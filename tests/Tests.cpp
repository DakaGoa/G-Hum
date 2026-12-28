// GHumTests                  run every offline test
// GHumTests ui <folder>      save screenshots of the interface
// GHumTests ai <tools>       send a synthetic hum to claude, codex or gemini, or several: claude,codex
// GHumTests vst3 <path>      load the built plugin as a host would
// GHumTests wav <folder>     render every preset playing a short line
#include "PluginEditor.h"
#include "PluginProcessor.h"
#include <cstdlib>
#include <iostream>
#include <thread>

using namespace ghum;

static int failures = 0;
#define CHECK(condition, what) \
    do { if (! (condition)) { ++failures; std::cout << "  FAIL line " << __LINE__ << ": " << what << "\n"; } } while (false)

struct Sung { double step, length; int pitch; };

struct Singer
{
    float detuneCents = -35, vibratoCents = 30, scoop = 1.5f, breath = 0.01f;
    double timingMs = 20, latencyMs = 35;
    double sampleRate = 48000, bpm = 145;
};

// A crude voice: a few harmonics, a scoop into each note, vibrato, breath noise and loose timing.
static std::vector<float> sing (const std::vector<Sung>& notes, const Singer& s, double leadIn = 0.5)
{
    juce::Random random (7);
    const double stepSeconds = 15 / s.bpm;
    double end = 0;
    for (auto& n : notes) end = juce::jmax (end, (n.step + n.length) * stepSeconds);
    std::vector<float> out ((size_t) ((leadIn + end + 0.5) * s.sampleRate));
    for (auto& x : out) x = (random.nextFloat() * 2 - 1) * s.breath;

    for (auto& n : notes)
    {
        const double start = leadIn + n.step * stepSeconds + (s.latencyMs + (random.nextDouble() * 2 - 1) * s.timingMs) / 1000;
        const double length = n.length * stepSeconds * 0.92;
        double phase = 0;
        for (int i = 0; i < (int) (length * s.sampleRate); ++i)
        {
            const double t = i / s.sampleRate;
            const double pitch = n.pitch + s.detuneCents / 100 - s.scoop * std::exp (-t / 0.02)
                               + s.vibratoCents / 100 * std::sin (juce::MathConstants<double>::twoPi * 5.5 * t);
            phase += 440 * std::exp2 ((pitch - 69) / 12) / s.sampleRate;
            double x = 0;
            const double level[] { 1, 0.6, 0.35, 0.15, 0.08 };
            for (int h = 0; h < 5; ++h) x += level[h] * std::sin (juce::MathConstants<double>::twoPi * phase * (h + 1));
            const double env = juce::jmin (1.0, t / 0.02) * juce::jmin (1.0, (length - t) / 0.03);
            const auto at = (size_t) (start * s.sampleRate) + (size_t) i;
            if (at < out.size()) out[at] += (float) (x * env * 0.15);
        }
    }
    return out;
}

static juce::String show (const std::vector<Note>& notes)
{
    juce::String s;
    for (auto& n : notes) s << juce::MidiMessage::getMidiNoteName (n.pitch, true, true, 4) << "@" << n.step << "/" << n.length << " ";
    return s;
}

static const std::vector<Sung> motif { { 0, 2, 64 }, { 2, 2, 65 }, { 4, 4, 68 }, { 8, 2, 65 }, { 10, 2, 64 }, { 12, 4, 59 },
                                       { 16, 3, 64 }, { 19, 3, 65 }, { 22, 2, 68 }, { 24, 4, 71 }, { 28, 4, 64 } };

static void testHum()
{
    std::cout << "hum to notes\n";
    for (const int transpose : { -19, -12, 0, 7 })
        for (const double rate : { 44100.0, 48000.0 })
        {
            auto notes = motif;
            for (auto& n : notes) n.pitch += transpose;
            Singer s;
            s.sampleRate = rate;
            const auto audio = sing (notes, s);
            const auto found = analyseHum (audio.data(), (int) audio.size(), rate, 0.5);
            const auto q = quantise (found.notes, { s.bpm });
            const auto where = "transpose " + juce::String (transpose) + " at " + juce::String (rate) + ": " + show (q.clip.notes);
            CHECK (std::abs (found.tuningCents + 35) < 12, "tuning " << found.tuningCents << " " << where);
            CHECK (q.clip.notes.size() == notes.size(), "note count, " << where);
            CHECK (q.clip.bars == 2, "bars " << q.clip.bars);
            for (size_t i = 0; i < juce::jmin (notes.size(), q.clip.notes.size()); ++i)
            {
                CHECK (q.clip.notes[i].pitch == notes[i].pitch, "pitch of note " << i << ", " << where);
                CHECK (q.clip.notes[i].step == notes[i].step, "step of note " << i << ", " << where);
            }
            CHECK (q.clip.root == (64 + transpose) % 12 && q.clip.scale == 0, "key " << noteNames[q.clip.root] << " " << q.clip.scale << ", " << where);
        }

    const std::vector<Sung> repeated { { 0, 2, 60 }, { 2, 2, 60 }, { 4, 2, 60 }, { 6, 2, 60 }, { 8, 4, 61 }, { 12, 4, 60 } };
    const auto da = sing (repeated, {});
    const auto split = quantise (analyseHum (da.data(), (int) da.size(), 48000, 0.5).notes, { 145 });
    CHECK (split.clip.notes.size() == 6, "repeated notes: " << show (split.clip.notes));

    Singer wide;
    wide.vibratoCents = 80;
    wide.scoop = 4;
    const std::vector<Sung> slow { { 0, 8, 57 }, { 8, 8, 64 }, { 16, 16, 60 } };
    const auto wobbly = sing (slow, wide);
    const auto held = quantise (analyseHum (wobbly.data(), (int) wobbly.size(), 48000, 0.5).notes, { 145 });
    CHECK (held.clip.notes.size() == 3, "wide vibrato: " << show (held.clip.notes));

    const auto free = quantise (analyseHum (da.data(), (int) da.size(), 48000, 0).notes, { 145, true });
    CHECK (! free.clip.notes.empty() && free.clip.notes[0].step == 0, "without a click the first note is step 0");

    std::vector<float> nothing (48000 * 2, 0.0f);
    CHECK (analyseHum (nothing.data(), (int) nothing.size(), 48000, 0).notes.empty(), "silence");
    juce::Random random (3);
    for (auto& x : nothing) x = random.nextFloat() * 0.2f - 0.1f;
    CHECK (analyseHum (nothing.data(), (int) nothing.size(), 48000, 0).notes.size() <= 1, "noise makes notes");
    CHECK (analyseHum (nothing.data(), 10, 48000, 0).notes.empty(), "ten samples");
    CHECK (quantise ({}, {}).clip.notes.empty(), "nothing to quantise");

    // "Mm-mm-mm" on one pitch: the level only sags between the notes. Then the same through a very quiet microphone.
    Singer mm;
    mm.breath = 0.001f;
    auto soft = sing ({ { 0, 17, 60 } }, mm);
    const double stepLength = 48000 * 15 / 145.0;
    for (size_t i = 0; i < soft.size(); ++i)
        for (int n = 1; n < 4; ++n)
            if (const double away = std::abs ((double) i - 48000 * 0.535 - n * 4 * stepLength) / (48000 * 0.06); away < 1)
                soft[i] *= juce::Decibels::decibelsToGain ((float) (-2.5 * (1 + std::cos (away * juce::MathConstants<double>::pi))));
    for (const float gain : { 1.0f, 0.008f })
    {
        auto copy = soft;
        for (auto& v : copy) v *= gain;
        const auto notes = quantise (analyseHum (copy.data(), (int) copy.size(), 48000, 0.5).notes, { 145 }).clip.notes;
        CHECK (notes.size() == 4 && notes[1].step == 4 && notes[2].step == 8 && notes[3].step == 12, "soft repeats at gain " << gain << ": " << show (notes));
    }

    std::vector<float> clicks (48000 * 3, 0.0f);
    for (size_t i = 0; i < clicks.size(); ++i)
    {
        const double t = std::fmod ((double) i / 48000, 60 / 145.0);
        clicks[i] = (float) (0.2 * std::sin (juce::MathConstants<double>::twoPi * 1500 * t) * std::exp (-t / 0.01));
    }
    CHECK (analyseHum (clicks.data(), (int) clicks.size(), 48000, 0).notes.empty(), "the metronome makes notes");

    const float sixteenth = 15 / 145.0f;
    const auto crowded = quantise ({ { 0, sixteenth, 60, 0.9f }, { 3.6f * sixteenth, sixteenth, 62, 0.9f }, { 4.4f * sixteenth, sixteenth, 64, 0.9f }, { 8 * sixteenth, sixteenth, 65, 0.9f } }, { 145 });
    CHECK (crowded.clip.notes.size() == 4, "a quick note was dropped: " << show (crowded.clip.notes));

    const std::vector<RawNote> shout { { 0, 0.2f, 60, 0.95f }, { 0.5f, 0.2f, 62, 0 } };
    CHECK (quantise (shout, {}).clip.notes.size() == 2, "shout");
    auto quiet = sing ({ { 0, 1, 64 }, { 4, 8, 60 }, { 14, 8, 62 }, { 24, 8, 65 }, { 34, 8, 60 }, { 44, 8, 62 } }, [] { Singer s; s.breath = 0.00002f; return s; }());
    for (size_t i = 0; i < quiet.size(); ++i) quiet[i] *= i < (size_t) (48000 * (0.5 + 2.5 * 15 / 145.0)) ? 4.0f : 0.048f;
    for (const auto& n : quantise (analyseHum (quiet.data(), (int) quiet.size(), 48000, 0.5).notes, { 145 }).clip.notes)
        CHECK (n.velocity >= 30, "a note after a shout has velocity " << n.velocity);
}

