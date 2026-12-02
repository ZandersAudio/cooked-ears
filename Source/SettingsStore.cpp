#include "SettingsStore.h"

#include "Paths.h"

namespace CookedEars
{
    SettingsStore::SettingsStore() : file (Paths::settings())
    {
        reload();
    }

    void SettingsStore::reload()
    {
        file = Paths::settings();
        UserSettings loaded;
        if (auto xml = juce::parseXML (file))
            for (size_t i = 0; i < settingSpecs.size(); ++i)
                if (xml->hasAttribute (settingSpecs[i].key))
                    loaded.set ((SettingId) i, xml->getDoubleAttribute (settingSpecs[i].key));
        lastModified = file.getLastModificationTime();
        if (loaded != current)
        {
            current = loaded;
            sendChangeMessage();
        }
    }

    void SettingsStore::reloadIfChanged()
    {
        if (Paths::settings() != file || file.getLastModificationTime() != lastModified)
            reload();
    }

    void SettingsStore::set (SettingId id, double value)
    {
        auto next = current;
        next.set (id, value);
        if (next == current)
            return;
        current = next;
        save();
        sendChangeMessage();
    }

    void SettingsStore::save()
    {
        juce::XmlElement xml ("COOKEDEARS_SETTINGS");
        for (size_t i = 0; i < settingSpecs.size(); ++i)
            xml.setAttribute (settingSpecs[i].key, current.values[i]);
        file.getParentDirectory().createDirectory();
        xml.writeTo (file);
        lastModified = file.getLastModificationTime();
    }
}
