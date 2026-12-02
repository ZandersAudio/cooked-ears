#include <juce_audio_formats/juce_audio_formats.h>

#include "CookedEarsEngine.h"
#include "CookedScore.h"
#include "Exposure.h"
#include "Format.h"
#include "KWeighting.h"
#include "ListeningLedger.h"
#include "LoopCounter.h"
#include "LoudnessMeter.h"
#include "SessionModel.h"
#include "SettingsSpec.h"
#include "SnapshotStore.h"
#include "SnapshotTypes.h"

#include "TestHarness.h"

#include <cstring>
#include <limits>
#include <vector>

using namespace CookedEars;
using TestHarness::approx;
using TestHarness::check;

namespace
{
    constexpr double pi = 3.14159265358979323846;

    juce::File makeTempDir (const char* name)
    {
        auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                       .getChildFile ("CookedEarsTests")
                       .getChildFile (juce::String (name) + "-" + juce::String (juce::Random::getSystemRandom().nextInt (1000000)));
        dir.deleteRecursively();
        dir.createDirectory();
        return dir;
    }

    double measureSineLufs (double sampleRate, double amplitude, double frequency, int channels)
    {
        KWeighting k[2];
        for (auto& f : k)
            f.prepare (sampleRate);
        const int n = (int) (sampleRate * 3.0);
        const int skip = (int) (sampleRate * 0.5);
        std::vector<float> x ((size_t) n);
        for (int i = 0; i < n; ++i)
            x[(size_t) i] = (float) (amplitude * std::sin (2.0 * pi * frequency * i / sampleRate));
        double energy = 0.0;
        for (int ch = 0; ch < channels; ++ch)
        {
            k[ch].sumOfSquares (x.data(), skip);
            energy += k[ch].sumOfSquares (x.data() + skip, n - skip);
        }
        return lufsFromMeanSquare (energy / (n - skip));
    }

    void testKWeighting()
    {
        TestHarness::section ("BS.1770 K-weighting");
        const double amplitude = std::pow (10.0, -23.0 / 20.0);
        check (approx (measureSineLufs (48000.0, amplitude, 997.0, 2), -23.0, 0.1), "a 997 Hz stereo sine at -23 dBFS reads -23 LUFS at 48 kHz");
        check (approx (measureSineLufs (44100.0, amplitude, 997.0, 2), -23.0, 0.1), "and at 44.1 kHz");
        check (approx (measureSineLufs (96000.0, amplitude, 997.0, 2), -23.0, 0.1), "and at 96 kHz");
        check (measureSineLufs (48000.0, amplitude, 30.0, 2) < -25.0, "the high-pass stage weights 30 Hz down");
        check (measureSineLufs (48000.0, amplitude, 4000.0, 2) > -23.0, "the shelf lifts the top end");
        check (approx (lufsFromMeanSquare (meanSquareFromLufs (-17.5)), -17.5, 1.0e-9), "LUFS and mean square convert both ways");
        check (juce::exactlyEqual (lufsFromMeanSquare (0.0), silentLufs), "silence reads as the silent floor");
    }

    void testLoudnessMeter()
    {
        TestHarness::section ("Loudness meter");
        LoudnessMeter meter;
        meter.prepare (48000.0);
        meter.setThresholdLufs (-50.0);
        int hops = 0;
        int heard = 0;
        const double ms = meanSquareFromLufs (-20.0);
        for (int i = 0; i < 100; ++i)
            meter.add (ms * 480.0, 480.0, 48000.0, [&] (const Hop& h) { ++hops; heard += h.heard ? 1 : 0; });
        check (hops == 10, "a second of audio makes ten 100 ms hops");
        check (heard == 10, "audio at -20 LUFS counts as heard");

        hops = 0;
        double lastLufs = 0.0;
        bool lastHeard = true;
        for (int i = 0; i < 7; ++i)
            meter.add (1.0e-12 * 700.0, 700.0, 48000.0, [&] (const Hop& h) { ++hops; lastLufs = h.momentaryLufs; lastHeard = h.heard; });
        check (hops == 1, "reports that straddle a hop boundary are split across it");
        meter.add (0.0, 48000.0, 48000.0, [&] (const Hop& h) { lastLufs = h.momentaryLufs; lastHeard = h.heard; });
        check (! lastHeard && lastLufs < -100.0, "silence below the threshold is not heard once the 400 ms window empties");

        int resampledHops = 0;
        meter.add (0.0, 44100.0, 44100.0, [&] (const Hop&) { ++resampledHops; });
        check (resampledHops == 10, "a new sample rate re-prepares the meter");
    }

    void fillAwkward (juce::AudioBuffer<float>& b, juce::Random& random)
    {
        const float specials[] = { 0.0f, -0.0f, 1.0f, -1.0f, 1.0e-38f, -1.0e-40f, 3.0f, -7.5f,
                                   std::numeric_limits<float>::denorm_min(), 1.0e-20f };
        for (int ch = 0; ch < b.getNumChannels(); ++ch)
            for (int i = 0; i < b.getNumSamples(); ++i)
                b.setSample (ch, i, (i % 7 == 0) ? specials[(size_t) (i / 7) % 10] : random.nextFloat() * 2.0f - 1.0f);
    }