static void testReplies()
{
    std::cout << "reading AI replies\n";
    const auto good = parseClip ("Here you go:\n```json\n{\"title\":\"A {b} \\\" c\",\"key\":\"Bb\",\"scale\":\"phrygian\",\"bars\":2,"
                                 "\"notes\":[{\"step\":4,\"length\":1,\"pitch\":60,\"velocity\":100},{\"step\":0,\"length\":2.5,\"pitch\":58}]}\n```\nEnjoy {x}");
    CHECK (good && good->notes.size() == 2 && good->notes[0].step == 0 && good->notes[0].velocity == 100 && good->root == 10 && good->scale == 1 && good->bars == 2, "fenced reply");
    const auto wild = parseClip (R"({"notes":[{"step":-1,"length":1,"pitch":60},{"step":3,"length":1,"pitch":400},{"step":1e99,"length":1,"pitch":60},
                                     {"step":"x","length":1,"pitch":60},{"step":40,"length":9999,"pitch":61,"velocity":900}],"bars":1e12})");
    CHECK (wild && wild->notes.size() == 1 && wild->bars == maxBars && wild->notes[0].velocity == 127 && wild->notes[0].length <= maxBars * 16, "wild values");
    const auto shortBars = parseClip (R"({"notes":[{"step":40,"length":1,"pitch":61}],"bars":1})");
    CHECK (shortBars && shortBars->bars == 3, "bars too few for the notes");
    for (auto* bad : { "", "no", "{", "{}", "{\"notes\":[]}", "{\"notes\":5}", "[1,2]", "{\"notes\":[1,null,{}]}", "}{" })
        CHECK (! parseClip (bad), "accepted: " << bad);
    CHECK (parseClip (good->toJson())->notes.size() == 2, "clip round trip");
    const auto tied = parseClip (R"({"bars":1,"notes":[{"step":0,"length":1.25,"pitch":64},{"step":1,"length":2,"pitch":64},{"step":1,"length":1,"pitch":60},{"step":4,"length":1,"pitch":64},{"step":4,"length":2,"pitch":64}]})");
    CHECK (tied && show (tied->notes) == "E4@0/1 E4@1/2 C4@1/1 E4@4/2 ", "overlaps on one pitch: " << (tied ? show (tied->notes) : juce::String ("nothing")));

    juce::MemoryOutputStream stream;
    CHECK (good->toMidiFile (145).writeTo (stream), "write MIDI");
    juce::MemoryInputStream in (stream.getData(), stream.getDataSize(), false);
    juce::MidiFile file;
    CHECK (file.readFrom (in) && file.getNumTracks() == 1, "read MIDI");
    int on = 0;
    for (auto* e : *file.getTrack (0)) on += e->message.isNoteOn();
    CHECK (on == 2 && std::abs (file.getTrack (0)->getEndTime() - 2 * 4 * 960) < 1, "MIDI notes and length " << file.getTrack (0)->getEndTime());
}

//==============================================================================
// Power outside the harmonics of `hz` relative to the total, in dB.
static double aliasing (int wave, bool sync)
{
    constexpr int order = 15, size = 1 << order;
    const float inc = 1037.0f / size * 1.0f; // an exact bin, prime, so aliases fall between harmonics
    Osc master, osc;
    std::vector<float> data (2 * size);
    for (int i = -100; i < size; ++i)
    {
        master.next (saw, inc, 0.5f, -1);
        const float x = sync ? osc.next (wave, inc * 2.37f, 0.4f, master.wrapTime) : osc.next (wave, inc, 0.4f, -1);
        if (i >= 0) data[(size_t) i] = x;
    }
    juce::dsp::FFT fft (order);
    fft.performFrequencyOnlyForwardTransform (data.data());
    double harmonic = 0, other = 0;
    for (int bin = 1; bin < size * 20 / 96; ++bin) // the audible part at 96 kHz
        (bin % 1037 == 0 ? harmonic : other) += juce::square ((double) data[(size_t) bin]);
    return 10 * std::log10 (other / harmonic + 1.0e-20);
}

static void render (Processor& p, juce::AudioBuffer<float>& out, const std::vector<std::pair<int, juce::MidiMessage>>& events, int block)
{
    for (int start = 0; start < out.getNumSamples(); start += block)
    {
        const int n = juce::jmin (block, out.getNumSamples() - start);
        float* channels[] { out.getWritePointer (0, start), out.getWritePointer (1, start) };
        juce::AudioBuffer<float> piece (channels, 2, n);
        juce::MidiBuffer midi;
        for (auto& [at, m] : events)
            if (at >= start && at < start + n) midi.addEvent (m, at - start);
        p.processBlock (piece, midi);
    }
}

