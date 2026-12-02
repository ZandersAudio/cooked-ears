#pragma once

#include "CookedScore.h"
#include "Exposure.h"
#include "ListeningLedger.h"
#include "LoopCounter.h"
#include "LoudnessMeter.h"
#include "SettingsSpec.h"
#include "Transport.h"

namespace CookedEars
{
    class SessionModel
    {
    public:
        static constexpr std::int64_t syncIntervalMs = 1000;

        SessionModel (juce::File ledgerFile, juce::String instanceId);
        ~SessionModel();

        void consume (const BlockReport& report, const UserSettings& settings);
        void tick (std::int64_t nowMs, const UserSettings& settings, bool force = false);
        void startNewSession (std::int64_t nowMs, const UserSettings& settings);
        void dismissNudge (std::int64_t nowMs) { reminder.dismiss (nowMs); }

        void restoreLoops (const juce::String& sessionId, const juce::String& data);
        juce::String getLoopSessionId() const { return loopSessionId; }
        juce::String serialiseLoops() const   { return loopCounter.serialise(); }

        static LedgerRules rulesFor (const UserSettings& s) noexcept
        {
            LedgerRules r;
            r.breakMs = (std::int64_t) (s.get (SettingId::breakMinutes) * 60000.0);
            r.sessionGapMs = (std::int64_t) (s.get (SettingId::sessionGapMinutes) * 60000.0);
            return r;
        }

        const LedgerState& getLedger() const noexcept { return ledgerState; }
        const LoopCounter& getLoops() const noexcept  { return loopCounter; }
        bool isHolder() const noexcept                { return holder; }
        double getScore() const noexcept              { return score; }
        const ScoreParts& getParts() const noexcept   { return parts; }
        const ScoreInputs& getInputs() const noexcept { return inputs; }
        bool isNudgeShowing() const noexcept          { return reminder.isShowing(); }
        int getNudgeCount() const noexcept            { return nudges; }
        bool isHearing() const noexcept               { return hearing; }
        double getMomentaryLufs() const noexcept      { return momentaryLufs; }
        double getTodaySeconds() const noexcept       { return todaySeconds; }
        bool isOnBreak() const noexcept               { return onBreak; }
        double getMinutesSinceBreak() const noexcept  { return inputs.minutesSinceBreak; }
        bool isPlaying() const noexcept               { return lastPlaying; }
        double getPlayheadPpq() const noexcept        { return lastPpq; }
        double getSampleRate() const noexcept         { return lastSampleRate; }
        std::int64_t getLastSyncMs() const noexcept   { return lastSyncMs; }

    private:
        void adoptState (const ListeningLedger::Result& result, std::int64_t nowMs, const UserSettings& settings);

        ListeningLedger ledger;
        LedgerState ledgerState;
        LoudnessMeter meter;
        LoopCounter loopCounter;
        BreakReminder reminder;
        TickInput pending;

        juce::String loopSessionId;
        bool holder = false;
        bool hearing = false;
        bool onBreak = false;
        double momentaryLufs = silentLufs;
        double todaySeconds = 0.0;
        double score = 0.0;
        ScoreParts parts;
        ScoreInputs inputs;
        int nudges = 0;
        bool lastPlaying = false;
        double lastPpq = 0.0;
        double lastSampleRate = 48000.0;
        std::int64_t lastSyncMs = 0;
    };
}
