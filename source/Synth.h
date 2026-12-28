#pragma once
#include "Params.h"

namespace ghum
{
inline float fastTanh (float x)
{
    x = juce::jlimit (-3.0f, 3.0f, x);
    return x * (27 + x * x) / (27 + 9 * x * x);
}

struct Random
{
    uint32_t state = 0x9E3779B9;
    float next() // -1 .. 1
    {
        state ^= state << 13; state ^= state >> 17; state ^= state << 5;
        return (float) state * (2.0f / 4294967295.0f) - 1.0f;
    }
};

// PolyBLEP oscillator. Edges are corrected on the sample before and after them,
// so the output runs one sample late. Increments may be negative (through-zero FM).
struct Osc
{
    float phase = 0, delayed = 0;
    float wrapTime = -1; // time since the last wrap in samples, or -1

    void reset (float p) { phase = p; delayed = 0; wrapTime = -1; }

    static float shape (int wave, float p, float pw)
    {
        switch (wave)
        {
            case saw:      return 2 * p - 1;
            case pulse:    return p < pw ? 1.0f : -1.0f;
            case triangle: return p < 0.5f ? 4 * p - 1 : 3 - 4 * p;
            default:       return std::sin (p * juce::MathConstants<float>::twoPi);
        }
    }

    // syncTime: time in samples since the master wrapped, or -1 for no sync.
    float next (int wave, float inc, float pw, float syncTime)
    {
        inc = juce::jlimit (-0.45f, 0.45f, inc);
        const float margin = std::abs (inc) * 1.5f;
        pw = juce::jlimit (juce::jmax (0.05f, margin), juce::jmin (0.95f, 1 - margin), pw);

        float correction = 0;
        wrapTime = -1;

        if (syncTime < 0)
        {
            advance (wave, inc, 1, 0, pw, correction);
        }
        else
        {
            advance (wave, inc, 1 - syncTime, syncTime, pw, correction);
            const float before = shape (wave, phase, pw);
            phase = 0;
            step (shape (wave, 0, pw) - before, syncTime, correction);
            advance (wave, inc, syncTime, 0, pw, correction);
        }

        const float out = delayed;
        delayed = shape (wave, phase, pw) + correction;
        return out;
    }

private:
    void step (float height, float t, float& correction)
    {
        t = juce::jlimit (0.0f, 1.0f, t);
        delayed    += height * 0.5f * t * t;
        correction -= height * 0.5f * (1 - t) * (1 - t);
    }

    void advance (int wave, float inc, float fraction, float timeAfter, float pw, float& correction)
    {
        if (fraction <= 0 || inc == 0)
            return;

        const float start = phase;
        float end = start + inc * fraction;
        const float sign = inc > 0 ? 1.0f : -1.0f;

        if (wave == pulse && (start < pw) != (end < pw) && end >= 0 && end < 1)
            step (-2 * sign, (end - pw) / inc + timeAfter, correction);

        if (end >= 1 || end < 0)
        {
            const float t = (end >= 1 ? end - 1 : end) / inc + timeAfter;
            wrapTime = juce::jlimit (0.0f, 1.0f, t);
            if (wave == saw)   step (-2 * sign, t, correction);
            if (wave == pulse) step (2 * sign, t, correction);
            end -= std::floor (end);
            if (end >= 1) end = 0;
        }
        phase = end;
    }
};

struct Env
{
    enum Stage { idle, attack, hold, release };
    Stage stage = idle;
    float value = 0, aCoef = 1, dCoef = 1, rCoef = 1, sustain = 1;

    void set (float a, float d, float s, float r, float rate)
    {
        const auto coef = [rate] (float seconds, float k) { return 1 - std::exp (-k / juce::jmax (1.0f, seconds * rate)); };
        aCoef = coef (a, 1.4663f); // ln(1.3/0.3): reaches 1 after `a` seconds when aiming at 1.3
        dCoef = coef (d, 4);
        rCoef = coef (r, 4);
        sustain = s;
    }