    bool identical (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
    {
        if (a.getNumChannels() != b.getNumChannels() || a.getNumSamples() != b.getNumSamples())
            return false;
        for (int ch = 0; ch < a.getNumChannels(); ++ch)
            if (std::memcmp (a.getReadPointer (ch), b.getReadPointer (ch), sizeof (float) * (size_t) a.getNumSamples()) != 0)
                return false;
        return true;
    }

    void testNullEngine()
    {
        TestHarness::section ("Null test: the engine passes audio through bit for bit");
        Engine engine;
        engine.prepare (48000.0);
        juce::Random random (42);
        bool allSame = true;
        double ppq = 0.0;
        const int sizes[] = { 1, 17, 64, 128, 480, 512, 1024, 4096 };
        for (int round = 0; round < 40; ++round)
        {
            const int n = sizes[(size_t) round % 8];
            const int channels = round % 5 == 0 ? 1 : 2;
            juce::AudioBuffer<float> buffer (channels, n);
            fillAwkward (buffer, random);
            juce::AudioBuffer<float> before;
            before.makeCopyOf (buffer);

            Transport t;
            t.hasPosition = round % 3 != 0;
            t.playing = round % 4 != 1;
            t.ppq = ppq;
            ppq += t.quarterNotesIn (n, 48000.0);
            const bool compare = round % 2 == 0;
            engine.process (buffer, t, round % 6 != 5, compare);
            allSame = allSame && identical (before, buffer);
            BlockReport r;
            while (engine.getReports().pop (r)) {}
        }
        check (allSame, "40 blocks of noise, extremes and denormals, mono and stereo, playing and stopped, with COMPARE on "
                        "and no snapshot loaded, come out bit-identical");
    }

    void testEngineReports()
    {
        TestHarness::section ("Engine analysis reports");
        Engine engine;
        engine.prepare (48000.0);
        juce::AudioBuffer<float> buffer (2, 256);
        const double amplitude = std::pow (10.0, -20.0 / 20.0);
        Transport t;
        t.hasPosition = true;
        t.playing = true;
        t.bpm = 120.0;
        double samples = 0.0;
        double energy = 0.0;
        int reports = 0;
        int phase = 0;
        for (int b = 0; b < 400; ++b)
        {
            for (int i = 0; i < 256; ++i, ++phase)
                for (int ch = 0; ch < 2; ++ch)
                    buffer.setSample (ch, i, (float) (amplitude * std::sin (2.0 * pi * 997.0 * phase / 48000.0)));
            engine.process (buffer, t, true, false);
            t.ppq += t.quarterNotesIn (256, 48000.0);
            if (b == 200)
                t.ppq = 0.0;
            BlockReport r;
            while (engine.getReports().pop (r))
            {
                ++reports;
                samples += r.samples;
                energy += r.energy;
            }
        }
        engine.release();
        BlockReport r;
        while (engine.getReports().pop (r))
        {
            samples += r.samples;
            energy += r.energy;
        }
        check (approx (samples, 400.0 * 256.0, 0.5), "every sample is reported once");
        check (reports > 100 && reports < 400, "blocks are coalesced into ~10 ms reports");
        check (approx (lufsFromMeanSquare (energy / samples), -20.0, 0.2), "the reported energy reads -20 LUFS for a -20 dBFS stereo sine");
    }

    void feedLinear (LoopCounter& counter, double from, double to, double barLength = 4.0, double step = 0.0213333)
    {
        for (double p = from; p < to - 1.0e-9; p += step)
            counter.feed ({ true, true, p, juce::jmin (to, p + step), barLength });
    }

    void testLoopCounter()
    {
        TestHarness::section ("Loop counter");
        LoopCounter counter;
        feedLinear (counter, 0.0, 16.0);
        check (counter.playsOf (1) == 1 && counter.playsOf (4) == 1, "a straight run through bars 1-4 counts each once");
        check (counter.playsOf (5) == 0, "bar 5 has not played");

        counter.reset();
        for (int pass = 0; pass < 5; ++pass)
            feedLinear (counter, 64.0, 96.0 + 0.0106);
        const auto range = counter.currentRange();
        check (range.first == 17 && range.last == 24, "looping 64-96 qn in 4/4 is recognised as bars 17-24");
        check (counter.playsOf (range) == 5, "you've heard bars 17-24 five times");
        check (counter.playsOf (25) == 0, "the overshoot of a block past the loop end does not count bar 25");
        check (Format::sentence (range, counter.playsOf (range)) == "You've heard bars 17-24 5 times this session.",
               "the sentence reads naturally");
        check (Format::heard (range, 5).startsWith ("BARS 17-24"), "the faceplate readout names the bars");

        counter.feed ({ false, true, 70.0, 70.0, 4.0 });
        feedLinear (counter, 70.0, 72.0);
        check (counter.playsOf (18) == 6, "starting playback inside a bar counts it once a quarter of it has played");

        LoopCounter late;
        feedLinear (late, 3.5, 4.0);
        check (late.playsOf (1) == 0, "less than a quarter of a bar does not count");

        LoopCounter waltz;
        feedLinear (waltz, 0.0, 9.0, 3.0);
        check (waltz.playsOf (3) == 1 && waltz.playsOf (4) == 0, "3/4 bars are three quarter notes long");

        LoopCounter restored;
        restored.deserialise (counter.serialise());
        check (restored.counts() == counter.counts(), "counts survive a save and restore");
        check (restored.lastLoop() == counter.lastLoop(), "and so does the last loop range");

        LoopCounter preRoll;
        feedLinear (preRoll, -4.0, 4.0);
        check (preRoll.playsOf (0) == 0 && preRoll.playsOf (1) == 1, "pre-roll before bar 1 is ignored");
    }

    void testScore()
    {
        TestHarness::section ("Cooked score");
        const ScoreWeights w;
        check (approx (Score::cooked ({}, w), 0.0, 1.0e-9), "nothing heard scores 0");

        ScoreInputs full;
        full.sessionHours = 3.0;
        full.loudnessHours = 4.0;
        full.loopPlays = 63;
        full.minutesSinceBreak = 90.0;
        check (approx (Score::cooked (full, w), 100.0, 1.0e-9), "every part at its full point scores 100");

        ScoreInputs half;
        half.sessionHours = 1.5;
        half.loudnessHours = 2.0;
        half.loopPlays = 7;
        half.minutesSinceBreak = 45.0;
        const auto p = Score::parts (half);
        check (approx (p.time, 0.5, 1.0e-9) && approx (p.loudness, 0.5, 1.0e-9) && approx (p.loops, 0.5, 1.0e-9)
               && approx (p.breaks, 0.5, 1.0e-9), "halfway inputs give each part 0.5 (7 plays is half of 63 on the log scale)");
        check (approx (Score::cooked (half, w), 50.0, 1.0e-9), "and the score 50");

        ScoreInputs day;
        day.todayHours = 4.0;
        check (approx (Score::parts (day).time, 0.5, 1.0e-9), "four hours today is half the time part, even in a new session");

        ScoreWeights onlyBreaks { 0.0, 0.0, 0.0, 10.0 };
        ScoreInputs rested = full;
        rested.minutesSinceBreak = 0.0;
        check (approx (Score::cooked (rested, onlyBreaks), 0.0, 1.0e-9), "weights pick which parts count");
        check (approx (Score::cooked (full, { 0.0, 0.0, 0.0, 0.0 }), 0.0, 1.0e-9), "all weights at zero scores 0");
        check (approx (Score::cooked (full, { -5.0, 30.0, 20.0, 25.0 }), 100.0, 1.0e-9), "negative weights count as zero");

        ScoreInputs beyond = full;
        beyond.sessionHours = 30.0;
        beyond.loopPlays = 5000;
        check (Score::cooked (beyond, w) <= 100.0, "the score never passes 100");

        double previous = -1.0;
        bool rising = true;
        for (int m = 0; m <= 180; m += 5)
        {
            ScoreInputs in;
            in.minutesSinceBreak = m;
            in.sessionHours = m / 60.0;
            const double sc = Score::cooked (in, w);
            rising = rising && sc >= previous;
            previous = sc;
        }
        check (rising, "the score never falls while you keep working without a break");

        BreakReminder reminder;
        check (! reminder.update (60.0, 70.0, true, 0), "no nudge under the line");
        check (reminder.update (71.0, 70.0, true, 1000), "a nudge when the score crosses the line");
        check (! reminder.update (75.0, 70.0, true, 2000), "only once per crossing");
        reminder.dismiss (3000);
        check (! reminder.isShowing(), "OK hides it");
        check (! reminder.update (75.0, 70.0, true, 3000 + 60 * 1000), "it stays away while snoozed");
        check (reminder.update (75.0, 70.0, true, 3000 + BreakReminder::snoozeMs), "and comes back after the snooze if still over");
        reminder.update (55.0, 70.0, true, 4000 + BreakReminder::snoozeMs);
        check (! reminder.isShowing(), "falling well under the line (after a break) clears it");
        check (reminder.update (72.0, 70.0, true, 5000 + BreakReminder::snoozeMs), "and re-arms it");
        check (! reminder.update (90.0, 70.0, false, 0) && ! reminder.isShowing(), "switched off, it never shows");
    }

    void testExposure()
    {
        TestHarness::section ("Loudness exposure");
        check (approx (Exposure::loudnessHours (-14.0, 3600.0, false, 0.0), 1.0, 1.0e-9), "an hour at -14 LUFS is one loudness-hour");
        check (approx (Exposure::loudnessHours (-11.0, 3600.0, false, 0.0), 1.9953, 1.0e-3), "3 dB louder about doubles it");
        check (approx (Exposure::loudnessHours (-20.0, 3600.0, true, 103.0), 1.0, 1.0e-9),
               "calibrated, an hour at 83 dB SPL is one loudness-hour");
        check (Exposure::loudnessHours (silentLufs, 3600.0, false, 0.0) == 0.0, "silence adds nothing");

        UserSettings s;
        s.set (SettingId::refLufs, -20.0);
        s.set (SettingId::refSpl, 79.0);
        check (approx (s.calibrationOffsetDb(), 99.0, 1.0e-9), "the calibration offset is SPL minus the reference loudness");
        s.set (SettingId::breakMinutes, 500.0);
        check (approx (s.get (SettingId::breakMinutes), 60.0, 1.0e-9), "settings are kept in range");
        s.set (SettingId::storeCapGb, 1.1);
        check (approx (s.get (SettingId::storeCapGb), 1.0, 1.0e-9), "and on their steps");
    }

    juce::String counterId()
    {
        static int n = 0;
        return "session-" + juce::String (++n);
    }

    void testLedgerState()
    {
        TestHarness::section ("Listening ledger");
        LedgerRules rules;
        rules.breakMs = 10 * 60000;
        rules.sessionGapMs = 120 * 60000;
        LedgerState s;
        const auto make = [] { return counterId(); };

        TickInput tick;
        tick.heardSeconds = 1.0;
        tick.heardHops = 10;
        tick.energy = 10.0 * meanSquareFromLufs (-14.0);
        tick.loudnessHours = 1.0 / 3600.0;

        const std::int64_t t0 = 1'000'000'000'000;
        check (s.applyTick (tick, t0, "2026-12-02", rules, make), "the first sound starts a session");
        for (int i = 1; i < 600; ++i)
            s.applyTick (tick, t0 + i * 1000, "2026-12-02", rules, make);
        check (approx (s.sessionActive, 600.0, 1.0e-6), "ten minutes of listening is 600 s of session time");
        check (approx (s.day ("2026-12-02").activeSeconds, 600.0, 1.0e-6), "and of today's");
        check (approx (s.minutesSinceBreak (t0 + 599000, rules), 9.98, 0.01), "time since the session started counts as time since a break");
        check (s.timeline.size() == 10, "one timeline bucket per minute");
        check (approx (s.sessionLeqLufs(), -14.0, 1.0e-6), "the session Leq is the loudness listened at");

        TickInput silent;
        check (! s.applyTick (silent, t0 + 700000, "2026-12-02", rules, make), "silence changes nothing");
        check (! s.isOnBreak (t0 + 599000 + 9 * 60000, rules), "nine quiet minutes is not a break yet");
        check (s.isOnBreak (t0 + 599000 + 10 * 60000, rules), "ten quiet minutes is a break");
        check (s.minutesSinceBreak (t0 + 599000 + 10 * 60000, rules) == 0.0, "on a break, time since break reads 0");

        const auto resume = t0 + 599000 + 15 * 60000;
        check (! s.applyTick (tick, resume, "2026-12-02", rules, make), "coming back after a break keeps the session");
        check (s.breaks == 1 && s.lastBreakEndMs == resume, "and records the break");
        check (approx (s.minutesSinceBreak (resume + 5 * 60000, rules), 5.0, 1.0e-6), "time since break counts from the end of the break");

        const auto id = s.sessionId;
        const auto later = resume + 3 * 3600 * 1000;
        check (s.applyTick (tick, later, "2026-12-03", rules, make), "three hours away starts a new session");
        check (s.sessionId != id && approx (s.sessionActive, 1.0, 1.0e-9), "the new session starts from zero");
        check (approx (s.day ("2026-12-02").activeSeconds, 601.0, 1.0e-6) && approx (s.day ("2026-12-03").activeSeconds, 1.0, 1.0e-6),
               "each day keeps its own total");

        const auto copy = LedgerState::fromVar (juce::JSON::parse (juce::JSON::toString (s.toVar())));
        check (copy.sessionId == s.sessionId && approx (copy.sessionActive, s.sessionActive, 1.0e-9)
               && copy.timeline.size() == s.timeline.size() && copy.days.size() == s.days.size()
               && copy.lastBreakEndMs == s.lastBreakEndMs, "the ledger survives a JSON round trip");

        LedgerState lease;
        check (lease.claimLease ("a", 1000, true), "the first listener takes the lease");
        check (! lease.claimLease ("b", 3000, true), "a second instance can't take a live lease");
        check (lease.claimLease ("b", 1000 + LedgerState::leaseStaleMs + 1, true), "but can once it goes stale");

        check (dayKeyFor (juce::Time (2026, 11, 2, 15, 30).toMilliseconds()) == "2026-12-02", "day keys are local dates");
        check (dayKeyBefore (juce::Time (2026, 11, 1, 0, 30).toMilliseconds()) == "2026-11-30", "yesterday crosses month ends");
    }

    void testLedgerFile()
    {
        TestHarness::section ("Ledger file shared by instances");
        const auto dir = makeTempDir ("ledger");
        const auto file = dir.getChildFile ("ledger.json");
        LedgerRules rules;
        ListeningLedger a (file, "instance-a");
        ListeningLedger b (file, "instance-b");

        TickInput tick;
        tick.heardSeconds = 1.0;
        tick.heardHops = 10;
        const std::int64_t t0 = 2'000'000'000'000;
        auto ra = a.sync (tick, t0, "2026-12-02", rules);
        check (ra.holder && ra.newSession && file.existsAsFile(), "the first instance that hears audio writes the ledger");
        auto rb = b.sync (tick, t0 + 500, "2026-12-02", rules);
        check (! rb.holder && approx (rb.state.sessionActive, 1.0, 1.0e-9), "a second instance hearing at the same time doesn't double count");
        ra = a.sync (tick, t0 + 1000, "2026-12-02", rules);
        check (approx (ra.state.sessionActive, 2.0, 1.0e-9), "the holder keeps counting");

        TickInput none;
        rb = b.sync (none, t0 + 1500, "2026-12-02", rules);
        check (approx (rb.state.sessionActive, 2.0, 1.0e-9), "other instances read the shared totals");

        a.release();
        rb = b.sync (tick, t0 + 2000, "2026-12-02", rules);
        check (rb.holder && approx (rb.state.sessionActive, 3.0, 1.0e-9), "after the holder closes, the next listener carries on the same session");

        ListeningLedger reopened (file, "instance-c");
        const auto rc = reopened.sync (none, t0 + 60000, "2026-12-02", rules);
        check (rc.state.sessionId == ra.state.sessionId && approx (rc.state.sessionActive, 3.0, 1.0e-9),
               "a reloaded plug-in, in any project, picks up the session from disk");

        const auto fresh = reopened.startNewSession (t0 + 70000);
        check (fresh.newSession && fresh.state.sessionId != ra.state.sessionId && fresh.state.sessionActive == 0.0,
               "NEW SESSION starts over");
        check (approx (fresh.state.day ("2026-12-02").activeSeconds, 3.0, 1.0e-9), "but keeps today's total");

        file.replaceWithText ("not json");
        const auto recovered = a.sync (tick, t0 + 80000, "2026-12-02", rules);
        check (recovered.holder && recovered.newSession, "a damaged ledger file starts afresh instead of failing");
        dir.deleteRecursively();
    }

    TakeInfo makeTake (const juce::String& id, std::int64_t wall, double startPpq, double endPpq, double sr = 48000.0)
    {
        TakeInfo t;
        t.id = id;
        t.wallStartMs = wall;
        t.sampleRate = sr;
        t.startPpq = startPpq;
        t.endPpq = endPpq;
        t.numSamples = (std::int64_t) ((endPpq - startPpq) * 0.5 * sr);
        t.anchors.push_back ({ 0, startPpq, 120.0 });
        for (int bar = LoopCounter::barAt (startPpq, 4.0); bar <= LoopCounter::barAt (endPpq - 1.0e-6, 4.0); ++bar)
            t.bars.push_back ({ bar, 1.0, 1.0 });
        t.energy = (double) t.numSamples;
        return t;
    }

    void testSnapshotChoice()
    {
        TestHarness::section ("Choosing a snapshot");
        const std::int64_t now = juce::Time (2026, 11, 2, 18, 0).toMilliseconds();
        const auto h = Snapshots::hourMs;
        std::vector<TakeInfo> takes {
            makeTake ("yesterday-morning", now - 33 * h, 64.0, 96.0),
            makeTake ("yesterday-evening", now - 23 * h, 64.0, 96.0),
            makeTake ("session-first", now - 3 * h, 64.0, 96.0),
            makeTake ("ninety-min", now - 90 * 60000, 64.0, 96.0),
            makeTake ("fifty-min", now - 50 * 60000, 64.0, 96.0),
            makeTake ("elsewhere", now - 60 * 60000, 0.0, 32.0),
            makeTake ("other-rate", now - 61 * 60000, 64.0, 96.0, 44100.0),
            makeTake ("latest", now - 60000, 64.0, 96.0),
        };

        ChoiceContext ctx;
        ctx.ppq = 70.0;
        ctx.nowMs = now;
        ctx.sessionStartMs = now - 3 * h - 1000;
        ctx.sampleRate = 48000.0;
        ctx.yesterdayKey = dayKeyBefore (now);
        ctx.dayKeyOf = [] (std::int64_t ms) { return dayKeyFor (ms); };

        const auto* hour = Snapshots::choose (takes, SnapshotSource::hourAgo, ctx);
        check (hour != nullptr && hour->id == "fifty-min", "1 HOUR AGO picks the take at the playhead closest to an hour ago");
        const auto* start = Snapshots::choose (takes, SnapshotSource::sessionStart, ctx);
        check (start != nullptr && start->id == "session-first", "SESSION START picks this session's first take at the playhead");
        const auto* yesterday = Snapshots::choose (takes, SnapshotSource::yesterday, ctx);
        check (yesterday != nullptr && yesterday->id == "yesterday-evening", "YESTERDAY picks yesterday's take nearest this time");

        ctx.pickedId = "ninety-min";
        ctx.pickedWallMs = now - 90 * 60000;
        const auto* picked = Snapshots::choose (takes, SnapshotSource::picked, ctx);
        check (picked != nullptr && picked->id == "ninety-min", "PICKED plays the take you chose");
        ctx.ppq = 10.0;
        const auto* nearby = Snapshots::choose (takes, SnapshotSource::picked, ctx);
        check (nearby != nullptr && nearby->id == "elsewhere", "away from it, PICKED plays the take from nearest that time");
        ctx.ppq = 200.0;
        check (Snapshots::choose (takes, SnapshotSource::hourAgo, ctx) == nullptr, "nothing is chosen where nothing was recorded");

        ctx.ppq = 70.0;
        const auto* reference = Snapshots::referenceFor (takes, *hour, 70.0);
        check (reference != nullptr && reference->id == "latest", "loudness is matched against the newest take at the playhead");

        auto quiet = makeTake ("quiet", now - h, 64.0, 96.0);
        for (auto& b : quiet.bars)
            b.energy = meanSquareFromLufs (-20.0);
        auto loud = makeTake ("loud", now, 64.0, 96.0);
        for (auto& b : loud.bars)
            b.energy = meanSquareFromLufs (-14.0);
        check (approx (Snapshots::matchGainDb (quiet, &loud), 6.0, 1.0e-6), "a snapshot 6 dB quieter is raised 6 dB");
        check (approx (Snapshots::matchGainDb (loud, &quiet), -6.0, 1.0e-6), "and a louder one lowered");
        for (auto& b : quiet.bars)
            b.energy = meanSquareFromLufs (-60.0);
        check (approx (Snapshots::matchGainDb (quiet, &loud), 12.0, 1.0e-6), "the match is limited to 12 dB");
        check (Snapshots::matchGainDb (quiet, nullptr) == 0.0, "with nothing to match against, the gain is 0 dB");

        auto tempo = makeTake ("tempo", now, 0.0, 16.0);
        tempo.anchors.push_back ({ 96000, 4.0, 60.0 });
        check (approx (tempo.sampleAt (2.0), 48000.0, 1.0e-6), "timeline to sample at 120 BPM");
        check (approx (tempo.sampleAt (5.0), 144000.0, 1.0e-6), "and after a tempo change to 60 BPM");
        check (approx (tempo.ppqAt (144000), 5.0, 1.0e-9), "sample to timeline inverts it");

        const auto parsed = TakeInfo::fromVar (juce::JSON::parse (juce::JSON::toString (tempo.toVar())), {});
        check (parsed.id == "tempo" && parsed.anchors.size() == 2 && parsed.bars.size() == tempo.bars.size(), "take metadata survives JSON");
    }

    struct Rig
    {
        Engine engine;
        SnapshotStore store { engine.getRecorder(), engine.getPlayer() };
        juce::File root;

        explicit Rig (const juce::File& dir, double capGb = 2.0) : root (dir)
        {
            engine.prepare (48000.0);
            SnapshotStore::Context ctx;
            ctx.projectId = "project";
            ctx.sessionId = "session";
            ctx.capBytes = SnapshotStore::bytesForGb (capGb);
            ctx.root = root;
            store.setContext (ctx);
            store.serviceOnce();
        }

        void play (double fromPpq, double seconds, const std::function<float (int, std::int64_t)>& signal, bool compare = false,
                   juce::AudioBuffer<float>* captured = nullptr, std::int64_t* counter = nullptr)
        {
            Transport t;
            t.hasPosition = true;
            t.playing = true;
            t.bpm = 120.0;
            t.ppq = fromPpq;
            const int block = 512;
            const int blocks = (int) (seconds * 48000.0 / block);
            juce::AudioBuffer<float> buffer (2, block);
            std::int64_t n = counter != nullptr ? *counter : 0;
            if (captured != nullptr)
                captured->setSize (2, blocks * block);
            for (int b = 0; b < blocks; ++b)
            {
                for (int i = 0; i < block; ++i)
                    for (int ch = 0; ch < 2; ++ch)
                        buffer.setSample (ch, i, signal (ch, n + i));
                engine.process (buffer, t, true, compare);
                if (captured != nullptr)
                    for (int ch = 0; ch < 2; ++ch)
                        captured->copyFrom (ch, b * block, buffer, ch, 0, block);
                n += block;
                t.ppq += t.quarterNotesIn (block, 48000.0);
                if (b % 8 == 0)
                    store.serviceOnce();
                BlockReport r;
                while (engine.getReports().pop (r)) {}
            }
            if (counter != nullptr)
                *counter = n;
        }

        void stop()
        {
            Transport t;
            juce::AudioBuffer<float> buffer (2, 512);
            buffer.clear();
            engine.process (buffer, t, true, false);
            store.serviceOnce();
            store.serviceOnce();
        }
    };

    float noiseAt (int ch, std::int64_t n)
    {
        const auto x = (std::uint32_t) (n * 2654435761u + (std::uint32_t) ch * 40503u);
        return ((float) ((x >> 8) & 0xffff) / 32768.0f - 1.0f) * 0.25f;
    }

    void testRecording()
    {
        TestHarness::section ("Recording snapshots");
        const auto dir = makeTempDir ("record");
        Rig rig (dir);

        rig.play (64.0, 4.0, noiseAt);
        check (rig.store.isWriting(), "a take is being written while the transport plays");
        rig.stop();
        check (! rig.store.isWriting(), "stopping the transport closes it");

        const auto takes = rig.store.getTakes();
        check (takes.size() == 1, "one take for one stretch of playback");
        if (takes.empty())
            return;
        const auto& take = takes.front();
        check (take.audioFile.existsAsFile() && take.audioFile.hasFileExtension ("flac"), "saved as FLAC");
        check (take.audioFile.withFileExtension ("json").existsAsFile(), "with its timestamp and timeline in a JSON file beside it");
        check (approx (take.startPpq, 64.0, 1.0e-9) && approx (take.endPpq, 72.0, 0.05),
               "keyed to the timeline where it was played");
        check (std::abs (take.wallStartMs - juce::Time::currentTimeMillis()) < 60000, "and to the time it was played");
        check (take.bars.size() >= 2 && take.bars.front().bar == 17, "with each bar's loudness for matching");

        juce::FlacAudioFormat flac;
        std::unique_ptr<juce::AudioFormatReader> reader (flac.createReaderFor (take.audioFile.createInputStream().release(), true));
        check (reader != nullptr && reader->numChannels == 2 && reader->bitsPerSample == 24, "a 24-bit stereo FLAC");
        if (reader != nullptr)
        {
            juce::AudioBuffer<float> back (2, (int) reader->lengthInSamples);
            reader->read (&back, 0, back.getNumSamples(), 0, true, true);
            double worst = 0.0;
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < back.getNumSamples(); ++i)
                    worst = juce::jmax (worst, (double) std::abs (back.getSample (ch, i) - noiseAt (ch, i)));
            check (back.getNumSamples() == (int) take.numSamples, "every sample that played is in the file");
            check (worst < 1.0e-6, "the audio comes back exactly at 24-bit resolution");
        }

        rig.play (64.0, 3.0, noiseAt);
        rig.play (64.0, 3.0, noiseAt);
        rig.stop();
        check (rig.store.getTakes().size() == 3, "a loop back to the start begins a new take");

        rig.play (0.0, 3.0, [] (int, std::int64_t) { return 0.0f; });
        rig.stop();
        check (rig.store.getTakes().size() == 3, "takes of pure silence are not kept");

        rig.play (0.0, 0.5, noiseAt);
        rig.stop();
        check (rig.store.getTakes().size() == 3, "takes shorter than a second are not kept");

        Engine offline;
        offline.prepare (48000.0);
        juce::AudioBuffer<float> buffer (2, 512);
        Transport t;
        t.playing = t.hasPosition = true;
        offline.process (buffer, t, false, false);
        check (! offline.getRecorder().isInTake(), "offline bounces are not recorded");

        dir.deleteRecursively();
    }

