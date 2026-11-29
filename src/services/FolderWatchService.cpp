#include "services/FolderWatchService.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <filesystem>
#include <utility>

#include "util/Diagnostics.h"
#include "util/Log.h"

namespace fs = std::filesystem;

namespace
{
    constexpr std::size_t kCoalescedEventReloadLimit = 64;
    using WatchState = hyperbrowse::services::FolderWatchService::SharedState;
    using ScopedHandle = std::unique_ptr<void, decltype(&CloseHandle)>;

    void RequestFullReload(hyperbrowse::services::FolderWatchUpdate* update,
                           std::wstring_view message = {})
    {
        if (!update)
        {
            return;
        }

        if (!update->requiresFullReload)
        {
            hyperbrowse::util::IncrementCounter(L"folder_watch.full_reload_fallbacks");
        }
        update->requiresFullReload = true;
        if (!message.empty())
        {
            update->message.assign(message);
        }
    }

    void MergeUpdate(hyperbrowse::services::FolderWatchUpdate& destination,
                     hyperbrowse::services::FolderWatchUpdate&& source)
    {
        if (destination.requestId != source.requestId)
        {
            destination = std::move(source);
            return;
        }

        if (destination.folderPath.empty())
        {
            destination.folderPath = std::move(source.folderPath);
        }

        if (!source.message.empty())
        {
            destination.message = std::move(source.message);
        }

        destination.requiresFullReload = destination.requiresFullReload || source.requiresFullReload;
        if (!source.events.empty())
        {
            destination.events.insert(destination.events.end(),
                                      std::make_move_iterator(source.events.begin()),
                                      std::make_move_iterator(source.events.end()));
            if (destination.events.size() >= kCoalescedEventReloadLimit)
            {
                RequestFullReload(&destination);
                destination.events.clear();
            }
        }
    }

    bool ShouldStop(const WatchState& sharedState, std::uint64_t requestId)
    {
        return sharedState.activeRequestId.load(std::memory_order_acquire) != requestId;
    }

    void QueueUpdate(WatchState& sharedState,
                     HWND targetWindow,
                     std::unique_ptr<hyperbrowse::services::FolderWatchUpdate> update)
    {
        if (!targetWindow || !update)
        {
            return;
        }

        bool postFailed = false;
        {
            std::scoped_lock lock(sharedState.mutex);
            if (ShouldStop(sharedState, update->requestId))
            {
                return;
            }
            if (sharedState.pendingUpdate)
            {
                MergeUpdate(*sharedState.pendingUpdate, std::move(*update));
            }
            else
            {
                if (update->events.size() >= kCoalescedEventReloadLimit)
                {
                    RequestFullReload(update.get());
                    update->events.clear();
                }
                sharedState.pendingUpdate = std::move(update);
            }

            if (!sharedState.updatePosted)
            {
                sharedState.updatePosted = PostMessageW(targetWindow,
                    hyperbrowse::services::FolderWatchService::kMessageId, 0, 0) != FALSE;
                postFailed = !sharedState.updatePosted;
            }
        }

        if (postFailed)
        {
            hyperbrowse::util::IncrementCounter(L"folder_watch.update_post_failed");
        }
    }

    std::wstring NormalizePath(std::wstring path)
    {
        std::replace(path.begin(), path.end(), L'/', L'\\');
        while (path.size() > 3 && !path.empty() && path.back() == L'\\')
        {
            path.pop_back();
        }
        return path;
    }

    std::wstring CombinePath(const std::wstring& folderPath, const std::wstring& relativePath)
    {
        fs::path combined = fs::path(folderPath) / fs::path(relativePath);
        return NormalizePath(combined.wstring());
    }

    HANDLE OpenWatchDirectory(const std::wstring& folderPath)
    {
        return CreateFileW(folderPath.c_str(), FILE_LIST_DIRECTORY,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                           OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED, nullptr);
    }

