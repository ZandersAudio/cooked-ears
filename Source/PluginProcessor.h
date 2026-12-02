#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>

#include "CookedEarsEngine.h"
#include "SessionModel.h"
#include "SettingsStore.h"
#include "SnapshotStore.h"

#include <atomic>

class CookedEarsAudioProcessor : public juce::AudioProcessor,
                                 private juce::Timer
{
public:
    CookedEarsAudioProcessor();
    ~CookedEarsAudioProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override;

    const juce::String getName() const override;
    bool acceptsMidi() const override;
    bool producesMidi() const override;
    bool isMidiEffect() const override;
    double getTailLengthSeconds() const override;

    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int index, const juce::String& newName) override;

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState&       getState() noexcept       { return apvts; }
    const juce::AudioProcessorValueTreeState& getState() const noexcept { return apvts; }

    CookedEars::Engine&             getEngine() noexcept         { return engine; }
    CookedEars::SnapshotStore&      getStore() noexcept          { return store; }
    CookedEars::SessionModel&       getSession() noexcept        { return session; }
    const CookedEars::SessionModel& getSession() const noexcept  { return session; }
    CookedEars::SettingsStore&      getSettings() noexcept       { return *settings; }

    juce::String getProjectId() const    { const juce::ScopedLock sl (stateLock); return projectId; }
    juce::String getPickedTakeId() const { const juce::ScopedLock sl (stateLock); return pickedTakeId; }
    void pickTake (const CookedEars::TakeInfo& take);

    bool isComparing() const noexcept;
    CookedEars::SnapshotSource getSource() const noexcept;
    void setSource (CookedEars::SnapshotSource source);

    void startNewSession();
    void dismissNudge();

    void update (std::int64_t nowMs, bool forceSync = false);

    static std::int64_t now() { return juce::Time::currentTimeMillis(); }

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    void timerCallback() override;
    CookedEars::Transport readTransport() const;
    void updateStoreContext();
    void requestAudition (std::int64_t nowMs);

    juce::AudioProcessorValueTreeState apvts;
    std::atomic<float>* compareParam = nullptr;
    juce::SharedResourcePointer<CookedEars::SettingsStore> settings;
    mutable juce::CriticalSection stateLock;
    juce::String projectId;
    juce::String pickedTakeId;
    std::int64_t pickedWallMs = 0;
    juce::String savedLoopSession;
    juce::String savedLoops;
    juce::String restoreLoopSession;
    juce::String restoreLoops;
    bool restorePending = false;

    CookedEars::Engine engine;
    CookedEars::SnapshotStore store { engine.getRecorder(), engine.getPlayer() };
    CookedEars::SessionModel session;

    std::int64_t lastSettingsCheckMs = 0;
    std::int64_t lastRequestMs = 0;
    bool requestWasActive = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CookedEarsAudioProcessor)
};
