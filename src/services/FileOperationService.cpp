#include "services/FileOperationService.h"

#include <objbase.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <wrl/client.h>

#include <algorithm>
#include <cwctype>
#include <filesystem>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

#include "util/Diagnostics.h"

namespace hyperbrowse::services
{
    struct FileOperationSharedState
    {
        std::atomic_uint64_t activeRequestId{0};
        std::atomic_bool cancellationRequested{false};
        std::atomic_bool shutdown{false};
    };

    std::wstring FileOperationTypeToLabel(FileOperationType type);
}

namespace
{
    using Microsoft::WRL::ComPtr;
    namespace fs = std::filesystem;

    class ComScope
    {
    public:
        explicit ComScope(DWORD apartmentType)
        {
            const HRESULT result = CoInitializeEx(nullptr, apartmentType);
            shouldUninitialize_ = SUCCEEDED(result) || result == S_FALSE;
        }

        ~ComScope()
        {
            if (shouldUninitialize_)
            {
                CoUninitialize();
            }
        }

    private:
        bool shouldUninitialize_{};
    };

    void PostUpdate(HWND targetWindow,
                    std::unique_ptr<hyperbrowse::services::FileOperationUpdate> update,
                    const std::atomic_bool* shutdown = nullptr)
    {
        if (!targetWindow || (shutdown && shutdown->load(std::memory_order_acquire)))
        {
            return;
        }

        if (!PostMessageW(targetWindow,
                          hyperbrowse::services::FileOperationService::kMessageId,
                          0,
                          reinterpret_cast<LPARAM>(update.get())))
        {
            return;
        }

        update.release();
    }

    void PostConflictPlanUpdate(
        HWND targetWindow,
        std::unique_ptr<hyperbrowse::services::FileOperationConflictPlanUpdate> update,
        const std::atomic_bool* shutdown = nullptr)
    {
        if (!targetWindow || (shutdown && shutdown->load(std::memory_order_acquire)))
        {
            return;
        }

        if (!PostMessageW(targetWindow,
                          hyperbrowse::services::FileOperationService::kConflictPlanMessageId,
                          0,
                          reinterpret_cast<LPARAM>(update.get())))
        {
            hyperbrowse::util::IncrementCounter(L"service.file_operation.conflict_plan.post_failed");
            return;
        }

        update.release();
    }

    std::wstring PathFromShellItem(IShellItem* item)
    {
        if (!item)
        {
            return {};
        }

        PWSTR rawPath = nullptr;
        const HRESULT result = item->GetDisplayName(SIGDN_FILESYSPATH, &rawPath);
        if (FAILED(result) || !rawPath)
        {
            return {};
        }

        std::wstring path = rawPath;
        CoTaskMemFree(rawPath);
        return path;
    }

    std::wstring BuildCaseInsensitiveKey(std::wstring_view value)
    {
        std::wstring key(value);
        std::transform(key.begin(), key.end(), key.begin(), [](wchar_t character)
        {
            return static_cast<wchar_t>(std::towlower(static_cast<wint_t>(character)));
        });
        return key;
    }

    bool PathExists(const fs::path& path)
    {
        std::error_code error;
        const bool exists = fs::exists(path, error);
        return exists && !error;
    }

    std::wstring BuildNumericSuffixFileName(std::wstring_view fileName, std::size_t suffix)
    {
        const fs::path namePath(fileName);
        std::wstring stem = namePath.stem().wstring();
        const std::wstring extension = namePath.extension().wstring();
        if (stem.empty())
        {
            stem = std::wstring(fileName);
        }

        stem.append(L".");
        stem.append(std::to_wstring(suffix));
        stem.append(extension);
        return stem;
    }

