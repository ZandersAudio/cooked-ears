#include "SnapshotStore.h"

#include "ListeningLedger.h"
#include "LoopCounter.h"

namespace CookedEars
{
    namespace
    {
        juce::File projectFolder (const juce::File& root, const juce::String& projectId)
        {
            return root.getChildFile (juce::File::createLegalFileName (projectId));
        }

        std::int64_t sizeOfTake (const juce::File& audio)
        {
            return audio.getSize() + audio.withFileExtension ("json").getSize();
        }
    }

    SnapshotStore::SnapshotStore (RecordRing& r, SnapshotPlayer& p)
        : juce::Thread ("CookedEars snapshots"), ring (r), player (p)
    {
    }

    SnapshotStore::~SnapshotStore()
    {
        try
        {
            stopAndFlush();
        }
        catch (...)
        {
            jassertfalse;
        }
    }

    void SnapshotStore::startThread()
    {
        juce::Thread::startThread (juce::Thread::Priority::low);
    }

    void SnapshotStore::stopAndFlush()
    {
        stopThread (4000);
        ring.drain (*this);
        closeTake();
        player.collectGarbage();
    }

    void SnapshotStore::setContext (const Context& next)
    {
        const juce::ScopedLock sl (lock);
        if (next == context)
            return;
        if (next.projectId != context.projectId || next.root != context.root || next.capBytes != context.capBytes)
            contextChanged = true;
        context = next;
        notify();
    }

    void SnapshotStore::request (const Request& next)
    {
        const juce::ScopedLock sl (lock);
        pendingRequest = next;
        ++requestSerial;
        notify();
    }

    SnapshotStore::Status SnapshotStore::getStatus() const
    {
        const juce::ScopedLock sl (lock);
        return status;
    }

    std::vector<TakeInfo> SnapshotStore::getTakes() const
    {
        const juce::ScopedLock sl (lock);
        return takes;
    }

    std::vector<TakeInfo> SnapshotStore::getTakeList() const
    {
        const juce::ScopedLock sl (lock);
        return lightTakes;
    }

    void SnapshotStore::publishLocked()
    {
        lightTakes.clear();
        lightTakes.reserve (takes.size());
        for (const auto& t : takes)
        {
            TakeInfo light;
            light.id = t.id;
            light.projectId = t.projectId;
            light.sessionId = t.sessionId;
            light.wallStartMs = t.wallStartMs;
            light.sampleRate = t.sampleRate;
            light.channels = t.channels;
            light.numSamples = t.numSamples;
            light.startPpq = t.startPpq;
            light.endPpq = t.endPpq;
            light.barLengthQn = t.barLengthQn;
            light.bytes = t.bytes;
            lightTakes.push_back (std::move (light));
        }
    }

    bool SnapshotStore::waitUntilIdle (int timeoutMs)
    {
        const auto deadline = juce::Time::getMillisecondCounter() + (juce::uint32) timeoutMs;
        while (juce::Time::getMillisecondCounter() < deadline)
        {
            const bool drained = ring.pendingFrames() == 0 && ring.pendingMarkers() == 0;
            const bool between = ! servicing.load();
            bool idle = false;
            {
                const juce::ScopedLock sl (lock);
                idle = ! contextChanged && servedSerial == requestSerial;
            }
            if (drained && between && idle && ! player.hasPendingClip())
                return true;
            if (! isThreadRunning())
                serviceOnce();
            juce::Thread::sleep (5);
        }
        return false;
    }

    void SnapshotStore::run()
    {
        while (! threadShouldExit())
        {
            serviceOnce();
            wait (20);
        }
    }

