#include <juce_audio_utils/juce_audio_utils.h>

#include "ParamIDs.h"
#include "Paths.h"
#include "PluginProcessor.h"

#include <cmath>
#include <cstdio>

struct RtPlayHead final : juce::AudioPlayHead
{
    double ppq = 0.0;

    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo info;
        info.setIsPlaying (true);
        info.setBpm (120.0);
        info.setPpqPosition (ppq);
        info.setTimeSignature (juce::AudioPlayHead::TimeSignature { 4, 4 });
        return info;
    }
};

int main()
{
    juce::ScopedJuceInitialiser_GUI init;
    const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("CookedEarsRtCheck");
    root.deleteRecursively();
    CookedEars::Paths::setRootForTesting (root);

    CookedEarsAudioProcessor proc;
    const double sr = 48000.0;
    const int bs = 512;
    proc.prepareToPlay (sr, bs);

    RtPlayHead playHead;
    proc.setPlayHead (&playHead);

    juce::AudioBuffer<float> buffer (2, bs);
    juce::MidiBuffer midi;
    const int blocksPerPass = (int) (sr / bs) * 4;
    double phase = 0.0;
    const double inc = 2.0 * juce::MathConstants<double>::pi * 220.0 / sr;
    int blocks = 0;

    for (int pass = 0; pass < 3; ++pass)
    {
        if (pass == 2)
        {
            const auto takes = proc.getStore().getTakes();
            if (takes.empty())
            {
                std::printf ("FAIL: no snapshot was recorded to audition\n");
                return 1;
            }
            proc.pickTake (takes.front());
            if (auto* p = proc.getState().getParameter (ParamID::compare))
                p->setValueNotifyingHost (1.0f);
        }

        playHead.ppq = 0.0;
        for (int b = 0; b < blocksPerPass; ++b, ++blocks)
        {
            for (int n = 0; n < bs; ++n)
            {
                const float s = (float) (0.25 * std::sin (phase));
                phase += inc;
                for (int ch = 0; ch < 2; ++ch)
                    buffer.setSample (ch, n, s);
            }
            proc.processBlock (buffer, midi);
            playHead.ppq += bs / sr * 2.0;
            if (b % 8 == 0)
            {
                proc.update (CookedEarsAudioProcessor::now());
                juce::Thread::sleep (2);
            }
        }
        proc.update (CookedEarsAudioProcessor::now(), true);
        proc.getStore().waitUntilIdle (2000);
    }

    const bool auditioned = proc.getEngine().getPlayer().getStatus() == CookedEars::SnapshotPlayer::Status::snapshot;
    proc.setPlayHead (nullptr);
    root.deleteRecursively();
    if (! auditioned)
    {
        std::printf ("FAIL: the snapshot audition never started\n");
        return 1;
    }
    std::printf ("PASS: %d blocks (analysis, recording two loop passes, then auditioning a snapshot with crossfades),\n"
                 "      no RT-safety violations\n", blocks);
    return 0;
}
