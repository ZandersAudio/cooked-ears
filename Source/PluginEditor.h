#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "EditorParts.h"
#include "PluginProcessor.h"
#include "Zanders/ZandersLookAndFeel.h"
#include "Zanders/ZandersThemeSwitch.h"

class CookedEarsAudioProcessorEditor final : public juce::AudioProcessorEditor,
                                             private juce::Timer,
                                             private Zanders::ThemeManager::Listener
{
public:
    static constexpr float kDesignWidth  = 600.0f;
    static constexpr float kDesignHeight = 384.0f;
    static constexpr float kPad = 26.0f;

    explicit CookedEarsAudioProcessorEditor (CookedEarsAudioProcessor&);
    ~CookedEarsAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    void refresh();
    bool isSetupShowing() const noexcept { return setupKey.getToggleState(); }
    void showSetup (bool show);
    juce::PopupMenu buildSourceMenu();
    void chooseFromMenu (int result);
    void showSourceMenu();
    void stepSource (int delta);

    juce::String getStatusText() const        { return statusText; }
    juce::String getNudgeText() const         { return nudgeText; }
    juce::String getStatText (int row) const  { return statValues[(size_t) row]; }

    CookedEars::Ui::ScoreDisplay&    getScoreDisplay() noexcept { return scoreDisplay; }
    CookedEars::Ui::SessionTimeline& getTimeline() noexcept     { return timeline; }
    CookedEars::Ui::BarHeatMap&      getHeatMap() noexcept      { return heatMap; }
    CookedEars::Ui::SourceWindow&    getSourceWindow() noexcept { return sourceWindow; }
    CookedEars::Ui::SetupPanel&      getSetupPanel() noexcept   { return setupPanel; }
    juce::TextButton& getCompareKey() noexcept { return compareKey; }
    juce::TextButton& getSetupKey() noexcept   { return setupKey; }
    juce::TextButton& getNudgeKey() noexcept   { return nudgeKey; }

private:
    void timerCallback() override;
    void themeChanged() override;
    void paintHeader (juce::Graphics&, float s);
    void paintStats (juce::Graphics&, float s);
    void paintLeds (juce::Graphics&, float s);
    void paintNudge (juce::Graphics&, float s);
    juce::String sourceLabel() const;

    CookedEarsAudioProcessor& processorRef;
    Zanders::LookAndFeel lookAndFeel;
    juce::TooltipWindow tooltips { this, 700 };

    CookedEars::Ui::ScoreDisplay scoreDisplay;
    CookedEars::Ui::SessionTimeline timeline;
    CookedEars::Ui::BarHeatMap heatMap;
    CookedEars::Ui::SourceWindow sourceWindow;
    CookedEars::Ui::SetupPanel setupPanel;
    Zanders::ThemeSwitch themeSwitch;
    Zanders::Draw::PlateCache plate;

    juce::TextButton compareKey, setupKey, nudgeKey;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> compareAttachment;

    std::array<juce::String, 5> statValues;
    juce::String sessionReadout, barsReadout, statusText, nudgeText;
    bool nudgeLit = false;
    float listenLevel = 0.0f, recLevel = 0.0f, snapLevel = 0.0f;
    float uiScale = 1.0f;

    struct Layout
    {
        juce::Rectangle<float> header, wordmark;
        juce::Rectangle<float> stats, leds, sessionRow, barsRow, abRow, divider, nudgeLed, nudgeWindow;
    } layout;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CookedEarsAudioProcessorEditor)
};
