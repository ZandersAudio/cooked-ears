#pragma once

#include "KWeighting.h"

#include <cmath>

namespace CookedEars::Exposure
{
    inline constexpr double relativeAnchorLufs = -14.0;
    inline constexpr double calibratedAnchorSpl = 83.0;

    inline double loudnessHours (double lufs, double seconds, bool calibrated, double offsetDb) noexcept
    {
        if (lufs <= silentLufs + 1.0)
            return 0.0;
        const double level  = calibrated ? lufs + offsetDb : lufs;
        const double anchor = calibrated ? calibratedAnchorSpl : relativeAnchorLufs;
        return std::pow (10.0, (level - anchor) / 10.0) * seconds / 3600.0;
    }
}
