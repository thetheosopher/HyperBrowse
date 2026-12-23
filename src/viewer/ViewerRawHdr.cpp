#include "viewer/ViewerRawHdr.h"

#include <DirectXPackedVector.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <new>

#include "decode/ImageDecoder.h"
#include "util/BackgroundExecutor.h"
#include "util/Diagnostics.h"
#include "util/Log.h"
#include "util/ResourceSizing.h"
#include "viewer/RawHdrToneCurve.h"

namespace
{
    constexpr double kQualifiedSceneWhite = 0.125976;
    constexpr double kScRgbWhiteNits = 80.0;
    constexpr std::size_t kToneCurveSteps = 8192;
    using ToneTable = std::array<double, kToneCurveSteps + 1>;

    std::atomic_bool g_reserved{};
    struct RawHdrReservation
    {
        bool held{};
        std::uint64_t budgetBytes{};
        std::uint64_t viewportPixels{};
        ~RawHdrReservation()
        {
            if (held) g_reserved.store(false, std::memory_order_release);
        }
    };

    std::shared_ptr<RawHdrReservation> TryReserve()
    {
        auto reservation = std::make_shared<RawHdrReservation>();
        bool expected = false;
        if (!g_reserved.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) return {};
        reservation->held = true;
        return reservation;
    }

    double Luminance(double red, double green, double blue)
    {
        return 0.2126 * red + 0.7152 * green + 0.0722 * blue;
    }

    std::optional<ToneTable> MatchPreview(const hyperbrowse::decode::LinearRawImage& source,
        const hyperbrowse::cache::CachedThumbnail& preview, std::stop_token stop, std::wstring& error)
    {
        using hyperbrowse::cache::SourceColorKind;
        const auto color = preview.SourceColor().kind;
        if (color != SourceColorKind::Srgb && color != SourceColorKind::Unspecified)
        {
            error = L"RAW HDR exposure matching requires an sRGB or untagged SDR preview.";
            return std::nullopt;
        }

        DIBSECTION dib{};
        if (preview.Width() <= 0 || preview.Height() <= 0
            || GetObjectW(preview.Bitmap(), sizeof(dib), &dib) != sizeof(dib)
            || !dib.dsBm.bmBits || dib.dsBm.bmBitsPixel != 32
            || dib.dsBm.bmWidth != preview.Width() || dib.dsBm.bmHeight != preview.Height()
            || dib.dsBm.bmWidthBytes != preview.Width() * 4)
        {
            error = L"Unable to read the SDR preview pixels for RAW HDR exposure matching.";
            return std::nullopt;
        }

        const auto shoulder = hyperbrowse::viewer::RawHdrToneCurve::Create(
            kQualifiedSceneWhite, hyperbrowse::viewer::kRawHdrReferenceWhiteNits, hyperbrowse::viewer::kRawHdrReferencePeakNits);
        if (!shoulder)
        {
            error = L"The RAW HDR reference white or peak is invalid.";
            return std::nullopt;
        }

        static const auto linearSrgb = []
        {
            std::array<double, 256> values{};
            for (std::size_t i = 0; i < values.size(); ++i)
            {
                const double channel = static_cast<double>(i) / 255.0;
                values[i] = channel <= 0.04045 ? channel / 12.92 : std::pow((channel + 0.055) / 1.055, 2.4);
            }
            return values;
        }();

        constexpr int kSampleGrid = 256;
        const auto* bgra = static_cast<const std::uint8_t*>(dib.dsBm.bmBits);
        std::vector<double> rawSamples;
        std::vector<double> sdrSamples;
        rawSamples.reserve(kSampleGrid * kSampleGrid);
        sdrSamples.reserve(kSampleGrid * kSampleGrid);
        for (int y = 0; y < kSampleGrid; ++y)
        {
            if (stop.stop_requested()) return std::nullopt;
            const auto rawRow = static_cast<std::size_t>((2 * y + 1) * source.height / (2 * kSampleGrid)) * source.width;
            const auto sdrRow = static_cast<std::size_t>((2 * y + 1) * preview.Height() / (2 * kSampleGrid)) * preview.Width();
            for (int x = 0; x < kSampleGrid; ++x)
            {
                const auto* raw = source.linearSrgbRgb16.data() + (rawRow + (2 * x + 1) * source.width / (2 * kSampleGrid)) * 3;
                const auto* sdr = bgra + (sdrRow + (2 * x + 1) * preview.Width() / (2 * kSampleGrid)) * 4;
                if (sdr[3] != 255)
                {
                    error = L"RAW HDR exposure matching requires an opaque SDR preview.";
                    return std::nullopt;
                }
                rawSamples.push_back(Luminance(raw[0], raw[1], raw[2]) / 65535.0);
                sdrSamples.push_back(Luminance(linearSrgb[sdr[2]], linearSrgb[sdr[1]], linearSrgb[sdr[0]])
                    * hyperbrowse::viewer::kRawHdrReferenceWhiteNits);
            }
        }
        std::sort(rawSamples.begin(), rawSamples.end());
        std::sort(sdrSamples.begin(), sdrSamples.end());

        // Match luminance ranks rather than pixel positions: the two decoders can crop differently.
        const double highlightStart = std::max(0.08, rawSamples[rawSamples.size() * 9 / 10]);
        ToneTable table{};
        std::size_t next = 0;
        for (std::size_t i = 1; i < table.size(); ++i)
        {
            const double level = static_cast<double>(i) / kToneCurveSteps;
            while (next < rawSamples.size() && rawSamples[next] <= level) ++next;
            double sdrNits = sdrSamples.back();
            if (next == 0)
                sdrNits = std::lerp(0.0, sdrSamples.front(), level / rawSamples.front());
            else if (next < rawSamples.size())
                sdrNits = std::lerp(sdrSamples[next - 1], sdrSamples[next],
                    (level - rawSamples[next - 1]) / (rawSamples[next] - rawSamples[next - 1]));

            const double blend = std::clamp((level - highlightStart) / kQualifiedSceneWhite, 0.0, 1.0);
            const double highlightNits = std::max(sdrNits, shoulder->MapToNits(level));
            table[i] = std::lerp(sdrNits, highlightNits, blend * blend * (3.0 - 2.0 * blend));
        }
        return table;
    }