    DWORD BuildOperationFlags(hyperbrowse::services::FileOperationType type,
                              hyperbrowse::services::FileConflictPolicy conflictPolicy,
                              bool showShellProgress)
    {
        DWORD flags = FOFX_SHOWELEVATIONPROMPT | FOF_NOCONFIRMMKDIR | FOFX_NOCOPYHOOKS;
        if (type == hyperbrowse::services::FileOperationType::Copy
            || type == hyperbrowse::services::FileOperationType::Move
            || !showShellProgress)
        {
            flags |= FOF_SILENT;
        }

        if (conflictPolicy == hyperbrowse::services::FileConflictPolicy::OverwriteExisting
            && (type == hyperbrowse::services::FileOperationType::Copy
                || type == hyperbrowse::services::FileOperationType::Move))
        {
            flags |= FOF_NOCONFIRMATION;
        }

        if (type == hyperbrowse::services::FileOperationType::DeleteRecycleBin)
        {
            flags |= FOF_ALLOWUNDO | FOFX_RECYCLEONDELETE | FOF_NOCONFIRMATION;
        }
        else if (type == hyperbrowse::services::FileOperationType::DeletePermanent)
        {
            flags |= FOF_NOCONFIRMATION;
        }

        return flags;
    }

    class FileOperationProgressSink final : public IFileOperationProgressSink
    {
    public:
        void SetCancellationState(std::shared_ptr<const hyperbrowse::services::FileOperationSharedState> sharedState,
                                  std::uint64_t requestId) noexcept
        {
            sharedState_ = std::move(sharedState);
            requestId_ = requestId;
        }

        void SetProgressTarget(HWND targetWindow, std::uint64_t requestId) noexcept
        {
            progressTargetWindow_ = targetWindow;
            progressRequestId_ = requestId;
            hasPostedProgressPercent_ = false;
            lastPostedProgressPercent_ = 0;
        }

        const std::vector<std::wstring>& SucceededSourcePaths() const noexcept
        {
            return succeededSourcePaths_;
        }

        const std::vector<std::wstring>& CreatedPaths() const noexcept
        {
            return createdPaths_;
        }

        std::size_t FailedCount() const noexcept
        {
            return failedCount_;
        }

        HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** object) override
        {
            if (!object)
            {
                return E_POINTER;
            }

            if (riid == IID_IUnknown || riid == IID_IFileOperationProgressSink)
            {
                *object = static_cast<IFileOperationProgressSink*>(this);
                AddRef();
                return S_OK;
            }

            *object = nullptr;
            return E_NOINTERFACE;
        }

        ULONG STDMETHODCALLTYPE AddRef() override
        {
            return static_cast<ULONG>(InterlockedIncrement(&refCount_));
        }

        ULONG STDMETHODCALLTYPE Release() override
        {
            const ULONG count = static_cast<ULONG>(InterlockedDecrement(&refCount_));
            if (count == 0)
            {
                delete this;
            }
            return count;
        }

        HRESULT STDMETHODCALLTYPE StartOperations() override
        {
            return S_OK;
        }

        HRESULT STDMETHODCALLTYPE FinishOperations(HRESULT) override
        {
            return S_OK;
        }

        HRESULT STDMETHODCALLTYPE PreRenameItem(DWORD, IShellItem*, LPCWSTR) override
        {
            return IsCancellationRequested() ? E_ABORT : S_OK;
        }

        HRESULT STDMETHODCALLTYPE PostRenameItem(DWORD,
                                                 IShellItem* item,
                                                 LPCWSTR newName,
                                                 HRESULT result,
                                                 IShellItem* newlyCreated) override
        {
            RecordResult(item, result, newlyCreated, {}, newName);
            return S_OK;
        }

        HRESULT STDMETHODCALLTYPE PreMoveItem(DWORD, IShellItem*, IShellItem*, LPCWSTR) override
        {
            return IsCancellationRequested() ? E_ABORT : S_OK;
        }

        HRESULT STDMETHODCALLTYPE PostMoveItem(DWORD,
                                               IShellItem* item,
                                               IShellItem*,
                                               LPCWSTR,
                                               HRESULT result,
                                               IShellItem* newlyCreated) override
        {
            RecordResult(item, result, newlyCreated);
            return S_OK;
        }

