#include "ListeningLedger.h"

#include "KWeighting.h"

namespace CookedEars
{
    namespace
    {
        juce::CriticalSection& ledgerMutex()
        {
            static juce::CriticalSection mutex;
            return mutex;
        }

        double number (const juce::var& v, double fallback = 0.0)
        {
            return v.isVoid() ? fallback : (double) v;
        }

        std::int64_t integer (const juce::var& v)
        {
            return v.isVoid() ? 0 : (std::int64_t) (juce::int64) v;
        }

        juce::String dateKey (const juce::Time& t)
        {
            return juce::String (t.getYear()) + "-" + juce::String (t.getMonth() + 1).paddedLeft ('0', 2)
                   + "-" + juce::String (t.getDayOfMonth()).paddedLeft ('0', 2);
        }
    }

    juce::String dayKeyFor (std::int64_t wallMs)
    {
        return dateKey (juce::Time (wallMs));
    }

    juce::String dayKeyBefore (std::int64_t wallMs)
    {
        const juce::Time now (wallMs);
        const juce::Time noon (now.getYear(), now.getMonth(), now.getDayOfMonth(), 12, 0, 0, 0, true);
        return dateKey (noon - juce::RelativeTime::days (1.0));
    }

    double LedgerState::sessionLeqLufs() const noexcept
    {
        return sessionHops > 0 ? lufsFromMeanSquare (sessionEnergy / (double) sessionHops) : silentLufs;
    }

    void LedgerState::startSession (const juce::String& newId, std::int64_t nowMs)
    {
        sessionId      = newId;
        sessionStartMs = nowMs;
        lastBreakEndMs = nowMs;
        lastHeardMs    = 0;
        breaks         = 0;
        sessionActive  = 0.0;
        sessionDose    = 0.0;
        sessionEnergy  = 0.0;
        sessionHops    = 0;
        timeline.clear();
    }

    bool LedgerState::claimLease (const juce::String& instance, std::int64_t nowMs, bool wantIt)
    {
        const bool mine  = leaseOwner == instance;
        const bool stale = leaseOwner.isEmpty() || nowMs - leaseBeatMs > leaseStaleMs || nowMs < leaseBeatMs;
        if (mine || (stale && wantIt))
        {
            leaseOwner  = instance;
            leaseBeatMs = nowMs;
            return true;
        }
        return false;
    }

    bool LedgerState::applyTick (const TickInput& tick, std::int64_t nowMs, const juce::String& dayKey,
                                 const LedgerRules& rules, const std::function<juce::String()>& makeId)
    {
        if (! tick.heardAnything())
            return false;

        bool newSession = false;
        if (! hasSession() || (lastHeardMs > 0 && nowMs - lastHeardMs >= rules.sessionGapMs)
            || (lastHeardMs == 0 && nowMs - sessionStartMs >= rules.sessionGapMs))
        {
            startSession (makeId(), nowMs);
            newSession = true;
        }
        else if (lastHeardMs > 0 && nowMs - lastHeardMs >= rules.breakMs)
        {
            lastBreakEndMs = nowMs;
            ++breaks;
        }

        lastHeardMs    = nowMs;
        sessionActive += tick.heardSeconds;
        sessionDose   += tick.loudnessHours;
        sessionEnergy += tick.energy;
        sessionHops   += tick.heardHops;

        const auto minute = (size_t) juce::jmax<std::int64_t> (0, (nowMs - sessionStartMs) / 60000);
        if (minute < maxTimelineMinutes)
        {
            if (timeline.size() <= minute)
                timeline.resize (minute + 1);
            auto& bucket = timeline[minute];
            bucket.heardSeconds += tick.heardSeconds;
            bucket.energy       += tick.energy;
            bucket.hops         += tick.heardHops;
        }

        auto& today = days[dayKey];
        today.activeSeconds += tick.heardSeconds;
        today.loudnessHours += tick.loudnessHours;
        while (days.size() > maxDays)
            days.erase (days.begin());

        return newSession;
    }

