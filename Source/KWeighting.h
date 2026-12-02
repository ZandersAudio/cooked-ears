#pragma once

#include <cmath>
#include <limits>

namespace CookedEars
{
    struct Biquad
    {
        double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
    };

    struct KWeightingCoefficients
    {
        Biquad shelf;
        Biquad highPass;

        static KWeightingCoefficients forSampleRate (double sampleRate) noexcept
        {
            constexpr double pi = 3.14159265358979323846;
            KWeightingCoefficients c;

            {
                const double f0 = 1681.974450955533;
                const double gainDb = 3.999843853973347;
                const double q = 0.7071752369554196;
                const double k = std::tan (pi * f0 / sampleRate);
                const double vh = std::pow (10.0, gainDb / 20.0);
                const double vb = std::pow (vh, 0.4996667741545416);
                const double a0 = 1.0 + k / q + k * k;
                c.shelf.b0 = (vh + vb * k / q + k * k) / a0;
                c.shelf.b1 = 2.0 * (k * k - vh) / a0;
                c.shelf.b2 = (vh - vb * k / q + k * k) / a0;
                c.shelf.a1 = 2.0 * (k * k - 1.0) / a0;
                c.shelf.a2 = (1.0 - k / q + k * k) / a0;
            }

            {
                const double f0 = 38.13547087602444;
                const double q = 0.5003270373238773;
                const double k = std::tan (pi * f0 / sampleRate);
                const double a0 = 1.0 + k / q + k * k;
                c.highPass.b0 = 1.0;
                c.highPass.b1 = -2.0;
                c.highPass.b2 = 1.0;
                c.highPass.a1 = 2.0 * (k * k - 1.0) / a0;
                c.highPass.a2 = (1.0 - k / q + k * k) / a0;
            }

            return c;
        }
    };

    class KWeighting
    {
    public:
        void prepare (double sampleRate) noexcept
        {
            coefficients = KWeightingCoefficients::forSampleRate (sampleRate);
            reset();
        }

        void reset() noexcept
        {
            s1 = s2 = h1 = h2 = 0.0;
        }

        double process (double x) noexcept
        {
            const auto& a = coefficients.shelf;
            const double y = a.b0 * x + s1;
            s1 = a.b1 * x - a.a1 * y + s2;
            s2 = a.b2 * x - a.a2 * y;

            const auto& b = coefficients.highPass;
            const double z = b.b0 * y + h1;
            h1 = b.b1 * y - b.a1 * z + h2;
            h2 = b.b2 * y - b.a2 * z;
            return z;
        }

        double sumOfSquares (const float* samples, int numSamples) noexcept
        {
            double sum = 0.0;
            for (int i = 0; i < numSamples; ++i)
            {
                const double y = process ((double) samples[i]);
                sum += y * y;
            }
            flushTiny();
            return sum;
        }

    private:
        void flushTiny() noexcept
        {
            constexpr double tiny = 1.0e-25;
            for (auto* v : { &s1, &s2, &h1, &h2 })
                if (std::abs (*v) < tiny)
                    *v = 0.0;
        }

        KWeightingCoefficients coefficients = KWeightingCoefficients::forSampleRate (48000.0);
        double s1 = 0.0, s2 = 0.0, h1 = 0.0, h2 = 0.0;
    };

    inline constexpr double silentLufs = -200.0;

    inline double lufsFromMeanSquare (double meanSquare) noexcept
    {
        if (! (meanSquare > 1.0e-20))
            return silentLufs;
        return -0.691 + 10.0 * std::log10 (meanSquare);
    }

    inline double meanSquareFromLufs (double lufs) noexcept
    {
        return std::pow (10.0, (lufs + 0.691) / 10.0);
    }
}