        HRESULT STDMETHODCALLTYPE PreCopyItem(DWORD, IShellItem*, IShellItem*, LPCWSTR) override
        {
            return IsCancellationRequested() ? E_ABORT : S_OK;
        }

        HRESULT STDMETHODCALLTYPE PostCopyItem(DWORD,
                                               IShellItem* item,
                                               IShellItem*,
                                               LPCWSTR,
                                               HRESULT result,
                                               IShellItem* newlyCreated) override
        {
            RecordResult(item, result, newlyCreated);
            return S_OK;
        }

        HRESULT STDMETHODCALLTYPE PreDeleteItem(DWORD, IShellItem* item) override
        {
            if (IsCancellationRequested())
            {
                return E_ABORT;
            }

            pendingDeleteSourcePaths_.push_back(PathFromShellItem(item));
            return S_OK;
        }

        HRESULT STDMETHODCALLTYPE PostDeleteItem(DWORD,
                                                 IShellItem* item,
                                                 HRESULT result,
                                                 IShellItem* newlyCreated) override
        {
            const std::wstring fallbackSourcePath = nextPendingDeleteSourcePathIndex_ < pendingDeleteSourcePaths_.size()
                ? pendingDeleteSourcePaths_[nextPendingDeleteSourcePathIndex_++]
                : std::wstring{};
            RecordResult(item, result, newlyCreated, fallbackSourcePath);
            return S_OK;
        }

        HRESULT STDMETHODCALLTYPE PreNewItem(DWORD, IShellItem*, LPCWSTR) override
        {
            return S_OK;
        }

        HRESULT STDMETHODCALLTYPE PostNewItem(DWORD,
                                              IShellItem*,
                                              LPCWSTR,
                                              LPCWSTR,
                                              DWORD,
                                              HRESULT,
                                              IShellItem*) override
        {
            return S_OK;
        }

        HRESULT STDMETHODCALLTYPE UpdateProgress(UINT workTotal, UINT workSoFar) override
        {
            if (IsCancellationRequested())
            {
                return E_ABORT;
            }

            if (progressTargetWindow_
                && workTotal > 0
                && sharedState_
                && !sharedState_->shutdown.load(std::memory_order_acquire))
            {
                const UINT boundedWorkSoFar = (std::min)(workSoFar, workTotal);
                const UINT progressPercent = static_cast<UINT>(
                    (static_cast<std::uint64_t>(boundedWorkSoFar) * 100) / workTotal);
                if (hasPostedProgressPercent_ && progressPercent <= lastPostedProgressPercent_)
                {
                    return S_OK;
                }

                auto* progress = new hyperbrowse::services::FileOperationProgress();
                progress->requestId = progressRequestId_;
                progress->completed = boundedWorkSoFar;
                progress->total = workTotal;
                if (PostMessageW(progressTargetWindow_,
                                  hyperbrowse::services::FileOperationService::kProgressMessageId,
                                  0,
                                  reinterpret_cast<LPARAM>(progress)))
                {
                    hasPostedProgressPercent_ = true;
                    lastPostedProgressPercent_ = progressPercent;
                }
                else
                {
                    delete progress;
                }
            }
            return S_OK;
        }

        HRESULT STDMETHODCALLTYPE ResetTimer() override
        {
            return S_OK;
        }

        HRESULT STDMETHODCALLTYPE PauseTimer() override
        {
            return S_OK;
        }

        HRESULT STDMETHODCALLTYPE ResumeTimer() override
        {
            return S_OK;
        }

    private:
        bool IsCancellationRequested() const noexcept
        {
            return sharedState_
                && (sharedState_->shutdown.load(std::memory_order_acquire)
                    || sharedState_->activeRequestId.load(std::memory_order_acquire) != requestId_);
        }