    std::shared_ptr<hyperbrowse::viewer::ViewerRawHdrFrame> PrepareFrame(const hyperbrowse::browser::BrowserItem& item,
        const hyperbrowse::cache::CachedThumbnail& preview,
        std::shared_ptr<RawHdrReservation> reservation, std::stop_token stop, std::wstring& error)
    {
        using namespace hyperbrowse;
        auto source = decode::DecodeLinearRaw(item, error, stop);
        if (!source || stop.stop_requested()) return {};
        const auto pixels = static_cast<std::uint64_t>(source->width) * static_cast<std::uint64_t>(source->height);
        if (!viewer::ViewerRawHdrFitsBudget(pixels, reservation->viewportPixels, reservation->budgetBytes))
        {
            error = L"RAW HDR image exceeds the available memory budget.";
            return {};
        }
        const auto* type = item.fileType.c_str() + (item.fileType.starts_with(L".") ? 1 : 0);
        if ((_wcsicmp(type, L"dng") == 0 || _wcsicmp(type, L"cr2") == 0 || _wcsicmp(type, L"cr3") == 0 || _wcsicmp(type, L"arw") == 0)
            && (source->width != preview.SourceWidth() || source->height != preview.SourceHeight()))
        {
            error = L"The RAW HDR frame does not match the SDR preview crop and orientation.";
            return {};
        }
        const auto curve = MatchPreview(*source, preview, stop, error);
        if (!curve || stop.stop_requested()) return {};

        auto frame = std::make_shared<viewer::ViewerRawHdrFrame>();
        frame->memoryBudgetBytes = reservation->budgetBytes;
        frame->reservation = std::move(reservation);
        frame->width = source->width;
        frame->height = source->height;
        frame->scRgbRgba16f.resize(pixels * 4);
        const auto histogramBin = [](double nits)
        {
            constexpr auto bins = viewer::ViewerRawHdrFrame::HistogramBins{}.size();
            constexpr auto nitsToBin = static_cast<double>(bins) / viewer::kRawHdrReferencePeakNits;
            return std::min(static_cast<std::size_t>(nits * nitsToBin), bins - 1);
        };
        for (std::size_t i = 0; i < pixels; ++i)
        {
            if (!(i % 8192) && stop.stop_requested()) return {};
            const auto* rgb = source->linearSrgbRgb16.data() + i * 3;
            const double luminance = Luminance(rgb[0], rgb[1], rgb[2]);
            const double position = luminance * (kToneCurveSteps / 65535.0);
            const auto bin = std::min(static_cast<std::size_t>(position), kToneCurveSteps - 1);
            const double nits = std::lerp((*curve)[bin], (*curve)[bin + 1], position - bin);
            ++frame->luminanceHistogram[histogramBin(nits)];
            const double scale = luminance > 0.0 ? nits / (luminance * kScRgbWhiteNits) : 0.0;
            auto* rgba = frame->scRgbRgba16f.data() + i * 4;
            for (std::size_t channel = 0; channel < 3; ++channel)
            {
                const double scRgb = rgb[channel] * scale;
                rgba[channel] = DirectX::PackedVector::XMConvertFloatToHalf(static_cast<float>(scRgb));
                ++frame->rgbHistograms[channel][histogramBin(scRgb * kScRgbWhiteNits)];
            }
            rgba[3] = 0x3c00;
        }
        return frame;
    }
}

