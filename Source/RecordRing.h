#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include "RtSafety.h"
#include "Transport.h"

#include <cstdint>

namespace CookedEars
{
    struct RecordMarker
    {
        enum class Kind : int { start, anchor, end };

        Kind kind = Kind::anchor;
        std::int64_t index = 0;
        double ppq = 0.0;
        double bpm = 120.0;
        double barLengthQn = 4.0;
        double sampleRate = 48000.0;
        int channels = 2;
    };

    class RecordRing
    {
    public:
        static constexpr int capacityFrames = 1 << 20;
        static constexpr int markerCapacity = 4096;
        static constexpr double jumpToleranceQn = 0.05;
        static constexpr double anchorSeconds = 0.1;

        RecordRing() : fifo (capacityFrames), ring (2, capacityFrames), markers (markerCapacity) {}

        void push (const juce::AudioBuffer<float>& buffer, int numSamples, const Transport& t,
                   double sampleRate, bool allowed) noexcept COOKEDEARS_RT_NONBLOCKING
        {
            const int channels = juce::jmin (2, buffer.getNumChannels());
            if (! allowed || ! t.playing || ! t.hasPosition || channels == 0 || numSamples <= 0 || sampleRate <= 0.0)
            {
                endTake();
                return;
            }

            if (inTake)
            {
                const bool jumped = std::abs (t.ppq - expectedPpq) > jumpToleranceQn;
                const bool changed = std::abs (t.barLengthQn - takeBarLength) > 1.0e-9
                                  || std::abs (sampleRate - takeSampleRate) > 0.5
                                  || channels != takeChannels;
                if (jumped || changed)
                    endTake();
            }

            if (fifo.getFreeSpace() < numSamples)
            {
                endTake();
                overflows.fetch_add (1, std::memory_order_relaxed);
                return;
            }

            if (! inTake)
            {
                if (markers.freeSpace() < 3)
                    return;
                markers.push ({ RecordMarker::Kind::start, written, t.ppq, t.bpm, t.barLengthQn, sampleRate, channels });
                inTake = true;
                takeBarLength = t.barLengthQn;
                takeSampleRate = sampleRate;
                takeChannels = channels;
                sinceAnchor = 0;
            }
            else if (sinceAnchor >= (std::int64_t) (sampleRate * anchorSeconds) && markers.freeSpace() >= 2)
            {
                markers.push ({ RecordMarker::Kind::anchor, written, t.ppq, t.bpm, t.barLengthQn, sampleRate, channels });
                sinceAnchor = 0;
            }

            int start1 = 0, size1 = 0, start2 = 0, size2 = 0;
            fifo.prepareToWrite (numSamples, start1, size1, start2, size2);
            for (int ch = 0; ch < channels; ++ch)
            {
                if (size1 > 0)
                    ring.copyFrom (ch, start1, buffer, ch, 0, size1);
                if (size2 > 0)
                    ring.copyFrom (ch, start2, buffer, ch, size1, size2);
            }
            fifo.finishedWrite (size1 + size2);

            written += numSamples;
            sinceAnchor += numSamples;
            expectedPpq = t.ppq + t.quarterNotesIn ((double) numSamples, sampleRate);
        }

        void endTake() noexcept
        {
            if (! inTake)
                return;
            markers.push ({ RecordMarker::Kind::end, written, expectedPpq, 0.0, takeBarLength, takeSampleRate, takeChannels });
            inTake = false;
        }

        bool isInTake() const noexcept { return inTake; }

        template <typename Sink>
        void drain (Sink& sink)
        {
            for (;;)
            {
                const int ready = fifo.getNumReady();
                RecordMarker marker;
                const bool hasMarker = markers.peek (marker);
                if (hasMarker && marker.index <= readIndex)
                {
                    markers.pop (marker);
                    sink.onMarker (marker);
                    continue;
                }
                if (ready <= 0)
                    return;

                int count = ready;
                if (hasMarker)
                    count = (int) juce::jmin<std::int64_t> (count, marker.index - readIndex);
                if (count <= 0)
                    return;

                int start1 = 0, size1 = 0, start2 = 0, size2 = 0;
                fifo.prepareToRead (count, start1, size1, start2, size2);
                if (size1 > 0)
                    deliver (sink, start1, size1);
                if (size2 > 0)
                    deliver (sink, start2, size2);
                fifo.finishedRead (size1 + size2);
                readIndex += size1 + size2;
            }
        }

        int pendingFrames() const noexcept     { return fifo.getNumReady(); }
        int pendingMarkers() const noexcept    { return markers.numReady(); }
        int overflowCount() const noexcept     { return overflows.load (std::memory_order_relaxed); }

    private:
        template <typename Sink>
        void deliver (Sink& sink, int start, int size)
        {
            const float* channels[2] = { ring.getReadPointer (0, start), ring.getReadPointer (1, start) };
            sink.onAudio (channels, size);
        }

        juce::AbstractFifo fifo;
        juce::AudioBuffer<float> ring;
        SpscQueue<RecordMarker> markers;

        bool inTake = false;
        std::int64_t written = 0;
        std::int64_t sinceAnchor = 0;
        double expectedPpq = 0.0;
        double takeBarLength = 4.0;
        double takeSampleRate = 48000.0;
        int takeChannels = 2;

        std::int64_t readIndex = 0;
        std::atomic<int> overflows { 0 };
    };
}
