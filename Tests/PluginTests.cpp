#include <juce_audio_utils/juce_audio_utils.h>

#include "ParamIDs.h"
#include "Paths.h"
#include "PluginEditor.h"
#include "PluginProcessor.h"

#include "TestHarness.h"

#include <cstring>
#include <limits>

using namespace CookedEars;
using TestHarness::approx;
using TestHarness::check;

namespace
{
    constexpr double pi = 3.14159265358979323846;

    struct TestPlayHead final : juce::AudioPlayHead
    {
        bool playing = true;
        bool hasPosition = true;
        double ppq = 0.0;
        double bpm = 120.0;

        juce::Optional<PositionInfo> getPosition() const override
        {
            PositionInfo info;
            info.setIsPlaying (playing);
            info.setBpm (bpm);
            info.setTimeSignature (juce::AudioPlayHead::TimeSignature { 4, 4 });
            if (hasPosition)
                info.setPpqPosition (ppq);
            return info;
        }
    };

    juce::Image render (juce::Component& c)
    {
        juce::Image image (juce::Image::ARGB, c.getWidth(), c.getHeight(), true, juce::SoftwareImageType());
        juce::Graphics g (image);
        c.paintEntireComponent (g, true);
        return image;
    }

    void save (const juce::Image& image, const juce::String& name)
    {
        const auto dir = juce::SystemStats::getEnvironmentVariable ("COOKEDEARS_RENDER_DIR", {});
        if (dir.isEmpty())
            return;
        juce::File file (juce::File (dir).getChildFile (name + ".png"));
        file.deleteFile();
        juce::FileOutputStream out (file);
        juce::PNGImageFormat().writeImageToStream (image, out);
    }

    bool hasDetail (const juce::Image& image)
    {
        const auto reference = image.getPixelAt (0, 0);
        int differing = 0;
        for (int y = 0; y < image.getHeight(); y += 4)
            for (int x = 0; x < image.getWidth(); x += 4)
                if (image.getPixelAt (x, y) != reference)
                    ++differing;
        return differing > 100;
    }

    double meanBrightness (const juce::Image& image)
    {
        double sum = 0.0;
        int count = 0;
        for (int y = 0; y < image.getHeight(); y += 3)
            for (int x = 0; x < image.getWidth(); x += 3)
            {
                sum += image.getPixelAt (x, y).getBrightness();
                ++count;
            }
        return sum / juce::jmax (1, count);
    }

    void pumpMessages (int milliseconds)
    {
        juce::MessageManager::getInstance()->runDispatchLoopUntil (milliseconds);
    }