    void WatchLoop(WatchState& sharedState,
                   const hyperbrowse::services::FolderWatchService::OpenDirectoryCallback& openDirectory,
                   HWND targetWindow,
                   const std::wstring& folderPath,
                   bool recursive,
                   std::uint64_t requestId)
    {
        if (ShouldStop(sharedState, requestId))
        {
            return;
        }

        const auto queueReload = [&](std::wstring_view message)
        {
            if (ShouldStop(sharedState, requestId))
            {
                return;
            }
            auto update = std::make_unique<hyperbrowse::services::FolderWatchUpdate>();
            update->requestId = requestId;
            update->folderPath = folderPath;
            RequestFullReload(update.get(), message);
            QueueUpdate(sharedState, targetWindow, std::move(update));
        };

        const HANDLE openedDirectory = openDirectory(folderPath);
        if (!openedDirectory || openedDirectory == INVALID_HANDLE_VALUE)
        {
            queueReload(L"Failed to open the folder watcher handle.");
            return;
        }
        const ScopedHandle directoryHandle(openedDirectory, CloseHandle);
        const ScopedHandle stopEvent(CreateEventW(nullptr, TRUE, FALSE, nullptr), CloseHandle);
        if (!stopEvent)
        {
            hyperbrowse::util::LogLastError(L"CreateEventW(FolderWatchStop)");
            return;
        }

        {
            std::scoped_lock lock(sharedState.mutex);
            if (ShouldStop(sharedState, requestId))
            {
                return;
            }
            sharedState.stopEvent = stopEvent.get();
        }

        constexpr DWORD kNotifyFilter = FILE_NOTIFY_CHANGE_FILE_NAME
            | FILE_NOTIFY_CHANGE_DIR_NAME
            | FILE_NOTIFY_CHANGE_LAST_WRITE
            | FILE_NOTIFY_CHANGE_SIZE
            | FILE_NOTIFY_CHANGE_CREATION;
        std::array<BYTE, 64 * 1024> buffer{};
        hyperbrowse::services::FolderWatchNotificationParser notificationParser;

        while (!ShouldStop(sharedState, requestId))
        {
            const ScopedHandle completionEvent(CreateEventW(nullptr, TRUE, FALSE, nullptr), CloseHandle);
            if (!completionEvent)
            {
                hyperbrowse::util::LogLastError(L"CreateEventW(FolderWatchCompletion)");
                break;
            }

            OVERLAPPED overlapped{};
            overlapped.hEvent = completionEvent.get();
            DWORD bytesReturned = 0;
            const BOOL started = ReadDirectoryChangesW(directoryHandle.get(),
                                                       buffer.data(),
                                                       static_cast<DWORD>(buffer.size()),
                                                       recursive ? TRUE : FALSE,
                                                       kNotifyFilter,
                                                       &bytesReturned,
                                                       &overlapped,
                                                       nullptr);
            if (!started)
            {
                queueReload(L"ReadDirectoryChangesW failed for the current folder watcher.");
                break;
            }

            HANDLE waitHandles[] = {stopEvent.get(), completionEvent.get()};
            const DWORD waitResult = WaitForMultipleObjects(2, waitHandles, FALSE, INFINITE);
            DWORD bytesTransferred = 0;
            if (waitResult != WAIT_OBJECT_0 + 1)
            {
                CancelIoEx(directoryHandle.get(), &overlapped);
                // The kernel still owns the OVERLAPPED and buffer until completion.
                GetOverlappedResult(directoryHandle.get(), &overlapped, &bytesTransferred, TRUE);
                if (waitResult != WAIT_OBJECT_0)
                {
                    queueReload(L"Waiting for a folder watch notification failed.");
                }
                break;
            }

            const BOOL overlappedResult = GetOverlappedResult(directoryHandle.get(), &overlapped, &bytesTransferred, FALSE);
            if (!overlappedResult)
            {
                const DWORD error = GetLastError();
                if (error == ERROR_OPERATION_ABORTED && ShouldStop(sharedState, requestId))
                {
                    notificationParser.Reset();
                    break;
                }

                notificationParser.Reset();
                queueReload(error == ERROR_NOTIFY_ENUM_DIR
                    ? L"Folder watcher overflowed and requested a full reload."
                    : L"Folder watcher could not process a filesystem notification.");
                continue;
            }

            if (bytesTransferred == 0 || ShouldStop(sharedState, requestId))
            {
                continue;
            }

            auto update = std::make_unique<hyperbrowse::services::FolderWatchUpdate>();
            update->requestId = requestId;
            update->folderPath = folderPath;
            notificationParser.Append(buffer.data(), bytesTransferred, folderPath, update.get());

            if (!update->events.empty() || update->requiresFullReload)
            {
                QueueUpdate(sharedState, targetWindow, std::move(update));
            }
        }

        std::scoped_lock lock(sharedState.mutex);
        sharedState.stopEvent = nullptr;
    }
}

