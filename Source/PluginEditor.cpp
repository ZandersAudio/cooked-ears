#include "PluginEditor.h"

#include "Exposure.h"
#include "ParamIDs.h"

using namespace CookedEars;

namespace
{
    juce::Font wordmarkFont (float s) { return Zanders::Fonts::legend (16.0f * s, true, 0.04f); }

    constexpr const char* statNames[] = { "SESSION", "TODAY", "SINCE BREAK", "LOUDNESS", "EXPOSURE" };
    constexpr int menuTakeBase = 100;
}

CookedEarsAudioProcessorEditor::CookedEarsAudioProcessorEditor (CookedEarsAudioProcessor& p)
    : AudioProcessorEditor (&p), processorRef (p)
{
    setLookAndFeel (&lookAndFeel);
    lookAndFeel.applyTheme();

    addAndMakeVisible (scoreDisplay);
    addAndMakeVisible (timeline);
    addAndMakeVisible (heatMap);
    addAndMakeVisible (sourceWindow);
    addChildComponent (setupPanel);

    themeSwitch.setComponentID ("theme");
    addAndMakeVisible (themeSwitch);
    Zanders::ThemeManager::get().reloadSavedMode();
    Zanders::ThemeManager::get().addListener (this);

    compareKey.setButtonText ("COMPARE");
    compareKey.setComponentID ("compare");
    compareKey.setClickingTogglesState (true);
    compareKey.setTooltip ("Lit: you hear the snapshot at the playhead instead of the live mix, loudness-matched. "
                           "Unlit: the plug-in passes the audio through untouched.");
    Zanders::LookAndFeel::setLamp (compareKey, Zanders::LookAndFeel::Lamp::toggle);
    addAndMakeVisible (compareKey);
    compareAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (p.getState(), ParamID::compare, compareKey);

    setupKey.setButtonText ("SETUP");
    setupKey.setComponentID ("setup");
    setupKey.setClickingTogglesState (true);
    setupKey.setTooltip ("Thresholds, score weights, the break nudge, calibration and the snapshot store's size.");
    Zanders::LookAndFeel::setLamp (setupKey, Zanders::LookAndFeel::Lamp::toggle);
    setupKey.onClick = [this] { showSetup (setupKey.getToggleState()); };
    addAndMakeVisible (setupKey);

    nudgeKey.setButtonText ("OK");
    nudgeKey.setComponentID ("nudgeOk");
    nudgeKey.setTooltip ("Dismiss the nudge. It comes back in 20 minutes if the score is still over the line.");
    Zanders::LookAndFeel::setLamp (nudgeKey, Zanders::LookAndFeel::Lamp::none);
    nudgeKey.onClick = [this] { processorRef.dismissNudge(); refresh(); };
    addAndMakeVisible (nudgeKey);

    sourceWindow.onStep = [this] (int delta) { stepSource (delta); };
    sourceWindow.onMenu = [this] { showSourceMenu(); };

    setupPanel.onChange = [this] (SettingId id, double value)
    {
        processorRef.getSettings().set (id, value);
        refresh();
    };
    setupPanel.onNewSession = [this]
    {
        processorRef.startNewSession();
        refresh();
    };

    setOpaque (true);
    setResizable (true, true);
    if (auto* aspect = getConstrainer())
        aspect->setFixedAspectRatio ((double) kDesignWidth / (double) kDesignHeight);
    setResizeLimits ((int) kDesignWidth, (int) kDesignHeight, (int) (kDesignWidth * 2.0f), (int) (kDesignHeight * 2.0f));
    setSize ((int) kDesignWidth, (int) kDesignHeight);

    refresh();
    startTimerHz (15);
}

CookedEarsAudioProcessorEditor::~CookedEarsAudioProcessorEditor()
{
    stopTimer();
    if (auto* themes = Zanders::ThemeManager::getInstanceWithoutCreating())
        themes->removeListener (this);
    compareAttachment.reset();
    setLookAndFeel (nullptr);
}

