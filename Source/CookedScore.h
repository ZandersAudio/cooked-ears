#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace CookedEars
{
    struct ScoreWeights
    {
        double time     = 25.0;
        double loudness = 30.0;
        double loops    = 20.0;
        double breaks   = 25.0;
    };

    struct ScoreInputs
    {
        double sessionHours      = 0.0;
        double todayHours        = 0.0;
        double loudnessHours     = 0.0;
        int    loopPlays         = 0;
        double minutesSinceBreak = 0.0;
    };

    struct ScoreParts
    {
        double time     = 0.0;
        double loudness = 0.0;
        double loops    = 0.0;
        double breaks   = 0.0;
    };

    namespace Score
    {
        inline constexpr double sessionHoursForFull  = 3.0;
        inline constexpr double todayHoursForFull    = 8.0;
        inline constexpr double loudnessHoursForFull = 4.0;
        inline constexpr double loopPlaysForFull     = 63.0;
        inline constexpr double breakMinutesForFull  = 90.0;

        inline double clamp01 (double x) noexcept { return std::clamp (x, 0.0, 1.0); }

        inline ScoreParts parts (const ScoreInputs& in) noexcept
        {
            ScoreParts p;
            p.time     = clamp01 (std::max (in.sessionHours / sessionHoursForFull, in.todayHours / todayHoursForFull));
            p.loudness = clamp01 (in.loudnessHours / loudnessHoursForFull);
            p.loops    = clamp01 (std::log2 (1.0 + std::max (0, in.loopPlays)) / std::log2 (1.0 + loopPlaysForFull));
            p.breaks   = clamp01 (in.minutesSinceBreak / breakMinutesForFull);
            return p;
        }

        inline double cooked (const ScoreInputs& in, const ScoreWeights& w) noexcept
        {
            const double wt = std::max (0.0, w.time);
            const double wl = std::max (0.0, w.loudness);
            const double wp = std::max (0.0, w.loops);
            const double wb = std::max (0.0, w.breaks);
            const double total = wt + wl + wp + wb;
            if (total <= 0.0)
                return 0.0;
            const auto p = parts (in);
            return 100.0 * (wt * p.time + wl * p.loudness + wp * p.loops + wb * p.breaks) / total;
        }
    }

    class BreakReminder
    {
    public:
        static constexpr double rearmMargin = 10.0;
        static constexpr std::int64_t snoozeMs = 20 * 60 * 1000;

        bool update (double score, double threshold, bool enabled, std::int64_t nowMs) noexcept
        {
            if (! enabled)
            {
                showing = false;
                armed = true;
                return false;
            }

            if (score < threshold - rearmMargin)
            {
                armed = true;
                showing = false;
                snoozedUntil = 0;
                return false;
            }

            if (score >= threshold && armed && nowMs >= snoozedUntil)
            {
                armed = false;
                showing = true;
                return true;
            }
            return false;
        }

        void dismiss (std::int64_t nowMs) noexcept
        {
            showing = false;
            armed = true;
            snoozedUntil = nowMs + snoozeMs;
        }

        bool isShowing() const noexcept { return showing; }

    private:
        bool armed = true;
        bool showing = false;
        std::int64_t snoozedUntil = 0;
    };
}