    float next()
    {
        switch (stage)
        {
            case attack:  value += (1.3f - value) * aCoef; if (value >= 1) { value = 1; stage = hold; } break;
            case hold:    value += (sustain - value) * dCoef; break;
            case release: value -= value * rCoef; if (value < 1.0e-4f) { value = 0; stage = idle; } break;
            case idle:    break;
        }
        return value;
    }
};

// Four-pole zero-delay ladder with a saturating input.
struct Ladder
{
    float s[4] {};
    void reset() { for (auto& x : s) x = 0; }

    float next (float x, float g, float k, float gain, int mode)
    {
        const float h = 1 / (1 + g), G = g * h;
        const float sum = h * (s[3] + G * (s[2] + G * (s[1] + G * s[0])));
        const float u = fastTanh ((x * gain * (1 + 0.5f * k) - k * sum) / (1 + k * G * G * G * G));

        float y[5] { u };
        for (int i = 0; i < 4; ++i)
        {
            const float v = (y[i] - s[i]) * G;
            y[i + 1] = v + s[i];
            s[i] = y[i + 1] + v;
        }

        switch (mode)
        {
            case lp12:     return y[2];
            case bandpass: return 2 * (y[1] - y[2]);
            case highpass: return y[0] - 4 * y[1] + 6 * y[2] - 4 * y[3] + y[4];
            default:       return y[4];
        }
    }
};

struct Modulation { float lfo1 = 0, lfo2 = 0, wheel = 0, bend = 0; }; // lfos -1..1, bend in semitones

struct Voice
{
    static constexpr int maxUnison = 7, controlStep = 16;

    int note = -1;
    bool held = false, pedalled = false;
    uint32_t age = 0;
    float velocity = 0, pitch = 60, target = 60;
    float g = 0.1f, gainL[maxUnison] {}, gainR[maxUnison] {};
    Osc a[maxUnison], b[maxUnison];
    float lastB[maxUnison] {};
    float subPhase = 0;
    Env amp, filter;
    Ladder ladderL, ladderR;
    float dcL = 0, dcR = 0; // slow averages of the filter output: saturation and sync push it off centre
    Random random;

    bool active() const { return amp.stage != Env::idle; }

    void start (int newNote, float vel, bool retrigger, bool glideFromLast, const Patch& p)
    {
        const bool wasSilent = ! active();
        note = newNote;
        held = true;
        pedalled = false;
        target = (float) newNote;
        if (! glideFromLast)
            pitch = target;

        if (retrigger || wasSilent)
        {
            velocity = vel;
            amp.stage = filter.stage = Env::attack;
            filter.value = 0; // every note gets its full filter sweep
        }

        if (wasSilent)
        {
            amp.value = 0;
            ladderL.reset();
            ladderR.reset();
            subPhase = 0;
            dcL = dcR = 0;
            const bool stacked = p.choice (unison) > 1;
            for (int i = 0; i < maxUnison; ++i)
            {
                a[i].reset (stacked ? 0.5f + 0.4999f * random.next() : 0);
                b[i].reset (stacked ? 0.5f + 0.4999f * random.next() : 0);
                lastB[i] = 0;
            }
        }
    }

    void stop()
    {
        held = pedalled = false;
        if (amp.stage != Env::idle)    amp.stage = Env::release;
        if (filter.stage != Env::idle) filter.stage = Env::release;
    }

    void kill() { amp.stage = filter.stage = Env::idle; amp.value = filter.value = 0; held = pedalled = false; }

