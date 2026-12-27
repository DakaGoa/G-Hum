#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include <atomic>
#include <vector>

namespace ghum
{
// One entry per parameter. The table in Params.cpp follows this order.
enum P : int
{
    osc1Wave, osc1Oct, osc1Semi, osc1Fine, osc1PW,
    osc2Wave, osc2Oct, osc2Semi, osc2Fine, osc2PW, osc2Env, osc2Sync,
    level1, level2, levelSub, levelNoise, levelRing, fmAmount,
    unison, detune, spread,
    fltMode, cutoff, reso, drive, envAmount, keyTrack, accent,
    ampA, ampD, ampS, ampR,
    fltA, fltD, fltS, fltR,
    lfo1Shape, lfo1Rate, lfo1Depth,
    lfo2Shape, lfo2Rate, lfo2Depth, lfo2Dest,
    voiceMode, glide,
    arpMode, arpRate, arpOct, arpGate,
    step1, // step1 .. step1 + 15
    fxDrive = step1 + 16, phaserMix, phaserRate,
    delayMix, delayTime, delayFeedback, delayTone,
    reverbMix, reverbSize,
    tempo, master,
    numParams
};

enum Wave { saw, pulse, triangle, sine };
enum FilterMode { lp24, lp12, bandpass, highpass };
enum Lfo2Dest { toPitch, toPulseWidth, toFm, toPan, toVolume };
enum VoiceMode { poly, mono, legato };
enum ArpMode { arpOff, arpUp, arpDown, arpUpDown, arpRandom, arpPlayed };
enum StepKind { stepRest, stepOn, stepAccent, stepSlide };

struct ParamDef
{
    juce::String id, name;
    float lo = 0, hi = 1, def = 0, step = 0, centre = 0; // centre 0 = linear
    juce::String unit;
    juce::StringArray choices;
};

const std::vector<ParamDef>& paramDefs();
juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

// Beats (quarter notes) for each entry of the synced rate lists.
float lfoBeats (int index);
float arpBeats (int index);
float delayBeats (int index);

// Plain values of every parameter, read once per block on the audio thread.
struct Patch
{
    std::array<float, numParams> v {};
    float operator[] (P p) const { return v[(size_t) p]; }
    int choice (int p) const { return (int) (v[(size_t) p] + 0.5f); }
};

struct Setting
{
    template <typename Value>
    Setting (P p, Value v) : param (p), value ((float) v) {}
    P param;
    float value;
};

struct Preset
{
    const char* name;
    std::vector<Setting> values;
    const char* steps; // 16 of . o A s (rest, on, accent, slide), or nullptr
};

const std::vector<Preset>& presets();
void applyPreset (juce::AudioProcessorValueTreeState&, const Preset&);
}