    juce::var LedgerState::toVar() const
    {
        auto* root = new juce::DynamicObject();
        root->setProperty ("version", 1);

        auto* lease = new juce::DynamicObject();
        lease->setProperty ("owner", leaseOwner);
        lease->setProperty ("beat", (juce::int64) leaseBeatMs);
        root->setProperty ("lease", juce::var (lease));

        auto* session = new juce::DynamicObject();
        session->setProperty ("id", sessionId);
        session->setProperty ("start", (juce::int64) sessionStartMs);
        session->setProperty ("lastHeard", (juce::int64) lastHeardMs);
        session->setProperty ("lastBreakEnd", (juce::int64) lastBreakEndMs);
        session->setProperty ("breaks", breaks);
        session->setProperty ("active", sessionActive);
        session->setProperty ("dose", sessionDose);
        session->setProperty ("energy", sessionEnergy);
        session->setProperty ("hops", (juce::int64) sessionHops);
        juce::Array<juce::var> minutes;
        for (const auto& b : timeline)
            minutes.add (juce::Array<juce::var> { b.heardSeconds, b.energy, b.hops });
        session->setProperty ("timeline", minutes);
        root->setProperty ("session", juce::var (session));

        auto* dayList = new juce::DynamicObject();
        for (const auto& [key, totals] : days)
        {
            auto* d = new juce::DynamicObject();
            d->setProperty ("active", totals.activeSeconds);
            d->setProperty ("dose", totals.loudnessHours);
            dayList->setProperty (key, juce::var (d));
        }
        root->setProperty ("days", juce::var (dayList));
        return juce::var (root);
    }

    LedgerState LedgerState::fromVar (const juce::var& v)
    {
        LedgerState s;
        if (! v.isObject())
            return s;

        const auto lease = v["lease"];
        s.leaseOwner  = lease["owner"].toString();
        s.leaseBeatMs = integer (lease["beat"]);

        const auto session = v["session"];
        s.sessionId      = session["id"].toString();
        s.sessionStartMs = integer (session["start"]);
        s.lastHeardMs    = integer (session["lastHeard"]);
        s.lastBreakEndMs = integer (session["lastBreakEnd"]);
        s.breaks         = (int) number (session["breaks"]);
        s.sessionActive  = number (session["active"]);
        s.sessionDose    = number (session["dose"]);
        s.sessionEnergy  = number (session["energy"]);
        s.sessionHops    = integer (session["hops"]);
        if (const auto* minutes = session["timeline"].getArray())
            for (const auto& m : *minutes)
                if (s.timeline.size() < maxTimelineMinutes)
                    s.timeline.push_back ({ number (m[0]), number (m[1]), (int) number (m[2]) });

        if (const auto* dayList = v["days"].getDynamicObject())
            for (const auto& entry : dayList->getProperties())
                s.days[entry.name.toString()] = { number (entry.value["active"]), number (entry.value["dose"]) };

        return s;
    }

    ListeningLedger::ListeningLedger (juce::File fileToUse, juce::String instanceId)
        : file (std::move (fileToUse)), instance (std::move (instanceId)),
          processLock ("ZandersCookedEarsLedger")
    {
    }

    LedgerState ListeningLedger::read() const
    {
        if (! file.existsAsFile())
            return {};
        return LedgerState::fromVar (juce::JSON::parse (file.loadFileAsString()));
    }

    bool ListeningLedger::write (const LedgerState& state) const
    {
        file.getParentDirectory().createDirectory();
        const auto temp = file.getSiblingFile (file.getFileName() + ".tmp");
        if (! temp.replaceWithText (juce::JSON::toString (state.toVar(), true)))
            return false;
        return temp.moveFileTo (file);
    }

    ListeningLedger::Result ListeningLedger::sync (const TickInput& tick, std::int64_t nowMs, const juce::String& dayKey,
                                                   const LedgerRules& rules)
    {
        const juce::ScopedLock local (ledgerMutex());
        const juce::InterProcessLock::ScopedLockType shared (processLock);

        Result result;
        result.state = read();
        if (! tick.heardAnything())
        {
            result.holder = result.state.leaseOwner == instance;
            return result;
        }

        result.holder = result.state.claimLease (instance, nowMs, true);
        if (result.holder)
        {
            result.newSession = result.state.applyTick (tick, nowMs, dayKey, rules,
                                                        [] { return juce::Uuid().toDashedString(); });
            write (result.state);
        }
        return result;
    }

    ListeningLedger::Result ListeningLedger::startNewSession (std::int64_t nowMs)
    {
        const juce::ScopedLock local (ledgerMutex());
        const juce::InterProcessLock::ScopedLockType shared (processLock);

        Result result;
        result.state = read();
        result.state.startSession (juce::Uuid().toDashedString(), nowMs);
        result.holder = result.state.claimLease (instance, nowMs, true);
        result.newSession = true;
        write (result.state);
        return result;
    }

    void ListeningLedger::release()
    {
        const juce::ScopedLock local (ledgerMutex());
        const juce::InterProcessLock::ScopedLockType shared (processLock);

        auto state = read();
        if (state.leaseOwner == instance)
        {
            state.leaseOwner = {};
            state.leaseBeatMs = 0;
            write (state);
        }
    }
}
