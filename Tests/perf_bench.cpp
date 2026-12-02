#define ANKERL_NANOBENCH_IMPLEMENT
#include <nanobench.h>

#include <juce_audio_utils/juce_audio_utils.h>

#include "ParamIDs.h"
#include "Paths.h"
#include "PluginProcessor.h"

#include <cmath>
#include <cstdio>

struct BenchPlayHead final : juce::AudioPlayHead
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

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("CookedEarsBench");
    root.deleteRecursively();
    CookedEars::Paths::setRootForTesting (root);

    const double sr = 48000.0;
    const int bs = 512;

    CookedEarsAudioProcessor proc;
    proc.prepareToPlay (sr, bs);
    BenchPlayHead head;
    proc.setPlayHead (&head);

    juce::AudioBuffer<float> buffer (2, bs);
    std::vector<float> sine ((size_t) bs);
    for (int n = 0; n < bs; ++n)
        sine[(size_t) n] = 0.25f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 220.0 * n / sr);

    int blocks = 0;
    const auto run = [&]
    {
        for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
            buffer.copyFrom (ch, 0, sine.data(), bs);
        juce::MidiBuffer midi;
        proc.processBlock (buffer, midi);
        head.ppq += bs / sr * 2.0;
        if (head.ppq >= 16.0)
            head.ppq = 0.0;
        if (++blocks % 64 == 0)
            proc.update (CookedEarsAudioProcessor::now());
        ankerl::nanobench::doNotOptimizeAway (buffer.getReadPointer (0)[0]);
    };

    ankerl::nanobench::Bench bench;
    bench.title ("Cooked Ears @48k/512").unit ("block").warmup (20).minEpochIterations (2500);
    bench.run ("processBlock (listening + recording)", run);
    const double liveNs = bench.results().back().median (ankerl::nanobench::Result::Measure::elapsed) * 1.0e9;

    proc.update (CookedEarsAudioProcessor::now(), true);
    proc.getStore().waitUntilIdle (3000);
    const auto takes = proc.getStore().getTakes();
    if (! takes.empty())
    {
        proc.pickTake (takes.front());
        if (auto* p = proc.getState().getParameter (ParamID::compare))
            p->setValueNotifyingHost (1.0f);
        head.ppq = 0.5;
        proc.update (CookedEarsAudioProcessor::now(), true);
        proc.getStore().waitUntilIdle (3000);
    }
    bench.run ("processBlock (auditioning a snapshot)", run);
    const double compareNs = bench.results().back().median (ankerl::nanobench::Result::Measure::elapsed) * 1.0e9;

    const double budgetNs = (double) bs / sr * 1.0e9;
    const double loadPct = juce::jmax (liveNs, compareNs) / budgetNs * 100.0;

    juce::String json;
    json << "[\n"
         << "  { \"name\": \"processBlock\",           \"unit\": \"ns/block\", \"value\": " << juce::String (liveNs, 3) << " },\n"
         << "  { \"name\": \"processBlock comparing\", \"unit\": \"ns/block\", \"value\": " << juce::String (compareNs, 3) << " },\n"
         << "  { \"name\": \"DSP load @48k/512\",      \"unit\": \"%\",        \"value\": " << juce::String (loadPct, 3) << " }\n"
         << "]\n";
    const juce::String out = argc > 1 ? juce::String (argv[1]) : juce::String ("bench_result.json");
    juce::File::getCurrentWorkingDirectory().getChildFile (out).replaceWithText (json);
    std::printf ("processBlock=%.0f ns, comparing=%.0f ns (%.2f%% RT load)\n", liveNs, compareNs, loadPct);

    proc.setPlayHead (nullptr);
    root.deleteRecursively();
    return 0;
}
