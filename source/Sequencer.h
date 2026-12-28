#pragma once
#include "Hum.h"
#include "Params.h"

namespace ghum
{
// Position of one audio block in beats.
struct BeatSpan
{
    double start = 0, perSample = 0;
    bool jumped = false; // the position does not follow on from the last block
};

// Loops the hummed clip as incoming MIDI, in time with the host.
class ClipPlayer
{
public:
    void process (const Clip* clip, bool playing, const BeatSpan& span, int n, juce::MidiBuffer& out)
    {
        if (clip == nullptr || ! playing || span.jumped)
            flush (out, 0);
        if (clip == nullptr || ! playing || clip->notes.empty())
            return;

        const double loop = clip->bars * 4.0;
        const double from = span.start, to = span.start + n * span.perSample;
        const auto sampleAt = [&] (double beat) { return juce::jlimit (0, n - 1, (int) ((beat - from) / span.perSample)); };

        for (double base = std::floor (from / loop) * loop; base < to; base += loop)
        {
            for (const auto& note : clip->notes)
            {
                const double on = base + note.step / 4;
                const double off = juce::jmin (base + loop, on + note.length / 4) - 1.0e-4;
                if (on >= from && on < to)
                {
                    out.addEvent (juce::MidiMessage::noteOn (1, note.pitch, (juce::uint8) note.velocity), sampleAt (on));
                    ++sounding[(size_t) note.pitch];
                }
                if (off >= from && off < to && sounding[(size_t) note.pitch] > 0)
                {
                    out.addEvent (juce::MidiMessage::noteOff (1, note.pitch), sampleAt (off));
                    --sounding[(size_t) note.pitch];
                }
            }
        }
    }

    void flush (juce::MidiBuffer& out, int sample)
    {
        for (size_t i = 0; i < sounding.size(); ++i)
            if (std::exchange (sounding[i], 0) > 0)
                out.addEvent (juce::MidiMessage::noteOff (1, (int) i), sample);
    }

private:
    std::array<int, 128> sounding {};
};

class Arp
{
public:
    void reset() { numHeld = 0; current = -1; lastStep = -1; index = 0; }

    void process (const juce::MidiBuffer& in, juce::MidiBuffer& out, const BeatSpan& span, int n, bool hostPlaying, const Patch& p)
    {
        const int mode = p.choice (arpMode);
        if (mode == arpOff)
        {
            if (current >= 0)
                out.addEvent (juce::MidiMessage::noteOff (1, std::exchange (current, -1)), 0);
            for (const auto item : in)
            {
                track (item.getMessage());
                out.addEvent (item.getMessage(), item.samplePosition);
            }
            lastStep = -1;
            direct = true;
            return;
        }

        if (std::exchange (direct, false)) // keys held until now sound on their own, and their note-offs end here
            out.addEvent (juce::MidiMessage::allNotesOff (1), 0);
        if (hostPlaying)
            origin = 0;

        const double length = arpBeats (p.choice (arpRate));
        if (span.jumped)
            lastStep = -1;

        auto next = in.begin();
        for (int i = 0; i < n; ++i)
        {
            const double beat = span.start + i * span.perSample;

            for (; next != in.end() && (*next).samplePosition <= i; ++next)
            {
                const auto m = (*next).getMessage();
                const bool wasEmpty = numHeld == 0;
                if (! track (m))
                    out.addEvent (m, i);
                if (wasEmpty && numHeld > 0)
                {
                    index = 0;
                    lastStep = -1;
                    if (! hostPlaying)
                        origin = beat; // the pattern starts with the first key
                }
            }

            if (current >= 0 && (numHeld == 0 || beat >= offBeat))
                out.addEvent (juce::MidiMessage::noteOff (1, std::exchange (current, -1)), i);

            if (numHeld == 0)
                continue;

            const auto step = (juce::int64) std::floor ((beat - origin) / length + 1.0e-6);
            if (step == lastStep)
                continue;
            const bool late = lastStep < 0 && beat - origin - (double) step * length > length * 0.25;
            lastStep = step;
            if (late)
                continue; // joined mid-step: wait for the next one

            const int kind = p.choice (step1 + (int) (((step % 16) + 16) % 16));
            if (kind == stepRest)
                continue;

            const auto [note, velocity] = pick (mode, p.choice (arpOct));
            const int sounding = std::exchange (current, note);
            const auto on = juce::MidiMessage::noteOn (1, note, (juce::uint8) (kind == stepAccent ? 127 : juce::jmax (1, velocity * 3 / 4)));

            // A sliding step overlaps the next note, which glides in the mono modes.
            if (sounding == note)
                out.addEvent (juce::MidiMessage::noteOff (1, sounding), i);
            out.addEvent (on, i);
            if (sounding >= 0 && sounding != note)
                out.addEvent (juce::MidiMessage::noteOff (1, sounding), i);

            const double start = origin + (double) step * length;
            offBeat = kind == stepSlide ? start + length * 1.5 : start + length * juce::jmin (0.98f, p[arpGate]);
        }
    }

private:
    std::array<std::pair<int, int>, 16> held {}; // note, velocity in the order played
    int numHeld = 0, current = -1, index = 0;
    bool direct = false; // the arp was off, so keys went straight to the synth
    juce::int64 lastStep = -1;
    double offBeat = 0, origin = 0;
    Random random;

    // Returns true for messages the arp consumes.
    bool track (const juce::MidiMessage& m)
    {
        if (m.isNoteOn())
        {
            remove (m.getNoteNumber());
            if (numHeld < (int) held.size())
                held[(size_t) numHeld++] = { m.getNoteNumber(), m.getVelocity() };
            return true;
        }
        if (m.isNoteOff())
        {
            remove (m.getNoteNumber());
            return true;
        }
        if (m.isAllNotesOff() || m.isAllSoundOff())
            numHeld = 0;
        return false;
    }

    void remove (int note)
    {
        int kept = 0;
        for (int i = 0; i < numHeld; ++i)
            if (held[(size_t) i].first != note)
                held[(size_t) kept++] = held[(size_t) i];
        numHeld = kept;
    }

    std::pair<int, int> pick (int mode, int octaves)
    {
        auto sorted = held;
        if (mode != arpPlayed)
            std::sort (sorted.begin(), sorted.begin() + numHeld);

        const int total = numHeld * juce::jmax (1, octaves);
        int i = index++;
        if (mode == arpRandom)
            i = (int) ((random.next() * 0.5f + 0.5f) * (float) total);
        else if (mode == arpUpDown && total > 1)
        {
            i %= 2 * total - 2;
            if (i >= total) i = 2 * total - 2 - i;
        }
        i %= total;
        if (mode == arpDown)
            i = total - 1 - i;

        const auto [note, velocity] = sorted[(size_t) (i % numHeld)];
        return { juce::jmin (127, note + 12 * (i / numHeld)), velocity };
    }
};
}
