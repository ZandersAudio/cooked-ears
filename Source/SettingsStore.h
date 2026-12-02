#pragma once

#include <juce_events/juce_events.h>

#include "SettingsSpec.h"

namespace CookedEars
{
    class SettingsStore final : public juce::ChangeBroadcaster
    {
    public:
        SettingsStore();

        const UserSettings& get() const noexcept { return current; }
        void set (SettingId id, double value);
        void reloadIfChanged();
        void reload();

    private:
        void save();

        juce::File file;
        juce::Time lastModified;
        UserSettings current;
    };
}