// Loudest 200 ms, in dBFS: how loud a sound feels when it is played, however short it is.
static float loudness (const juce::AudioBuffer<float>& b, int length, double rate)
{
    const int window = (int) (rate * 0.2);
    float best = 0;
    for (int at = 0; at + window <= length; at += window / 4)
        best = juce::jmax (best, b.getRMSLevel (0, at, window), b.getRMSLevel (1, at, window));
    return juce::Decibels::gainToDecibels (best);
}

static bool finite (const juce::AudioBuffer<float>& b)
{
    for (int c = 0; c < b.getNumChannels(); ++c)
        for (int i = 0; i < b.getNumSamples(); ++i)
            if (! std::isfinite (b.getSample (c, i))) return false;
    return true;
}

static void set (Processor& p, int param, float value)
{
    auto* parameter = p.apvts.getParameter (paramDefs()[(size_t) param].id);
    parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
}

static void testSynth()
{
    std::cout << "synth\n";
    for (int wave = saw; wave <= pulse; ++wave)
        for (bool sync : { false, true })
        {
            const double db = aliasing (wave, sync);
            std::cout << "  aliasing " << (wave == saw ? "saw" : "pulse") << (sync ? " synced " : " ") << juce::String (db, 1) << " dB\n";
            CHECK (db < -40, "aliasing " << db);
        }

    auto plugin = std::make_unique<Processor>();
    auto& p = *plugin;
    using M = juce::MidiMessage;

    // Tuning, at each sample rate and through the decimator.
    for (const double rate : { 44100.0, 48000.0, 96000.0 })
    {
        applyPreset (p.apvts, { "Init", { { level2, 0 }, { cutoff, 3000 }, { envAmount, 0 }, { delayMix, 0 }, { reverbMix, 0 } }, nullptr });
        p.prepareToPlay (rate, 512);
        juce::AudioBuffer<float> out (2, (int) rate);
        render (p, out, { { 0, M::noteOn (1, 69, (juce::uint8) 100) } }, 512);
        const float pitch = livePitch (out.getReadPointer (0), out.getNumSamples(), rate);
        CHECK (std::abs (pitch - 69) < 0.05f, "A4 plays at " << pitch << " at " << rate);
    }

    std::cout << "  preset levels (peak / loudest 200 ms, dBFS, master)\n";
    for (const double rate : { 44100.0, 96000.0 })
        for (int i = 0; i < (int) presets().size(); ++i)
        {
            p.loadPreset (i);
            p.prepareToPlay (rate, 480);
            juce::AudioBuffer<float> out (2, (int) (rate * 14));
            const int note = juce::String (presets()[(size_t) i].name).contains ("Bass") ? 33 : 64;
            const int off = (int) (rate * 3);
            render (p, out, { { 10, M::noteOn (1, note, (juce::uint8) 100) }, { 20, M::noteOn (1, note + 7, (juce::uint8) 100) },
                              { off, M::noteOff (1, note) }, { off, M::noteOff (1, note + 7) } }, 480);
            const juce::String name = presets()[(size_t) i].name;
            const float peak = out.getMagnitude (0, off), tail = out.getMagnitude ((int) (rate * 13.5), (int) (rate * 0.5));
            const float loud = loudness (out, off, rate);
            if (rate < 50000)
                std::cout << "    " << name.paddedRight (' ', 18) << juce::String (juce::Decibels::gainToDecibels (peak), 1) << " / " << juce::String (loud, 1) << "   " << p.apvts.getRawParameterValue ("master")->load() << "\n";
            CHECK (finite (out), name << " is not finite");
            CHECK (peak < 1.0f && std::abs (loud + 15) < 2.5f, name << " level: peak " << peak << ", loudness " << loud);
            double mean = 0;
            for (int s = off / 2; s < off; ++s) mean += out.getSample (0, s) / (off / 2.0);
            CHECK (std::abs (mean) < 0.01, name << " has a DC offset of " << mean);
            CHECK (tail < 0.02f, name << " still sounds after 10 s: " << tail);
        }

    // Extremes of every parameter with awkward block sizes.
    juce::Random random (11);
    for (int round = 0; round < 60; ++round)
    {
        for (int i = 0; i < numParams; ++i)
        {
            const float choice = random.nextFloat();
            p.apvts.getParameter (paramDefs()[(size_t) i].id)->setValueNotifyingHost (choice < 0.3f ? 0.0f : choice > 0.7f ? 1.0f : random.nextFloat());
        }
        p.prepareToPlay (round % 2 == 0 ? 44100 : 192000, 64);
        juce::AudioBuffer<float> out (2, 20000);
        std::vector<std::pair<int, M>> events;
        for (int e = 0; e < 40; ++e)
        {
            const int at = random.nextInt (20000), note = random.nextInt (128);
            events.push_back ({ at, random.nextBool() ? M::noteOn (1, note, (juce::uint8) (1 + random.nextInt (127))) : random.nextInt (5) == 0 ? M::pitchWheel (1, random.nextInt (16384)) : M::noteOff (1, note) });
        }
        render (p, out, events, 1 + random.nextInt (200)); // sometimes larger than announced
        CHECK (finite (out) && out.getMagnitude (0, 20000) <= 1.0f, "random patch " << round << ", peak " << out.getMagnitude (0, 20000));
    }

    // Heaviest realistic patch.
    p.loadPreset (8);
    set (p, unison, 7);
    p.prepareToPlay (48000, 256);
    juce::AudioBuffer<float> out (2, 48000 * 4);
    std::vector<std::pair<int, M>> chord;
    for (int i = 0; i < 8; ++i) chord.push_back ({ 0, M::noteOn (1, 48 + i * 3, (juce::uint8) 100) });
    const auto began = juce::Time::getMillisecondCounterHiRes();
    render (p, out, chord, 256);
    std::cout << "  CPU with 8 notes of 7 voices: " << juce::String ((juce::Time::getMillisecondCounterHiRes() - began) / 40, 1) << "% of one core\n";
}