    void SnapshotStore::serviceOnce()
    {
        servicing.store (true);
        Context now;
        bool rescanNeeded = false;
        {
            const juce::ScopedLock sl (lock);
            now = context;
            rescanNeeded = contextChanged;
            contextChanged = false;
        }

        if (rescanNeeded)
        {
            rescan (now);
            enforceCap (now);
        }

        if (now.projectId.isNotEmpty() && now.root != juce::File())
            ring.drain (*this);
        serviceRequest();
        player.collectGarbage();

        const auto tick = juce::Time::getMillisecondCounter();
        if (tick - lastCapCheck > 30000)
        {
            lastCapCheck = tick;
            enforceCap (now);
        }
        servicing.store (false);
    }

    void SnapshotStore::onMarker (const RecordMarker& marker)
    {
        switch (marker.kind)
        {
            case RecordMarker::Kind::start:
                closeTake();
                openTake (marker);
                break;
            case RecordMarker::Kind::anchor:
                if (open != nullptr)
                    open->info.anchors.push_back ({ marker.index - open->anchorBase, marker.ppq, marker.bpm });
                break;
            case RecordMarker::Kind::end:
                closeTake();
                break;
        }
    }

    void SnapshotStore::openTake (const RecordMarker& marker)
    {
        Context ctx;
        {
            const juce::ScopedLock sl (lock);
            ctx = context;
        }
        if (ctx.projectId.isEmpty() || ctx.root == juce::File())
            return;

        auto take = std::make_unique<OpenTake>();
        const auto backlog = (double) ring.pendingFrames() / juce::jmax (1.0, marker.sampleRate);
        const auto wall = juce::jmax<std::int64_t> (juce::Time::currentTimeMillis() - (std::int64_t) (backlog * 1000.0), lastTakeEndMs);
        auto& info = take->info;
        info.id = juce::Time (wall).formatted ("%Y%m%d-%H%M%S") + "-"
                + juce::String::toHexString (juce::Random::getSystemRandom().nextInt()).paddedLeft ('0', 8).substring (0, 6);
        info.projectId   = ctx.projectId;
        info.sessionId   = ctx.sessionId;
        info.wallStartMs = wall;
        info.sampleRate  = marker.sampleRate;
        info.channels    = juce::jlimit (1, 2, marker.channels);
        info.startPpq    = marker.ppq;
        info.barLengthQn = marker.barLengthQn;
        info.anchors.push_back ({ 0, marker.ppq, marker.bpm });
        info.audioFile   = projectFolder (ctx.root, ctx.projectId).getChildFile (info.id + ".flac");
        take->json       = info.audioFile.withFileExtension ("json");
        take->anchorBase = marker.index;

        if (! info.audioFile.getParentDirectory().createDirectory())
            return;

        auto stream = info.audioFile.createOutputStream();
        if (stream == nullptr)
            return;
        take->writer.reset (flac.createWriterFor (stream.get(), info.sampleRate, (unsigned int) info.channels, 24, {}, 5));
        stream.release();
        if (take->writer == nullptr)
        {
            info.audioFile.deleteFile();
            return;
        }

        for (auto& k : take->weighting)
            k.prepare (info.sampleRate);
        open = std::move (take);
        writing.store (true);
    }

    void SnapshotStore::onAudio (const float* const* channels, int numSamples)
    {
        if (open == nullptr || numSamples <= 0)
            return;

        auto& info = open->info;
        const int numChannels = info.channels;
        if (! open->writer->writeFromFloatArrays (channels, numChannels, numSamples))
        {
            open->writer.reset();
            info.audioFile.deleteFile();
            open.reset();
            writing.store (false);
            return;
        }

        constexpr int chunk = 64;
        for (int offset = 0; offset < numSamples; offset += chunk)
        {
            const int count = juce::jmin (chunk, numSamples - offset);
            double energy = 0.0;
            for (int ch = 0; ch < numChannels; ++ch)
            {
                energy += open->weighting[(size_t) ch].sumOfSquares (channels[ch] + offset, count);
                for (int i = 0; i < count; ++i)
                    info.peak = juce::jmax (info.peak, std::abs (channels[ch][offset + i]));
            }
            const int bar = LoopCounter::barAt (info.ppqAt (info.numSamples + offset), info.barLengthQn);
            auto& slot = open->bars[bar];
            slot.bar = bar;
            slot.energy += energy;
            slot.samples += count;
            info.energy += energy;
        }
        info.numSamples += numSamples;
    }