void CookedEarsAudioProcessorEditor::themeChanged()
{
    lookAndFeel.applyTheme();
    sendLookAndFeelChange();
    repaint();
}

void CookedEarsAudioProcessorEditor::showSetup (bool show)
{
    setupKey.setToggleState (show, juce::dontSendNotification);
    setupPanel.setVisible (show);
    for (juce::Component* c : { (juce::Component*) &timeline, (juce::Component*) &heatMap,
                                (juce::Component*) &sourceWindow, (juce::Component*) &compareKey })
        c->setVisible (! show);
    if (show)
        setupPanel.setValues (processorRef.getSettings().get());
    repaint();
}

void CookedEarsAudioProcessorEditor::timerCallback()
{
    refresh();
}

juce::String CookedEarsAudioProcessorEditor::sourceLabel() const
{
    const auto source = processorRef.getSource();
    if (source == SnapshotSource::picked)
    {
        const auto picked = processorRef.getPickedTakeId();
        for (const auto& take : processorRef.getStore().getTakeList())
            if (take.id == picked)
                return "PICKED " + Format::when (take.wallStartMs, CookedEarsAudioProcessor::now());
        return "PICKED";
    }
    return snapshotSourceNames()[(int) source];
}

void CookedEarsAudioProcessorEditor::refresh()
{
    const auto nowMs = CookedEarsAudioProcessor::now();
    const auto& session = processorRef.getSession();
    const auto& ledger = session.getLedger();
    const auto& settings = processorRef.getSettings().get();
    auto& store = processorRef.getStore();
    const auto& player = processorRef.getEngine().getPlayer();

    scoreDisplay.setScore (session.getScore());

    std::array<juce::String, 5> stats;
    stats[0] = Format::hoursMinutes (ledger.sessionActive);
    stats[1] = Format::hoursMinutes (session.getTodaySeconds());
    stats[2] = ! ledger.hasSession() ? juce::String ("--") : (session.isOnBreak() ? juce::String ("ON BREAK") : Format::minutesAsHours (session.getMinutesSinceBreak()));
    const double leq = ledger.sessionLeqLufs();
    if (settings.flag (SettingId::calibrated))
        stats[3] = leq <= silentLufs + 1.0 ? juce::String ("-- dB SPL") : Format::spl (leq + settings.calibrationOffsetDb());
    else
        stats[3] = Format::lufs (leq);
    stats[4] = Format::loudnessHours (ledger.sessionDose);
    if (stats != statValues)
    {
        statValues = stats;
        repaint (layout.stats.expanded (2.0f * uiScale).toNearestInt());
    }

    const auto takes = store.getTakeList();
    const auto status = store.getStatus();

    Ui::TimelineData td;
    td.minutes = ledger.timeline;
    td.sessionStartMs = ledger.sessionStartMs;
    td.nowMs = nowMs;
    for (const auto& take : takes)
        td.takeStarts.push_back (take.wallStartMs);
    td.markerMs = processorRef.isComparing() && status.found ? status.wallStartMs : 0;
    timeline.setData (std::move (td));

    const auto& loops = session.getLoops();
    Ui::HeatData hd;
    hd.counts = loops.counts();
    hd.playheadBar = loops.getPlayheadBar();
    hd.range = loops.currentRange();
    heatMap.setData (hd);

    auto sessionLine = ledger.sessionStartMs > 0 ? "SINCE " + Format::clock (ledger.sessionStartMs) : juce::String ("NO SESSION YET");
    auto bars = Format::heard (loops.currentRange(), loops.currentPlays());

    juce::String statusNow;
    if (! processorRef.isComparing())
        statusNow = "LIVE";
    else
    {
        switch (player.getStatus())
        {
            case SnapshotPlayer::Status::snapshot:
                statusNow = Format::age (status.wallStartMs, nowMs) + Format::dot()
                          + (status.matched ? "MATCH " + Format::decibels (status.gainDb) : juce::String ("UNMATCHED"));
                break;
            case SnapshotPlayer::Status::noTake:  statusNow = "NO TAKE HERE"; break;
            case SnapshotPlayer::Status::stopped: statusNow = "PLAY TO COMPARE"; break;
            case SnapshotPlayer::Status::waiting: statusNow = status.found ? "LOADING" : "NO TAKE HERE"; break;
            case SnapshotPlayer::Status::live:    statusNow = "LIVE"; break;
        }
    }

    if (sessionLine != sessionReadout || bars != barsReadout || statusNow != statusText)
    {
        sessionReadout = sessionLine;
        barsReadout = bars;
        statusText = statusNow;
        repaint (layout.sessionRow.getUnion (layout.barsRow).getUnion (layout.abRow).expanded (2.0f * uiScale).toNearestInt());
    }

    sourceWindow.setText (sourceLabel());

    const bool showing = session.isNudgeShowing();
    juce::String nudge;
    if (showing)
        nudge = "TAKE A BREAK" + Format::dot() + "COOKED " + juce::String (juce::roundToInt (session.getScore())) + " (EST.)";
    else if (settings.flag (SettingId::remindOn))
        nudge = "NUDGE AT " + juce::String (juce::roundToInt (settings.get (SettingId::remindAt)));
    else
        nudge = "NUDGES OFF";
    nudgeKey.setEnabled (showing);
    if (nudge != nudgeText || showing != nudgeLit)
    {
        nudgeText = nudge;
        nudgeLit = showing;
        repaint (layout.nudgeWindow.getUnion (layout.nudgeLed).expanded (8.0f * uiScale).toNearestInt());
    }

    const float listen = session.isHearing() ? 1.0f : 0.0f;
    const float rec = store.isWriting() ? 1.0f : 0.0f;
    const float snap = player.getFade();
    if (! juce::exactlyEqual (listen, listenLevel) || ! juce::exactlyEqual (rec, recLevel) || std::abs (snap - snapLevel) > 0.01f)
    {
        listenLevel = listen;
        recLevel = rec;
        snapLevel = snap;
        repaint (layout.leds.expanded (10.0f * uiScale).toNearestInt());
    }

    if (setupPanel.isVisible())
        setupPanel.setValues (settings);
}