namespace hyperbrowse::viewer
{
    bool ViewerRawHdrFitsBudget(std::uint64_t imagePixels, std::uint64_t viewportPixels,
                                std::uint64_t budgetBytes, bool expandHighlights) noexcept
    {
        return decode::RawHdrFitsBudget(imagePixels, viewportPixels, budgetBytes, expandHighlights);
    }

    ViewerRawHdr::~ViewerRawHdr()
    {
        Reset();
    }

    bool ViewerRawHdr::NeedsRefresh() const
    {
        return budgetReported_ || preferenceGeneration_ != decode::LibRawHelperPreferenceGeneration()
            || (job_ && job_->done.load(std::memory_order_acquire));
    }

    void ViewerRawHdr::Reset()
    {
        CancelPending();
        frame_.reset();
        sdrImage_.reset();
        identity_ = {};
        attempted_ = false;
        budgetReported_ = false;
    }

    void ViewerRawHdr::CancelPending()
    {
        if (!job_) return;
        job_->stop.request_stop();
        {
            std::lock_guard lock(job_->targetMutex);
            job_->target = nullptr;
        }
        job_.reset();
        attempted_ = false;
    }

    std::shared_ptr<const ViewerRawHdrFrame> ViewerRawHdr::Update(HWND viewer, const browser::BrowserItem& item,
        const cache::ThumbnailCacheKey& identity, std::shared_ptr<const cache::CachedThumbnail> sdrImage,
        util::BackgroundExecutor& executor, bool canPresent, bool allowDecode)
    {
        const auto preference = decode::LibRawHelperPreferenceGeneration();
        if (!(identity == identity_) || sdrImage != sdrImage_.lock() || preferenceGeneration_ != preference)
        {
            Reset();
            identity_ = identity;
            sdrImage_ = sdrImage;
            preferenceGeneration_ = preference;
        }
        if (job_ && job_->done.load(std::memory_order_acquire))
        {
            {
                std::lock_guard lock(job_->targetMutex);
                job_->target = nullptr;
            }
            frame_ = std::move(job_->frame);
            if (!job_->error.empty()) util::LogInfo(L"Viewer RAW HDR fallback: " + job_->error);
            if (frame_)
            {
                const double elapsedMs = std::chrono::duration<double, std::milli>(
                    std::chrono::steady_clock::now() - job_->started).count();
                util::RecordTiming(L"viewer.raw_hdr.ready", elapsedMs);
                util::LogInfo(L"Viewer RAW HDR pixels ready (ms)=" + std::to_wstring(elapsedMs));
            }
            job_.reset();
        }

        RECT client{};
        if (!canPresent || !sdrImage || !GetClientRect(viewer, &client) || client.right <= 0 || client.bottom <= 0)
            return {};
        const auto viewport = static_cast<std::uint64_t>(client.right) * static_cast<std::uint64_t>(client.bottom);
        const auto memory = util::QueryMemorySnapshot();
        const auto budget = frame_ ? frame_->memoryBudgetBytes : decode::RawHdrBudget(memory.availablePhysicalBytes);
        const auto pixels = frame_ ? static_cast<std::uint64_t>(frame_->width) * static_cast<std::uint64_t>(frame_->height)
                                   : static_cast<std::uint64_t>(sdrImage->SourceWidth()) * sdrImage->SourceHeight();
        if (!ViewerRawHdrFitsBudget(pixels, viewport, budget))
        {
            if (!budgetReported_) util::LogInfo(L"Viewer RAW HDR fallback: image or viewport exceeds the available memory budget.");
            budgetReported_ = true;
            return {};
        }
        if (frame_ || attempted_ || !allowDecode) return frame_;

        if (!decode::IsLibRawBuildEnabled() || !decode::IsLinearRawCandidate(item.fileType))
        {
            util::LogInfo(L"Viewer RAW HDR fallback: requires a supported NEF, NRW, DNG, CR2, CR3, or ARW and a LibRaw-enabled build.");
            attempted_ = true;
            return {};
        }

        try
        {
            auto reservation = TryReserve();
            if (!reservation)
            {
                if (!budgetReported_) util::LogInfo(L"Viewer RAW HDR fallback: memory is reserved by another HDR image.");
                budgetReported_ = true;
                return {};
            }
            reservation->budgetBytes = budget;
            reservation->viewportPixels = viewport;
            budgetReported_ = false;
            auto job = std::make_shared<Job>();
            job->started = std::chrono::steady_clock::now();
            job->target = viewer;
            if (!executor.Post([item, sdrImage = std::move(sdrImage), preference, job, reservation = std::move(reservation)]() mutable
            {
                const auto stop = job->stop.get_token();
                if (!stop.stop_requested() && preference == decode::LibRawHelperPreferenceGeneration())
                {
                    try
                    {
                        job->frame = PrepareFrame(item, *sdrImage, std::move(reservation), stop, job->error);
                    }
                    catch (const std::bad_alloc&)
                    {
                        job->error = L"Unable to allocate the RAW HDR frame.";
                    }
                    catch (const std::filesystem::filesystem_error&)
                    {
                        job->error = L"Unable to access the RAW HDR source or helper output.";
                    }
                }
                job->done.store(true, std::memory_order_release);
                std::lock_guard lock(job->targetMutex);
                if (!stop.stop_requested() && job->target && !PostMessageW(job->target, kViewerRawHdrReadyMessage, 0, 0))
                    util::LogLastError(L"PostMessage(ViewerRawHdrReady)");
            }))
            {
                util::LogInfo(L"Viewer RAW HDR fallback: decoder worker unavailable.");
                return {};
            }
            job_ = std::move(job);
            attempted_ = true;
        }
        catch (const std::bad_alloc&)
        {
            attempted_ = true;
            util::LogInfo(L"Viewer RAW HDR fallback: unable to allocate a decode request.");
        }
        return {};
    }
}