    void testStoreCap()
    {
        TestHarness::section ("Snapshot store size cap");
        const auto dir = makeTempDir ("cap");
        Rig rig (dir);
        for (int i = 0; i < 4; ++i)
        {
            rig.play (i * 32.0, 2.0, noiseAt);
            rig.stop();
            juce::Thread::sleep (20);
        }
        const auto before = rig.store.getStoreBytes();
        check (rig.store.getTakes().size() == 4 && before > 0, "four takes on disk");

        const auto oldest = rig.store.getTakes().front().audioFile;
        SnapshotStore::Context ctx;
        ctx.projectId = "project";
        ctx.sessionId = "session";
        ctx.capBytes = before - 1;
        ctx.root = dir;
        rig.store.setContext (ctx);
        rig.store.serviceOnce();
        check (rig.store.getStoreBytes() <= ctx.capBytes, "lowering the cap trims the store under it");
        check (! oldest.existsAsFile() && rig.store.getTakes().size() == 3, "the oldest take goes first");
        dir.deleteRecursively();
    }

    void testAudition()
    {
        TestHarness::section ("Auditioning a snapshot");
        const auto dir = makeTempDir ("audition");
        Rig rig (dir);

        const auto tone = [] (double amp) { return [amp] (int, std::int64_t n) { return (float) (amp * std::sin (2.0 * pi * 220.0 * (double) n / 48000.0)); }; };
        rig.play (64.0, 3.0, tone (0.2));
        rig.stop();
        juce::Thread::sleep (20);
        rig.play (64.0, 3.0, tone (0.4));
        rig.stop();
        const auto takes = rig.store.getTakes();
        check (takes.size() == 2, "two passes over the same bars");
        if (takes.size() != 2)
            return;

        SnapshotStore::Request req;
        req.active = true;
        req.source = SnapshotSource::picked;
        req.pickedId = takes.front().id;
        req.pickedWallMs = takes.front().wallStartMs;
        req.ppq = 64.5;
        req.nowMs = juce::Time::currentTimeMillis();
        req.sampleRate = 48000.0;
        rig.store.request (req);
        rig.store.serviceOnce();
        const auto status = rig.store.getStatus();
        check (status.found && status.takeId == takes.front().id, "the first pass is found at the playhead");
        check (status.matched && approx (status.gainDb, 6.0, 0.2), "and matched to the newer, 6 dB louder pass");

        juce::AudioBuffer<float> out;
        std::int64_t n = 0;
        rig.play (64.0, 1.0, tone (0.4), true, &out, &n);
        const auto status2 = rig.engine.getPlayer().getStatus();
        check (status2 == SnapshotPlayer::Status::snapshot, "with COMPARE on, the snapshot plays");

        double worstStep = 0.0;
        for (int i = 1; i < out.getNumSamples(); ++i)
            worstStep = juce::jmax (worstStep, (double) std::abs (out.getSample (0, i) - out.getSample (0, i - 1)));
        const double toneStep = 0.4 * 2.0 * pi * 220.0 / 48000.0;
        check (worstStep < toneStep * 2.0, "the switch to the snapshot has no click");

        double peak = 0.0;
        for (int i = out.getNumSamples() / 2; i < out.getNumSamples(); ++i)
            peak = juce::jmax (peak, (double) std::abs (out.getSample (0, i)));
        check (approx (peak, 0.4, 0.03), "the quieter old pass is heard at the live level");

        juce::AudioBuffer<float> after;
        rig.play (64.0 + 2.0, 0.5, tone (0.4), false, &after, &n);
        juce::AudioBuffer<float> again;
        rig.play (64.0 + 3.0, 0.5, tone (0.4), false, &again, &n);
        bool live = true;
        for (int i = 0; i < again.getNumSamples(); ++i)
            live = live && juce::exactlyEqual (again.getSample (0, i), tone (0.4) (0, n - again.getNumSamples() + i));
        check (live, "after COMPARE goes off and the fade ends, the output is the live input again, bit for bit");

        req.ppq = 500.0;
        rig.store.request (req);
        rig.store.serviceOnce();
        juce::AudioBuffer<float> nowhere;
        rig.play (500.0, 0.3, tone (0.4), true, &nowhere, &n);
        check (rig.engine.getPlayer().getStatus() == SnapshotPlayer::Status::noTake, "where nothing was recorded, COMPARE says so");
        bool untouched = true;
        for (int i = 0; i < nowhere.getNumSamples(); ++i)
            untouched = untouched && juce::exactlyEqual (nowhere.getSample (0, i), tone (0.4) (0, n - nowhere.getNumSamples() + i));
        check (untouched, "and the live audio passes untouched");
        dir.deleteRecursively();
    }

