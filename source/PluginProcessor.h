#pragma once
#include "Fx.h"
#include "HumSession.h"
#include "Sequencer.h"
#include <juce_audio_utils/juce_audio_utils.h>

namespace ghum
{
class Processor : public juce::AudioProcessor
{
public:
    Processor();

    void prepareToPlay (double, int) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& l) const override { return l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo(); }
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "G-Hum"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 8; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    void loadPreset (int index);
    Clip clip() const;
    void setClip (Clip); // any thread
    void nudge (int steps); // moves the clip, for a hum that landed early or late

    juce::AudioProcessorValueTreeState apvts;
    juce::MidiKeyboardState keyboard;
    std::atomic<int> presetIndex { 0 };
    std::atomic<bool> clipPlaying { false };

    // For the editor.
    std::atomic<double> bpm { 145 }, clipStep { -1 };
    std::atomic<bool> hostHasTempo { false };
    std::atomic<float> peak { 0 };

    HumSession hum; // last: its thread calls setClip, so it must stop first

private:
    std::array<std::atomic<float>*, numParams> raw {};
    Synth synth;
    Fx fx;
    ClipPlayer player;
    Arp arp;
    Decimator decimators[2];
    juce::AudioBuffer<float> oversampled;
    juce::MidiBuffer incoming, notes;
    double sampleRate = 44100, freeBeat = 0, expectedBeat = -1, quietSamples = 0;
    int factor = 2, preparedBlock = 0;
    bool wasPlayingClip = false;

    mutable juce::SpinLock clipLock;
    Clip currentClip;
    bool clipReplaced = false;

    float clickPhase = 0, clickLevel = 0, clickHz = 0;
    double clickOrigin = 0;

    void processChunk (juce::AudioBuffer<float>&, int start, int n, const Patch&, BeatSpan, bool hostPlaying);
    void placeHumStart (BeatSpan&, const juce::Optional<juce::AudioPlayHead::PositionInfo>&, bool hostPlaying);
    void addClick (juce::AudioBuffer<float>&, int start, int n, const BeatSpan&);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Processor)
};
}
