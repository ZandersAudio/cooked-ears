#pragma once

#include <juce_core/juce_core.h>

#include <vector>

namespace CookedEars
{
    struct Transport
    {
        bool   hasPosition = false;
        bool   playing     = false;
        double ppq         = 0.0;
        double bpm         = 120.0;
        double barLengthQn = 4.0;

        double quarterNotesIn (double samples, double sampleRate) const noexcept
        {
            return sampleRate > 0.0 ? samples / sampleRate * bpm / 60.0 : 0.0;
        }
    };

    struct BlockReport
    {
        double sampleRate  = 48000.0;
        double samples     = 0.0;
        double energy      = 0.0;
        bool   playing     = false;
        bool   hasPosition = false;
        double ppqStart    = 0.0;
        double ppqEnd      = 0.0;
        double barLengthQn = 4.0;
    };

    template <typename Item>
    class SpscQueue
    {
    public:
        explicit SpscQueue (int capacity) : fifo (capacity), items ((size_t) capacity) {}

        bool push (const Item& item) noexcept
        {
            const auto scope = fifo.write (1);
            if (scope.blockSize1 > 0)
            {
                items[(size_t) scope.startIndex1] = item;
                return true;
            }
            if (scope.blockSize2 > 0)
            {
                items[(size_t) scope.startIndex2] = item;
                return true;
            }
            return false;
        }

        bool pop (Item& item) noexcept
        {
            const auto scope = fifo.read (1);
            if (scope.blockSize1 > 0)
            {
                item = items[(size_t) scope.startIndex1];
                return true;
            }
            if (scope.blockSize2 > 0)
            {
                item = items[(size_t) scope.startIndex2];
                return true;
            }
            return false;
        }

        bool peek (Item& item) const noexcept
        {
            int start1 = 0, size1 = 0, start2 = 0, size2 = 0;
            fifo.prepareToRead (1, start1, size1, start2, size2);
            if (size1 > 0)
            {
                item = items[(size_t) start1];
                return true;
            }
            if (size2 > 0)
            {
                item = items[(size_t) start2];
                return true;
            }
            return false;
        }

        int freeSpace() const noexcept   { return fifo.getFreeSpace(); }
        int numReady() const noexcept    { return fifo.getNumReady(); }
        void clear() noexcept            { fifo.reset(); }

    private:
        juce::AbstractFifo fifo;
        std::vector<Item> items;
    };
}
