#pragma once

#include <windows.h>

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "util/BackgroundExecutor.h"

namespace hyperbrowse::services
{
    struct FileOperationSharedState;

    enum class FileOperationType : int
    {
        Copy = 0,
        Move = 1,
        DeleteRecycleBin = 2,
        DeletePermanent = 3,
        Rename = 4,
    };

    enum class FileConflictPolicy : int
    {
        PromptShell = 0,
        OverwriteExisting = 1,
        AutoRenameNumericSuffix = 2,
    };

    struct FileConflictPlan
    {
        std::size_t conflictCount{};
        std::size_t renamedCount{};
        std::vector<std::wstring> targetLeafNames;
    };

    struct FileOperationPathState
    {
        std::uint64_t volumeSerial{};
        std::uint64_t fileIndex{};
        std::uint64_t size{};
        std::uint64_t lastWriteTime{};
        std::uint32_t attributes{};
        bool valid{};

        bool operator==(const FileOperationPathState&) const = default;
    };

    bool TryCaptureFileOperationPathState(std::wstring_view path,
                                          FileOperationPathState* state) noexcept;
    std::vector<FileOperationPathState> CaptureFileOperationPathStates(
        const std::vector<std::wstring>& paths);

    struct FileOperationUpdate
    {
        std::uint64_t requestId{};
        FileOperationType type{FileOperationType::Copy};
        FileConflictPolicy conflictPolicy{FileConflictPolicy::PromptShell};
        std::size_t requestedCount{};
        std::size_t failedCount{};
        std::vector<std::wstring> succeededSourcePaths;
        std::vector<FileOperationPathState> succeededSourcePathStates;
        std::vector<std::wstring> createdPaths;
        std::vector<FileOperationPathState> createdPathStates;
        std::wstring destinationFolder;
        bool finished{};
        bool aborted{};
        std::wstring message;
    };

    // Lightweight progress tick posted while an operation runs (percent 0-100).
    struct FileOperationProgress
    {
        std::uint64_t requestId{};
        UINT completed{};
        UINT total{};
    };

    struct FileOperationConflictPlanUpdate
    {
        std::uint64_t requestId{};
        FileConflictPlan conflictPlan;
        std::vector<FileOperationPathState> pathStates;
        bool cancelled{};
        std::wstring message;
    };

    FileConflictPlan PlanDestinationConflicts(const std::vector<std::wstring>& sourcePaths,
                                              std::wstring_view destinationFolder,
                                              FileConflictPolicy conflictPolicy,
                                              const std::function<bool()>& shouldCancel = {});

    std::wstring FileOperationTypeToLabel(FileOperationType type);
    std::wstring FileOperationTypeToActivityLabel(FileOperationType type);

    class FileOperationService
    {
    public:
        static constexpr UINT kMessageId = WM_APP + 48;
        static constexpr UINT kProgressMessageId = WM_APP + 51;
        static constexpr UINT kConflictPlanMessageId = WM_APP + 54;
        using PerformOperationsCallback = std::function<HRESULT()>;

        explicit FileOperationService(PerformOperationsCallback performOperationsCallback = {});
        ~FileOperationService();

        void Cancel() noexcept;
        void Shutdown() noexcept;
        bool IsCancellationRequested() const noexcept;
        bool IsShutdownRequested() const noexcept;

        std::uint64_t Start(HWND targetWindow,
                            HWND ownerWindow,
                            FileOperationType type,
                            std::vector<std::wstring> sourcePaths,
                            std::wstring destinationFolder = {},
                            FileConflictPolicy conflictPolicy = FileConflictPolicy::PromptShell,
                            std::vector<std::wstring> targetLeafNames = {},
                            bool showShellProgress = true);
        std::uint64_t StartConflictPlanning(HWND targetWindow,
                                            std::vector<std::wstring> sourcePaths,
                                            std::wstring destinationFolder,
                                            std::vector<std::wstring> identityPaths = {});
        std::size_t ActiveTaskCount() const noexcept
        {
            return executor_.ActiveTaskCount();
        }
        std::size_t PendingTaskCount() const noexcept
        {
            return executor_.PendingTaskCount();
        }
        std::size_t RejectedTaskCount() const noexcept
        {
            return executor_.RejectedTaskCount();
        }
        std::size_t PeakPendingTaskCount() const noexcept
        {
            return executor_.PeakPendingTaskCount();
        }
        std::uint64_t CancellationCount() const noexcept
        {
            return cancellationCount_.load(std::memory_order_acquire);
        }

    private:
        std::shared_ptr<FileOperationSharedState> sharedState_;
        util::BackgroundExecutor executor_;
        PerformOperationsCallback performOperationsCallback_;
        std::atomic_uint64_t nextRequestId_{0};
        std::atomic_uint64_t cancellationCount_{0};
    };
}