static void testTiming()
{
    std::cout << "arp and clip timing\n";
    // Clip: 120 BPM at 48 kHz gives 6000 samples per step.
    Clip clip;
    clip.notes = { { 0, 1, 60, 100 }, { 3, 2, 62, 100 }, { 15, 4, 64, 100 } };
    ClipPlayer player;
    std::vector<std::pair<int, juce::MidiMessage>> events;
    int position = 0;
    juce::Random random (5);
    while (position < 96000 * 3)
    {
        const int n = 1 + random.nextInt (700);
        juce::MidiBuffer midi;
        player.process (&clip, true, { position / 24000.0, 1 / 24000.0, position == 0 }, n, midi);
        for (auto m : midi) events.push_back ({ position + m.samplePosition, m.getMessage() });
        position += n;
    }
    int on = 0, off = 0;
    for (auto& [at, m] : events)
    {
        on += m.isNoteOn();
        off += m.isNoteOff();
        if (m.isNoteOn())
        {
            const int expected = m.getNoteNumber() == 60 ? 0 : m.getNoteNumber() == 62 ? 3 : 15;
            CHECK ((at - expected * 6000 + 1 + 96000) % 96000 <= 2, "clip note " << m.getNoteNumber() << " at " << at);
        }
    }
    CHECK (on >= 9 && on - off <= 1, "clip note on/off " << on << "/" << off);

    // Arp: 1/16 at 120 BPM, one held note.
    Patch patch;
    for (size_t i = 0; i < numParams; ++i) patch.v[i] = paramDefs()[i].def;
    patch.v[arpMode] = arpUp;
    patch.v[arpOct] = 2;
    patch.v[step1 + 2] = stepRest;
    patch.v[step1 + 4] = stepSlide;
    Arp arp;
    events.clear();
    for (position = 0; position < 48000 * 2;)
    {
        const int n = 1 + random.nextInt (700);
        juce::MidiBuffer in, midi;
        if (position == 0) in.addEvent (juce::MidiMessage::noteOn (1, 50, (juce::uint8) 100), 0);
        if (position < 90000 && position + n >= 90000) in.addEvent (juce::MidiMessage::noteOff (1, 50), 90000 - position - 1 < 0 ? 0 : 90000 - position - 1);
        arp.process (in, midi, { position / 24000.0, 1 / 24000.0, false }, n, false, patch);
        for (auto m : midi) events.push_back ({ position + m.samplePosition, m.getMessage() });
        position += n;
    }
    on = off = 0;
    for (auto& [at, m] : events)
    {
        if (m.isNoteOn())
        {
            CHECK (at % 6000 <= 1 || at % 6000 >= 5999, "arp note at " << at);
            CHECK (juce::roundToInt (at / 6000.0) != 2, "played a rest");
        }
        on += m.isNoteOn();
        off += m.isNoteOff();
    }
    CHECK (on == 14 && off == on, "arp note on/off " << on << "/" << off); // 15 steps, one rest

    // A key held since before the host started: the arp moves onto the song's grid.
    arp.reset();
    patch.v[step1 + 2] = stepOn;
    juce::MidiBuffer key, sound;
    key.addEvent (juce::MidiMessage::noteOn (1, 50, (juce::uint8) 100), 0);
    arp.process (key, sound, { 0.1, 1 / 24000.0, false }, 6000, false, patch);
    sound.clear();
    arp.process ({}, sound, { 8, 1 / 24000.0, true }, 24000, true, patch);
    on = 0;
    for (auto m : sound)
        if (m.getMessage().isNoteOn())
        {
            ++on;
            CHECK (m.samplePosition % 6000 <= 1, "arp off the song's grid at " << m.samplePosition / 6000.0);
        }
    CHECK (on == 4, "arp notes in one beat: " << on);
}

// Level of the last half second after `seconds` of playing.
static float playFor (Processor& p, double seconds, const std::vector<std::pair<int, juce::MidiMessage>>& events = {})
{
    juce::AudioBuffer<float> out (2, (int) (48000 * seconds));
    render (p, out, events, 512);
    return out.getMagnitude (out.getNumSamples() - 24000, 24000);
}

static void testHangingNotes()
{
    std::cout << "hanging notes and silence\n";
    using M = juce::MidiMessage;
    const Preset organ { "Organ", { { ampS, 1 }, { ampR, 0.05f }, { delayMix, 0 }, { reverbMix, 0 } }, nullptr };
    {
        Processor p;
        p.prepareToPlay (48000, 512);
        applyPreset (p.apvts, organ);
        Clip draft, final;
        draft.notes = { { 0, 8, 60, 100 } };
        final.notes = { { 0, 1, 72, 100 } };
        p.setClip (draft);
        p.clipPlaying = true;
        playFor (p, 0.6);
        p.setClip (final); // as when the AI answers
        const float level = playFor (p, 3 * 240.0 / 145 - 0.6); // ends with the bar, long after its only note
        CHECK (level < 0.001f, "a note of the old clip still sounds: " << level);
    }
    for (const int mode : { poly, legato })
    {
        Processor p;
        p.prepareToPlay (48000, 512);
        applyPreset (p.apvts, organ);
        set (p, voiceMode, (float) mode);
        playFor (p, 0.6, { { 0, M::noteOn (1, 60, (juce::uint8) 100) } });
        set (p, arpMode, arpUp);
        const float level = playFor (p, 3, { { 100, M::noteOff (1, 60) } });
        CHECK (level < 0.001f, "a key held while the arp came on still sounds: " << level);

        // Silence costs next to nothing, and the synth wakes from it.
        set (p, arpMode, arpOff);
        const auto began = juce::Time::getMillisecondCounterHiRes();
        const float silence = playFor (p, 10);
        std::cout << "  CPU when silent: " << juce::String ((juce::Time::getMillisecondCounterHiRes() - began) / 100, 2) << "% of one core\n";
        CHECK (silence == 0, "silence is not silent: " << silence);
        const float awake = playFor (p, 0.6, { { 0, M::noteOn (1, 60, (juce::uint8) 100) } });
        CHECK (awake > 0.05f, "still asleep after a note: " << awake);
    }

    // An echo that was turned down when the synth fell asleep is gone, not waiting.
    Processor p;
    p.prepareToPlay (48000, 512);
    applyPreset (p.apvts, organ);
    set (p, delayFeedback, 0.9f);
    playFor (p, 0.6, { { 0, M::noteOn (1, 60, (juce::uint8) 100) }, { 20000, M::noteOff (1, 60) } });
    playFor (p, 5);
    set (p, delayMix, 1);
    std::vector<std::pair<int, juce::MidiMessage>> wheel;
    for (int at = 0; at < 48000; at += 256) wheel.push_back ({ at, M::controllerEvent (1, 1, 0) });
    const float echo = playFor (p, 1, wheel);
    CHECK (echo < 0.001f, "an old echo came back: " << echo);
}

// The AIs are played by a function here: `answers` says who delivers, `combines` whether the last step works.
static void testTeam()
{
    std::cout << "several AIs together\n";
    for (int ais = 1; ais < 8; ++ais)
        for (int answers = 0; answers < 8; ++answers)
            for (const bool combines : { true, false })
            {
                std::atomic<int> asked { 0 }, combined { 0 };
                std::atomic<bool> order { true };
                const auto ask = [&] (Provider p, const AiRequest& r) -> AiReply
                {
                    Clip c;
                    c.notes = { { 0, 1, 60 + (int) p, 100 } };
                    if (! r.takes.empty())
                    {
                        ++combined;
                        const int came = ais & answers;
                        if ((only (p) & came) == 0 || only (p) != (came & -came) || (int) r.takes.size() != juce::countNumberOfBits ((juce::uint32) came)) order = false;
                        c.notes[0].pitch = 99;
                        return combines ? AiReply { c, {} } : AiReply { {}, "no" };
                    }
                    asked |= only (p);
                    return answers & only (p) ? AiReply { c, {} } : AiReply { {}, providerName (p) + " failed." };
                };
                const auto reply = askTogether ({}, ais, ask, [] (Provider, int) {});
                const int came = ais & answers, count = juce::countNumberOfBits ((juce::uint32) came);
                const auto where = "chosen " + juce::String (ais) + ", answering " + juce::String (answers) + ", combines " + juce::String ((int) combines) + ": " + reply.error;
                CHECK (asked == ais && order, "asked " << asked << ", " << where);
                CHECK (combined == (count > 1 ? 1 : 0), "combined " << combined << " times, " << where);
                CHECK (reply.clip.has_value() == (came != 0), "clip, " << where);
                CHECK (reply.by == (count > 1 && combines ? came : came & -came), "by " << namesOf (reply.by) << ", " << where);
                CHECK (! reply.clip || (reply.clip->notes[0].pitch == 99) == (count > 1 && combines), "which take, " << where);
                CHECK (reply.error.isEmpty() == (came == ais && (count == 1 || combines)), "error text, " << where);
            }
    for (const bool same : { true, false })
    {
        int calls = 0;
        juce::CriticalSection counting;
        const auto reply = askTogether ({}, 7, [&] (Provider p, const AiRequest&) -> AiReply
        {
            const juce::ScopedLock l (counting);
            ++calls;
            Clip c;
            c.notes = { { 0, 1, 60, 80 + (int) p }, { 4, same || p != Provider::codex ? 2.0 : 3.0, 62, 100 } };
            return { c, {} };
        }, [] (Provider, int) {});
        CHECK (calls == (same ? 3 : 4) && reply.by == 7, "takes " << (same ? "alike" : "different") << ": " << calls << " requests, by " << namesOf (reply.by));
    }
    CHECK (namesOf (1) == "Claude" && namesOf (6) == "Codex and Gemini" && namesOf (7) == "Claude, Codex and Gemini", namesOf (7));

    AiRequest r;
    CHECK (! buildPrompt (r).contains ("TAKES"), "takes in a first request");
    r.takes.resize (2);
    r.takes[1].notes = { { 3, 1, 77, 90 } };
    CHECK (buildPrompt (r).contains ("TAKES: 2") && buildPrompt (r).contains (r.takes[1].toJson()), "takes missing from the prompt");
}

