#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <functional>
#include <optional>
#include <vector>

namespace ghum
{
struct TraceFrame { float time, pitch, db; };                 // seconds, MIDI pitch (-1 when unvoiced), level
struct RawNote    { float start, length, pitch, velocity; };  // seconds, fractional MIDI pitch, 0..1

struct Note { double step, length; int pitch, velocity; };    // in 16th-note steps

struct Clip
{
    std::vector<Note> notes;
    int bars = 1;
    int root = -1, scale = -1; // -1 = unknown
    juce::String title;

    juce::MidiFile toMidiFile (double bpm) const;
    juce::String toJson() const;
};

struct Scale { const char* name; int semitones[7]; };
const std::vector<Scale>& scales();
extern const juce::StringArray noteNames;

constexpr int maxBars = 16;

struct HumAnalysis
{
    std::vector<TraceFrame> trace; // times relative to `zero`
    std::vector<RawNote> notes;
    float tuningCents = 0;
};

// Finds the sung notes. `zero` is the time in seconds that becomes 0 in the result.
HumAnalysis analyseHum (const float* samples, int numSamples, double sampleRate, double zero,
                        const std::function<bool()>& shouldStop = {});

// Pitch of the last ~65 ms, or -1. Cheap enough for a UI timer.
float livePitch (const float* samples, int numSamples, double sampleRate);

struct QuantiseOptions
{
    double bpm = 145;
    bool anchorToFirstNote = false; // no beat was given, so the first note defines step 0
    int root = -1;                  // -1 = detect
    int scale = -1;                 // -1 = detect, scales().size() = do not snap
    double delay = 0;               // seconds the recording is known to run behind the beat
};

struct Quantised
{
    Clip clip;
    double offsetSteps = 0; // subtract from raw step positions to line up with the grid
};

Quantised quantise (const std::vector<RawNote>&, const QuantiseOptions&);

// Shifts a clip in time. What leaves one end of the loop comes back in at the other.
Clip moved (Clip, int steps);

// Reads a clip out of a model's reply. Everything out of range is dropped or clamped.
std::optional<Clip> parseClip (const juce::String& reply);
}