    void SnapshotStore::closeTake()
    {
        if (open == nullptr)
            return;

        auto take = std::move (open);
        writing.store (false);
        take->writer.reset();

        auto& info = take->info;
        info.endPpq = info.ppqAt (info.numSamples);
        for (const auto& [bar, energy] : take->bars)
            info.bars.push_back (energy);

        if (info.seconds() < minimumTakeSeconds || info.peak < silentPeak)
        {
            info.audioFile.deleteFile();
            return;
        }

        if (! take->json.replaceWithText (juce::JSON::toString (info.toVar(), true)))
        {
            info.audioFile.deleteFile();
            return;
        }
        info.bytes = sizeOfTake (info.audioFile);
        lastTakeEndMs = juce::jmax<std::int64_t> (lastTakeEndMs, info.wallStartMs + (std::int64_t) std::ceil (info.seconds() * 1000.0));

        Context ctx;
        {
            const juce::ScopedLock sl (lock);
            ctx = context;
            if (info.projectId == context.projectId)
            {
                takes.push_back (info);
                publishLocked();
            }
        }
        storeBytes.fetch_add (info.bytes);
        if (storeBytes.load() > ctx.capBytes)
            enforceCap (ctx);
    }

    void SnapshotStore::rescan (const Context& ctx)
    {
        std::vector<TakeInfo> found;
        if (ctx.projectId.isNotEmpty() && ctx.root != juce::File())
        {
            const auto folder = projectFolder (ctx.root, ctx.projectId);
            for (const auto& json : folder.findChildFiles (juce::File::findFiles, false, "*.json"))
            {
                const auto audio = json.withFileExtension ("flac");
                if (! audio.existsAsFile())
                    continue;
                auto info = TakeInfo::fromVar (juce::JSON::parse (json.loadFileAsString()), audio);
                if (info.isValid())
                    found.push_back (std::move (info));
            }
        }
        std::sort (found.begin(), found.end(), [] (const TakeInfo& a, const TakeInfo& b) { return a.wallStartMs < b.wallStartMs; });

        for (const auto& t : found)
            lastTakeEndMs = juce::jmax<std::int64_t> (lastTakeEndMs, t.wallStartMs + (std::int64_t) std::ceil (t.seconds() * 1000.0));

        const juce::ScopedLock sl (lock);
        takes = std::move (found);
        publishLocked();
    }

    void SnapshotStore::enforceCap (const Context& ctx)
    {
        if (ctx.root == juce::File())
            return;

        struct Entry
        {
            juce::File audio;
            juce::Time modified;
            std::int64_t bytes;
        };
        std::vector<Entry> entries;
        std::int64_t total = 0;
        const auto openFile = open != nullptr ? open->info.audioFile : juce::File();
        for (const auto& audio : ctx.root.findChildFiles (juce::File::findFiles, true, "*.flac"))
        {
            const auto bytes = sizeOfTake (audio);
            total += bytes;
            if (audio != openFile)
                entries.push_back ({ audio, audio.getLastModificationTime(), bytes });
        }
        std::sort (entries.begin(), entries.end(), [] (const Entry& a, const Entry& b) { return a.modified < b.modified; });

        std::vector<juce::File> removed;
        for (const auto& e : entries)
        {
            if (total <= ctx.capBytes)
                break;
            e.audio.deleteFile();
            e.audio.withFileExtension ("json").deleteFile();
            total -= e.bytes;
            removed.push_back (e.audio);
        }
        storeBytes.store (total);

        if (! removed.empty())
        {
            const juce::ScopedLock sl (lock);
            takes.erase (std::remove_if (takes.begin(), takes.end(), [&removed] (const TakeInfo& t)
                                         { return std::find (removed.begin(), removed.end(), t.audioFile) != removed.end(); }),
                         takes.end());
            publishLocked();
        }
    }

