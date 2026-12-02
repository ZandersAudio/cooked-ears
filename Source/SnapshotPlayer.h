#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include "RtSafety.h"
#include "SnapshotTypes.h"
#include "Transport.h"

#include <atomic>
#include <cmath>
#include <memory>

namespace CookedEars
{
    struct SnapshotClip
    {
        TakeInfo info;
        juce::AudioBuffer<float> audio;
        std::int64_t windowStart = 0;
        float gain = 1.0f;

        bool isEmpty() const noexcept { return audio.getNumSamples() == 0 || ! info.isValid(); }

        std::int64_t windowEnd() const noexcept { return windowStart + audio.getNumSamples(); }

        bool contains (double sample) const noexcept
        {
            return sample >= (double) windowStart && sample < (double) windowEnd();
        }

        float sampleAt (int channel, double position) const noexcept
        {
            const auto i = (std::int64_t) std::floor (position) - windowStart;
            if (i < 0 || i >= audio.getNumSamples())
                return 0.0f;
            const int ch = juce::jmin (channel, audio.getNumChannels() - 1);
            return audio.getSample (ch, (int) i);
        }
    };

    class SnapshotPlayer
    {
    public:
        enum class Status : int { live = 0, snapshot, noTake, stopped, waiting };

        static constexpr double fadeSeconds = 0.03;
        static constexpr double resyncSeconds = 0.02;
        static constexpr int jumpFadeSamples = 64;

        ~SnapshotPlayer()
        {
            delete pending.exchange (nullptr);
            delete retired.exchange (nullptr);
            delete current;
        }

        void prepare (double newSampleRate) noexcept
        {
            sampleRate = newSampleRate > 0.0 ? newSampleRate : 48000.0;
            fadeStep = 1.0 / (fadeSeconds * sampleRate);
            fade = 0.0;
            readValid = false;
            jumpRemaining = 0;
            fadeLevel.store (0.0f);
        }

        void offer (std::unique_ptr<SnapshotClip> clip)
        {
            delete pending.exchange (clip.release());
        }

        void collectGarbage()
        {
            delete retired.exchange (nullptr);
        }

        bool hasPendingClip() const noexcept { return pending.load() != nullptr; }

        Status getStatus() const noexcept { return (Status) status.load (std::memory_order_relaxed); }
        float getFade() const noexcept    { return fadeLevel.load (std::memory_order_relaxed); }
        bool isAuditioning() const noexcept { return getFade() > 0.0f; }

        void process (juce::AudioBuffer<float>& buffer, int numSamples, const Transport& t, bool wanted) noexcept COOKEDEARS_RT_NONBLOCKING
        {
            if (retired.load() == nullptr)
                if (auto* incoming = pending.exchange (nullptr))
                {
                    retired.store (current);
                    current = incoming;
                    readValid = false;
                }

            const bool running = t.playing && t.hasPosition;
            const bool clipReady = current != nullptr && ! current->isEmpty();
            double mapped = 0.0;
            bool covered = false;
            if (wanted && running && clipReady && current->info.covers (t.ppq))
            {
                mapped = current->info.sampleAt (t.ppq);
                covered = current->contains (mapped);
            }

            if (! wanted)
                status.store ((int) Status::live, std::memory_order_relaxed);
            else if (! running)
                status.store ((int) Status::stopped, std::memory_order_relaxed);
            else if (current == nullptr)
                status.store ((int) Status::waiting, std::memory_order_relaxed);
            else
                status.store ((int) (covered ? Status::snapshot : Status::noTake), std::memory_order_relaxed);

            const double target = covered ? 1.0 : 0.0;
            if (fade <= 0.0 && target <= 0.0)
            {
                readValid = false;
                fadeLevel.store (0.0f, std::memory_order_relaxed);
                return;
            }

            if (covered)
            {
                if (! readValid)
                {
                    readPos = mapped;
                    readValid = true;
                    jumpRemaining = 0;
                }
                else if (std::abs (mapped - readPos) > resyncSeconds * sampleRate)
                {
                    jumpFrom = readPos;
                    readPos = mapped;
                    jumpRemaining = jumpFadeSamples;
                }
            }

            const int channels = buffer.getNumChannels();
            const float startGain = gainNow;
            const float endGain = current != nullptr ? current->gain : gainNow;
            const auto* clip = current;
            constexpr double halfPi = 1.5707963267948966;

            for (int i = 0; i < numSamples; ++i)
            {
                if (fade < target)
                    fade = juce::jmin (target, fade + fadeStep);
                else if (fade > target)
                    fade = juce::jmax (target, fade - fadeStep);

                const double liveGain = fade >= 1.0 ? 0.0 : (fade <= 0.0 ? 1.0 : std::cos (fade * halfPi));
                const double snapGain = fade >= 1.0 ? 1.0 : (fade <= 0.0 ? 0.0 : std::sin (fade * halfPi));
                const float g = startGain + (endGain - startGain) * ((float) i / (float) numSamples);
                const double position = readPos + i;

                float snapL = 0.0f, snapR = 0.0f;
                if (clip != nullptr && readValid)
                {
                    snapL = clip->sampleAt (0, position);
                    snapR = clip->sampleAt (1, position);
                    if (jumpRemaining > 0)
                    {
                        const float w = (float) jumpRemaining / (float) jumpFadeSamples;
                        snapL = snapL * (1.0f - w) + clip->sampleAt (0, jumpFrom + i) * w;
                        snapR = snapR * (1.0f - w) + clip->sampleAt (1, jumpFrom + i) * w;
                        --jumpRemaining;
                    }
                }

                if (channels == 1)
                {
                    const float snap = clip != nullptr && clip->audio.getNumChannels() > 1 ? 0.5f * (snapL + snapR) : snapL;
                    auto* d = buffer.getWritePointer (0);
                    d[i] = (float) (d[i] * liveGain + snap * g * snapGain);
                }
                else
                {
                    for (int ch = 0; ch < channels; ++ch)
                    {
                        auto* d = buffer.getWritePointer (ch);
                        const float snap = ch == 0 ? snapL : snapR;
                        d[i] = (float) (d[i] * liveGain + snap * g * snapGain);
                    }
                }
            }

            gainNow = endGain;
            if (readValid)
            {
                readPos += numSamples;
                jumpFrom += numSamples;
            }
            if (fade <= 0.0)
                readValid = false;
            fadeLevel.store ((float) fade, std::memory_order_relaxed);
        }

    private:
        std::atomic<SnapshotClip*> pending { nullptr };
        std::atomic<SnapshotClip*> retired { nullptr };
        SnapshotClip* current = nullptr;

        double sampleRate = 48000.0;
        double fadeStep = 1.0 / (fadeSeconds * 48000.0);
        double fade = 0.0;
        double readPos = 0.0;
        double jumpFrom = 0.0;
        int jumpRemaining = 0;
        bool readValid = false;
        float gainNow = 1.0f;

        std::atomic<int> status { (int) Status::live };
        std::atomic<float> fadeLevel { 0.0f };
    };
}