juce::PopupMenu CookedEarsAudioProcessorEditor::buildSourceMenu()
{
    juce::PopupMenu menu;
    const auto current = processorRef.getSource();
    menu.addSectionHeader ("COMPARE WITH");
    for (int i = 0; i < 3; ++i)
        menu.addItem (i + 1, snapshotSourceNames()[i], true, current == (SnapshotSource) i);

    const double ppq = processorRef.getSession().getPlayheadPpq();
    const auto& loops = processorRef.getSession().getLoops();
    auto takes = processorRef.getStore().getTakeList();
    std::sort (takes.begin(), takes.end(), [] (const TakeInfo& a, const TakeInfo& b) { return a.wallStartMs > b.wallStartMs; });

    menu.addSectionHeader ("TAKES AT " + Format::bars ({ loops.getPlayheadBar(), loops.getPlayheadBar() }));
    const auto nowMs = CookedEarsAudioProcessor::now();
    const auto picked = processorRef.getPickedTakeId();
    int added = 0;
    for (size_t i = 0; i < takes.size() && added < 40; ++i)
    {
        if (! takes[i].covers (ppq))
            continue;
        const auto label = Format::when (takes[i].wallStartMs, nowMs) + Format::dot() + Format::age (takes[i].wallStartMs, nowMs);
        menu.addItem (menuTakeBase + (int) i, label, true, current == SnapshotSource::picked && takes[i].id == picked);
        ++added;
    }
    if (added == 0)
        menu.addItem (-1, "NO TAKES HERE YET", false, false);
    return menu;
}