namespace hyperbrowse::services
{
    void FolderWatchNotificationParser::Append(const BYTE* buffer,
                                               DWORD bufferSize,
                                               const std::wstring& folderPath,
                                               FolderWatchUpdate* update)
    {
        if (!buffer || bufferSize < offsetof(FILE_NOTIFY_INFORMATION, FileName) || !update)
        {
            if (update)
            {
                RequestFullReload(update, L"Folder watcher received a malformed filesystem notification.");
            }
            Reset();
            return;
        }

        DWORD offset = 0;
        while (offset < bufferSize)
        {
            const DWORD remainingBytes = bufferSize - offset;
            if (remainingBytes < offsetof(FILE_NOTIFY_INFORMATION, FileName))
            {
                RequestFullReload(update, L"Folder watcher received a malformed filesystem notification.");
                Reset();
                return;
            }

            const auto* info = reinterpret_cast<const FILE_NOTIFY_INFORMATION*>(buffer + offset);
            const DWORD recordBytes = info->NextEntryOffset == 0 ? remainingBytes : info->NextEntryOffset;
            if (recordBytes < offsetof(FILE_NOTIFY_INFORMATION, FileName)
                || recordBytes > remainingBytes
                || info->FileNameLength > recordBytes - offsetof(FILE_NOTIFY_INFORMATION, FileName)
                || info->FileNameLength % sizeof(WCHAR) != 0)
            {
                RequestFullReload(update, L"Folder watcher received a malformed filesystem notification.");
                Reset();
                return;
            }

            const std::wstring relativePath(info->FileName, info->FileNameLength / sizeof(WCHAR));
            const std::wstring fullPath = CombinePath(folderPath, relativePath);
            if (info->Action != FILE_ACTION_RENAMED_NEW_NAME && !pendingRenameOldPath_.empty())
            {
                RequestFullReload(update, L"Folder watcher received an unpaired rename notification.");
                pendingRenameOldPath_.clear();
            }

            switch (info->Action)
            {
            case FILE_ACTION_ADDED:
                update->events.push_back({FolderWatchEventKind::Added, fullPath, {}});
                break;
            case FILE_ACTION_REMOVED:
                update->events.push_back({FolderWatchEventKind::Removed, fullPath, {}});
                break;
            case FILE_ACTION_MODIFIED:
                update->events.push_back({FolderWatchEventKind::Modified, fullPath, {}});
                break;
            case FILE_ACTION_RENAMED_OLD_NAME:
                if (!pendingRenameOldPath_.empty())
                {
                    RequestFullReload(update, L"Folder watcher received an unpaired rename notification.");
                }
                pendingRenameOldPath_ = fullPath;
                break;
            case FILE_ACTION_RENAMED_NEW_NAME:
                if (pendingRenameOldPath_.empty())
                {
                    RequestFullReload(update, L"Folder watcher received an unpaired rename notification.");
                }
                else
                {
                    update->events.push_back({FolderWatchEventKind::Renamed, fullPath, std::move(pendingRenameOldPath_)});
                    pendingRenameOldPath_.clear();
                }
                break;
            default:
                break;
            }

            if (info->NextEntryOffset == 0)
            {
                return;
            }
            offset += info->NextEntryOffset;
        }
    }

    void FolderWatchNotificationParser::Reset()
    {
        pendingRenameOldPath_.clear();
    }

    FolderWatchService::FolderWatchService(OpenDirectoryCallback openDirectory)
        : openDirectory_(openDirectory ? std::move(openDirectory) : OpenWatchDirectory)
    {
    }

    FolderWatchService::~FolderWatchService()
    {
        {
            std::scoped_lock lock(sharedState_.mutex);
            shuttingDown_ = true;
            StopLocked();
        }
        requestChanged_.notify_one();
        if (worker_.joinable())
        {
            worker_.join();
        }
    }

    std::uint64_t FolderWatchService::StartWatching(HWND targetWindow, std::wstring folderPath, bool recursive)
    {
        folderPath = NormalizePath(std::move(folderPath));
        std::uint64_t requestId{};
        {
            std::scoped_lock lock(sharedState_.mutex);
            StopLocked();
            requestId = ++nextRequestId_;
            sharedState_.activeRequestId.store(requestId, std::memory_order_release);
            pendingRequest_ = Request{requestId, targetWindow, std::move(folderPath), recursive};
            if (!worker_.joinable())
            {
                worker_ = std::thread(&FolderWatchService::WorkerLoop, this);
            }
        }
        requestChanged_.notify_one();
        return requestId;
    }

    void FolderWatchService::Stop()
    {
        std::scoped_lock lock(sharedState_.mutex);
        StopLocked();
    }

    void FolderWatchService::StopLocked()
    {
        sharedState_.activeRequestId.store(0, std::memory_order_release);
        pendingRequest_.reset();
        sharedState_.pendingUpdate.reset();
        sharedState_.updatePosted = false;
        if (sharedState_.stopEvent)
        {
            SetEvent(sharedState_.stopEvent);
        }
    }

    void FolderWatchService::WorkerLoop()
    {
        while (true)
        {
            Request request;
            {
                std::unique_lock lock(sharedState_.mutex);
                requestChanged_.wait(lock, [this] { return shuttingDown_ || pendingRequest_.has_value(); });
                if (shuttingDown_)
                {
                    return;
                }
                request = std::move(*pendingRequest_);
                pendingRequest_.reset();
            }
            util::LogInfo(L"Starting folder watch for " + request.folderPath);
            WatchLoop(sharedState_, openDirectory_, request.targetWindow, request.folderPath, request.recursive, request.id);
        }
    }

    std::unique_ptr<FolderWatchUpdate> FolderWatchService::TakePendingUpdate()
    {
        std::scoped_lock lock(sharedState_.mutex);
        sharedState_.updatePosted = false;
        return std::move(sharedState_.pendingUpdate);
    }
}