        void RecordResult(IShellItem* sourceItem,
                          HRESULT result,
                          IShellItem* newlyCreated,
                          std::wstring_view fallbackSourcePath = {},
                          LPCWSTR renameName = nullptr)
        {
            if (SUCCEEDED(result))
            {
                std::wstring sourcePath = PathFromShellItem(sourceItem);
                if (sourcePath.empty() && !fallbackSourcePath.empty())
                {
                    sourcePath.assign(fallbackSourcePath);
                }
                if (!sourcePath.empty())
                {
                    succeededSourcePaths_.push_back(sourcePath);
                }

                std::wstring createdPath = PathFromShellItem(newlyCreated);
                if (createdPath.empty() && renameName && !sourcePath.empty())
                {
                    const fs::path sourceFilePath(sourcePath);
                    if (!sourceFilePath.parent_path().empty())
                    {
                        createdPath = (sourceFilePath.parent_path() / renameName).wstring();
                    }
                }
                if (!createdPath.empty())
                {
                    createdPaths_.push_back(createdPath);
                }
                return;
            }

            ++failedCount_;
        }

        volatile long refCount_{1};
        HWND progressTargetWindow_{};
        std::uint64_t progressRequestId_{};
        std::vector<std::wstring> succeededSourcePaths_;
        std::vector<std::wstring> createdPaths_;
        std::vector<std::wstring> pendingDeleteSourcePaths_;
        std::size_t nextPendingDeleteSourcePathIndex_{};
        std::size_t failedCount_{};
        std::shared_ptr<const hyperbrowse::services::FileOperationSharedState> sharedState_;
        std::uint64_t requestId_{};
        UINT lastPostedProgressPercent_{};
        bool hasPostedProgressPercent_{};
    };

    std::wstring BuildCompletionMessage(hyperbrowse::services::FileOperationType type,
                                        std::size_t requestedCount,
                                        std::size_t succeededCount,
                                        std::size_t failedCount,
                                        bool aborted)
    {
        std::wstring message = hyperbrowse::services::FileOperationTypeToLabel(type);
        message.append(L" finished.");

        if (requestedCount > 0)
        {
            message.append(L" Success: ");
            message.append(std::to_wstring(succeededCount));
            message.append(L" of ");
            message.append(std::to_wstring(requestedCount));
            message.append(L" item(s).");
        }

        if (failedCount > 0)
        {
            message.append(L" Failures: ");
            message.append(std::to_wstring(failedCount));
            message.append(L".");
        }

        if (aborted)
        {
            message.append(L" Some operations were cancelled or skipped.");
        }

        return message;
    }
}

namespace hyperbrowse::services
{
    bool TryCaptureFileOperationPathState(std::wstring_view path,
                                          FileOperationPathState* state) noexcept
    {
        if (!state || path.empty())
        {
            return false;
        }

        *state = {};
        const std::wstring pathCopy(path);
        const HANDLE file = CreateFileW(
            pathCopy.c_str(),
            FILE_READ_ATTRIBUTES,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
            nullptr,
            OPEN_EXISTING,
            FILE_FLAG_BACKUP_SEMANTICS,
            nullptr);
        if (file == INVALID_HANDLE_VALUE)
        {
            return false;
        }

        BY_HANDLE_FILE_INFORMATION information{};
        const bool captured = GetFileInformationByHandle(file, &information) != FALSE;
        CloseHandle(file);
        if (!captured)
        {
            return false;
        }

        state->volumeSerial = information.dwVolumeSerialNumber;
        state->fileIndex = (static_cast<std::uint64_t>(information.nFileIndexHigh) << 32)
            | information.nFileIndexLow;
        state->size = (static_cast<std::uint64_t>(information.nFileSizeHigh) << 32)
            | information.nFileSizeLow;
        state->lastWriteTime = (static_cast<std::uint64_t>(information.ftLastWriteTime.dwHighDateTime) << 32)
            | information.ftLastWriteTime.dwLowDateTime;
        state->attributes = information.dwFileAttributes;
        state->valid = true;
        return true;
    }

    std::vector<FileOperationPathState> CaptureFileOperationPathStates(
        const std::vector<std::wstring>& paths)
    {
        std::vector<FileOperationPathState> states;
        states.reserve(paths.size());
        for (const std::wstring& path : paths)
        {
            FileOperationPathState state;
            TryCaptureFileOperationPathState(path, &state);
            states.push_back(state);
        }
        return states;
    }

