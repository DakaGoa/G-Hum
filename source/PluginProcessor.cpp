#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace ghum
{
Processor::Processor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo())),
      apvts (*this, nullptr, "GHUM", createLayout()),
      hum ([this] (Clip c) { setClip (std::move (c)); })
{
    for (int i = 0; i < numParams; ++i)
        raw[(size_t) i] = apvts.getRawParameterValue (paramDefs()[(size_t) i].id);
    loadPreset (0);

    auto s = hum.settings();
    s.ais = 0;
    for (auto p : { Provider::gemini, Provider::codex, Provider::claude })
        if (findCli (p) != juce::File())
            s.ais = only (p); // start with one, Claude if it is there: each AI uses up the user's plan
    hum.setSettings (s);
}

void Processor::prepareToPlay (double rate, int maxBlock)
{
    sampleRate = rate;
    factor = rate > 60000 ? 1 : 2;
    preparedBlock = juce::jmax (1, maxBlock);
    oversampled.setSize (2, preparedBlock * factor);
    incoming.ensureSize (4096);
    notes.ensureSize (4096);
    fx.prepare (rate, preparedBlock);
    synth.reset();
    arp.reset();
    for (auto& d : decimators) d.reset();
    expectedBeat = -1;
    quietSamples = 0;
}

void Processor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    const juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    buffer.clear();
    if (n == 0 || preparedBlock == 0)
        return;

    Patch patch;
    for (size_t i = 0; i < raw.size(); ++i)
        patch.v[i] = raw[i]->load (std::memory_order_relaxed);

    juce::Optional<juce::AudioPlayHead::PositionInfo> position;
    if (auto* head = getPlayHead())
        position = head->getPosition();

    const auto hostBpm = position ? position->getBpm() : juce::nullopt;
    const bool hasTempo = hostBpm && *hostBpm > 1;
    const double tempoNow = hasTempo ? *hostBpm : (double) patch[tempo];
    hostHasTempo = hasTempo;
    bpm = tempoNow;

    const auto ppq = position ? position->getPpqPosition() : juce::nullopt;
    const bool hostPlaying = position && position->getIsPlaying() && ppq;

    const bool playing = clipPlaying && ! hum.isListening();
    if (playing && ! std::exchange (wasPlayingClip, playing) && ! hostPlaying)
        freeBeat = 0; // with the host stopped, Play starts at the top of the clip
    wasPlayingClip = playing;

    BeatSpan span { hostPlaying ? *ppq : freeBeat, tempoNow / 60 / sampleRate, false };
    placeHumStart (span, position, hostPlaying);
    span.jumped = std::abs (span.start - expectedBeat) > 0.01;

    keyboard.processNextMidiBuffer (midi, 0, n, true);

    // Hosts may send more than they announced, so work in pieces of the prepared size.
    for (int start = 0; start < n; start += preparedBlock)
    {
        const int count = juce::jmin (preparedBlock, n - start);
        incoming.clear();
        incoming.addEvents (midi, start, count, -start);
        processChunk (buffer, start, count, patch, span, hostPlaying);
        span.start += count * span.perSample;
        span.jumped = false;
    }

    expectedBeat = span.start;
    freeBeat = span.start;
    midi.clear();
    peak = juce::jmax (buffer.getMagnitude (0, n), peak.load() * 0.9f);
}

