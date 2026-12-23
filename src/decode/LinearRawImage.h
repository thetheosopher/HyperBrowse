#pragma once

#include <cstdint>
#include <vector>

namespace hyperbrowse::decode
{
    inline constexpr std::uint64_t kMaxLinearRawPixels = 100'000'000;
    inline constexpr std::uint64_t kRawHdrMaxBudget = 4ULL * 1024 * 1024 * 1024;
    inline constexpr std::uint64_t kRawHdrOverhead = 64ULL * 1024 * 1024;

    constexpr std::uint64_t RawHdrBudget(std::uint64_t availableBytes) noexcept
    {
        return availableBytes / 2 < kRawHdrMaxBudget ? availableBytes / 2 : kRawHdrMaxBudget;
    }

    constexpr bool RawHdrFitsBudget(std::uint64_t pixels, std::uint64_t viewportPixels,
                                    std::uint64_t budgetBytes, bool expandHighlights = false) noexcept
    {
        if (!pixels || pixels > kMaxLinearRawPixels || !viewportPixels || budgetBytes <= kRawHdrOverhead)
            return false;
        const auto available = budgetBytes - kRawHdrOverhead;
        // Include decoder, helper, FP16 upload, and optional highlight-effect copies.
        const auto bytesPerPixel = expandHighlights ? 40ULL : 32ULL;
        return pixels <= available / bytesPerPixel
            && viewportPixels <= (available - pixels * bytesPerPixel) / 16;
    }

    struct LinearRawImage
    {
        int width{};
        int height{};
        std::vector<std::uint16_t> linearSrgbRgb16; // Oriented, packed RGB; no exposure or display transform.
    };
}