// A pretend gemini.cmd, the way npm installs it, first on the PATH.
struct FakeTool
{
    const juce::File folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("G-Hum test " + juce::Uuid().toString()),
                     before = juce::File::getCurrentWorkingDirectory();
    const juce::String path = juce::SystemStats::getEnvironmentVariable ("PATH", {});
    const juce::String answer = R"(echo {"title":"Fake","key":"E","scale":"Phrygian","bars":1,"notes":[{"step":0,"length":1,"pitch":64,"velocity":100}]})";

    FakeTool()
    {
        folder.createDirectory();
        _putenv_s ("PATH", (folder.getFullPathName() + ";" + path).toRawUTF8());
    }
    ~FakeTool()
    {
        before.setAsCurrentWorkingDirectory();
        _putenv_s ("PATH", path.toRawUTF8());
        folder.deleteRecursively();
    }
    void does (const juce::String& script) const { folder.getChildFile ("gemini.cmd").replaceWithText ("@echo off\r\n" + script + "\r\n"); }
};

static void testTools()
{
    std::cout << "starting an AI tool\n";
    const FakeTool tool;
    AiRequest r;
    r.direction = "dark & \"heavy\" %PATH%";

    tool.does ("more > \"%~dp0stdin.txt\"\r\n" + tool.answer);
    auto reply = askAi (Provider::gemini, r, {});
    CHECK (reply.clip && reply.clip->title == "Fake", "no answer: " << reply.error);
    CHECK (tool.folder.getChildFile ("stdin.txt").loadFileAsString().contains (r.direction), "the prompt changed on its way");

    // Windows looks for "cmd.exe" in the DAW's current folder before its own.
    juce::File::getSpecialLocation (juce::File::windowsSystemDirectory).getChildFile ("whoami.exe").copyFileTo (tool.folder.getChildFile ("cmd.exe"));
    tool.folder.setAsCurrentWorkingDirectory();
    _putenv_s ("NoDefaultCurrentDirectoryInExePath", "");
    reply = askAi (Provider::gemini, r, {});
    CHECK (reply.clip, "ran a cmd.exe from the current folder: " << reply.error);

    tool.does ("echo Please sign in first. 1>&2\r\nexit /b 41");
    reply = askAi (Provider::gemini, r, {});
    CHECK (reply.error == "Gemini failed: Please sign in first.", "error text: " << reply.error);

    tool.does ("ping -n 20 127.0.0.1 >nul");
    const auto began = juce::Time::getMillisecondCounter();
    reply = askAi (Provider::gemini, r, [began] { return juce::Time::getMillisecondCounter() - began > 300; });
    CHECK (! reply.clip && juce::Time::getMillisecondCounter() - began < 4000, "stopping took too long");

    Processor p;
    auto s = p.hum.settings();
    s.ais = only (Provider::gemini);
    p.hum.setSettings (s);
    const auto ask = [&]
    {
        p.hum.transcribe (sing (motif, {}), 48000, 0.5, false, 145);
        while (p.hum.state() == HumState::analysing) juce::Thread::sleep (5);
        CHECK (p.hum.state() == HumState::asking, "not asking: " << p.hum.status());
    };
    ask();
    p.hum.cancel();
    CHECK (p.hum.state() == HumState::idle && p.hum.status() == "Cancelled.", "status after Cancel: " << p.hum.status());

    // Loading a project while the AI is still thinking.
    tool.does ("ping -n 2 127.0.0.1 >nul\r\n" + tool.answer);
    Processor other;
    Clip saved;
    saved.title = "Saved";
    saved.notes = { { 0, 4, 50, 100 } };
    other.setClip (saved);
    juce::MemoryBlock state;
    other.getStateInformation (state);
    ask();
    p.setStateInformation (state.getData(), (int) state.getSize());
    p.hum.waitUntilDone (20000);
    CHECK (p.clip().title == "Saved", "the late answer replaced the loaded clip with " << p.clip().title);
}

// A microphone made of code. Only its second input hears anything, and it hears late.
struct FakeMicrophone : juce::AudioIODevice
{
    static constexpr int block = 480, latency = 7200; // 150 ms
    juce::AudioIODeviceCallback* listener = nullptr;
    bool opened = false;

    FakeMicrophone() : AudioIODevice ("Desk mic", "Fake") {}
    juce::StringArray getOutputChannelNames() override { return {}; }
    juce::StringArray getInputChannelNames() override { return { "1", "2" }; }
    juce::Array<double> getAvailableSampleRates() override { return { 48000.0 }; }
    juce::Array<int> getAvailableBufferSizes() override { return { block }; }
    int getDefaultBufferSize() override { return block; }
    juce::String open (const juce::BigInteger& in, const juce::BigInteger&, double, int) override { inputs = in; opened = true; return {}; }
    void close() override { stop(); opened = false; }
    bool isOpen() override { return opened; }
    void start (juce::AudioIODeviceCallback* c) override { listener = c; if (c != nullptr) c->audioDeviceAboutToStart (this); }
    void stop() override { if (auto* c = std::exchange (listener, nullptr)) c->audioDeviceStopped(); }
    bool isPlaying() override { return listener != nullptr; }
    juce::String getLastError() override { return {}; }
    int getCurrentBufferSizeSamples() override { return block; }
    double getCurrentSampleRate() override { return 48000; }
    int getCurrentBitDepth() override { return 32; }
    juce::BigInteger getActiveOutputChannels() const override { return {}; }
    juce::BigInteger getActiveInputChannels() const override { return inputs; }
    int getOutputLatencyInSamples() override { return 0; }
    int getInputLatencyInSamples() override { return latency; }