    void testSessionModel()
    {
        TestHarness::section ("Session model");
        const auto dir = makeTempDir ("session");
        SessionModel model (dir.getChildFile ("ledger.json"), "model");
        UserSettings settings;
        const std::int64_t t0 = 3'000'000'000'000;
        model.tick (t0, settings, true);
        check (! model.getLedger().hasSession(), "no session before anything is heard");

        const double ms = meanSquareFromLufs (-14.0) * 2.0;
        double ppq = 0.0;
        for (int second = 0; second < 30; ++second)
        {
            for (int i = 0; i < 100; ++i)
            {
                BlockReport r;
                r.sampleRate = 48000.0;
                r.samples = 480.0;
                r.energy = ms * 0.5 * 480.0;
                r.playing = true;
                r.hasPosition = true;
                r.ppqStart = ppq;
                r.ppqEnd = ppq + 0.02;
                r.barLengthQn = 4.0;
                ppq = r.ppqEnd;
                if (ppq >= 8.0)
                    ppq -= 8.0;
                model.consume (r, settings);
            }
            model.tick (t0 + (second + 1) * 1000, settings);
        }
        check (model.getLedger().hasSession() && model.isHolder(), "listening starts a session");
        check (approx (model.getLedger().sessionActive, 30.0, 0.2), "thirty seconds of audio is thirty seconds of listening");
        check (approx (model.getLedger().sessionLeqLufs(), -14.0, 0.1), "at -14 LUFS");
        check (approx (model.getLedger().sessionDose, 30.0 / 3600.0, 1.0e-4), "and 30 s worth of loudness-hours");
        check (model.getLoops().currentRange().first == 1 && model.getLoops().currentRange().last == 2, "the loop of bars 1-2 is seen");
        check (model.getInputs().loopPlays >= 6, "and counted");
        check (model.getScore() > 0.0 && model.getScore() < 30.0, "a short session scores a little");

        const auto loops = model.serialiseLoops();
        const auto loopSession = model.getLoopSessionId();
        SessionModel other (dir.getChildFile ("ledger.json"), "other");
        other.tick (t0 + 31000, settings, true);
        other.restoreLoops (loopSession, loops);
        check (other.getLoops().counts() == model.getLoops().counts(), "loop counts saved with the project come back in the same session");
        SessionModel stale (dir.getChildFile ("ledger.json"), "stale");
        stale.tick (t0 + 32000, settings, true);
        stale.restoreLoops ("an-old-session", loops);
        check (stale.getLoops().counts().empty(), "but not into a different session");

        model.startNewSession (t0 + 40000, settings);
        check (model.getLoops().counts().empty() && model.getLedger().sessionActive == 0.0, "NEW SESSION clears time and loops");
        dir.deleteRecursively();
    }

