#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "ParamIDs.h"
#include "Paths.h"

using namespace CookedEars;

CookedEarsAudioProcessor::CookedEarsAudioProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMETERS", createParameterLayout()),
      projectId (juce::Uuid().toDashedString()),
      session (Paths::ledger(), juce::Uuid().toDashedString())
{
    compareParam = apvts.getRawParameterValue (ParamID::compare);
    updateStoreContext();
    store.startThread();
    update (now(), true);
    startTimerHz (10);
}

CookedEarsAudioProcessor::~CookedEarsAudioProcessor()
{
    stopTimer();
    engine.release();
    store.stopAndFlush();
}

juce::AudioProcessorValueTreeState::ParameterLayout CookedEarsAudioProcessor::createParameterLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { ParamID::compare, 1 }, "Compare", false,
        juce::AudioParameterBoolAttributes().withStringFromValueFunction ([] (bool on, int) { return on ? juce::String ("Snapshot") : juce::String ("Live"); })));
    juce::StringArray sources { "1 Hour Ago", "Session Start", "Yesterday", "Picked" };
    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { ParamID::source, 1 }, "Snapshot", sources, 0));
    return layout;
}

void CookedEarsAudioProcessor::prepareToPlay (double sampleRate, int)
{
    engine.prepare (sampleRate);
    updateStoreContext();
}

void CookedEarsAudioProcessor::releaseResources()
{
    engine.release();
}

bool CookedEarsAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;
    return layouts.getMainInputChannelSet() == out;
}

Transport CookedEarsAudioProcessor::readTransport() const
{
    Transport t;
    if (auto* head = getPlayHead())
        if (const auto position = head->getPosition())
        {
            t.playing = position->getIsPlaying();
            if (const auto ppq = position->getPpqPosition())
            {
                t.ppq = *ppq;
                t.hasPosition = true;
            }
            if (const auto bpm = position->getBpm(); bpm.hasValue() && *bpm > 1.0)
                t.bpm = *bpm;
            if (const auto sig = position->getTimeSignature(); sig.hasValue() && sig->numerator > 0 && sig->denominator > 0)
                t.barLengthQn = (double) sig->numerator * 4.0 / (double) sig->denominator;
        }
    return t;
}

void CookedEarsAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const auto transport = readTransport();
    engine.process (buffer, transport, ! isNonRealtime(), compareParam->load() >= 0.5f);
}

void CookedEarsAudioProcessor::timerCallback()
{
    update (now());
}

void CookedEarsAudioProcessor::update (std::int64_t nowMs, bool forceSync)
{
    if (nowMs - lastSettingsCheckMs > 5000 || nowMs < lastSettingsCheckMs)
    {
        lastSettingsCheckMs = nowMs;
        settings->reloadIfChanged();
    }

    const auto& values = settings->get();
    BlockReport report;
    while (engine.getReports().pop (report))
        session.consume (report, values);

    session.tick (nowMs, values, forceSync);

    {
        const juce::ScopedLock sl (stateLock);
        if (restorePending)
        {
            session.restoreLoops (restoreLoopSession, restoreLoops);
            restorePending = false;
        }
        savedLoopSession = session.getLoopSessionId();
        savedLoops = session.serialiseLoops();
    }

    updateStoreContext();
    requestAudition (nowMs);
}

void CookedEarsAudioProcessor::updateStoreContext()
{
    SnapshotStore::Context ctx;
    {
        const juce::ScopedLock sl (stateLock);
        ctx.projectId = projectId;
    }
    ctx.sessionId = session.getLedger().sessionId;
    ctx.capBytes  = SnapshotStore::bytesForGb (settings->get().get (SettingId::storeCapGb));
    ctx.root      = Paths::snapshots();
    store.setContext (ctx);
}

void CookedEarsAudioProcessor::requestAudition (std::int64_t nowMs)
{
    const bool active = isComparing();
    if (! active && ! requestWasActive)
        return;
    if (active == requestWasActive && nowMs - lastRequestMs < 200 && nowMs >= lastRequestMs)
        return;

    SnapshotStore::Request req;
    req.active         = active;
    req.source         = getSource();
    {
        const juce::ScopedLock sl (stateLock);
        req.pickedId     = pickedTakeId;
        req.pickedWallMs = pickedWallMs;
    }
    req.ppq            = session.getPlayheadPpq();
    req.nowMs          = nowMs;
    req.sessionStartMs = session.getLedger().sessionStartMs;
    req.sampleRate     = engine.getSampleRate();
    store.request (req);
    lastRequestMs = nowMs;
    requestWasActive = active;
}