    void hear (const float* samples)
    {
        const float nothing[block] {};
        const float* channels[] { nothing, samples };
        if (listener != nullptr)
            listener->audioDeviceIOCallbackWithContext (channels, juce::jmin (2, inputs.countNumberOfSetBits()), nullptr, 0, block, {});
    }

private:
    juce::BigInteger inputs;
};

struct FakeMicrophones : juce::AudioDeviceManager
{
    struct Type : juce::AudioIODeviceType
    {
        Type() : AudioIODeviceType ("Fake") {}
        void scanForDevices() override {}
        juce::StringArray getDeviceNames (bool input) const override { return input ? juce::StringArray { "Desk mic" } : juce::StringArray(); }
        int getDefaultDeviceIndex (bool input) const override { return input ? 0 : -1; }
        int getIndexOfDevice (juce::AudioIODevice* d, bool input) const override { return d != nullptr && input ? 0 : -1; }
        bool hasSeparateInputsAndOutputs() const override { return true; }
        juce::AudioIODevice* createDevice (const juce::String&, const juce::String&) override { return new FakeMicrophone(); }
    };
    void createAudioDeviceTypes (juce::OwnedArray<juce::AudioIODeviceType>& types) override { types.add (new Type()); }
};

namespace ghum
{
struct HumTester
{
    static void plugIn (HumSession& h) { h.devices = std::make_unique<FakeMicrophones>(); }
    static FakeMicrophone* microphone (HumSession& h) { return dynamic_cast<FakeMicrophone*> (h.devices->getCurrentAudioDevice()); }
    static void waitLonger (HumSession& h, double ms) { h.beatZeroMs = h.beatZeroMs - ms; }
};
}

struct FakeSong : juce::AudioPlayHead
{
    double beat = 0;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo info;
        info.setBpm (145.0);
        info.setPpqPosition (beat);
        info.setIsPlaying (true);
        return info;
    }
};

// The whole way round, in real time: the plugin gives the beat, someone hums on it, the notes must land on it.
static void testMicrophone()
{
    std::cout << "count-in, microphone and beat\n";
    for (const bool song : { false, true })
    {
        Processor p;
        p.prepareToPlay (48000, FakeMicrophone::block);
        HumTester::plugIn (p.hum);
        auto s = p.hum.settings();
        s.ais = 0;
        s.mic = "Desk mic";
        p.hum.setSettings (s);
        FakeSong playhead;
        playhead.beat = 3.2; // the next bar is too close, so recording starts at beat 8
        if (song) p.setPlayHead (&playhead);
        p.hum.startListening();
        CHECK (p.hum.isListening(), "not listening: " << p.hum.status());
        if (! p.hum.isListening()) return;

        constexpr double samplesPerBeat = 48000 * 60 / 145.0;
        const int length = (int) (samplesPerBeat * (song ? 12 - 3.2 : 8)) + 4000;
        std::vector<float> room ((size_t) (length + 48000)); // what the microphone's membrane feels, sample by sample
        const auto hum = [&room] (int from)
        {
            for (int i = 0; i < 9000; ++i)
                for (int h = 1; h < 5; ++h)
                    room[(size_t) (from + i)] += 0.1f / (float) h * (float) std::sin (juce::MathConstants<double>::twoPi * 220 * h * i / 48000);
        };
        if (song)
            for (int beat = 8; beat < 12; ++beat) hum ((int) ((beat - 3.2) * samplesPerBeat));

        const double began = juce::Time::getMillisecondCounterHiRes();
        int lastClick = -48000;
        for (int at = 0; at < length; at += FakeMicrophone::block)
        {
            while (juce::Time::getMillisecondCounterHiRes() < began + at / 48.0) std::this_thread::yield();
            juce::AudioBuffer<float> out (2, FakeMicrophone::block);
            juce::MidiBuffer midi;
            p.processBlock (out, midi);
            playhead.beat += FakeMicrophone::block / samplesPerBeat;
            for (int i = 0; i < FakeMicrophone::block && ! song; ++i)
                if (std::abs (out.getSample (0, i)) > 0.1f && at + i - lastClick > 9600)
                    hum (lastClick = at + i);
            float late[FakeMicrophone::block] {};
            for (int i = 0; i < FakeMicrophone::block; ++i)
                if (at + i >= FakeMicrophone::latency) late[i] = room[(size_t) (at + i - FakeMicrophone::latency)];
            HumTester::microphone (p.hum)->hear (late);
        }
        p.hum.finishListening();
        p.hum.waitUntilDone (20000);
        const auto notes = p.clip().notes;
        bool onBeat = notes.size() == 4;
        for (size_t i = 0; i < notes.size() && onBeat; ++i) onBeat = notes[i].step == 4.0 * (double) i && notes[i].pitch == 57;
        CHECK (onBeat, (song ? "with a song: " : "with the click: ") << show (notes) << " " << p.hum.status());

        // It stops by itself when the clip is full.
        p.setPlayHead (nullptr);
        p.hum.startListening();
        juce::AudioBuffer<float> out (2, FakeMicrophone::block);
        juce::MidiBuffer midi;
        p.processBlock (out, midi);
        HumTester::waitLonger (p.hum, 20000);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (250);
        CHECK (p.hum.isListening(), "stopped before the clip was full");
        HumTester::waitLonger (p.hum, 9000);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (250);
        CHECK (! p.hum.isListening(), "still recording after 16 bars");

        s.mic = "Unplugged";
        p.hum.setSettings (s);
        p.hum.startListening();
        CHECK (! p.hum.isListening() && p.hum.status().startsWith ("Unplugged isn't connected"), "recorded from another microphone: " << p.hum.status());
    }
}

// Delay the plugin can't know about: one press per 1/16, once.
static void testNudge()
{
    std::cout << "late hums\n";
    for (const auto [latency, presses] : { std::pair (35.0, 0), std::pair (80.0, 1), std::pair (200.0, 2) })
    {
        Singer late;
        late.latencyMs = latency;
        const auto audio = sing (motif, late);
        Processor p;
        auto s = p.hum.settings();
        s.ais = 0;
        p.hum.setSettings (s);
        const auto right = [&]
        {
            const auto c = p.clip();
            if (c.bars != 2 || c.notes.size() != motif.size()) return false;
            for (size_t i = 0; i < motif.size(); ++i) if (c.notes[i].step != motif[i].step) return false;
            for (const auto& f : p.hum.traceInSteps()) if (f.pitch >= 0) return std::abs (f.time) < 1; // the drawn voice starts with the first note
            return false;
        };
        const auto take = [&] { p.hum.transcribe (audio, 48000, 0.5, false, 145); p.hum.waitUntilDone (20000); };
        take();
        for (int i = 0; i < presses; ++i)
        {
            CHECK (! right(), latency << " ms is right after " << i << " presses");
            p.nudge (-1);
        }
        CHECK (right(), latency << " ms after nudging: " << show (p.clip().notes) << p.clip().bars << " bars");
        take();
        CHECK (right(), latency << " ms, second take: " << show (p.clip().notes));

        juce::MemoryBlock state;
        p.getStateInformation (state);
        Processor q;
        q.setStateInformation (state.getData(), (int) state.getSize());
        CHECK (std::abs (q.hum.settings().delay - presses * 15 / 145.0) < 1.0e-6, "delay after reload: " << q.hum.settings().delay);
    }
    Clip c;
    c.notes = { { 0, 1, 60, 100 }, { 15, 1, 62, 100 } };
    CHECK (show (moved (c, -1).notes) == "D4@14/1 C4@15/1 " && show (moved (c, 1).notes) == "D4@0/1 C4@1/1 ", "round the loop: " << show (moved (c, -1).notes));
    CHECK (show (moved (moved (c, -1), 1).notes) == show (c.notes), "there and back");
}