    FileConflictPlan PlanDestinationConflicts(const std::vector<std::wstring>& sourcePaths,
                                              std::wstring_view destinationFolder,
                                              FileConflictPolicy conflictPolicy,
                                              const std::function<bool()>& shouldCancel)
    {
        FileConflictPlan plan;
        if (destinationFolder.empty()
            || (conflictPolicy != FileConflictPolicy::OverwriteExisting
                && conflictPolicy != FileConflictPolicy::AutoRenameNumericSuffix))
        {
            return plan;
        }

        const fs::path destinationRoot(destinationFolder);
        std::unordered_set<std::wstring> queuedNames;
        if (conflictPolicy == FileConflictPolicy::AutoRenameNumericSuffix)
        {
            plan.targetLeafNames.resize(sourcePaths.size());
        }

        for (std::size_t index = 0; index < sourcePaths.size(); ++index)
        {
            if (shouldCancel && shouldCancel())
            {
                return plan;
            }

            const std::wstring fileName = fs::path(sourcePaths[index]).filename().wstring();
            if (fileName.empty())
            {
                continue;
            }

            const std::wstring fileKey = BuildCaseInsensitiveKey(fileName);
            const bool conflictsWithDestination = PathExists(destinationRoot / fileName);
            const bool conflictsWithQueuedName = queuedNames.contains(fileKey);
            const bool hasConflict = conflictsWithDestination || conflictsWithQueuedName;

            if (!hasConflict)
            {
                queuedNames.insert(fileKey);
                continue;
            }

            ++plan.conflictCount;
            if (conflictPolicy == FileConflictPolicy::OverwriteExisting)
            {
                queuedNames.insert(fileKey);
                continue;
            }

            for (std::size_t suffix = 1;; ++suffix)
            {
                if (shouldCancel && shouldCancel())
                {
                    return plan;
                }

                const std::wstring renamedFileName = BuildNumericSuffixFileName(fileName, suffix);
                const std::wstring renamedKey = BuildCaseInsensitiveKey(renamedFileName);
                if (queuedNames.contains(renamedKey) || PathExists(destinationRoot / renamedFileName))
                {
                    continue;
                }

                plan.targetLeafNames[index] = renamedFileName;
                queuedNames.insert(renamedKey);
                ++plan.renamedCount;
                break;
            }
        }

        return plan;
    }

    std::wstring FileOperationTypeToLabel(FileOperationType type)
    {
        switch (type)
        {
        case FileOperationType::Rename:
            return L"Rename";
        case FileOperationType::Move:
            return L"Move";
        case FileOperationType::DeleteRecycleBin:
            return L"Delete";
        case FileOperationType::DeletePermanent:
            return L"Permanent delete";
        case FileOperationType::Copy:
        default:
            return L"Copy";
        }
    }

    std::wstring FileOperationTypeToActivityLabel(FileOperationType type)
    {
        switch (type)
        {
        case FileOperationType::Rename:
            return L"Renaming";
        case FileOperationType::Move:
            return L"Moving";
        case FileOperationType::DeleteRecycleBin:
            return L"Deleting";
        case FileOperationType::DeletePermanent:
            return L"Deleting permanently";
        case FileOperationType::Copy:
        default:
            return L"Copying";
        }
    }

    FileOperationService::FileOperationService(PerformOperationsCallback performOperationsCallback)
        : sharedState_(std::make_shared<FileOperationSharedState>())
        , executor_(1, 1)
        , performOperationsCallback_(std::move(performOperationsCallback))
    {
    }

    FileOperationService::~FileOperationService()
    {
        Shutdown();
    }

    void FileOperationService::Cancel() noexcept
    {
        sharedState_->activeRequestId.fetch_add(1, std::memory_order_acq_rel);
        sharedState_->cancellationRequested.store(true, std::memory_order_release);
        cancellationCount_.fetch_add(1, std::memory_order_relaxed);
        util::IncrementCounter(L"service.file_operation.cancelled");
    }

