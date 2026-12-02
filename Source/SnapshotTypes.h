#pragma once

#include <juce_core/juce_core.h>

#include "KWeighting.h"

#include <algorithm>
#include <cstdint>
#include <vector>

namespace CookedEars
{
    struct Anchor
    {
        std::int64_t sample = 0;
        double ppq = 0.0;
        double bpm = 120.0;
    };

    struct BarEnergy
    {
        int bar = 0;
        double energy = 0.0;
        double samples = 0.0;
    };

    enum class SnapshotSource : int { hourAgo = 0, sessionStart, yesterday, picked };

    inline juce::StringArray snapshotSourceNames()
    {
        return { "1 HOUR AGO", "SESSION START", "YESTERDAY", "PICKED" };
    }

    struct TakeInfo
    {
        juce::String id;
        juce::String projectId;
        juce::String sessionId;
        std::int64_t wallStartMs = 0;
        double sampleRate = 48000.0;
        int channels = 2;
        std::int64_t numSamples = 0;
        double startPpq = 0.0;
        double endPpq = 0.0;
        double barLengthQn = 4.0;
        double energy = 0.0;
        float peak = 0.0f;
        std::vector<Anchor> anchors;
        std::vector<BarEnergy> bars;
        juce::File audioFile;
        std::int64_t bytes = 0;

        bool isValid() const noexcept { return id.isNotEmpty() && numSamples > 0 && ! anchors.empty(); }

        bool covers (double ppq) const noexcept { return ppq >= startPpq && ppq < endPpq; }

        double seconds() const noexcept { return sampleRate > 0.0 ? (double) numSamples / sampleRate : 0.0; }

        double loudnessLufs() const noexcept
        {
            return numSamples > 0 ? lufsFromMeanSquare (energy / (double) numSamples) : silentLufs;
        }

        double ppqAt (std::int64_t sample) const noexcept
        {
            if (anchors.empty())
                return startPpq;
            auto it = std::upper_bound (anchors.begin(), anchors.end(), sample,
                                        [] (std::int64_t s, const Anchor& a) { return s < a.sample; });
            const auto& a = it == anchors.begin() ? anchors.front() : *std::prev (it);
            return a.ppq + (double) (sample - a.sample) / sampleRate * a.bpm / 60.0;
        }

        double sampleAt (double ppq) const noexcept
        {
            if (anchors.empty())
                return 0.0;
            auto it = std::upper_bound (anchors.begin(), anchors.end(), ppq,
                                        [] (double p, const Anchor& a) { return p < a.ppq; });
            const auto& a = it == anchors.begin() ? anchors.front() : *std::prev (it);
            const double bpm = a.bpm > 0.0 ? a.bpm : 120.0;
            return (double) a.sample + (ppq - a.ppq) * 60.0 / bpm * sampleRate;
        }

        juce::var toVar() const
        {
            auto* o = new juce::DynamicObject();
            o->setProperty ("version", 1);
            o->setProperty ("id", id);
            o->setProperty ("project", projectId);
            o->setProperty ("session", sessionId);
            o->setProperty ("wallStart", (juce::int64) wallStartMs);
            o->setProperty ("wallStartText", juce::Time (wallStartMs).toISO8601 (true));
            o->setProperty ("sampleRate", sampleRate);
            o->setProperty ("channels", channels);
            o->setProperty ("samples", (juce::int64) numSamples);
            o->setProperty ("startPpq", startPpq);
            o->setProperty ("endPpq", endPpq);
            o->setProperty ("barLength", barLengthQn);
            o->setProperty ("energy", energy);
            o->setProperty ("peak", (double) peak);

            juce::Array<juce::var> anchorList;
            for (const auto& a : anchors)
                anchorList.add (juce::Array<juce::var> { (juce::int64) a.sample, a.ppq, a.bpm });
            o->setProperty ("anchors", anchorList);

            juce::Array<juce::var> barList;
            for (const auto& b : bars)
                barList.add (juce::Array<juce::var> { b.bar, b.energy, b.samples });
            o->setProperty ("bars", barList);
            return juce::var (o);
        }

        static TakeInfo fromVar (const juce::var& v, const juce::File& audio)
        {
            TakeInfo t;
            if (! v.isObject())
                return t;
            t.id          = v["id"].toString();
            t.projectId   = v["project"].toString();
            t.sessionId   = v["session"].toString();
            t.wallStartMs = (std::int64_t) (juce::int64) v["wallStart"];
            t.sampleRate  = (double) v["sampleRate"];
            t.channels    = (int) v["channels"];
            t.numSamples  = (std::int64_t) (juce::int64) v["samples"];
            t.startPpq    = (double) v["startPpq"];
            t.endPpq      = (double) v["endPpq"];
            t.barLengthQn = (double) v["barLength"];
            t.energy      = (double) v["energy"];
            t.peak        = (float) (double) v["peak"];
            if (const auto* list = v["anchors"].getArray())
                for (const auto& a : *list)
                    t.anchors.push_back ({ (std::int64_t) (juce::int64) a[0], (double) a[1], (double) a[2] });
            if (const auto* list = v["bars"].getArray())
                for (const auto& b : *list)
                    t.bars.push_back ({ (int) b[0], (double) b[1], (double) b[2] });
            t.audioFile = audio;
            t.bytes = audio.getSize();
            if (t.sampleRate <= 0.0 || t.channels < 1 || t.channels > 2)
                t.id.clear();
            return t;
        }
    };

