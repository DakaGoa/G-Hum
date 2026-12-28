#pragma once
#include "AiCli.h"
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_events/juce_events.h>

namespace ghum
{
struct HumSettings
{
    int ais = only (Provider::claude); // who works on the notes, see only(); 0 = transcribe without AI
    Style style = Style::asHummed;
    juce::String direction;
    int root = -1, scale = -1; // see QuantiseOptions
    juce::String mic;          // empty = system default
    bool click = true;
    double delay = 0;          // see QuantiseOptions; nudge() finds it
};

enum class HumState { idle, countIn, recording, analysing, asking };

// Records the microphone, transcribes it on a background thread and asks the chosen AIs.
// Broadcasts a change whenever the state, status or result moves on.
class HumSession : public juce::ChangeBroadcaster,
                   private juce::Thread,
                   private juce::Timer,
                   private juce::AudioIODeviceCallback
{
public:
    explicit HumSession (std::function<void (Clip)> onClipReady);
    ~HumSession() override;

    // Message thread.
    juce::StringArray microphones();
    void startListening();
    void finishListening();
    void cancel();
    void askAgain(); // same recording, current settings
    bool canAskAgain() const;
    void nudge (int steps); // the clip was moved: move the trace along and allow for the delay next time

    // For tests and for anything that already has audio.
    void transcribe (std::vector<float> audio, double sampleRate, double zeroSeconds, bool anchorToFirstNote, double bpm);
    void waitUntilDone (int timeoutMs) { waitForThreadToExit (timeoutMs); }

    HumState state() const;
    int beatsUntilStart() const;
    float inputLevel() const { return level.load(); }
    float currentPitch() const;
    juce::String status() const;
    bool statusIsError() const { return failed.load(); }
    std::vector<TraceFrame> traceInSteps() const; // time field holds 16th steps

    HumSettings settings() const           { const juce::ScopedLock l (lock); return current; }
    void setSettings (const HumSettings& s) { const juce::ScopedLock l (lock); current = s; }

    // Audio thread.
    bool isListening() const { return listening.load(); }
    bool wantsBeat() const   { return listening.load() && beatZeroMs.load() == 0; }
    bool clickEnabled() const { return click.load(); }
    void setBeatZero (double timeMs, double tempo, bool hasBeat)
    {
        bpm = tempo;
        onGrid = hasBeat;
        beatZeroMs = timeMs;
    }

private:
    friend struct HumTester; // tests/Tests.cpp plugs in a pretend microphone
    static constexpr double maxSeconds = 60;

    std::function<void (Clip)> onClip;
    std::unique_ptr<juce::AudioDeviceManager> devices;

    std::atomic<bool> listening { false }, click { true }, onGrid { false }, failed { false };
    std::atomic<double> beatZeroMs { 0 }, captureStartMs { 0 }, bpm { 145 };
    std::atomic<int> captured { 0 };
    std::atomic<float> level { 0 };
    std::atomic<HumState> working { HumState::idle };
    std::vector<float> capture;
    double captureRate = 48000;
    int captureLatency = 0; // samples, as Windows reports it

    // The job for the worker thread; only touched while it is stopped.
    std::vector<float> audio;
    double audioRate = 48000, audioZero = 0, audioBpm = 145;
    bool audioAnchored = false, analyseFirst = true;

    juce::CriticalSection lock; // guards everything below
    HumSettings current;
    juce::String message;
    HumAnalysis analysis;
    double analysisBpm = 145, offsetSteps = 0;

    void setStatus (HumState, const juce::String&, bool isError = false);
    void closeMicrophone();
    void run() override;
    void timerCallback() override;
    void audioDeviceIOCallbackWithContext (const float* const*, int, float* const*, int, int, const juce::AudioIODeviceCallbackContext&) override;
    void audioDeviceAboutToStart (juce::AudioIODevice*) override;
    void audioDeviceStopped() override {}
};
}