void Processor::processChunk (juce::AudioBuffer<float>& buffer, int start, int n, const Patch& patch, BeatSpan span, bool hostPlaying)
{
    {
        const juce::SpinLock::ScopedTryLockType l (clipLock);
        if (l.isLocked())
        {
            if (std::exchange (clipReplaced, false))
                player.flush (incoming, 0); // the new clip doesn't know when the old notes end
            player.process (&currentClip, wasPlayingClip, span, n, incoming);
            clipStep = wasPlayingClip ? std::fmod (span.start, currentClip.bars * 4.0) * 4 : -1.0;
        }
        else
        {
            player.flush (incoming, 0); // the clip is being replaced this instant
        }
    }

    notes.clear();
    arp.process (incoming, notes, span, n, hostPlaying, patch);

    // Asleep: no voice for longer than the longest echo, and the effects have died away.
    if (quietSamples > 2 * sampleRate && notes.isEmpty())
    {
        addClick (buffer, start, n, span);
        return;
    }

    oversampled.clear();
    auto* left = oversampled.getWritePointer (0);
    auto* right = oversampled.getWritePointer (1);
    const auto rate = (float) (sampleRate * factor);
    const float lfo1Length = lfoBeats (patch.choice (lfo1Rate)), lfo2Length = lfoBeats (patch.choice (lfo2Rate));

    auto next = notes.begin();
    for (int done = 0; done < n;)
    {
        for (; next != notes.end() && (*next).samplePosition <= done; ++next)
            synth.handle ((*next).getMessage(), patch);

        int end = juce::jmin (n, done + 32);
        if (next != notes.end())
            end = juce::jmin (end, (*next).samplePosition);

        const double beat = span.start + done * span.perSample;
        synth.render (left + done * factor, right + done * factor, (end - done) * factor, rate, patch,
                      lfoValue (patch.choice (lfo1Shape), beat, lfo1Length),
                      lfoValue (patch.choice (lfo2Shape), beat, lfo2Length));
        done = end;
    }

    if (const float amount = patch[fxDrive]; amount > 0.001f)
    {
        const float gain = 1 + amount * amount * 24, level = 1 / std::pow (gain, 0.6f);
        for (auto* channel : { left, right })
            for (int i = 0; i < n * factor; ++i)
                channel[i] = fastTanh (channel[i] * gain) * level;
    }

    for (int c = 0; c < 2; ++c)
    {
        auto* out = buffer.getWritePointer (c, start);
        if (factor == 2) decimators[c].process (oversampled.getReadPointer (c), out, n);
        else             juce::FloatVectorOperations::copy (out, oversampled.getReadPointer (c), n);
    }

    float* channels[] { buffer.getWritePointer (0, start), buffer.getWritePointer (1, start) };
    juce::AudioBuffer<float> piece (channels, 2, n);
    fx.process (piece, n, patch, bpm);
    quietSamples = synth.active() || piece.getMagnitude (0, n) > 1.0e-5f ? 0 : quietSamples + n;
    if (quietSamples > 2 * sampleRate)
        fx.reset(); // an echo hidden by its mix knob must not come back after the sleep
    addClick (buffer, start, n, span);
}

// Decides which moment of the recording is the first beat.
void Processor::placeHumStart (BeatSpan& span, const juce::Optional<juce::AudioPlayHead::PositionInfo>& position, bool hostPlaying)
{
    if (! hum.wantsBeat())
        return;

    double zero = span.start;
    if (hostPlaying) // sing along with the song: start at the next bar that leaves a beat to breathe
    {
        const auto signature = position->getTimeSignature();
        const double bar = signature ? signature->numerator * 4.0 / signature->denominator : 4.0;
        zero = position->getPpqPositionOfLastBarStart().orFallback (std::floor (span.start / bar) * bar);
        while (zero - span.start < 1)
            zero += bar;
    }
    else if (hum.clickEnabled())
    {
        span.start = clickOrigin = 0;
        zero = 4;
    }
    hum.setBeatZero (juce::Time::getMillisecondCounterHiRes() + (zero - span.start) / span.perSample / sampleRate * 1000,
                     bpm, hostPlaying || hum.clickEnabled());
    clickHz = hostPlaying || ! hum.clickEnabled() ? 0.0f : 2400.0f;
}

