#include "SessionModel.h"

namespace CookedEars
{
    SessionModel::SessionModel (juce::File ledgerFile, juce::String instanceId)
        : ledger (std::move (ledgerFile), std::move (instanceId))
    {
    }

    SessionModel::~SessionModel()
    {
        ledger.release();
    }

    void SessionModel::consume (const BlockReport& report, const UserSettings& settings)
    {
        meter.setThresholdLufs (settings.get (SettingId::silenceLufs));
        const bool calibrated = settings.flag (SettingId::calibrated);
        const double offset = settings.calibrationOffsetDb();

        meter.add (report.energy, report.samples, report.sampleRate, [&] (const Hop& hop)
        {
            hearing = hop.heard;
            momentaryLufs = hop.momentaryLufs;
            if (! hop.heard)
                return;
            pending.heardSeconds  += hop.seconds;
            pending.energy        += hop.meanSquare;
            pending.heardHops     += 1;
            pending.loudnessHours += Exposure::loudnessHours (hop.lufs, hop.seconds, calibrated, offset);
        });

        loopCounter.feed ({ report.playing, report.hasPosition, report.ppqStart, report.ppqEnd, report.barLengthQn });
        lastPlaying = report.playing && report.hasPosition;
        lastPpq = report.ppqEnd;
        lastSampleRate = report.sampleRate;
    }

    void SessionModel::tick (std::int64_t nowMs, const UserSettings& settings, bool force)
    {
        if (! force && lastSyncMs != 0 && nowMs - lastSyncMs < syncIntervalMs && nowMs >= lastSyncMs)
            return;

        const auto rules = rulesFor (settings);
        const auto result = ledger.sync (pending, nowMs, dayKeyFor (nowMs), rules);
        pending.clear();
        lastSyncMs = nowMs;
        adoptState (result, nowMs, settings);
    }

    void SessionModel::startNewSession (std::int64_t nowMs, const UserSettings& settings)
    {
        pending.clear();
        const auto result = ledger.startNewSession (nowMs);
        lastSyncMs = nowMs;
        adoptState (result, nowMs, settings);
    }

    void SessionModel::restoreLoops (const juce::String& sessionId, const juce::String& data)
    {
        if (sessionId.isEmpty() || sessionId != ledgerState.sessionId)
            return;
        loopCounter.deserialise (data);
        loopSessionId = sessionId;
    }

    void SessionModel::adoptState (const ListeningLedger::Result& result, std::int64_t nowMs, const UserSettings& settings)
    {
        ledgerState = result.state;
        holder = result.holder;

        if (ledgerState.sessionId != loopSessionId)
        {
            if (loopSessionId.isNotEmpty())
                loopCounter.reset();
            loopSessionId = ledgerState.sessionId;
        }

        const auto rules = rulesFor (settings);
        onBreak = ledgerState.isOnBreak (nowMs, rules);
        todaySeconds = ledgerState.day (dayKeyFor (nowMs)).activeSeconds;

        inputs.sessionHours      = ledgerState.sessionActive / 3600.0;
        inputs.todayHours        = todaySeconds / 3600.0;
        inputs.loudnessHours     = ledgerState.sessionDose;
        inputs.loopPlays         = loopCounter.currentPlays();
        inputs.minutesSinceBreak = ledgerState.minutesSinceBreak (nowMs, rules);

        parts = Score::parts (inputs);
        score = Score::cooked (inputs, settings.weights());

        if (reminder.update (score, settings.get (SettingId::remindAt), settings.flag (SettingId::remindOn), nowMs))
            ++nudges;
    }
}
