#pragma once

#include <cmath>
#include <optional>

namespace hyperbrowse::viewer
{
    class RawHdrToneCurve
    {
    public:
        static std::optional<RawHdrToneCurve> Create(double sceneDiffuseWhite, double diffuseWhiteNits, double peakNits)
        {
            if (!std::isfinite(sceneDiffuseWhite) || !std::isfinite(diffuseWhiteNits) || !std::isfinite(peakNits)
                || sceneDiffuseWhite <= 0.0 || diffuseWhiteNits <= 0.0 || peakNits <= diffuseWhiteNits)
            {
                return std::nullopt;
            }
            return RawHdrToneCurve{sceneDiffuseWhite, diffuseWhiteNits, peakNits - diffuseWhiteNits};
        }

        double MapToNits(double sceneLuminance) const
        {
            const double nits = (sceneLuminance / sceneDiffuseWhite_) * diffuseWhiteNits_;
            const double excess = nits - diffuseWhiteNits_;
            if (excess <= 0.0) return nits;
            return diffuseWhiteNits_ + headroomNits_ / (1.0 + headroomNits_ / excess);
        }

    private:
        RawHdrToneCurve(double sceneDiffuseWhite, double diffuseWhiteNits, double headroomNits)
            : sceneDiffuseWhite_(sceneDiffuseWhite), diffuseWhiteNits_(diffuseWhiteNits), headroomNits_(headroomNits)
        {
        }

        double sceneDiffuseWhite_;
        double diffuseWhiteNits_;
        double headroomNits_;
    };
}
