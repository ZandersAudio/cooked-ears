#pragma once

#include <juce_core/juce_core.h>

#include <cstdint>
#include <map>
#include <vector>

namespace CookedEars
{
    struct MinuteBucket
    {
        double heardSeconds = 0.0;
        double energy       = 0.0;
        int    hops         = 0;
    };

    struct DayTotals
    {
        double activeSeconds = 0.0;
        double loudnessHours = 0.0;
    };

    struct TickInput
    {
        double heardSeconds  = 0.0;
        double energy        = 0.0;
        int    heardHops     = 0;
        double loudnessHours = 0.0;

        bool heardAnything() const noexcept { return heardSeconds > 0.0; }
        void clear() noexcept { *this = {}; }
    };

    struct LedgerRules
    {
        std::int64_t breakMs      = 10 * 60 * 1000;
        std::int64_t sessionGapMs = 120 * 60 * 1000;
    };

    struct LedgerState
    {
        juce::String sessionId;
        std::int64_t sessionStartMs  = 0;
        std::int64_t lastHeardMs     = 0;
        std::int64_t lastBreakEndMs  = 0;
        int          breaks          = 0;
        double       sessionActive   = 0.0;
        double       sessionDose     = 0.0;
        double       sessionEnergy   = 0.0;
        std::int64_t sessionHops     = 0;
        std::vector<MinuteBucket> timeline;
        std::map<juce::String, DayTotals> days;
        juce::String leaseOwner;
        std::int64_t leaseBeatMs     = 0;

        static constexpr std::int64_t leaseStaleMs = 6000;
        static constexpr size_t maxTimelineMinutes = 24 * 60;
        static constexpr size_t maxDays = 14;

        bool hasSession() const noexcept { return sessionId.isNotEmpty(); }

        bool isOnBreak (std::int64_t nowMs, const LedgerRules& rules) const noexcept
        {
            return lastHeardMs > 0 && nowMs - lastHeardMs >= rules.breakMs;
        }

        double minutesSinceBreak (std::int64_t nowMs, const LedgerRules& rules) const noexcept
        {
            if (! hasSession() || isOnBreak (nowMs, rules))
                return 0.0;
            return (double) juce::jmax<std::int64_t> (0, nowMs - lastBreakEndMs) / 60000.0;
        }

        DayTotals day (const juce::String& key) const
        {
            const auto it = days.find (key);
            return it == days.end() ? DayTotals {} : it->second;
        }

        double sessionLeqLufs() const noexcept;

        void startSession (const juce::String& newId, std::int64_t nowMs);

        bool claimLease (const juce::String& instance, std::int64_t nowMs, bool wantIt);

        bool applyTick (const TickInput& tick, std::int64_t nowMs, const juce::String& dayKey,
                        const LedgerRules& rules, const std::function<juce::String()>& makeId);

        juce::var toVar() const;
        static LedgerState fromVar (const juce::var& v);
    };

    juce::String dayKeyFor (std::int64_t wallMs);
    juce::String dayKeyBefore (std::int64_t wallMs);

    class ListeningLedger
    {
    public:
        ListeningLedger (juce::File fileToUse, juce::String instanceId);

        struct Result
        {
            LedgerState state;
            bool holder     = false;
            bool newSession = false;
        };

        Result sync (const TickInput& tick, std::int64_t nowMs, const juce::String& dayKey, const LedgerRules& rules);
        Result startNewSession (std::int64_t nowMs);
        void release();

        const juce::File& getFile() const noexcept { return file; }
        const juce::String& getInstanceId() const noexcept { return instance; }

    private:
        LedgerState read() const;
        bool write (const LedgerState&) const;

        juce::File file;
        juce::String instance;
        juce::InterProcessLock processLock;
    };
}