    void render (float* left, float* right, int n, float rate, const Patch& p, const Modulation& m)
    {
        const int voices = juce::jlimit (1, maxUnison, p.choice (unison));
        const int wave1 = p.choice (osc1Wave), wave2 = p.choice (osc2Wave), mode = p.choice (fltMode), dest = p.choice (lfo2Dest);
        const bool sync = p.choice (osc2Sync) == 1;
        const float lfo2 = m.lfo2 * p[lfo2Depth];
        const float glideCoef = p[glide] < 0.001f ? 1.0f : 1 - std::exp (-3.0f * controlStep / (p[glide] * rate));

        amp.set (p[ampA], p[ampD], p[ampS], p[ampR], rate);
        filter.set (p[fltA], p[fltD], p[fltS], p[fltR], rate);

        const float dcCoef = 1 - std::exp (-juce::MathConstants<float>::twoPi * 12 / rate);
        const float pan = dest == toPan ? lfo2 : 0;
        for (int i = 0; i < voices; ++i)
        {
            const float position = voices == 1 ? 0.0f : 2.0f * (float) i / (float) (voices - 1) - 1;
            const float side = juce::jlimit (-1.0f, 1.0f, position * p[spread] + pan);
            const float angle = (side + 1) * juce::MathConstants<float>::pi / 4;
            const float norm = 1 / std::sqrt ((float) voices);
            gainL[i] = std::cos (angle) * norm;
            gainR[i] = std::sin (angle) * norm;
        }

        const float pw1 = p[osc1PW] + (dest == toPulseWidth ? lfo2 * 0.45f : 0);
        const float pw2 = p[osc2PW] + (dest == toPulseWidth ? lfo2 * 0.45f : 0);
        const float fmBase = juce::jlimit (0.0f, 1.0f, p[fmAmount] + (dest == toFm ? lfo2 * 0.5f : 0));
        const float fm = fmBase * fmBase * 8;
        const float volume = (dest == toVolume ? 1 - p[lfo2Depth] * (0.5f - 0.5f * m.lfo2) : 1.0f)
                           * juce::jmap (p[accent], 0.75f, 0.3f + 0.7f * velocity);
        const float envOctaves = p[envAmount] * 7 * juce::jmap (p[accent], 1.0f, 0.25f + 1.25f * velocity * velocity);
        const float k = p[reso] * p[reso] * 1.2f + p[reso] * 2.9f; // 4.1 at full: just past self-oscillation
        const float inputGain = 0.6f + p[drive] * p[drive] * 7;
        const float makeup = 2 / std::sqrt (inputGain);
        const bool stereo = (voices > 1 && p[spread] > 0) || dest == toPan;

        for (int done = 0; done < n;)
        {
            const int count = juce::jmin (controlStep, n - done);
            pitch += (target - pitch) * glideCoef;

            const float base = pitch + m.bend + (dest == toPitch ? lfo2 * 12 : 0);
            const auto increment = [rate] (float semitone) { return 440.0f * std::exp2 ((semitone - 69) / 12) / rate; };
            const float inc1 = increment (base + p[osc1Oct] * 12 + p[osc1Semi] + p[osc1Fine] / 100);
            const float inc2 = increment (base + p[osc2Oct] * 12 + p[osc2Semi] + p[osc2Fine] / 100 + p[osc2Env] * filter.value);
            const float incSub = increment (base + p[osc1Oct] * 12 - 12);

            const float octaves = envOctaves * filter.value + m.lfo1 * p[lfo1Depth] * 4 + m.wheel * 3 + p[keyTrack] * (pitch - 60) / 12;
            const float hz = juce::jlimit (20.0f, juce::jmin (20000.0f, rate * 0.45f), p[cutoff] * std::exp2 (octaves));
            const float gTarget = std::tan (juce::MathConstants<float>::pi * hz / rate);
            const float gStep = (gTarget - g) / (float) count;

            float ratio[maxUnison];
            for (int i = 0; i < voices; ++i)
            {
                const float position = voices == 1 ? 0.0f : 2.0f * (float) i / (float) (voices - 1) - 1;
                ratio[i] = std::exp2 (position * p[detune] * p[detune] * 0.6f / 12);
            }

            for (int s = 0; s < count; ++s)
            {
                float l = 0, r = 0;
                for (int i = 0; i < voices; ++i)
                {
                    const float x = a[i].next (wave1, inc1 * ratio[i] * (1 + fm * lastB[i]), pw1, -1);
                    const float y = b[i].next (wave2, inc2 * ratio[i], pw2, sync ? a[i].wrapTime : -1);
                    lastB[i] = y;
                    const float mix = x * p[level1] + y * p[level2] + x * y * p[levelRing];
                    l += mix * gainL[i];
                    r += mix * gainR[i];
                }

                subPhase += incSub;
                subPhase -= std::floor (subPhase);
                const float centre = 0.7f * (std::sin (subPhase * juce::MathConstants<float>::twoPi) * p[levelSub] + random.next() * p[levelNoise]);
                l += centre;
                r += centre;

                g += gStep;
                const float level = amp.next() * volume * makeup;
                filter.next();
                const float outL = ladderL.next (l, g, k, inputGain, mode);
                const float outR = stereo ? ladderR.next (r, g, k, inputGain, mode) : outL;
                dcL += (outL - dcL) * dcCoef;
                dcR += (outR - dcR) * dcCoef;
                left[done + s]  += (outL - dcL) * level;
                right[done + s] += (outR - dcR) * level;
            }
            done += count;
        }
    }
};

// Voice allocation and note handling.
class Synth
{
public:
    static constexpr int numVoices = 8;

