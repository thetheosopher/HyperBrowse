#pragma once

#include <windows.h>

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <mutex>
#include <stop_token>
#include <string>
#include <vector>

#include "cache/ThumbnailCache.h"

namespace hyperbrowse::browser { struct BrowserItem; }
namespace hyperbrowse::util { class BackgroundExecutor; }

namespace hyperbrowse::viewer
{
    inline constexpr UINT kViewerRawHdrReadyMessage = WM_APP + 86;
    inline constexpr float kRawHdrReferencePeakNits = 600.0f;
    inline constexpr float kRawHdrReferenceWhiteNits = 240.0f;

    struct ViewerRawHdrFrame
    {
        using HistogramBins = std::array<std::uint32_t, 256>;

        std::shared_ptr<void> reservation;
        std::vector<std::uint16_t> scRgbRgba16f;
        HistogramBins luminanceHistogram{};
        std::array<HistogramBins, 3> rgbHistograms{};
        std::uint64_t memoryBudgetBytes{};
        int width{};
        int height{};
    };

    bool ViewerRawHdrFitsBudget(std::uint64_t imagePixels, std::uint64_t viewportPixels,
                                std::uint64_t budgetBytes, bool expandHighlights = false) noexcept;

    class ViewerRawHdr
    {
    public:
        ~ViewerRawHdr();
        void Reset();
        void CancelPending();
        bool NeedsRefresh() const;
        std::shared_ptr<const ViewerRawHdrFrame> Update(HWND viewer, const browser::BrowserItem& item,
            const cache::ThumbnailCacheKey& identity, std::shared_ptr<const cache::CachedThumbnail> sdrImage,
            util::BackgroundExecutor& executor, bool canPresent, bool allowDecode);

    private:
        friend struct ViewerOverlayTestAccess;

        struct Job
        {
            std::stop_source stop;
            std::mutex targetMutex;
            HWND target{};
            std::atomic_bool done{};
            std::shared_ptr<ViewerRawHdrFrame> frame;
            std::wstring error;
            std::chrono::steady_clock::time_point started;
        };

        cache::ThumbnailCacheKey identity_;
        std::weak_ptr<const cache::CachedThumbnail> sdrImage_;
        std::uint64_t preferenceGeneration_{};
        std::shared_ptr<Job> job_;
        std::shared_ptr<ViewerRawHdrFrame> frame_;
        bool attempted_{};
        bool budgetReported_{};
    };
}