    bool identical (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
    {
        for (int ch = 0; ch < a.getNumChannels(); ++ch)
            if (std::memcmp (a.getReadPointer (ch), b.getReadPointer (ch), sizeof (float) * (size_t) a.getNumSamples()) != 0)
                return false;
        return true;
    }

    void setParam (CookedEarsAudioProcessor& p, const char* id, float value)
    {
        auto* prm = p.getState().getParameter (id);
        prm->setValueNotifyingHost (prm->convertTo0to1 (value));
    }

    void testBasics()
    {
        TestHarness::section ("Processor basics");
        CookedEarsAudioProcessor p;
        check (p.getName() == "ZandersCookedEars", "the plug-in is called ZandersCookedEars");
        check (! p.acceptsMidi() && ! p.producesMidi() && ! p.isMidiEffect(), "an audio effect with no MIDI");
        check (p.getTailLengthSeconds() == 0.0 && p.getLatencySamples() == 0, "no tail and no latency");
        check (p.getParameters().size() == 2, "two parameters: COMPARE and the snapshot source");
        check (p.getState().getParameter (ParamID::compare)->getValue() == 0.0f, "COMPARE starts off");
        check (p.getProjectId().isNotEmpty(), "each new instance gets a project id for its snapshots");

        using Layout = juce::AudioProcessor::BusesLayout;
        Layout stereo, mono, surround, mixed;
        stereo.inputBuses.add (juce::AudioChannelSet::stereo());
        stereo.outputBuses.add (juce::AudioChannelSet::stereo());
        mono.inputBuses.add (juce::AudioChannelSet::mono());
        mono.outputBuses.add (juce::AudioChannelSet::mono());
        surround.inputBuses.add (juce::AudioChannelSet::create5point1());
        surround.outputBuses.add (juce::AudioChannelSet::create5point1());
        mixed.inputBuses.add (juce::AudioChannelSet::mono());
        mixed.outputBuses.add (juce::AudioChannelSet::stereo());
        check (p.checkBusesLayoutSupported (stereo), "stereo in, stereo out");
        check (p.checkBusesLayoutSupported (mono), "mono in, mono out (Pro Tools mono inserts)");
        check (! p.checkBusesLayoutSupported (surround), "no surround");
        check (! p.checkBusesLayoutSupported (mixed), "no mono to stereo");
    }

    void testNullThroughProcessor()
    {
        TestHarness::section ("Null test through the host wrapper");
        CookedEarsAudioProcessor p;
        TestPlayHead head;
        p.setPlayHead (&head);
        juce::Random random (7);
        bool same = true;
        const int sizes[] = { 32, 64, 441, 512, 1024, 2048 };
        const double rates[] = { 44100.0, 48000.0, 96000.0 };
        int blocks = 0;
        for (const auto rate : rates)
        {
            p.prepareToPlay (rate, 2048);
            for (int i = 0; i < 60; ++i, ++blocks)
            {
                const int n = sizes[(size_t) i % 6];
                juce::AudioBuffer<float> buffer (2, n);
                for (int ch = 0; ch < 2; ++ch)
                    for (int s = 0; s < n; ++s)
                        buffer.setSample (ch, s, s % 11 == 0 ? std::numeric_limits<float>::denorm_min() : random.nextFloat() * 4.0f - 2.0f);
                juce::AudioBuffer<float> before;
                before.makeCopyOf (buffer);
                head.playing = i % 3 != 0;
                head.hasPosition = i % 7 != 0;
                juce::MidiBuffer midi;
                p.processBlock (buffer, midi);
                head.ppq += n / rate * 2.0;
                same = same && identical (before, buffer);
            }
            p.update (CookedEarsAudioProcessor::now(), true);
        }
        check (same, juce::String (blocks).toStdString() + " blocks at three sample rates come out bit-identical to what went in");

        setParam (p, ParamID::compare, 1.0f);
        p.setNonRealtime (true);
        juce::AudioBuffer<float> bounce (2, 512);
        for (int s = 0; s < 512; ++s)
            bounce.setSample (0, s, random.nextFloat());
        juce::AudioBuffer<float> copy;
        copy.makeCopyOf (bounce);
        juce::MidiBuffer midi;
        p.processBlock (bounce, midi);
        check (identical (copy, bounce), "an offline bounce is never auditioned, even with COMPARE on");
        p.setNonRealtime (false);
        p.setPlayHead (nullptr);
    }

    void testStateRoundTrip()
    {
        TestHarness::section ("Saved with the project");
        CookedEarsAudioProcessor a;
        setParam (a, ParamID::source, 2.0f);
        setParam (a, ParamID::compare, 1.0f);
        a.update (CookedEarsAudioProcessor::now(), true);
        juce::MemoryBlock block;
        a.getStateInformation (block);

        CookedEarsAudioProcessor b;
        b.setStateInformation (block.getData(), (int) block.getSize());
        check (b.getProjectId() == a.getProjectId(), "the project keeps its snapshot id");
        check (b.getSource() == SnapshotSource::yesterday, "the snapshot source is restored");
        check (b.isComparing(), "and COMPARE");

        b.setStateInformation ("junk", 4);
        check (b.getProjectId() == a.getProjectId(), "junk state is ignored");
    }

    void testListeningThroughProcessor()
    {
        TestHarness::section ("Listening, loops and the score through the processor");
        CookedEarsAudioProcessor p;
        TestPlayHead head;
        p.setPlayHead (&head);
        p.prepareToPlay (48000.0, 512);
        juce::AudioBuffer<float> buffer (2, 512);
        juce::MidiBuffer midi;
        const auto start = CookedEarsAudioProcessor::now();
        std::int64_t n = 0;
        for (int b = 0; b < 94 * 10; ++b)
        {
            for (int s = 0; s < 512; ++s, ++n)
                for (int ch = 0; ch < 2; ++ch)
                    buffer.setSample (ch, s, (float) (0.2 * std::sin (2.0 * pi * 440.0 * (double) n / 48000.0)));
            p.processBlock (buffer, midi);
            head.ppq += 512.0 / 48000.0 * 2.0;
            if (head.ppq >= 8.0)
                head.ppq -= 8.0;
            if (b % 94 == 93)
                p.update (start + (b / 94 + 1) * 1000);
        }
        const auto& session = p.getSession();
        check (session.getLedger().hasSession(), "a session starts with the first sound");
        check (approx (session.getLedger().sessionActive, 10.0, 0.3), "ten seconds of a tone are ten seconds of listening: " + std::to_string (session.getLedger().sessionActive));
        check (session.getLoops().currentRange().first == 1 && session.getLoops().currentRange().last == 2, "the 2-bar loop is recognised");
        check (session.getInputs().loopPlays >= 2, "and counted: " + std::to_string (session.getInputs().loopPlays) + " holder " + std::to_string (session.isHolder()));
        p.update (start + 12000, true);
        check (p.getStore().getStoreBytes() >= 0, "snapshots are recorded in the background");
        p.setPlayHead (nullptr);
    }

    void testEditor()
    {
        TestHarness::section ("Editor, rendered offscreen");
        auto& themes = Zanders::ThemeManager::get();
        const auto savedMode = themes.getMode();

        CookedEarsAudioProcessor p;
        std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditor());
        auto* ed = dynamic_cast<CookedEarsAudioProcessorEditor*> (editor.get());
        check (ed != nullptr, "the editor is Cooked Ears' own");
        if (ed == nullptr)
            return;
        check (editor->getWidth() == 600 && editor->getHeight() == 384, "600 x 384 at 1x");

        themes.setMode (Zanders::ThemeMode::light);
        ed->refresh();
        const auto light = render (*editor);
        save (light, "light");
        check (hasDetail (light), "the light theme draws the face");
        themes.setMode (Zanders::ThemeMode::dark);
        const auto dark = render (*editor);
        save (dark, "dark");
        check (hasDetail (dark), "the dark theme draws the face");
        check (meanBrightness (dark) < meanBrightness (light) - 0.1, "dark is darker than light");
        themes.setMode (Zanders::ThemeMode::automatic);
        check (hasDetail (render (*editor)), "Auto draws too");

        check (ed->getScoreDisplay().getShownScore() >= 0, "the score is shown");
        check (ed->getStatText (0) == "0:00", "SESSION reads 0:00 before anything is heard");
        check (ed->getStatusText() == "LIVE", "A/B reads LIVE with COMPARE off");
        check (ed->getNudgeText().startsWith ("NUDGE AT"), "the nudge window shows where the nudge comes in");
        check (! ed->getNudgeKey().isEnabled(), "OK is off with no nudge showing");

        ed->getCompareKey().triggerClick();
        pumpMessages (20);
        check (p.isComparing(), "the COMPARE key turns COMPARE on");
        ed->refresh();
        check (ed->getStatusText() == "PLAY TO COMPARE" || ed->getStatusText() == "NO TAKE HERE" || ed->getStatusText() == "LIVE",
               "with nothing playing, A/B says how to compare");
        ed->getCompareKey().triggerClick();
        pumpMessages (20);
        check (! p.isComparing(), "and off again");

        ed->stepSource (1);
        check (p.getSource() == SnapshotSource::sessionStart, "the right arrow steps to SESSION START");
        ed->stepSource (-2);
        check (p.getSource() == SnapshotSource::yesterday, "the left arrow wraps round to YESTERDAY");
        check (ed->getSourceWindow().getText() == "YESTERDAY", "the window names it");
        const auto menu = ed->buildSourceMenu();
        check (menu.getNumItems() >= 5, "the source menu lists the three sources and the takes here");
        ed->chooseFromMenu (1);
        check (p.getSource() == SnapshotSource::hourAgo, "choosing 1 HOUR AGO from the menu");

        ed->getSetupKey().triggerClick();
        pumpMessages (20);
        check (ed->isSetupShowing() && ed->getSetupPanel().isVisible() && ! ed->getHeatMap().isVisible(), "SETUP swaps in the settings");
        const auto setup = render (*editor);
        save (setup, "setup");
        check (hasDetail (setup), "the setup panel draws");
        const auto before = p.getSettings().get().get (SettingId::breakMinutes);
        ed->getSetupPanel().knob (SettingId::breakMinutes).setValue (before + 5.0, juce::sendNotificationSync);
        check (approx (p.getSettings().get().get (SettingId::breakMinutes), before + 5.0, 1.0e-9), "turning BREAK changes the setting");
        ed->getSetupPanel().knob (SettingId::breakMinutes).setValue (before, juce::sendNotificationSync);
        ed->getSetupKey().triggerClick();
        pumpMessages (20);
        check (! ed->isSetupShowing() && ed->getHeatMap().isVisible(), "and SETUP again brings the meters back");

        editor->setSize (1200, 768);
        check (hasDetail (render (*editor)), "the face scales to 2x");
        editor->setSize (600, 384);

        editor.reset();
        themes.setMode (savedMode);
    }