    Synth() { for (size_t i = 0; i < voices.size(); ++i) voices[i].random.state += (uint32_t) i * 7919u; }

    void reset() { for (auto& v : voices) v.kill(); stackSize = 0; pedal = false; mod = {}; }

    bool active() const { return std::any_of (voices.begin(), voices.end(), [] (auto& v) { return v.active(); }); }

    void handle (const juce::MidiMessage& m, const Patch& p)
    {
        const int mode = p.choice (voiceMode);
        if (mode != lastMode)
        {
            for (auto& v : voices) v.stop();
            stackSize = 0;
            lastMode = mode;
        }

        if (m.isNoteOn())                         noteOn (m.getNoteNumber(), m.getFloatVelocity(), mode, p);
        else if (m.isNoteOff())                   noteOff (m.getNoteNumber(), mode, p);
        else if (m.isPitchWheel())                mod.bend = (float) (m.getPitchWheelValue() - 8192) / 8192.0f * 2;
        else if (m.isControllerOfType (1))        mod.wheel = (float) m.getControllerValue() / 127.0f;
        else if (m.isControllerOfType (64))       setPedal (m.getControllerValue() >= 64);
        else if (m.isAllSoundOff())               { for (auto& v : voices) v.kill(); stackSize = 0; }
        else if (m.isAllNotesOff())               { for (auto& v : voices) v.stop(); stackSize = 0; }
    }

    void render (float* left, float* right, int n, float rate, const Patch& p, float lfo1, float lfo2)
    {
        mod.lfo1 = lfo1;
        mod.lfo2 = lfo2;
        for (auto& v : voices)
            if (v.active())
                v.render (left, right, n, rate, p, mod);
    }

private:
    std::array<Voice, numVoices> voices;
    std::array<std::pair<int, float>, 32> stack {}; // held keys in mono modes, newest last
    int stackSize = 0, lastMode = poly;
    uint32_t clock = 0;
    float lastPitch = -1;
    bool pedal = false;
    Modulation mod;

    void noteOn (int note, float velocity, int mode, const Patch& p)
    {
        if (mode == poly)
        {
            auto* chosen = &voices[0];
            const auto rank = [] (const Voice& v) // free voices first, then released, then held; oldest first
            {
                return std::make_pair (! v.active() ? 0 : v.held || v.pedalled ? 2 : 1, v.age);
            };
            for (auto& v : voices)
            {
                if (v.active() && v.note == note) { chosen = &v; break; }
                if (rank (v) < rank (*chosen)) chosen = &v;
            }
            if (p[glide] > 0.001f && lastPitch >= 0)
                chosen->pitch = lastPitch;
            chosen->start (note, velocity, true, p[glide] > 0.001f && lastPitch >= 0, p);
            chosen->age = ++clock;
        }
        else
        {
            removeFromStack (note);
            if (stackSize == (int) stack.size())
                removeFromStack (stack[0].first);
            const bool overlapped = stackSize > 0;
            stack[(size_t) stackSize++] = { note, velocity };

            auto& v = voices[0];
            const bool slide = mode == mono ? v.active() || lastPitch >= 0 : overlapped;
            if (! v.active() && lastPitch >= 0)
                v.pitch = lastPitch;
            v.start (note, velocity, mode == mono || ! overlapped, slide, p);
        }
        lastPitch = (float) note;
    }

