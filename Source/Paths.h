#pragma once

#include <juce_core/juce_core.h>

namespace CookedEars::Paths
{
    inline juce::File& overrideRoot()
    {
        static juce::File root;
        return root;
    }

    inline void setRootForTesting (const juce::File& root) { overrideRoot() = root; }

    inline juce::File root()
    {
        if (overrideRoot() != juce::File())
            return overrideRoot();

        const auto fromEnvironment = juce::SystemStats::getEnvironmentVariable ("COOKEDEARS_DATA_DIR", {});
        if (fromEnvironment.isNotEmpty() && juce::File::isAbsolutePath (fromEnvironment))
            return juce::File (fromEnvironment);

        const auto base = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory);
       #if JUCE_MAC
        return base.getChildFile ("Application Support").getChildFile ("Zanders").getChildFile ("CookedEars");
       #else
        return base.getChildFile ("Zanders").getChildFile ("CookedEars");
       #endif
    }

    inline juce::File ledger()    { return root().getChildFile ("ledger.json"); }
    inline juce::File settings()  { return root().getChildFile ("CookedEars.settings"); }
    inline juce::File snapshots() { return root().getChildFile ("Snapshots"); }
}