static void testSession()
{
    std::cout << "recording session and saved state\n";
    Processor p;
    p.prepareToPlay (48000, 512);
    HumSettings s;
    s.ais = 0;
    s.direction = "dark & <heavy> \"quotes\"";
    s.root = 4;
    p.hum.setSettings (s);
    p.hum.transcribe (sing (motif, {}), 48000, 0.5, false, 145);
    p.hum.waitUntilDone (20000);
    CHECK (p.clip().notes.size() == motif.size(), "session clip: " << p.hum.status());
    CHECK (p.hum.state() == HumState::idle && ! p.hum.statusIsError(), p.hum.status());
    std::cout << "  status: " << p.hum.status() << "\n";

    p.clipPlaying = true;
    juce::AudioBuffer<float> out (2, 48000 * 3);
    render (p, out, {}, 512);
    CHECK (out.getRMSLevel (0, 0, out.getNumSamples()) > 0.01f, "the clip is silent");

    set (p, cutoff, 4321);
    juce::MemoryBlock state;
    p.getStateInformation (state);
    Processor q;
    q.setStateInformation (state.getData(), (int) state.getSize());
    CHECK (std::abs (q.apvts.getRawParameterValue ("cutoff")->load() - 4321) < 5, "cutoff after reload");
    CHECK (q.clip().notes.size() == motif.size(), "clip after reload");
    CHECK (q.hum.settings().direction == s.direction && q.hum.settings().root == 4 && q.hum.settings().ais == 0, "settings after reload");
    for (const int ais : { 0, 1, 5, 7 })
    {
        s.ais = ais;
        p.hum.setSettings (s);
        p.getStateInformation (state);
        q.setStateInformation (state.getData(), (int) state.getSize());
        CHECK (q.hum.settings().ais == ais, "AIs after reload: " << q.hum.settings().ais << ", not " << ais);
    }
    s.ais = 0;
    p.hum.setSettings (s);
    for (const auto [saved, expected] : { std::pair (1, 2), std::pair (3, 0) }) // projects from the first build
    {
        juce::ValueTree old ("GHUM"), h ("HUM");
        h.setProperty ("provider", saved, nullptr);
        h.setProperty ("clip", p.clip().toJson(), nullptr);
        old.appendChild (h, nullptr);
        juce::AudioProcessor::copyXmlToBinary (*old.createXml(), state);
        q.setStateInformation (state.getData(), (int) state.getSize());
        CHECK (q.hum.settings().ais == expected, "old provider " << saved << " became " << q.hum.settings().ais);
    }
    q.setStateInformation ("garbage", 7);
    CHECK (q.clip().notes.size() == motif.size(), "garbage state changed the clip");

    std::vector<Sung> line;
    for (int i = 0; i < 96; ++i) line.push_back ({ i * 4.0, 3, 60 + i % 5 });
    p.hum.transcribe (sing (line, {}), 48000, 0.5, false, 145);
    p.hum.waitUntilDone (20000);
    CHECK (p.clip().bars == 16 && p.hum.status().contains ("Stopped at 16 bars"), "a hum longer than a clip: " << p.hum.status());
    p.hum.transcribe (sing (motif, {}), 48000, 0.5, false, 145);
    p.hum.waitUntilDone (20000);
    CHECK (! p.hum.status().contains ("Stopped"), p.hum.status());

    p.hum.transcribe (std::vector<float> (48000, 0.0f), 48000, 0, false, 145);
    p.hum.waitUntilDone (20000);
    CHECK (p.hum.statusIsError(), "silence should say so");
    CHECK (p.clip().notes.size() == motif.size(), "a silent take must not erase the clip");
}

//==============================================================================
static void screenshot (juce::Component& c, const juce::File& file)
{
    for (int i = 0; i < 12; ++i)
        juce::MessageManager::getInstance()->runDispatchLoopUntil (30);
    const auto image = c.createComponentSnapshot (c.getLocalBounds(), true, 1.5f);
    file.deleteFile();
    juce::FileOutputStream stream (file);
    juce::PNGImageFormat().writeImageToStream (image, stream);
    std::cout << "saved " << file.getFullPathName() << "\n";
}

static juce::Button* findButton (juce::Component& parent, const juce::String& text)
{
    for (auto* child : parent.getChildren())
    {
        if (auto* b = dynamic_cast<juce::Button*> (child); b != nullptr && b->getButtonText() == text) return b;
        if (auto* b = findButton (*child, text)) return b;
    }
    return nullptr;
}

static void testAiButtons (Processor& p, juce::Component& editor)
{
    auto s = p.hum.settings();
    s.ais = 1;
    p.hum.setSettings (s);
    p.hum.sendChangeMessage();
    juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
    for (const auto& [text, expected] : std::initializer_list<std::pair<const char*, int>> { { "Codex", 3 }, { "Gemini", 7 }, { "Claude", 6 }, { "Codex", 4 }, { "Gemini", 0 },
                                                                                                { "Off", 0 }, { "Codex", 2 }, { "Claude", 3 }, { "Off", 0 } })
    {
        auto* button = findButton (editor, text);
        CHECK (button != nullptr, "no button " << text);
        if (button == nullptr) return;
        button->triggerClick();
        juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
        int lit = 0;
        for (int i = 0; i < numProviders; ++i)
            if (findButton (editor, providerName ((Provider) i))->getToggleState()) lit |= 1 << i;
        CHECK (p.hum.settings().ais == expected && lit == expected && findButton (editor, "Off")->getToggleState() == (expected == 0),
               "after clicking " << text << ": chosen " << p.hum.settings().ais << ", lit " << lit << ", expected " << expected);
    }
}

static void ui (const juce::File& folder)
{
    folder.createDirectory();
    Processor p;
    p.prepareToPlay (48000, 512);
    std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditor());
    screenshot (*editor, folder.getChildFile ("empty.png"));
    testAiButtons (p, *editor);

    HumSettings s = p.hum.settings();
    s.ais = 0;
    p.hum.setSettings (s);
    p.hum.transcribe (sing (motif, {}), 48000, 0.5, false, 145);
    p.hum.waitUntilDone (20000);
    p.loadPreset (1);
    screenshot (*editor, folder.getChildFile ("clip.png"));
    s.ais = 7;
    p.hum.setSettings (s);
    p.hum.sendChangeMessage();
    screenshot (*editor, folder.getChildFile ("together.png"));
    editor->setSize (840, 576);
    screenshot (*editor, folder.getChildFile ("small.png"));

    // The longest texts have to be readable in the smallest window.
    s.ais = 0;
    p.hum.setSettings (s);
    std::vector<Sung> line;
    for (int i = 0; i < 80; ++i) line.push_back ({ i * 4.0, 3, 60 + i % 5 });
    p.hum.transcribe (sing (line, {}), 48000, 0.5, false, 145);
    p.hum.waitUntilDone (20000);
    p.hum.sendChangeMessage();
    screenshot (*editor, folder.getChildFile ("full.png"));
    s.mic = "Microphone (Unplugged USB Audio)";
    p.hum.setSettings (s);
    p.hum.startListening();
    screenshot (*editor, folder.getChildFile ("unplugged.png"));
}

