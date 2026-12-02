#pragma once

#include <juce_core/juce_core.h>

#include "LoopCounter.h"

#include <cmath>
#include <cstdint>

namespace CookedEars::Format
{
    inline juce::String dot()
    {
        return " " + juce::String::charToString ((juce::juce_wchar) 0x00B7) + " ";
    }

    inline juce::String hoursMinutes (double seconds)
    {
        const auto total = (std::int64_t) std::floor (juce::jmax (0.0, seconds) / 60.0);
        return juce::String (total / 60) + ":" + juce::String (total % 60).paddedLeft ('0', 2);
    }

    inline juce::String minutesAsHours (double minutes)
    {
        return hoursMinutes (minutes * 60.0);
    }

    inline juce::String decibels (double db, int decimals = 1)
    {
        const auto text = juce::String (std::abs (db), decimals);
        if (std::abs (db) < 0.5 * std::pow (10.0, -decimals))
            return juce::String (0.0, decimals) + " dB";
        return (db > 0 ? "+" : "-") + text + " dB";
    }

    inline juce::String lufs (double value)
    {
        if (value <= -199.0)
            return "-- LUFS";
        return juce::String (value, 1) + " LUFS";
    }

    inline juce::String spl (double value)
    {
        if (value <= -100.0)
            return "-- dB SPL";
        return juce::String (juce::roundToInt (value)) + " dB SPL";
    }

    inline juce::String loudnessHours (double lh)
    {
        return juce::String (lh, lh < 10.0 ? 2 : 1) + " LH";
    }

    inline juce::String age (std::int64_t thenMs, std::int64_t nowMs)
    {
        const auto minutes = juce::jmax<std::int64_t> (0, (nowMs - thenMs) / 60000);
        if (minutes < 1)
            return "JUST NOW";
        if (minutes < 60)
            return juce::String (minutes) + " MIN AGO";
        const auto hours = minutes / 60;
        if (hours < 48)
            return juce::String (hours) + " H AGO";
        return juce::String (hours / 24) + " DAYS AGO";
    }

    inline juce::String clock (std::int64_t ms)
    {
        return juce::Time (ms).formatted ("%H:%M");
    }

    inline juce::String when (std::int64_t thenMs, std::int64_t nowMs)
    {
        const juce::Time then (thenMs), now (nowMs);
        const auto sameDay = [] (const juce::Time& a, const juce::Time& b)
        {
            return a.getYear() == b.getYear() && a.getMonth() == b.getMonth() && a.getDayOfMonth() == b.getDayOfMonth();
        };
        if (sameDay (then, now))
            return "TODAY " + clock (thenMs);
        if (sameDay (then, now - juce::RelativeTime::days (1.0)))
            return "YESTERDAY " + clock (thenMs);
        return then.formatted ("%a %d %b ").toUpperCase() + clock (thenMs);
    }

    inline juce::String bars (const BarRange& range)
    {
        if (! range.isValid())
            return "--";
        if (range.first == range.last)
            return "BAR " + juce::String (range.first);
        return "BARS " + juce::String (range.first) + "-" + juce::String (range.last);
    }

    inline juce::String heard (const BarRange& range, int plays)
    {
        if (! range.isValid())
            return "NOT PLAYING";
        return bars (range) + dot() + juce::String (plays) + "x";
    }

    inline juce::String sentence (const BarRange& range, int plays)
    {
        if (! range.isValid())
            return "Nothing has played yet this session.";
        const auto what = range.first == range.last ? "bar " + juce::String (range.first)
                                                    : "bars " + juce::String (range.first) + "-" + juce::String (range.last);
        return "You've heard " + what + " " + juce::String (plays) + (plays == 1 ? " time" : " times") + " this session.";
    }
}