void Processor::addClick (juce::AudioBuffer<float>& buffer, int start, int n, const BeatSpan& span)
{
    if (! hum.isListening() || clickHz == 0)
    {
        clickLevel = 0;
        return;
    }
    const float decay = std::exp (-1.0f / (0.008f * (float) sampleRate));
    for (int i = 0; i < n; ++i)
    {
        const double beat = span.start + i * span.perSample - clickOrigin;
        if (std::floor (beat) != std::floor (beat - span.perSample))
        {
            clickLevel = 0.3f;
            clickPhase = 0;
            clickHz = std::fmod (std::floor (beat), 4.0) == 0 ? 3200.0f : 2400.0f;
        }
        const float x = std::sin (clickPhase * juce::MathConstants<float>::twoPi) * clickLevel;
        clickPhase = std::fmod (clickPhase + clickHz / (float) sampleRate, 1.0f);
        clickLevel *= decay;
        buffer.addSample (0, start + i, x);
        buffer.addSample (1, start + i, x);
    }
}

//==============================================================================
void Processor::loadPreset (int index)
{
    presetIndex = juce::jlimit (0, (int) presets().size() - 1, index);
    applyPreset (apvts, presets()[(size_t) presetIndex.load()]);
}

Clip Processor::clip() const
{
    const juce::SpinLock::ScopedLockType l (clipLock);
    return currentClip;
}

void Processor::setClip (Clip c)
{
    const juce::SpinLock::ScopedLockType l (clipLock);
    std::swap (currentClip, c); // the old notes are freed after the lock, not under it
    clipReplaced = true;
}

void Processor::nudge (int steps)
{
    setClip (moved (clip(), steps));
    hum.nudge (steps);
}

void Processor::getStateInformation (juce::MemoryBlock& block)
{
    auto state = apvts.copyState();
    state.setProperty ("preset", presetIndex.load(), nullptr);
    const auto s = hum.settings();
    juce::ValueTree h ("HUM");
    h.setProperty ("ais", s.ais, nullptr);
    h.setProperty ("style", (int) s.style, nullptr);
    h.setProperty ("direction", s.direction, nullptr);
    h.setProperty ("key", s.root, nullptr);
    h.setProperty ("scale", s.scale, nullptr);
    h.setProperty ("mic", s.mic, nullptr);
    h.setProperty ("click", s.click, nullptr);
    h.setProperty ("delay", s.delay, nullptr);
    if (const auto c = clip(); ! c.notes.empty())
        h.setProperty ("clip", c.toJson(), nullptr);
    state.removeChild (state.getChildWithName ("HUM"), nullptr);
    state.appendChild (h, nullptr);
    if (const auto xml = state.createXml())
        copyXmlToBinary (*xml, block);
}

void Processor::setStateInformation (const void* data, int size)
{
    const auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr || ! xml->hasTagName (apvts.state.getType()))
        return;

    auto state = juce::ValueTree::fromXml (*xml);
    presetIndex = juce::jlimit (0, (int) presets().size() - 1, (int) state["preset"]);
    if (const auto h = state.getChildWithName ("HUM"); h.isValid())
    {
        hum.cancel(); // a late answer must not replace the clip loaded here
        HumSettings s;
        // The first build saved one "provider": 0 to 2, or 3 for off.
        s.ais = (h.hasProperty ("ais") ? (int) h["ais"] : 1 << juce::jlimit (0, 3, (int) h["provider"])) & 7;
        s.style = (Style) juce::jlimit (0, 2, (int) h["style"]);
        s.direction = h["direction"].toString();
        s.root = juce::jlimit (-1, 11, (int) h["key"]);
        s.scale = juce::jlimit (-1, (int) scales().size(), (int) h["scale"]);
        s.mic = h["mic"].toString();
        s.click = h["click"];
        s.delay = juce::jlimit (0.0, 0.5, (double) h["delay"]);
        hum.setSettings (s);
        setClip (parseClip (h["clip"].toString()).value_or (Clip {}));
        state.removeChild (h, nullptr);
    }
    apvts.replaceState (state);
    hum.sendChangeMessage();
}

juce::AudioProcessorEditor* Processor::createEditor() { return new Editor (*this); }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new ghum::Processor(); }