    void noteOff (int note, int mode, const Patch& p)
    {
        if (mode == poly)
        {
            for (auto& v : voices)
                if (v.held && v.note == note)
                {
                    v.held = false;
                    if (pedal) v.pedalled = true;
                    else       v.stop();
                }
            return;
        }

        const bool wasTop = stackSize > 0 && stack[(size_t) stackSize - 1].first == note;
        removeFromStack (note);
        auto& v = voices[0];
        if (stackSize == 0)
        {
            v.held = false;
            if (pedal) v.pedalled = true;
            else       v.stop();
        }
        else if (wasTop)
        {
            const auto [previous, velocity] = stack[(size_t) stackSize - 1];
            v.start (previous, velocity, false, true, p);
            lastPitch = (float) previous;
        }
    }

    void removeFromStack (int note)
    {
        int kept = 0;
        for (int i = 0; i < stackSize; ++i)
            if (stack[(size_t) i].first != note)
                stack[(size_t) kept++] = stack[(size_t) i];
        stackSize = kept;
    }

    void setPedal (bool down)
    {
        pedal = down;
        if (! down)
            for (auto& v : voices)
                if (v.pedalled)
                    v.stop();
    }
};

// 2:1 half-band decimator for the oversampled voices.
class Decimator
{
public:
    Decimator()
    {
        float sum = 0;
        for (int i = 0; i < taps; ++i)
        {
            const float x = (float) (i - taps / 2) * juce::MathConstants<float>::halfPi;
            const float window = 0.42f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) (i + 1) / (taps + 1))
                                       + 0.08f * std::cos (2 * juce::MathConstants<float>::twoPi * (float) (i + 1) / (taps + 1));
            h[i] = (x == 0 ? 1.0f : std::sin (x) / x) * window;
            sum += h[i];
        }
        for (auto& c : h) c /= sum;
    }

    void reset() { for (auto& x : history) x = 0; }

    void process (const float* in, float* out, int numOut)
    {
        for (int n = 0; n < numOut; ++n)
        {
            push (in[2 * n]);
            push (in[2 * n + 1]);
            float y = 0;
            for (int i = 0; i < taps; ++i)
                y += h[i] * history[pos + i];
            out[n] = y;
        }
    }

private:
    static constexpr int taps = 47;
    float h[taps] {}, history[2 * taps] {};
    int pos = 0;

    void push (float x)
    {
        pos = pos == 0 ? taps - 1 : pos - 1;
        history[pos] = history[pos + taps] = x;
    }
};

// Tempo-synced LFO value (-1..1) at a position in beats.
inline float lfoValue (int shape, double beat, float beatsPerCycle)
{
    const double cycles = beat / beatsPerCycle;
    const double whole = std::floor (cycles);
    const float x = (float) (cycles - whole);
    switch (shape)
    {
        case 0:  return std::sin (x * juce::MathConstants<float>::twoPi);
        case 1:  return x < 0.5f ? 4 * x - 1 : 3 - 4 * x;
        case 2:  return 1 - 2 * x;
        case 3:  return x < 0.5f ? 1.0f : -1.0f;
        default: // the same random value every time the song passes this cycle
        {
            auto h = (uint32_t) (int64_t) whole * 2654435761u;
            h ^= h >> 15; h *= 2246822519u; h ^= h >> 13;
            return (float) h * (2.0f / 4294967295.0f) - 1;
        }
    }
}
}
