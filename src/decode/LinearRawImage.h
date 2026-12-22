#pragma once

#include <cstdint>
#include <vector>

namespace hyperbrowse::decode
{
    inline constexpr std::uint64_t kMaxLinearRawPixels = 24'000'000;

    struct LinearRawImage
    {
        int width{};
        int height{};
        std::vector<std::uint16_t> linearSrgbRgb16; // Oriented, packed RGB; no exposure or display transform.
    };
}
