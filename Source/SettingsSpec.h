#pragma once

#include "CookedScore.h"

#include <array>
#include <cmath>
#include <cstddef>

namespace CookedEars
{
    enum class SettingId : int
    {
        silenceLufs,
        breakMinutes,
        sessionGapMinutes,
        storeCapGb,
        weightTime,
        weightLoudness,
        weightLoops,
        weightBreaks,
        remindAt,
        refLufs,
        refSpl,
        remindOn,
        calibrated,
        count
    };

    struct SettingSpec
    {
        const char* key;
        const char* name;
        double min;
        double max;
        double step;
        double defaultValue;
        const char* tooltip;
    };

    inline constexpr std::array<SettingSpec, (size_t) SettingId::count> settingSpecs {{
        { "silenceLufs",       "THRESH",  -70.0, -20.0, 1.0,   -50.0,
          "Silence threshold: audio counts as listening while its momentary loudness is above this." },
        { "breakMinutes",      "BREAK",     1.0,  60.0, 1.0,    10.0,
          "A break is silence (or the plug-in not running) for at least this many minutes." },
        { "sessionGapMinutes", "SESSION",  30.0, 720.0, 5.0,   120.0,
          "A new session starts after this long without listening." },
        { "storeCapGb",        "STORE",     0.25, 20.0, 0.25,    2.0,
          "Largest size of the snapshot store on disk, for every project together. The oldest takes go first." },
        { "weightTime",        "TIME",      0.0, 100.0, 1.0,    25.0,
          "Score weight for listening time." },
        { "weightLoudness",    "LOUD",      0.0, 100.0, 1.0,    30.0,
          "Score weight for loudness exposure." },
        { "weightLoops",       "LOOPS",     0.0, 100.0, 1.0,    20.0,
          "Score weight for hearing the same bars over and over." },
        { "weightBreaks",      "REST",      0.0, 100.0, 1.0,    25.0,
          "Score weight for time since your last break." },
        { "remindAt",          "NUDGE",    10.0, 100.0, 1.0,    70.0,
          "The Cooked score that brings up a break nudge." },
        { "refLufs",           "REF",     -36.0, -6.0,  0.5,   -20.0,
          "Calibration: the loudness of the reference signal you measured." },
        { "refSpl",            "SPL",      50.0, 110.0, 0.5,    79.0,
          "Calibration: the SPL your monitors produced with the reference signal at your listening position." },
        { "remindOn",          "NUDGE",     0.0,   1.0, 1.0,     1.0,
          "Show a break nudge when the score reaches NUDGE." },
        { "calibrated",        "CAL",       0.0,   1.0, 1.0,     0.0,
          "Use your calibration to show estimated dB SPL instead of relative loudness." },
    }};

    inline const SettingSpec& specOf (SettingId id) noexcept { return settingSpecs[(size_t) id]; }

    struct UserSettings
    {
        std::array<double, (size_t) SettingId::count> values {};

        UserSettings()
        {
            for (size_t i = 0; i < values.size(); ++i)
                values[i] = settingSpecs[i].defaultValue;
        }

        double get (SettingId id) const noexcept { return values[(size_t) id]; }

        void set (SettingId id, double v) noexcept
        {
            const auto& spec = specOf (id);
            v = std::fmin (spec.max, std::fmax (spec.min, v));
            if (spec.step > 0.0)
                v = spec.min + std::round ((v - spec.min) / spec.step) * spec.step;
            values[(size_t) id] = std::fmin (spec.max, std::fmax (spec.min, v));
        }

        bool flag (SettingId id) const noexcept { return get (id) >= 0.5; }

        ScoreWeights weights() const noexcept
        {
            return { get (SettingId::weightTime), get (SettingId::weightLoudness),
                     get (SettingId::weightLoops), get (SettingId::weightBreaks) };
        }

        double calibrationOffsetDb() const noexcept
        {
            return get (SettingId::refSpl) - get (SettingId::refLufs);
        }

        bool operator== (const UserSettings& o) const noexcept { return values == o.values; }
        bool operator!= (const UserSettings& o) const noexcept { return ! (*this == o); }
    };
}