    void FileOperationService::Shutdown() noexcept
    {
        sharedState_->shutdown.store(true, std::memory_order_release);
        Cancel();
        executor_.Shutdown();
    }

    bool FileOperationService::IsCancellationRequested() const noexcept
    {
        return sharedState_->shutdown.load(std::memory_order_acquire)
            || sharedState_->cancellationRequested.load(std::memory_order_acquire);
    }

    bool FileOperationService::IsShutdownRequested() const noexcept
    {
        return sharedState_->shutdown.load(std::memory_order_acquire);
    }

    std::uint64_t FileOperationService::StartConflictPlanning(
        HWND targetWindow,
        std::vector<std::wstring> sourcePaths,
        std::wstring destinationFolder,
        std::vector<std::wstring> identityPaths)
    {
        Cancel();

        const std::uint64_t requestId = nextRequestId_.fetch_add(1, std::memory_order_acq_rel) + 1;
        sharedState_->activeRequestId.store(requestId, std::memory_order_release);
        sharedState_->cancellationRequested.store(false, std::memory_order_release);

        const bool accepted = executor_.Post(
            [sharedState = sharedState_,
             targetWindow,
             sourcePaths = std::move(sourcePaths),
             destinationFolder = std::move(destinationFolder),
             identityPaths = std::move(identityPaths),
             requestId]() mutable
        {
            auto update = std::make_unique<FileOperationConflictPlanUpdate>();
            update->requestId = requestId;

            const auto isCancelled = [&]()
            {
                return sharedState->shutdown.load(std::memory_order_acquire)
                    || sharedState->cancellationRequested.load(std::memory_order_acquire)
                    || sharedState->activeRequestId.load(std::memory_order_acquire) != requestId;
            };

            try
            {
                if (!isCancelled())
                {
                    std::error_code error;
                    if (!fs::is_directory(fs::path(destinationFolder), error) || error)
                    {
                        update->message = L"The selected destination folder is no longer available.";
                    }
                    else
                    {
                        update->conflictPlan = PlanDestinationConflicts(
                            sourcePaths,
                            destinationFolder,
                            FileConflictPolicy::AutoRenameNumericSuffix,
                            isCancelled);
                        for (const std::wstring& path : identityPaths)
                        {
                            if (isCancelled())
                            {
                                break;
                            }
                            FileOperationPathState state;
                            TryCaptureFileOperationPathState(path, &state);
                            update->pathStates.push_back(state);
                        }
                    }
                }
                update->cancelled = isCancelled();
                if (update->cancelled)
                {
                    update->conflictPlan = {};
                    update->pathStates.clear();
                }
            }
            catch (const std::exception&)
            {
                update->message = L"Could not check destination filename conflicts.";
            }
            catch (...)
            {
                update->message = L"Could not check destination filename conflicts.";
            }

            PostConflictPlanUpdate(targetWindow, std::move(update), &sharedState->shutdown);
        });

        if (!accepted)
        {
            util::IncrementCounter(L"service.file_operation.conflict_plan.queue_rejected");
            auto update = std::make_unique<FileOperationConflictPlanUpdate>();
            update->requestId = requestId;
            update->message = L"The destination filename check could not be queued.";
            PostConflictPlanUpdate(targetWindow, std::move(update), &sharedState_->shutdown);
        }

        util::RecordMaximum(L"service.file_operation.queue_depth_peak",
                            executor_.PeakPendingTaskCount());

        return requestId;
    }

