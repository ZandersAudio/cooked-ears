#pragma once

#include "KWeighting.h"

#include <array>

namespace CookedEars
{
    struct Hop
    {
        double meanSquare    = 0.0;
        double lufs          = silentLufs;
        double momentaryLufs = silentLufs;
        double seconds       = 0.1;
        bool   heard         = false;
    };

    class LoudnessMeter
    {
    public:
        static constexpr double hopSeconds = 0.1;
        static constexpr int    windowHops = 4;

        void prepare (double newSampleRate) noexcept
        {
            sampleRate = newSampleRate > 0.0 ? newSampleRate : 48000.0;
            hopSamples = sampleRate * hopSeconds;
            reset();
        }

        void reset() noexcept
        {
            accumulatedSamples = 0.0;
            accumulatedEnergy  = 0.0;
            window.fill (0.0);
            windowFill = 0;
            windowPos  = 0;
        }

        void setThresholdLufs (double lufs) noexcept   { thresholdLufs = lufs; }
        double getThresholdLufs() const noexcept      { return thresholdLufs; }
        double getSampleRate() const noexcept         { return sampleRate; }

        template <typename OnHop>
        void add (double energy, double samples, double reportSampleRate, OnHop&& onHop)
        {
            if (reportSampleRate > 0.0 && std::abs (reportSampleRate - sampleRate) > 0.5)
                prepare (reportSampleRate);

            while (samples > 1.0e-9)
            {
                const double room = hopSamples - accumulatedSamples;
                const double take = samples < room ? samples : room;
                const double part = energy * (take / samples);
                accumulatedSamples += take;
                accumulatedEnergy  += part;
                energy  -= part;
                samples -= take;

                if (accumulatedSamples >= hopSamples - 1.0e-6)
                    onHop (finishHop());
            }
        }

    private:
        Hop finishHop() noexcept
        {
            Hop hop;
            hop.meanSquare = accumulatedEnergy / hopSamples;
            hop.lufs       = lufsFromMeanSquare (hop.meanSquare);
            hop.seconds    = hopSeconds;

            window[(size_t) windowPos] = hop.meanSquare;
            windowPos = (windowPos + 1) % windowHops;
            if (windowFill < windowHops)
                ++windowFill;

            double sum = 0.0;
            for (int i = 0; i < windowFill; ++i)
                sum += window[(size_t) i];
            hop.momentaryLufs = lufsFromMeanSquare (sum / windowFill);
            hop.heard = hop.momentaryLufs >= thresholdLufs;

            accumulatedSamples = 0.0;
            accumulatedEnergy  = 0.0;
            return hop;
        }

        double sampleRate = 48000.0;
        double hopSamples = 4800.0;
        double thresholdLufs = -50.0;
        double accumulatedSamples = 0.0;
        double accumulatedEnergy  = 0.0;
        std::array<double, windowHops> window {};
        int windowFill = 0;
        int windowPos  = 0;
    };
}