bool CookedEarsAudioProcessor::isComparing() const noexcept
{
    return compareParam->load() >= 0.5f;
}

SnapshotSource CookedEarsAudioProcessor::getSource() const noexcept
{
    return (SnapshotSource) juce::jlimit (0, 3, juce::roundToInt (apvts.getRawParameterValue (ParamID::source)->load()));
}

void CookedEarsAudioProcessor::setSource (SnapshotSource source)
{
    if (auto* p = apvts.getParameter (ParamID::source))
        p->setValueNotifyingHost (p->convertTo0to1 ((float) source));
    lastRequestMs = 0;
}

void CookedEarsAudioProcessor::pickTake (const TakeInfo& take)
{
    {
        const juce::ScopedLock sl (stateLock);
        pickedTakeId = take.id;
        pickedWallMs = take.wallStartMs;
    }
    setSource (SnapshotSource::picked);
}

void CookedEarsAudioProcessor::startNewSession()
{
    session.startNewSession (now(), settings->get());
    updateStoreContext();
}

void CookedEarsAudioProcessor::dismissNudge()
{
    session.dismissNudge (now());
}

juce::AudioProcessorEditor* CookedEarsAudioProcessor::createEditor()
{
    return new CookedEarsAudioProcessorEditor (*this);
}

bool CookedEarsAudioProcessor::hasEditor() const                 { return true; }
const juce::String CookedEarsAudioProcessor::getName() const     { return JucePlugin_Name; }
bool CookedEarsAudioProcessor::acceptsMidi() const               { return false; }
bool CookedEarsAudioProcessor::producesMidi() const              { return false; }
bool CookedEarsAudioProcessor::isMidiEffect() const              { return false; }
double CookedEarsAudioProcessor::getTailLengthSeconds() const    { return 0.0; }
int CookedEarsAudioProcessor::getNumPrograms()                   { return 1; }
int CookedEarsAudioProcessor::getCurrentProgram()                { return 0; }
void CookedEarsAudioProcessor::setCurrentProgram (int)           {}
const juce::String CookedEarsAudioProcessor::getProgramName (int) { return {}; }
void CookedEarsAudioProcessor::changeProgramName (int, const juce::String&) {}

void CookedEarsAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    juce::ValueTree root ("COOKEDEARS");
    root.setProperty ("version", 1, nullptr);
    {
        const juce::ScopedLock sl (stateLock);
        root.setProperty ("project", projectId, nullptr);
        root.setProperty ("picked", pickedTakeId, nullptr);
        root.setProperty ("pickedWall", (juce::int64) pickedWallMs, nullptr);
        root.setProperty ("loopSession", savedLoopSession, nullptr);
        root.setProperty ("loops", savedLoops, nullptr);
    }
    root.appendChild (apvts.copyState(), nullptr);
    if (auto xml = root.createXml())
        copyXmlToBinary (*xml, destData);
}

void CookedEarsAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    const auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr)
        return;
    const auto root = juce::ValueTree::fromXml (*xml);
    if (! root.hasType ("COOKEDEARS"))
        return;

    if (const auto params = root.getChildWithName (apvts.state.getType()); params.isValid())
        apvts.replaceState (params);

    {
        const juce::ScopedLock sl (stateLock);
        const auto savedProject = root.getProperty ("project").toString();
        if (savedProject.isNotEmpty())
            projectId = savedProject;
        pickedTakeId = root.getProperty ("picked").toString();
        pickedWallMs = (std::int64_t) (juce::int64) root.getProperty ("pickedWall", 0);
        restoreLoopSession = root.getProperty ("loopSession").toString();
        restoreLoops = root.getProperty ("loops").toString();
        restorePending = true;
    }

    if (juce::MessageManager::existsAndIsCurrentThread())
        update (now(), false);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new CookedEarsAudioProcessor();
}