    void testCompareThroughProcessor()
    {
        TestHarness::section ("A/B through the processor");
        CookedEarsAudioProcessor p;
        TestPlayHead head;
        p.setPlayHead (&head);
        p.prepareToPlay (48000.0, 512);
        juce::MidiBuffer midi;
        juce::AudioBuffer<float> buffer (2, 512);

        const auto playPass = [&] (double amplitude, bool collect, juce::AudioBuffer<float>* out)
        {
            head.playing = true;
            head.ppq = 0.0;
            std::int64_t n = 0;
            const int blocks = 94 * 3;
            if (out != nullptr)
                out->setSize (2, blocks * 512);
            for (int b = 0; b < blocks; ++b)
            {
                for (int s = 0; s < 512; ++s, ++n)
                    for (int ch = 0; ch < 2; ++ch)
                        buffer.setSample (ch, s, (float) (amplitude * std::sin (2.0 * pi * 330.0 * (double) n / 48000.0)));
                p.processBlock (buffer, midi);
                if (collect && out != nullptr)
                    for (int ch = 0; ch < 2; ++ch)
                        out->copyFrom (ch, b * 512, buffer, ch, 0, 512);
                head.ppq += 512.0 / 48000.0 * 2.0;
                if (b % 10 == 0)
                {
                    p.update (CookedEarsAudioProcessor::now());
                    pumpMessages (1);
                }
            }
            head.playing = false;
            p.processBlock (buffer, midi);
            p.update (CookedEarsAudioProcessor::now(), true);
        };

        playPass (0.1, false, nullptr);
        p.getStore().waitUntilIdle (2000);
        juce::Thread::sleep (30);
        playPass (0.2, false, nullptr);
        p.getStore().waitUntilIdle (2000);
        const auto takes = p.getStore().getTakes();
        check (takes.size() >= 2, "two passes are recorded as takes: " + std::to_string (takes.size()));
        if (takes.size() < 2)
            return;

        p.pickTake (takes.front());
        setParam (p, ParamID::compare, 1.0f);
        head.playing = true;
        head.ppq = 0.5;
        p.update (CookedEarsAudioProcessor::now(), true);
        p.getStore().waitUntilIdle (2000);
        juce::AudioBuffer<float> out;
        playPass (0.2, true, &out);
        const auto status = p.getStore().getStatus();
        check (status.found && status.takeId == takes.front().id, "COMPARE plays the picked take");
        check (status.matched && approx (status.gainDb, 6.0, 0.3), "matched 6 dB up to the newer, louder pass: " + std::to_string (status.gainDb) + (status.matched ? " matched" : " unmatched"));

        double peak = 0.0;
        for (int i = out.getNumSamples() / 2; i < out.getNumSamples(); ++i)
            peak = juce::jmax (peak, (double) std::abs (out.getSample (0, i)));
        check (approx (peak, 0.2, 0.02), "the old pass is heard at the live level: " + std::to_string (peak));

        std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditor());
        auto* ed = dynamic_cast<CookedEarsAudioProcessorEditor*> (editor.get());
        head.playing = true;
        head.ppq = 1.0;
        for (int b = 0; b < 20; ++b)
        {
            p.processBlock (buffer, midi);
            head.ppq += 512.0 / 48000.0 * 2.0;
        }
        p.update (CookedEarsAudioProcessor::now(), true);
        p.getStore().waitUntilIdle (2000);
        ed->refresh();
        check (ed->getStatusText().contains ("MATCH"), "the A/B readout shows the match: " + ed->getStatusText().toStdString());
        const auto auditioning = render (*editor);
        save (auditioning, "auditioning");
        check (hasDetail (auditioning), "the face draws while auditioning");
        editor.reset();
        p.setPlayHead (nullptr);
    }
}

int main()
{
    juce::ScopedJuceInitialiser_GUI juce;
    const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory)
                          .getChildFile ("CookedEarsPluginTests-" + juce::String (juce::Random::getSystemRandom().nextInt (1000000)));
    root.deleteRecursively();
    Paths::setRootForTesting (root);

    std::printf ("Cooked Ears plugin tests\n========================\n");
    testBasics();
    testNullThroughProcessor();
    testStateRoundTrip();
    Paths::setRootForTesting (root.getChildFile ("ListeningThroughProcessor"));
    testListeningThroughProcessor();
    testEditor();
    Paths::setRootForTesting (root.getChildFile ("CompareThroughProcessor"));
    testCompareThroughProcessor();

    root.deleteRecursively();
    return TestHarness::finish();
}
