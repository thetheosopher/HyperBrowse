#pragma once

#include <windows.h>

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace hyperbrowse::services
{
    enum class FolderWatchEventKind
    {
        Added,
        Removed,
        Modified,
        Renamed,
    };

    struct FolderWatchEvent
    {
        FolderWatchEventKind kind{FolderWatchEventKind::Modified};
        std::wstring path;
        std::wstring oldPath;
    };

    struct FolderWatchUpdate
    {
        std::uint64_t requestId{};
        std::wstring folderPath;
        std::vector<FolderWatchEvent> events;
        bool requiresFullReload{};
        std::wstring message;
    };

    class FolderWatchNotificationParser
    {
    public:
        void Append(const BYTE* buffer,
                    DWORD bufferSize,
                    const std::wstring& folderPath,
                    FolderWatchUpdate* update);
        void Reset();

    private:
        std::wstring pendingRenameOldPath_;
    };

    class FolderWatchService
    {
    public:
        static constexpr UINT kMessageId = WM_APP + 46;
        using OpenDirectoryCallback = std::function<HANDLE(const std::wstring&)>;

        struct SharedState
        {
            std::atomic_uint64_t activeRequestId{0};
            std::mutex mutex;
            HANDLE stopEvent{};
            std::unique_ptr<FolderWatchUpdate> pendingUpdate;
            bool updatePosted{};
        };

        explicit FolderWatchService(OpenDirectoryCallback openDirectory = {});
        ~FolderWatchService();

        std::uint64_t StartWatching(HWND targetWindow, std::wstring folderPath, bool recursive);
        void Stop(); // Invalidate the watch now; the worker drains the cancelled I/O.
        std::unique_ptr<FolderWatchUpdate> TakePendingUpdate();

    private:
        struct Request
        {
            std::uint64_t id{};
            HWND targetWindow{};
            std::wstring folderPath;
            bool recursive{};
        };

        void StopLocked();
        void WorkerLoop();

        SharedState sharedState_;
        OpenDirectoryCallback openDirectory_;
        std::condition_variable requestChanged_;
        std::optional<Request> pendingRequest_;
        bool shuttingDown_{};
        std::uint64_t nextRequestId_{};
        std::thread worker_;
    };
}