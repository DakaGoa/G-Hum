#include "HumSession.h"

namespace ghum
{
static double nowMs() { return juce::Time::getMillisecondCounterHiRes(); }

HumSession::HumSession (std::function<void (Clip)> onClipReady)
    : Thread ("G-Hum transcription"), onClip (std::move (onClipReady))
{
}

HumSession::~HumSession()
{
    closeMicrophone();
    stopThread (5000);
}

juce::StringArray HumSession::microphones()
{
    if (devices == nullptr)
        devices = std::make_unique<juce::AudioDeviceManager>();
    const auto& types = devices->getAvailableDeviceTypes();
    if (types.isEmpty())
        return {};
    types[0]->scanForDevices();
    return types[0]->getDeviceNames (true);
}

void HumSession::startListening()
{
    cancel();
    const auto s = settings();
    if (devices == nullptr)
        devices = std::make_unique<juce::AudioDeviceManager>();
    if (s.mic.isNotEmpty() && ! microphones().contains (s.mic)) // JUCE would quietly record from another one
    {
        setStatus (HumState::idle, s.mic + " isn't connected. Choose another microphone.", true);
        return;
    }

    captured = 0;
    captureStartMs = 0;
    beatZeroMs = 0;
    click = s.click;

    const auto error = devices->initialise (2, 0, nullptr, true, s.mic); // on an interface the microphone may be in input 2
    if (error.isNotEmpty() || devices->getCurrentAudioDevice() == nullptr)
    {
        setStatus (HumState::idle, "Can't open the microphone. " + (error.isNotEmpty() ? error : juce::String ("Check Windows Settings > Privacy > Microphone.")), true);
        return;
    }
    setStatus (HumState::idle, {});
    devices->addAudioCallback (this);
    listening = true;
    startTimer (100);
    sendChangeMessage();
}

void HumSession::closeMicrophone()
{
    stopTimer();
    listening = false;
    if (devices != nullptr)
    {
        devices->removeAudioCallback (this);
        devices->closeAudioDevice(); // the microphone is open only while recording
    }
    level = 0;
}

void HumSession::finishListening()
{
    if (! listening)
        return;
    closeMicrophone();

    const double zero = beatZeroMs > 0 ? (beatZeroMs - captureStartMs) / 1000 : 0;
    transcribe ({ capture.begin(), capture.begin() + captured }, captureRate, zero, beatZeroMs == 0 || ! onGrid, bpm);
}

void HumSession::transcribe (std::vector<float> newAudio, double sampleRate, double zeroSeconds, bool anchorToFirstNote, double tempo)
{
    stopThread (5000);
    audio = std::move (newAudio);
    audioRate = sampleRate;
    audioZero = zeroSeconds;
    audioAnchored = anchorToFirstNote;
    audioBpm = tempo;
    analyseFirst = true;
    setStatus (HumState::analysing, "Finding the notes...");
    startThread();
}

void HumSession::askAgain()
{
    if (! canAskAgain())
        return;
    stopThread (5000);
    analyseFirst = false;
    setStatus (HumState::analysing, {});
    startThread();
}

bool HumSession::canAskAgain() const
{
    const juce::ScopedLock l (lock);
    return ! listening && ! analysis.notes.empty();
}

void HumSession::cancel()
{
    closeMicrophone();
    stopThread (5000);
    if (working != HumState::idle)
        setStatus (HumState::idle, "Cancelled.");
    else
        sendChangeMessage();
}

void HumSession::nudge (int steps)
{
    {
        const juce::ScopedLock l (lock);
        offsetSteps -= steps;
        if (! analysis.notes.empty() && ! audioAnchored)
            current.delay = juce::jlimit (0.0, 0.5, current.delay - steps * 15 / analysisBpm);
    }
    sendChangeMessage();
}

void HumSession::run()
{
    const auto s = settings();
    const auto shouldStop = [this] { return threadShouldExit(); };

    if (analyseFirst)
    {
        auto found = analyseHum (audio.data(), (int) audio.size(), audioRate, audioZero, shouldStop);
        if (threadShouldExit())
            return;
        const bool empty = found.notes.empty();
        {
            const juce::ScopedLock l (lock);
            analysis = std::move (found);
            analysisBpm = audioBpm;
        }
        if (empty)
        {
            setStatus (HumState::idle, "No notes heard. Hum closer to the microphone, or choose another one.", true);
            return;
        }
    }

    AiRequest request;
    {
        const juce::ScopedLock l (lock);
        request.raw = analysis.notes;
        request.bpm = analysisBpm;
    }
    request.style = s.style;
    request.direction = s.direction;
    request.root = s.root;
    request.scale = s.scale;
    request.draft = quantise (request.raw, { request.bpm, audioAnchored, s.root, s.scale, s.delay });
    {
        const juce::ScopedLock l (lock);
        offsetSteps = request.draft.offsetSteps;
    }

    const auto& draft = request.draft.clip;
    if (draft.notes.empty())
    {
        setStatus (HumState::idle, "You stopped before the count-in ended. Hum after the fourth click.", true);
        return;
    }
    onClip (draft); // playable at once, and the fallback if the AI can't answer

    const auto describe = [] (const Clip& c)
    {
        juce::String text;
        text << (int) c.notes.size() << (c.notes.size() == 1 ? " note, " : " notes, ") << c.bars << (c.bars == 1 ? " bar" : " bars");
        if (c.root >= 0)
            text << ", " << noteNames[c.root] << (c.scale >= 0 ? " " + juce::String (scales()[(size_t) c.scale].name).toLowerCase() : juce::String());
        return text;
    };

    const double seconds = (double) audio.size() / audioRate;
    const juce::String limit = seconds - audioZero > maxBars * 240 / request.bpm - 0.5 ? " Stopped at " + juce::String (maxBars) + " bars, the limit."
                             : seconds >= maxSeconds                                   ? " Stopped after " + juce::String ((int) maxSeconds) + " seconds, the limit."
                                                                                       : juce::String();

    if (s.ais == 0)
    {
        setStatus (HumState::idle, describe (draft) + "." + limit + " Transcribed without AI.");
        return;
    }

    setStatus (HumState::asking, namesOf (s.ais) + (s.ais & (s.ais - 1) ? " are " : " is ")
                                     + (s.style == Style::asHummed ? "cleaning up your hum..." : s.style == Style::goaLead ? "writing a goa lead from your hum..." : "writing a bassline for your hum..."));

    const auto reply = askTogether (request, s.ais, [&] (Provider p, const AiRequest& r) { return askAi (p, r, shouldStop); },
        [this] (Provider lead, int takes) { setStatus (HumState::asking, providerName (lead) + " is combining the " + juce::String (takes) + " takes..."); });
    if (threadShouldExit())
        return;
    if (reply.clip)
    {
        onClip (*reply.clip);
        setStatus (HumState::idle, (reply.clip->title.isNotEmpty() ? reply.clip->title + ": " : juce::String()) + describe (*reply.clip) + "." + limit + " By " + namesOf (reply.by) + "."
                                       + (reply.error.isNotEmpty() ? " " + reply.error : juce::String()));
    }
    else
    {
        setStatus (HumState::idle, reply.error + limit + " Showing the plain transcription.", true);
    }
}

//==============================================================================
HumState HumSession::state() const
{
    if (! listening)
        return working;
    const double zero = beatZeroMs;
    if (zero == 0) // the host may not be running audio: record anyway after a moment
        return captureStartMs > 0 && nowMs() - captureStartMs > 1000 ? HumState::recording : HumState::countIn;
    return nowMs() < zero ? HumState::countIn : HumState::recording;
}

int HumSession::beatsUntilStart() const
{
    const double zero = beatZeroMs;
    return zero == 0 ? 0 : juce::jmax (0, (int) std::ceil ((zero - nowMs()) * bpm / 60000));
}

float HumSession::currentPitch() const
{
    return listening ? livePitch (capture.data(), captured, captureRate) : -1.0f;
}

juce::String HumSession::status() const
{
    const juce::ScopedLock l (lock);
    return message;
}

std::vector<TraceFrame> HumSession::traceInSteps() const
{
    const juce::ScopedLock l (lock);
    auto trace = analysis.trace;
    for (auto& f : trace)
        f.time = (float) (f.time * analysisBpm / 60 * 4 - offsetSteps);
    return trace;
}

void HumSession::setStatus (HumState newState, const juce::String& text, bool isError)
{
    {
        const juce::ScopedLock l (lock);
        message = text;
    }
    failed = isError;
    working = newState;
    sendChangeMessage();
}

void HumSession::timerCallback()
{
    const double begin = beatZeroMs > 0 ? beatZeroMs : captureStartMs;
    const bool clipFull = begin > 0 && nowMs() - begin > maxBars * 240000.0 / bpm + settings().delay * 1000;
    if (clipFull || (captured >= (int) capture.size() && ! capture.empty()))
        finishListening();
}

void HumSession::audioDeviceAboutToStart (juce::AudioIODevice* device)
{
    captureRate = device->getCurrentSampleRate();
    captureLatency = device->getInputLatencyInSamples();
    capture.assign ((size_t) (captureRate * maxSeconds), 0.0f);
    captured = 0;
}

void HumSession::audioDeviceIOCallbackWithContext (const float* const* in, int numIn, float* const* out, int numOut, int n, const juce::AudioIODeviceCallbackContext&)
{
    for (int c = 0; c < numOut; ++c)
        if (out[c] != nullptr)
            juce::FloatVectorOperations::clear (out[c], n);
    if (numIn < 1)
        return;

    if (captureStartMs == 0)
        captureStartMs = nowMs() - juce::jmax (n, captureLatency) * 1000.0 / captureRate;

    const int at = captured, count = juce::jmin (n, (int) capture.size() - at);
    if (count <= 0)
        return;
    auto* take = capture.data() + at; // still zero from audioDeviceAboutToStart
    for (int c = 0; c < numIn; ++c)
        if (in[c] != nullptr)
            juce::FloatVectorOperations::add (take, in[c], count);
    captured = at + count;

    const auto range = juce::FloatVectorOperations::findMinAndMax (take, count);
    const float peak = juce::jmax (-range.getStart(), range.getEnd());
    level = juce::jmax (peak, level * 0.85f);
}
}
