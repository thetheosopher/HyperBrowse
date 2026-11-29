#pragma once

#include <windows.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "services/FileOperationService.h"
#include "services/XmpSidecar.h"

namespace hyperbrowse::services
{
    struct UserMetadataEntry
    {
        int rating{};
        std::wstring tags;
        bool picked{};
        std::wstring colorLabel;

        bool operator==(const UserMetadataEntry&) const = default;
    };

    struct UserMetadataSidecarUpdate
    {
        std::vector<std::wstring> imagePaths;
        std::wstring errorMessage;
    };

    class UserMetadataStore
    {
    public:
        static constexpr UINT kMessageId = WM_APP + 76;
        static constexpr UINT kXmpSidecarMessageId = WM_APP + 79;

        explicit UserMetadataStore(std::wstring storageDirectory = {});
        ~UserMetadataStore();

        UserMetadataStore(const UserMetadataStore&) = delete;
        UserMetadataStore& operator=(const UserMetadataStore&) = delete;

        UserMetadataEntry EntryForPath(std::wstring_view filePath, bool requestXmpRead = true) const;
        void SetRating(const std::vector<std::wstring>& filePaths, int rating);
        void SetTags(const std::vector<std::wstring>& filePaths, std::wstring_view tags);
        void SetPicked(const std::vector<std::wstring>& filePaths, bool picked);
        void SetXmpSidecarFields(const std::vector<std::wstring>& filePaths, const XmpSidecarUpdate& update);
        void BackfillXmpSidecars(const std::vector<std::wstring>& filePaths);
        void ApplyFileOperationUpdate(FileOperationType type,
                                      const std::vector<std::wstring>& sourcePaths,
                                      const std::vector<std::wstring>& createdPaths,
                                      const std::vector<FileOperationPathState>& createdPathStates = {},
                                      FileConflictPolicy conflictPolicy = FileConflictPolicy::PromptShell,
                                      HWND ownerWindow = nullptr);

        void SetNotificationWindow(HWND window) noexcept;
        std::wstring LastSaveError() const;
        bool Flush(std::chrono::milliseconds timeout, std::wstring* errorMessage = nullptr);
        bool FlushXmpSidecarWork(std::chrono::milliseconds timeout, std::wstring* errorMessage = nullptr);
        void Shutdown();

    private:
        struct PendingMutation
        {
            std::optional<UserMetadataEntry> entry;
            std::uint64_t generation{};
        };

        struct CachedXmpSidecar
        {
            bool checked{};
            bool loading{};
            XmpSidecarReadResult result;
        };

        struct XmpWorkItem
        {
            enum class Kind
            {
                Read,
                Write,
                Backfill,
                FileOperation,
            };

            Kind kind{Kind::Read};
            std::wstring imagePath;
            std::wstring destinationImagePath;
            XmpSidecarUpdate update;
            UserMetadataEntry appEntry;
            FileOperationType fileOperationType{FileOperationType::Copy};
            FileConflictPolicy conflictPolicy{FileConflictPolicy::PromptShell};
            HWND ownerWindow{};
            std::uint64_t generation{};
        };

        void EnsureLoadedLocked() const;
        bool LoadLocked() const;
        void QueueSaveLocked(const std::vector<std::wstring>& changedKeys);
        void QueueXmpReadLocked(std::wstring imagePath, const std::wstring& normalizedPath) const;
        void QueueXmpWriteLocked(std::wstring imagePath, XmpSidecarUpdate update);
        void QueueXmpBackfillLocked(std::wstring imagePath, UserMetadataEntry appEntry);
        void QueueXmpFileOperationLocked(FileOperationType type,
                                         std::wstring sourceImagePath,
                                         std::wstring destinationImagePath,
                                         FileConflictPolicy conflictPolicy,
                                         HWND ownerWindow);
        void InvalidateXmpSidecarCacheLocked(std::wstring_view imagePath, bool includeDescendants);
        void XmpSidecarWorkerLoop() noexcept;
        void PostXmpSidecarNotification(UserMetadataSidecarUpdate update) const noexcept;
        void SaveWorkerLoop() noexcept;
        static std::wstring NormalizeTags(std::wstring_view tags);
        static bool IsEmptyEntry(const UserMetadataEntry& entry) noexcept;

        std::wstring storageDirectory_;
        std::wstring metadataFilePath_;
        std::wstring lockFilePath_;

        mutable std::mutex mutex_;
        mutable bool loaded_{};
        mutable std::unordered_map<std::wstring, UserMetadataEntry> entries_;
        std::unordered_map<std::wstring, PendingMutation> pendingMutations_;
        std::uint64_t mutationGeneration_{};
        mutable std::unordered_map<std::wstring, CachedXmpSidecar> xmpSidecarCache_;
        mutable std::deque<XmpWorkItem> xmpWorkQueue_;
        mutable std::condition_variable xmpWorkAvailable_;
        mutable std::condition_variable xmpWorkFinished_;
        bool xmpShuttingDown_{};
        bool xmpShutdownComplete_{};
        std::uint64_t xmpRequestedGeneration_{};
        std::uint64_t xmpCompletedGeneration_{};
        std::wstring lastXmpSidecarError_;

        mutable std::mutex saveMutex_;
        std::condition_variable saveAvailable_;
        std::condition_variable saveFinished_;
        std::uint64_t requestedSaveGeneration_{};
        std::uint64_t attemptedSaveGeneration_{};
        std::uint64_t successfulSaveGeneration_{};
        bool saveShuttingDown_{};
        bool shutdownComplete_{};
        std::wstring lastSaveError_;
        std::atomic<HWND> notificationWindow_{nullptr};
        std::thread xmpWorker_;
        std::thread saveWorker_;
    };
}
