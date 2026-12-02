#pragma once

#include <juce_audio_formats/juce_audio_formats.h>

#include "KWeighting.h"
#include "RecordRing.h"
#include "SnapshotPlayer.h"
#include "SnapshotTypes.h"

#include <atomic>
#include <map>
#include <memory>
#include <vector>

namespace CookedEars
{
    class SnapshotStore final : private juce::Thread
    {
    public:
        struct Context
        {
            juce::String projectId;
            juce::String sessionId;
            std::int64_t capBytes = (std::int64_t) 2 << 30;
            juce::File root;

            bool operator== (const Context& o) const
            {
                return projectId == o.projectId && sessionId == o.sessionId && capBytes == o.capBytes && root == o.root;
            }
        };

        struct Request
        {
            bool active = false;
            SnapshotSource source = SnapshotSource::hourAgo;
            juce::String pickedId;
            std::int64_t pickedWallMs = 0;
            double ppq = 0.0;
            std::int64_t nowMs = 0;
            std::int64_t sessionStartMs = 0;
            double sampleRate = 48000.0;
        };

        struct Status
        {
            bool found = false;
            bool matched = false;
            juce::String takeId;
            std::int64_t wallStartMs = 0;
            double gainDb = 0.0;
            std::uint64_t servedSerial = 0;
        };

        static constexpr double windowBeforeSeconds = 5.0;
        static constexpr double windowSeconds = 90.0;
        static constexpr double reloadMarginSeconds = 10.0;
        static constexpr double minimumTakeSeconds = 1.0;
        static constexpr float silentPeak = 1.0e-4f;

        SnapshotStore (RecordRing& ring, SnapshotPlayer& player);
        ~SnapshotStore() override;

        void startThread();
        void stopAndFlush();

        void setContext (const Context& context);
        void request (const Request& request);

        Status getStatus() const;
        std::vector<TakeInfo> getTakes() const;
        std::vector<TakeInfo> getTakeList() const;
        std::int64_t getStoreBytes() const noexcept { return storeBytes.load(); }
        bool isWriting() const noexcept             { return writing.load(); }

        bool waitUntilIdle (int timeoutMs);
        void serviceOnce();

        static std::int64_t bytesForGb (double gb) { return (std::int64_t) (gb * 1024.0 * 1024.0 * 1024.0); }

        void onMarker (const RecordMarker& marker);
        void onAudio (const float* const* channels, int numSamples);

    private:
        struct OpenTake
        {
            TakeInfo info;
            std::unique_ptr<juce::AudioFormatWriter> writer;
            std::array<KWeighting, 2> weighting;
            std::map<int, BarEnergy> bars;
            juce::File json;
            std::int64_t anchorBase = 0;
        };

        void run() override;
        void openTake (const RecordMarker& marker);
        void closeTake();
        void rescan (const Context& context);
        void enforceCap (const Context& context);
        void serviceRequest();
        void publishLocked();
        std::unique_ptr<SnapshotClip> loadClip (const TakeInfo& take, double ppq);

        RecordRing& ring;
        SnapshotPlayer& player;

        mutable juce::CriticalSection lock;
        Context context;
        bool contextChanged = true;
        Request pendingRequest;
        std::uint64_t requestSerial = 0;
        std::uint64_t servedSerial = 0;
        Status status;
        std::vector<TakeInfo> takes;
        std::vector<TakeInfo> lightTakes;

        std::unique_ptr<OpenTake> open;
        juce::String loadedTakeId;
        std::int64_t loadedWindowStart = 0;
        std::int64_t loadedWindowEnd = 0;
        bool loadedEmpty = false;
        double loadedGainDb = 0.0;
        std::int64_t lastTakeEndMs = 0;
        juce::uint32 lastCapCheck = 0;

        std::atomic<std::int64_t> storeBytes { 0 };
        std::atomic<bool> writing { false };
        std::atomic<bool> servicing { false };
        juce::FlacAudioFormat flac;
    };
}