    std::uint64_t FileOperationService::Start(HWND targetWindow,
                                              HWND ownerWindow,
                                              FileOperationType type,
                                              std::vector<std::wstring> sourcePaths,
                                              std::wstring destinationFolder,
                                              FileConflictPolicy conflictPolicy,
                                              std::vector<std::wstring> targetLeafNames,
                                              bool showShellProgress)
    {
        Cancel();

        const std::uint64_t requestId = nextRequestId_.fetch_add(1, std::memory_order_acq_rel) + 1;
        sharedState_->activeRequestId.store(requestId, std::memory_order_release);
        sharedState_->cancellationRequested.store(false, std::memory_order_release);
        if (targetLeafNames.size() != sourcePaths.size())
        {
            targetLeafNames.clear();
        }

        const std::size_t requestedItemCount = sourcePaths.size();
        const std::wstring requestedDestinationFolder = destinationFolder;
        const bool accepted = executor_.Post(
            [sharedState = sharedState_,
             targetWindow,
             ownerWindow,
             type,
             sourcePaths = std::move(sourcePaths),
             destinationFolder = std::move(destinationFolder),
             conflictPolicy,
             showShellProgress,
             targetLeafNames = std::move(targetLeafNames),
             performOperationsCallback = performOperationsCallback_,
             requestId]() mutable
        {
            auto update = std::make_unique<FileOperationUpdate>();
            update->requestId = requestId;
            update->type = type;
            update->conflictPolicy = conflictPolicy;
            update->requestedCount = sourcePaths.size();
            update->destinationFolder = destinationFolder;
            update->finished = true;

            const auto performOperation = [&]()
            {
                const auto isCancelled = [&]()
                {
                    return sharedState->shutdown.load(std::memory_order_acquire)
                        || sharedState->activeRequestId.load(std::memory_order_acquire) != requestId;
                };

                if (sourcePaths.empty())
                {
                    update->message = L"No files were selected for the requested file operation.";
                    return;
                }

                if (isCancelled())
                {
                    update->aborted = true;
                    update->message = L"The file operation was cancelled.";
                    return;
                }

                ComScope comScope(COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);

                ComPtr<IFileOperation> operation;
                HRESULT result = CoCreateInstance(CLSID_FileOperation,
                                                  nullptr,
                                                  CLSCTX_INPROC_SERVER,
                                                  IID_PPV_ARGS(operation.GetAddressOf()));
                if (FAILED(result) || !operation)
                {
                    update->failedCount = sourcePaths.size();
                    update->message = L"Failed to initialize the Windows file operation service.";
                    return;
                }

                operation->SetOwnerWindow(ownerWindow);
                operation->SetOperationFlags(BuildOperationFlags(type, conflictPolicy, showShellProgress));

                ComPtr<IShellItem> destinationItem;
                if (type == FileOperationType::Copy || type == FileOperationType::Move)
                {
                    result = SHCreateItemFromParsingName(destinationFolder.c_str(), nullptr, IID_PPV_ARGS(destinationItem.GetAddressOf()));
                    if (FAILED(result) || !destinationItem)
                    {
                        update->failedCount = sourcePaths.size();
                        update->message = L"Failed to open the destination folder for the requested file operation.";
                        return;
                    }
                }

                auto* sink = new FileOperationProgressSink();
                sink->SetCancellationState(sharedState, requestId);
                sink->SetProgressTarget(targetWindow, requestId);
                DWORD sinkCookie = 0;
                result = operation->Advise(sink, &sinkCookie);
                if (FAILED(result))
                {
                    sink->Release();
                    update->failedCount = sourcePaths.size();
                    update->message = L"Failed to register the Windows file operation progress sink.";
                    return;
                }

                std::size_t queueFailures = 0;
                std::size_t queuedCount = 0;
                for (std::size_t index = 0; index < sourcePaths.size(); ++index)
                {
                    const std::wstring& sourcePath = sourcePaths[index];
                    ComPtr<IShellItem> sourceItem;
                    result = SHCreateItemFromParsingName(sourcePath.c_str(), nullptr, IID_PPV_ARGS(sourceItem.GetAddressOf()));
                    if (FAILED(result) || !sourceItem)
                    {
                        ++queueFailures;
                        continue;
                    }

                    const wchar_t* targetLeafName = nullptr;
                    if ((type == FileOperationType::Copy || type == FileOperationType::Move || type == FileOperationType::Rename)
                        && index < targetLeafNames.size()
                        && !targetLeafNames[index].empty())
                    {
                        targetLeafName = targetLeafNames[index].c_str();
                    }

                    switch (type)
                    {
                    case FileOperationType::Copy:
                        result = operation->CopyItem(sourceItem.Get(), destinationItem.Get(), targetLeafName, nullptr);
                        break;
                    case FileOperationType::Move:
                        result = operation->MoveItem(sourceItem.Get(), destinationItem.Get(), targetLeafName, nullptr);
                        break;
                    case FileOperationType::Rename:
                        result = targetLeafName
                            ? operation->RenameItem(sourceItem.Get(), targetLeafName, nullptr)
                            : E_INVALIDARG;
                        break;
                    case FileOperationType::DeleteRecycleBin:
                    case FileOperationType::DeletePermanent:
                        result = operation->DeleteItem(sourceItem.Get(), nullptr);
                        break;
                    default:
                        result = E_NOTIMPL;
                        break;
                    }

                    if (FAILED(result))
                    {
                        ++queueFailures;
                        continue;
                    }

                    ++queuedCount;
                }

                if (isCancelled())
                {
                    operation->Unadvise(sinkCookie);
                    sink->Release();
                    update->aborted = true;
                    update->message = L"The file operation was cancelled.";
                    return;
                }

                if (queuedCount == 0)
                {
                    operation->Unadvise(sinkCookie);
                    sink->Release();
                    update->failedCount = queueFailures;
                    update->message = L"No files could be queued for the requested file operation.";
                    return;
                }

                result = performOperationsCallback
                    ? performOperationsCallback()
                    : operation->PerformOperations();
                BOOL aborted = FALSE;
                operation->GetAnyOperationsAborted(&aborted);
                operation->Unadvise(sinkCookie);

                update->aborted = aborted != FALSE || isCancelled();
                update->failedCount = queueFailures + sink->FailedCount();
                update->succeededSourcePaths = sink->SucceededSourcePaths();
                update->createdPaths = sink->CreatedPaths();
                sink->Release();

                if (FAILED(result) && update->succeededSourcePaths.empty())
                {
                    update->failedCount = (std::max)(update->failedCount, sourcePaths.size());
                    update->message = L"The Windows file operation did not complete successfully.";
                    return;
                }

                update->message = BuildCompletionMessage(type,
                                                         update->requestedCount,
                                                         update->succeededSourcePaths.size(),
                                                         update->failedCount,
                                                         update->aborted);
            };

            try
            {
                // Shell windows and the COM apartment must finish tearing down before
                // the UI restores activation or starts the next queued operation.
                performOperation();
            }
            catch (const std::exception&)
            {
                update->failedCount = update->requestedCount;
                update->message = L"The file operation failed unexpectedly.";
            }
            catch (...)
            {
                update->failedCount = update->requestedCount;
                update->message = L"The file operation failed unexpectedly.";
            }

            if (!sharedState->shutdown.load(std::memory_order_acquire)
                && (type == FileOperationType::Copy
                    || type == FileOperationType::Move
                    || type == FileOperationType::Rename))
            {
                update->createdPathStates = CaptureFileOperationPathStates(update->createdPaths);
                if (type == FileOperationType::Copy)
                {
                    update->succeededSourcePathStates = CaptureFileOperationPathStates(update->succeededSourcePaths);
                }
            }
            PostUpdate(targetWindow, std::move(update), &sharedState->shutdown);
        });

        if (!accepted)
        {
            util::IncrementCounter(L"service.file_operation.queue_rejected");
            auto update = std::make_unique<FileOperationUpdate>();
            update->requestId = requestId;
            update->type = type;
            update->conflictPolicy = conflictPolicy;
            update->requestedCount = requestedItemCount;
            update->failedCount = requestedItemCount;
            update->destinationFolder = requestedDestinationFolder;
            update->finished = true;
            update->aborted = true;
            update->message = L"The file operation could not be queued.";
            PostUpdate(targetWindow, std::move(update), &sharedState_->shutdown);
        }

        util::RecordMaximum(L"service.file_operation.queue_depth_peak",
                            executor_.PeakPendingTaskCount());

        return requestId;
    }
}