    void SnapshotStore::serviceRequest()
    {
        Request req;
        std::uint64_t serial = 0;
        std::vector<TakeInfo> index;
        {
            const juce::ScopedLock sl (lock);
            if (servedSerial == requestSerial)
                return;
            req = pendingRequest;
            serial = requestSerial;
            if (req.active)
                index = takes;
        }

        Status next;
        next.servedSerial = serial;

        if (req.active)
        {
            ChoiceContext ctx;
            ctx.ppq            = req.ppq;
            ctx.nowMs          = req.nowMs;
            ctx.sessionStartMs = req.sessionStartMs;
            ctx.sampleRate     = req.sampleRate;
            ctx.pickedId       = req.pickedId;
            ctx.pickedWallMs   = req.pickedWallMs;
            ctx.yesterdayKey   = dayKeyBefore (req.nowMs);
            ctx.dayKeyOf       = [] (std::int64_t ms) { return dayKeyFor (ms); };

            if (const auto* chosen = Snapshots::choose (index, req.source, ctx))
            {
                const auto* reference = Snapshots::referenceFor (index, *chosen, req.ppq);
                next.found       = true;
                next.matched     = reference != nullptr;
                next.takeId      = chosen->id;
                next.wallStartMs = chosen->wallStartMs;
                next.gainDb      = Snapshots::matchGainDb (*chosen, reference);

                const auto position = (std::int64_t) chosen->sampleAt (req.ppq);
                const auto margin = (std::int64_t) (reloadMarginSeconds * chosen->sampleRate);
                const bool windowOk = loadedTakeId == chosen->id && position >= loadedWindowStart
                                   && std::abs (loadedGainDb - next.gainDb) < 0.05
                                   && (position < loadedWindowEnd - margin || loadedWindowEnd >= chosen->numSamples);
                if (! windowOk)
                {
                    if (auto clip = loadClip (*chosen, req.ppq))
                    {
                        clip->gain = juce::Decibels::decibelsToGain ((float) next.gainDb);
                        loadedTakeId = chosen->id;
                        loadedWindowStart = clip->windowStart;
                        loadedWindowEnd = clip->windowEnd();
                        loadedEmpty = false;
                        loadedGainDb = next.gainDb;
                        player.offer (std::move (clip));
                    }
                    else
                    {
                        next.found = false;
                    }
                }
            }

            if (! next.found && ! loadedEmpty)
            {
                player.offer (std::make_unique<SnapshotClip>());
                loadedTakeId.clear();
                loadedWindowStart = loadedWindowEnd = 0;
                loadedEmpty = true;
            }
        }

        const juce::ScopedLock sl (lock);
        status = next;
        servedSerial = serial;
    }

    std::unique_ptr<SnapshotClip> SnapshotStore::loadClip (const TakeInfo& take, double ppq)
    {
        auto stream = take.audioFile.createInputStream();
        if (stream == nullptr)
            return nullptr;
        std::unique_ptr<juce::AudioFormatReader> reader (flac.createReaderFor (stream.release(), true));
        if (reader == nullptr)
            return nullptr;

        const auto total = (std::int64_t) reader->lengthInSamples;
        const auto position = (std::int64_t) take.sampleAt (ppq);
        const auto before = (std::int64_t) (windowBeforeSeconds * take.sampleRate);
        const auto length = (std::int64_t) (windowSeconds * take.sampleRate);
        const auto start = juce::jlimit<std::int64_t> (0, juce::jmax<std::int64_t> (0, total - 1), position - before);
        const auto count = juce::jmin (length, total - start);
        if (count <= 0)
            return nullptr;

        auto clip = std::make_unique<SnapshotClip>();
        clip->info = take;
        clip->windowStart = start;
        clip->audio.setSize ((int) reader->numChannels, (int) count);
        if (! reader->read (&clip->audio, 0, (int) count, start, true, reader->numChannels > 1))
            return nullptr;
        return clip;
    }
}
