#pragma once

#include <juce_core/juce_core.h>

#include <cmath>
#include <map>

namespace CookedEars
{
    struct BarRange
    {
        int first = 0;
        int last  = 0;

        bool isValid() const noexcept             { return first >= 1 && last >= first; }
        bool contains (int bar) const noexcept    { return bar >= first && bar <= last; }
        bool operator== (const BarRange& o) const noexcept { return first == o.first && last == o.last; }
    };

    struct PlaySegment
    {
        bool   playing     = false;
        bool   hasPosition = false;
        double ppqStart    = 0.0;
        double ppqEnd      = 0.0;
        double barLengthQn = 4.0;
    };

    class LoopCounter
    {
    public:
        static constexpr double jumpToleranceQn = 0.05;
        static constexpr double countAfterFraction = 0.25;

        static int barAt (double ppq, double barLengthQn) noexcept
        {
            if (barLengthQn <= 0.0)
                barLengthQn = 4.0;
            return (int) std::floor (ppq / barLengthQn + 1.0e-9) + 1;
        }

        void reset()
        {
            plays.clear();
            inPass = false;
            lastCountedBar = 0;
            loopRange = {};
            playheadBar = 0;
            currentBar = 0;
            playedInBar = 0.0;
            counted = false;
        }

        void feed (const PlaySegment& s)
        {
            if (! s.playing || ! s.hasPosition)
            {
                inPass = false;
                return;
            }

            const double barLength = s.barLengthQn > 0.0 ? s.barLengthQn : 4.0;

            if (inPass && std::abs (s.ppqStart - lastEnd) > jumpToleranceQn)
            {
                if (s.ppqStart < lastEnd)
                {
                    const BarRange range { barAt (s.ppqStart, barLength), lastCountedBar };
                    if (range.isValid())
                        loopRange = range;
                }
                inPass = false;
            }

            if (! inPass)
            {
                inPass = true;
                lastCountedBar = 0;
                currentBar = 0;
                playedInBar = 0.0;
                counted = false;
            }

            double position = s.ppqStart;
            const double end = juce::jmax (s.ppqStart, s.ppqEnd);
            while (position < end - 1.0e-12)
            {
                const int bar = barAt (position, barLength);
                const double barEnd = (double) bar * barLength;
                const double pieceEnd = juce::jmin (end, barEnd);
                if (bar != currentBar)
                {
                    currentBar = bar;
                    playedInBar = 0.0;
                    counted = false;
                }
                playedInBar += pieceEnd - position;
                if (! counted && bar >= 1 && playedInBar >= countAfterFraction * barLength - 1.0e-9)
                {
                    ++plays[bar];
                    counted = true;
                    lastCountedBar = bar;
                }
                position = pieceEnd > position ? pieceEnd : end;
            }

            lastEnd = s.ppqEnd;
            playheadBar = barAt (s.ppqStart, barLength);
        }

        int playsOf (int bar) const
        {
            const auto it = plays.find (bar);
            return it == plays.end() ? 0 : it->second;
        }

        int playsOf (const BarRange& range) const
        {
            if (! range.isValid())
                return 0;
            int least = std::numeric_limits<int>::max();
            for (int bar = range.first; bar <= range.last; ++bar)
                least = juce::jmin (least, playsOf (bar));
            return least;
        }

        BarRange currentRange() const noexcept
        {
            if (loopRange.isValid() && loopRange.contains (playheadBar))
                return loopRange;
            if (playheadBar >= 1)
                return { playheadBar, playheadBar };
            return {};
        }

        int currentPlays() const        { return playsOf (currentRange()); }
        BarRange lastLoop() const noexcept { return loopRange; }
        int getPlayheadBar() const noexcept { return playheadBar; }
        bool isPlaying() const noexcept { return inPass; }

        int maxBar() const              { return plays.empty() ? 0 : plays.rbegin()->first; }

        int maxPlays() const
        {
            int most = 0;
            for (const auto& [bar, count] : plays)
                most = juce::jmax (most, count);
            return most;
        }

        const std::map<int, int>& counts() const noexcept { return plays; }

        juce::String serialise() const
        {
            juce::StringArray parts;
            for (const auto& [bar, count] : plays)
                parts.add (juce::String (bar) + ":" + juce::String (count));
            if (loopRange.isValid())
                parts.add ("loop:" + juce::String (loopRange.first) + "-" + juce::String (loopRange.last));
            return parts.joinIntoString (",");
        }

        void deserialise (const juce::String& text)
        {
            reset();
            for (const auto& part : juce::StringArray::fromTokens (text, ",", {}))
            {
                if (part.startsWith ("loop:"))
                {
                    const auto range = part.fromFirstOccurrenceOf ("loop:", false, false);
                    loopRange = { range.upToFirstOccurrenceOf ("-", false, false).getIntValue(),
                                  range.fromFirstOccurrenceOf ("-", false, false).getIntValue() };
                    if (! loopRange.isValid())
                        loopRange = {};
                    continue;
                }
                const int bar   = part.upToFirstOccurrenceOf (":", false, false).getIntValue();
                const int count = part.fromFirstOccurrenceOf (":", false, false).getIntValue();
                if (bar >= 1 && count > 0)
                    plays[bar] = count;
            }
        }

    private:
        std::map<int, int> plays;
        bool inPass = false;
        double lastEnd = 0.0;
        int lastCountedBar = 0;
        BarRange loopRange;
        int playheadBar = 0;
        int currentBar = 0;
        double playedInBar = 0.0;
        bool counted = false;
    };
}
