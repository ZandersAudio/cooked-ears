#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include "KWeighting.h"
#include "RecordRing.h"
#include "RtSafety.h"
#include "SnapshotPlayer.h"
#include "Transport.h"

#include <array>

namespace CookedEars
{
    class Engine
    {
    public:
        static constexpr int reportCapacity = 8192;
        static constexpr double flushSeconds = 0.01;
        static constexpr double jumpToleranceQn = 0.05;

        Engine() : reports (reportCapacity) {}

        void prepare (double newSampleRate) noexcept
        {
            sampleRate = newSampleRate > 0.0 ? newSampleRate : 48000.0;
            for (auto& k : weighting)
                k.prepare (sampleRate);
            flushSamples = sampleRate * flushSeconds;
            pending = {};
            recorder.endTake();
            player.prepare (sampleRate);
        }

        void release() noexcept
        {
            flush();
            recorder.endTake();
        }

        void process (juce::AudioBuffer<float>& buffer, const Transport& transport, bool realtime, bool compare) noexcept COOKEDEARS_RT_NONBLOCKING
        {
            const int numSamples = buffer.getNumSamples();
            if (numSamples <= 0)
                return;

            if (realtime)
            {
                analyse (buffer, numSamples, transport);
                recorder.push (buffer, numSamples, transport, sampleRate, true);
            }
            else
            {
                recorder.endTake();
            }

            player.process (buffer, numSamples, transport, compare && realtime);
        }

        SpscQueue<BlockReport>& getReports() noexcept { return reports; }
        RecordRing& getRecorder() noexcept            { return recorder; }
        SnapshotPlayer& getPlayer() noexcept          { return player; }
        const SnapshotPlayer& getPlayer() const noexcept { return player; }
        double getSampleRate() const noexcept         { return sampleRate; }

    private:
        void analyse (const juce::AudioBuffer<float>& buffer, int numSamples, const Transport& t) noexcept
        {
            double energy = 0.0;
            const int channels = juce::jmin ((int) weighting.size(), buffer.getNumChannels());
            for (int ch = 0; ch < channels; ++ch)
                energy += weighting[(size_t) ch].sumOfSquares (buffer.getReadPointer (ch), numSamples);

            const double ppqEnd = t.ppq + t.quarterNotesIn ((double) numSamples, sampleRate);
            if (pending.samples > 0.0)
            {
                bool continuous = pending.playing == t.playing && pending.hasPosition == t.hasPosition;
                if (continuous && t.playing && t.hasPosition)
                    continuous = std::abs (t.ppq - pending.ppqEnd) <= jumpToleranceQn
                              && std::abs (t.barLengthQn - pending.barLengthQn) <= 1.0e-9;
                if (! continuous)
                    flush();
            }

            if (pending.samples <= 0.0)
            {
                pending.sampleRate  = sampleRate;
                pending.playing     = t.playing;
                pending.hasPosition = t.hasPosition;
                pending.ppqStart    = t.ppq;
                pending.barLengthQn = t.barLengthQn;
                pending.energy      = 0.0;
            }

            pending.samples += numSamples;
            pending.energy  += energy;
            pending.ppqEnd   = ppqEnd;

            if (pending.samples >= flushSamples)
                flush();
        }

        void flush() noexcept
        {
            if (pending.samples > 0.0)
                reports.push (pending);
            pending.samples = 0.0;
            pending.energy = 0.0;
        }

        double sampleRate = 48000.0;
        double flushSamples = 480.0;
        std::array<KWeighting, 2> weighting;
        BlockReport pending;
        SpscQueue<BlockReport> reports;
        RecordRing recorder;
        SnapshotPlayer player;
    };
}