    void testFormat()
    {
        TestHarness::section ("Readouts");
        check (Format::hoursMinutes (3725.0) == "1:02", "durations read H:MM");
        check (Format::decibels (-1.84) == "-1.8 dB" && Format::decibels (2.0) == "+2.0 dB" && Format::decibels (0.01) == "0.0 dB", "decibels carry a sign");
        check (Format::lufs (-14.23) == "-14.2 LUFS" && Format::lufs (silentLufs) == "-- LUFS", "loudness in LUFS");
        const std::int64_t now = juce::Time (2026, 11, 2, 18, 0).toMilliseconds();
        check (Format::age (now - 52 * 60000, now) == "52 MIN AGO" && Format::age (now - 3 * 3600000, now) == "3 H AGO", "ages");
        check (Format::when (now - 3600000, now).startsWith ("TODAY") && Format::when (now - 20 * 3600000, now).startsWith ("YESTERDAY"), "and dates");
    }
}

int main()
{
    std::printf ("Cooked Ears core tests\n======================\n");

    testKWeighting();
    testLoudnessMeter();
    testNullEngine();
    testEngineReports();
    testLoopCounter();
    testScore();
    testExposure();
    testLedgerState();
    testLedgerFile();
    testSnapshotChoice();
    testRecording();
    testStoreCap();
    testAudition();
    testSessionModel();
    testFormat();

    return TestHarness::finish();
}