static void wav (const juce::File& folder)
{
    folder.createDirectory();
    Processor p;
    for (int i = 0; i < (int) presets().size(); ++i)
    {
        const juce::String name = presets()[(size_t) i].name;
        p.loadPreset (i);
        p.prepareToPlay (48000, 512);
        const bool held = name.contains ("Pad") || name.contains ("Choir") || p.apvts.getRawParameterValue ("arpMode")->load() > 0.5f;
        const int shift = name.contains ("Bass") ? -24 : name.contains ("303") || name.contains ("Acid") ? -12 : 0;
        std::vector<std::pair<int, juce::MidiMessage>> events;
        const double step = 48000 * 15.0 / 145;
        for (int bar = 0; bar < 2; ++bar)
            for (auto& n : motif)
            {
                if (held && (int) n.step % 16 != 0) continue;
                const double start = (bar * 32 + n.step) * step, length = held ? 15.8 : n.length * 1.02; // slight overlap, so legato slides
                events.push_back ({ (int) start, juce::MidiMessage::noteOn (1, n.pitch + shift, (juce::uint8) ((int) n.step % 8 == 0 ? 120 : 85)) });
                events.push_back ({ (int) (start + length * step), juce::MidiMessage::noteOff (1, n.pitch + shift) });
            }
        juce::AudioBuffer<float> out (2, (int) (64 * step) + 96000);
        render (p, out, events, 512);
        const auto file = folder.getChildFile (name + ".wav");
        file.deleteFile();
        std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
        if (auto writer = juce::WavAudioFormat().createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (48000).withNumChannels (2).withBitsPerSample (24)))
            writer->writeFromAudioSampleBuffer (out, 0, out.getNumSamples());
    }
}

static void ai (const juce::String& tools)
{
    int ais = 0;
    for (int i = 0; i < numProviders; ++i)
        if (tools.containsIgnoreCase (providerName ((Provider) i)))
            ais |= 1 << i;
    const auto audio = sing (motif, {});
    AiRequest r;
    r.raw = analyseHum (audio.data(), (int) audio.size(), 48000, 0.5).notes;
    r.draft = quantise (r.raw, { 145 });
    for (const auto style : { Style::asHummed, Style::goaLead, Style::bassline })
    {
        r.style = style;
        const auto began = juce::Time::getMillisecondCounter();
        juce::CriticalSection printing;
        const auto ask = [&] (Provider p, const AiRequest& request)
        {
            auto reply = askAi (p, request, {});
            const juce::ScopedLock l (printing);
            std::cout << "\n  " << (request.takes.empty() ? "take by " : "combined by ") << providerName (p) << " after " << (juce::Time::getMillisecondCounter() - began) / 1000.0 << " s: "
                      << (reply.clip ? show (reply.clip->notes) : reply.error) << "\n";
            return reply;
        };
        const auto reply = askTogether (r, ais, ask, [] (Provider, int) {});
        std::cout << "\n" << namesOf (reply.by) << " style " << (int) style << ", " << (juce::Time::getMillisecondCounter() - began) / 1000.0 << " s\n";
        CHECK (reply.clip.has_value() && reply.error.isEmpty(), reply.error);
        if (reply.clip)
            std::cout << reply.clip->title << ", " << reply.clip->bars << " bars, root " << reply.clip->root << " scale " << reply.clip->scale << "\n" << show (reply.clip->notes) << "\n";
    }

    Processor p; // and once the way the plugin does it, with the texts the user reads
    auto s = p.hum.settings();
    s.ais = ais;
    p.hum.setSettings (s);
    p.hum.transcribe (audio, 48000, 0.5, false, 145);
    juce::String last;
    do
    {
        juce::Thread::sleep (20);
        if (const auto now = p.hum.status(); now != last && now.isNotEmpty())
            std::cout << "  status: " << (last = now) << "\n";
    }
    while (p.hum.state() != HumState::idle);
    CHECK (p.clip().title.isNotEmpty(), "the plugin shows no clip from the AIs");
}

static void vst3 (const juce::String& path)
{
    juce::VST3PluginFormat format;
    juce::OwnedArray<juce::PluginDescription> found;
    format.findAllTypesForFile (found, path);
    CHECK (found.size() == 1, "found " << found.size() << " plugins in " << path);
    if (found.isEmpty()) return;
    std::cout << found[0]->name << " " << found[0]->version << ", " << found[0]->category << ", instrument: " << (int) found[0]->isInstrument << "\n";
    CHECK (found[0]->isInstrument, "not an instrument");

    juce::String error;
    juce::AudioPluginFormatManager manager;
    auto plugin = format.createInstanceFromDescription (*found[0], 48000, 512, error);
    CHECK (plugin != nullptr, error);
    if (plugin == nullptr) return;
    plugin->prepareToPlay (48000, 512);
    std::cout << plugin->getParameters().size() << " parameters\n";

    juce::AudioBuffer<float> buffer (juce::jmax (2, plugin->getTotalNumOutputChannels()), 512);
    float loudest = 0;
    for (int i = 0; i < 100; ++i)
    {
        juce::MidiBuffer midi;
        if (i == 0) midi.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
        buffer.clear();
        plugin->processBlock (buffer, midi);
        loudest = juce::jmax (loudest, buffer.getMagnitude (0, 512));
    }
    CHECK (loudest > 0.02f && loudest <= 1, "output peak " << loudest);

    juce::MemoryBlock state;
    plugin->getStateInformation (state);
    CHECK (state.getSize() > 100, "state size " << state.getSize());
    plugin->setStateInformation (state.getData(), (int) state.getSize());

    for (int i = 0; i < 3; ++i) // open and close the window while audio runs
    {
        std::unique_ptr<juce::AudioProcessorEditor> editor (plugin->createEditorAndMakeActive());
        CHECK (editor != nullptr && editor->getWidth() > 500, "editor");
        juce::MessageManager::getInstance()->runDispatchLoopUntil (150);
        juce::MidiBuffer midi;
        plugin->processBlock (buffer, midi);
    }
    plugin->releaseResources();
}

int main (int argc, char* argv[])
{
    const juce::ScopedJuceInitialiser_GUI juceStarted;
    const juce::String mode = argc > 1 ? argv[1] : "", argument = argc > 2 ? argv[2] : "";

    if (mode == "ui")        ui (juce::File::getCurrentWorkingDirectory().getChildFile (argument));
    else if (mode == "ai")   ai (argument);
    else if (mode == "wav")  wav (juce::File::getCurrentWorkingDirectory().getChildFile (argument));
    else if (mode == "vst3") vst3 (juce::File::getCurrentWorkingDirectory().getChildFile (argument).getFullPathName());
    else
    {
        testHum();
        testReplies();
        testTeam();
        testTools();
        testSynth();
        testTiming();
        testHangingNotes();
        testSession();
        testNudge();
        testMicrophone();
    }
    std::cout << (failures == 0 ? "\nAll passed\n" : "\n" + juce::String (failures) + " checks failed\n");
    return failures == 0 ? 0 : 1;
}