void CookedEarsAudioProcessorEditor::showSourceMenu()
{
    juce::Component::SafePointer<CookedEarsAudioProcessorEditor> safe (this);
    Zanders::LookAndFeel::showMenu (buildSourceMenu(), sourceWindow, [safe] (int result)
    {
        if (safe != nullptr)
            safe->chooseFromMenu (result);
    });
}

void CookedEarsAudioProcessorEditor::chooseFromMenu (int result)
{
    if (result >= 1 && result <= 3)
    {
        processorRef.setSource ((SnapshotSource) (result - 1));
    }
    else if (result >= menuTakeBase)
    {
        auto takes = processorRef.getStore().getTakeList();
        std::sort (takes.begin(), takes.end(), [] (const TakeInfo& a, const TakeInfo& b) { return a.wallStartMs > b.wallStartMs; });
        const auto index = (size_t) (result - menuTakeBase);
        if (index < takes.size())
            processorRef.pickTake (takes[index]);
    }
    refresh();
}

void CookedEarsAudioProcessorEditor::stepSource (int delta)
{
    const int count = processorRef.getPickedTakeId().isNotEmpty() ? 4 : 3;
    const int current = juce::jmin ((int) processorRef.getSource(), count - 1);
    processorRef.setSource ((SnapshotSource) (((current + delta) % count + count) % count));
    refresh();
}

void CookedEarsAudioProcessorEditor::resized()
{
    const float s = (float) getWidth() / kDesignWidth;
    uiScale = s;
    lookAndFeel.setUiScale (s);

    const auto r = [s] (float x, float y, float w, float h) { return juce::Rectangle<float> (x * s, y * s, w * s, h * s); };

    layout.header = r (kPad, kPad, kDesignWidth - 2.0f * kPad, 20.0f);
    setupKey.setBounds (r (kDesignWidth - kPad - 70.0f, kPad, 70.0f, 20.0f).toNearestInt());
    themeSwitch.setBounds (r (kDesignWidth - kPad - 70.0f - 8.0f - 41.0f, kPad + 2.0f, 41.0f, 16.0f).toNearestInt());

    scoreDisplay.setBounds (r (kPad, 60.0f, 180.0f, 126.0f).toNearestInt());
    layout.stats = r (kPad, 200.0f, 180.0f, 90.0f);
    layout.leds = r (kPad, 338.0f, 180.0f, 20.0f);

    const float x = 226.0f, w = 348.0f;
    layout.sessionRow = r (x, 60.0f, w, 14.0f);
    timeline.setBounds (r (x, 80.0f, w, 56.0f).toNearestInt());
    layout.barsRow = r (x, 152.0f, w, 14.0f);
    heatMap.setBounds (r (x, 172.0f, w, 78.0f).toNearestInt());
    layout.abRow = r (x, 266.0f, w, 14.0f);
    compareKey.setBounds (r (x, 286.0f, 90.0f, 20.0f).toNearestInt());
    sourceWindow.setBounds (r (x + 98.0f, 286.0f, w - 98.0f, 20.0f).toNearestInt());
    setupPanel.setBounds (r (x, 60.0f, w, 246.0f).toNearestInt());

    layout.divider = r (kPad, 326.0f, kDesignWidth - 2.0f * kPad, 2.0f);
    layout.nudgeLed = r (x, 338.0f, 60.0f, 20.0f);
    nudgeKey.setBounds (r (kDesignWidth - kPad - 56.0f, 338.0f, 56.0f, 20.0f).toNearestInt());
    layout.nudgeWindow = r (x + 68.0f, 338.0f, w - 68.0f - 56.0f - 8.0f, 20.0f);
}