    struct ChoiceContext
    {
        double ppq = 0.0;
        std::int64_t nowMs = 0;
        std::int64_t sessionStartMs = 0;
        double sampleRate = 48000.0;
        juce::String pickedId;
        std::int64_t pickedWallMs = 0;
        juce::String yesterdayKey;
        std::function<juce::String (std::int64_t)> dayKeyOf;
    };

    namespace Snapshots
    {
        inline constexpr std::int64_t hourMs = 60 * 60 * 1000;
        inline constexpr std::int64_t dayMs = 24 * hourMs;
        inline constexpr double maxMatchDb = 12.0;

        inline bool playable (const TakeInfo& t, const ChoiceContext& ctx) noexcept
        {
            return t.isValid() && t.covers (ctx.ppq) && std::abs (t.sampleRate - ctx.sampleRate) < 1.0;
        }

        inline const TakeInfo* closestTo (const std::vector<TakeInfo>& takes, const ChoiceContext& ctx,
                                          std::int64_t target, const std::function<bool (const TakeInfo&)>& allowed)
        {
            const TakeInfo* best = nullptr;
            std::int64_t bestDistance = 0;
            for (const auto& t : takes)
            {
                if (! playable (t, ctx) || ! allowed (t))
                    continue;
                const auto distance = std::abs (t.wallStartMs - target);
                if (best == nullptr || distance < bestDistance)
                {
                    best = &t;
                    bestDistance = distance;
                }
            }
            return best;
        }

        inline const TakeInfo* choose (const std::vector<TakeInfo>& takes, SnapshotSource source, const ChoiceContext& ctx)
        {
            switch (source)
            {
                case SnapshotSource::hourAgo:
                    return closestTo (takes, ctx, ctx.nowMs - hourMs, [] (const TakeInfo&) { return true; });

                case SnapshotSource::sessionStart:
                {
                    const TakeInfo* best = nullptr;
                    for (const auto& t : takes)
                        if (playable (t, ctx) && t.wallStartMs >= ctx.sessionStartMs
                            && (best == nullptr || t.wallStartMs < best->wallStartMs))
                            best = &t;
                    return best;
                }

                case SnapshotSource::yesterday:
                    return closestTo (takes, ctx, ctx.nowMs - dayMs, [&ctx] (const TakeInfo& t)
                                      { return ctx.dayKeyOf != nullptr && ctx.dayKeyOf (t.wallStartMs) == ctx.yesterdayKey; });

                case SnapshotSource::picked:
                {
                    for (const auto& t : takes)
                        if (t.id == ctx.pickedId && playable (t, ctx))
                            return &t;
                    if (ctx.pickedId.isEmpty())
                        return nullptr;
                    return closestTo (takes, ctx, ctx.pickedWallMs, [] (const TakeInfo&) { return true; });
                }
            }
            return nullptr;
        }

        inline bool sharesBars (const TakeInfo& a, const TakeInfo& b) noexcept
        {
            if (std::abs (a.barLengthQn - b.barLengthQn) > 1.0e-6)
                return false;
            for (const auto& x : a.bars)
                for (const auto& y : b.bars)
                    if (x.bar == y.bar)
                        return true;
            return false;
        }

        inline const TakeInfo* referenceFor (const std::vector<TakeInfo>& takes, const TakeInfo& chosen, double ppq)
        {
            const TakeInfo* covering = nullptr;
            const TakeInfo* sharing = nullptr;
            for (const auto& t : takes)
            {
                if (t.id == chosen.id || ! t.isValid())
                    continue;
                if (t.covers (ppq) && (covering == nullptr || t.wallStartMs > covering->wallStartMs))
                    covering = &t;
                if (sharesBars (t, chosen) && (sharing == nullptr || t.wallStartMs > sharing->wallStartMs))
                    sharing = &t;
            }
            if (covering != nullptr && covering->wallStartMs > chosen.wallStartMs)
                return covering;
            if (sharing != nullptr && sharing->wallStartMs > chosen.wallStartMs)
                return sharing;
            return nullptr;
        }

        inline double matchGainDb (const TakeInfo& snapshot, const TakeInfo* reference)
        {
            if (reference == nullptr)
                return 0.0;

            double snapEnergy = 0.0, snapSamples = 0.0, refEnergy = 0.0, refSamples = 0.0;
            if (std::abs (snapshot.barLengthQn - reference->barLengthQn) <= 1.0e-6)
            {
                for (const auto& s : snapshot.bars)
                    for (const auto& r : reference->bars)
                        if (s.bar == r.bar && s.samples > 0.0 && r.samples > 0.0)
                        {
                            snapEnergy += s.energy;
                            snapSamples += s.samples;
                            refEnergy += r.energy;
                            refSamples += r.samples;
                        }
            }

            if (snapSamples <= 0.0 || refSamples <= 0.0)
            {
                snapEnergy = snapshot.energy;
                snapSamples = (double) snapshot.numSamples;
                refEnergy = reference->energy;
                refSamples = (double) reference->numSamples;
            }

            const double snapLufs = snapSamples > 0.0 ? lufsFromMeanSquare (snapEnergy / snapSamples) : silentLufs;
            const double refLufs  = refSamples > 0.0 ? lufsFromMeanSquare (refEnergy / refSamples) : silentLufs;
            if (snapLufs <= silentLufs + 1.0 || refLufs <= silentLufs + 1.0)
                return 0.0;
            return std::clamp (refLufs - snapLufs, -maxMatchDb, maxMatchDb);
        }
    }
}