void CookedEarsAudioProcessorEditor::paint (juce::Graphics& g)
{
    const auto& t = Zanders::theme();
    const float s = uiScale;

    g.fillAll (t.plate.edge);
    plate.draw (g, getLocalBounds(), t, s);

    if (g.clipRegionIntersects (layout.header.toNearestInt()))
        paintHeader (g, s);

    if (! isSetupShowing())
    {
        Ui::legendRow (g, layout.sessionRow, "SESSION", sessionReadout, s);
        Ui::legendRow (g, layout.barsRow, "BARS HEARD", barsReadout, s);
        Ui::legendRow (g, layout.abRow, "A/B", statusText, s);
    }

    Zanders::Draw::engravedLineH (g, layout.stats.getX(), layout.stats.getRight(), layout.stats.getY() - 6.0f * s, t, s);
    paintStats (g, s);
    Zanders::Draw::engravedLineH (g, layout.divider.getX(), layout.divider.getRight(), layout.divider.getY(), t, s);
    paintLeds (g, s);
    paintNudge (g, s);
}

void CookedEarsAudioProcessorEditor::paintHeader (juce::Graphics& g, float s)
{
    const auto& t = Zanders::theme();
    const auto font = wordmarkFont (s);
    g.setFont (font);
    const juce::String house ("ZANDERS ");
    Zanders::Draw::engravedText (g, house, layout.header, juce::Justification::centredLeft, t.ink.strong, t, s);
    Zanders::Draw::engravedText (g, "CookedEars", layout.header.withTrimmedLeft (Zanders::Fonts::width (font, house)),
                                 juce::Justification::centredLeft, t.ink.brand, t, s);
}

void CookedEarsAudioProcessorEditor::paintStats (juce::Graphics& g, float s)
{
    const float rowH = layout.stats.getHeight() / (float) statValues.size();
    for (size_t i = 0; i < statValues.size(); ++i)
        Ui::legendRow (g, layout.stats.withY (layout.stats.getY() + rowH * (float) i).withHeight (rowH), statNames[i], statValues[i], s);
}

void CookedEarsAudioProcessorEditor::paintLeds (juce::Graphics& g, float s)
{
    const auto& t = Zanders::theme();
    const std::array<std::tuple<const char*, juce::Colour, float>, 3> leds {{
        { "LISTEN", t.led.green, listenLevel }, { "REC", t.led.red, recLevel }, { "SNAP", t.led.blue, snapLevel } }};
    const float cellW = layout.leds.getWidth() / 3.0f;
    g.setFont (Zanders::Fonts::legend (12.0f * s, true, 0.08f));
    for (size_t i = 0; i < leds.size(); ++i)
    {
        const auto cell = layout.leds.withX (layout.leds.getX() + cellW * (float) i).withWidth (cellW);
        const auto& [name, colour, level] = leds[i];
        Zanders::Draw::led (g, { cell.getX() + 5.0f * s, cell.getCentreY() }, 10.0f * s, colour, level, t, s);
        Zanders::Draw::engravedText (g, name, cell.withTrimmedLeft (18.0f * s), juce::Justification::centredLeft, t.ink.regular, t, s);
    }
}

void CookedEarsAudioProcessorEditor::paintNudge (juce::Graphics& g, float s)
{
    const auto& t = Zanders::theme();
    const auto led = layout.nudgeLed;
    Zanders::Draw::led (g, { led.getX() + 5.0f * s, led.getCentreY() }, 10.0f * s, t.led.amber, nudgeLit ? 1.0f : 0.0f, t, s);
    g.setFont (Zanders::Fonts::legend (12.0f * s, true, 0.08f));
    Zanders::Draw::engravedText (g, "BREAK", led.withTrimmedLeft (18.0f * s), juce::Justification::centredLeft, t.ink.regular, t, s);

    Zanders::Draw::recess (g, layout.nudgeWindow, 2.0f * s, t.cut.window, t, s);
    g.setFont (Ui::windowFont (s));
    g.setColour (nudgeLit ? t.led.amber : t.cut.idle);
    const auto text = layout.nudgeWindow.reduced (6.0f * s, 0.0f);
    g.drawText (Zanders::Fonts::fitted (Ui::windowFont (s), nudgeText, text.getWidth()), text, juce::Justification::centred, false);
}
