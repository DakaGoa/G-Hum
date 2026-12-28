#include "Hum.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numeric>
#include <utility>

namespace ghum
{
const juce::StringArray noteNames { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };

const std::vector<Scale>& scales()
{
    static const std::vector<Scale> list {
        { "Phrygian dominant", { 0, 1, 4, 5, 7, 8, 10 } },
        { "Phrygian",          { 0, 1, 3, 5, 7, 8, 10 } },
        { "Double harmonic",   { 0, 1, 4, 5, 7, 8, 11 } },
        { "Harmonic minor",    { 0, 2, 3, 5, 7, 8, 11 } },
        { "Natural minor",     { 0, 2, 3, 5, 7, 8, 10 } },
    };
    return list;
}

//==============================================================================
// Pitch tracking: YIN candidates per frame, then the smoothest path through them.

static constexpr double trackRate = 16000;
static constexpr int hop = 160, window = 640, maxLag = 246, minLag = 16; // 10 ms, 40 ms, 65 Hz, 1 kHz
static constexpr int frameLength = window + maxLag + 1;
static constexpr float quietest = -80; // dB. Many microphones record a hum below -60; noise is told apart by its pitch

static std::vector<float> toTrackRate (const float* in, int n, double sampleRate)
{
    // Two one-kHz low-pass stages keep the metronome click and hiss out of the tracker.
    std::vector<float> filtered (in, in + n);
    const auto coefficients = juce::IIRCoefficients::makeLowPass (sampleRate, 1100);
    const auto rumble = juce::IIRCoefficients::makeHighPass (sampleRate, 55);
    for (const auto& c : { coefficients, coefficients, rumble })
    {
        juce::IIRFilter filter;
        filter.setCoefficients (c);
        filter.processSamples (filtered.data(), n);
    }

    const double ratio = sampleRate / trackRate;
    std::vector<float> out ((size_t) juce::jmax (0.0, std::floor ((n - 1) / ratio)));
    for (size_t i = 0; i < out.size(); ++i)
    {
        const double x = (double) i * ratio;
        const auto j = (size_t) x;
        const auto frac = (float) (x - (double) j);
        out[i] = filtered[j] + (filtered[j + 1] - filtered[j]) * frac;
    }
    return out;
}

struct Candidate { float pitch, cost; };

static std::vector<Candidate> yin (const float* x)
{
    float diff[maxLag + 1] {};
    for (int lag = 1; lag <= maxLag; ++lag)
    {
        float sum = 0;
        for (int i = 0; i < window; ++i)
        {
            const float d = x[i] - x[i + lag];
            sum += d * d;
        }
        diff[lag] = sum;
    }

    float normal[maxLag + 1];
    normal[0] = 1;
    float running = 0;
    for (int lag = 1; lag <= maxLag; ++lag)
    {
        running += diff[lag];
        normal[lag] = running > 0 ? diff[lag] * (float) lag / running : 1.0f;
    }

    std::vector<Candidate> found;
    for (int lag = minLag; lag < maxLag; ++lag)
    {
        const float before = normal[lag - 1], here = normal[lag], after = normal[lag + 1];
        if (here > 0.45f || here > before || here >= after)
            continue;
        const float curve = before - 2 * here + after;
        const float shift = curve > 0 ? 0.5f * (before - after) / curve : 0.0f;
        const float period = (float) lag + juce::jlimit (-0.5f, 0.5f, shift);
        // Multiples of the true period fit equally well, so longer periods cost a little more.
        const float cost = juce::jmax (0.0f, here) + 0.04f * std::log2 (period / (float) minLag);
        found.push_back ({ 69 + 12 * std::log2 ((float) trackRate / period / 440), cost });
    }

    std::sort (found.begin(), found.end(), [] (auto& a, auto& b) { return a.cost < b.cost; });
    if (found.size() > 5) found.resize (5);
    return found;
}

static float levelDb (const float* x, int n)
{
    float sum = 0;
    for (int i = 0; i < n; ++i) sum += x[i] * x[i];
    return juce::Decibels::gainToDecibels (std::sqrt (sum / (float) n), -100.0f);
}

float livePitch (const float* samples, int numSamples, double sampleRate)
{
    const int needed = (int) std::ceil ((frameLength + 200) * sampleRate / trackRate);
    if (numSamples < needed)
        return -1;
    const auto x = toTrackRate (samples + numSamples - needed, needed, sampleRate);
    const float* frame = x.data() + x.size() - frameLength;
    if (levelDb (frame, window) < quietest)
        return -1;
    const auto c = yin (frame);
    return c.empty() || c.front().cost > 0.35f ? -1.0f : c.front().pitch;
}

static std::vector<TraceFrame> track (const std::vector<float>& x, const std::function<bool()>& shouldStop)
{
    const int frames = juce::jmax (0, ((int) x.size() - frameLength) / hop + 1);
    std::vector<TraceFrame> trace ((size_t) frames);
    std::vector<std::vector<Candidate>> candidates ((size_t) frames);
    std::vector<float> levels;

    for (int f = 0; f < frames; ++f)
    {
        const float db = levelDb (x.data() + f * hop, window);
        trace[(size_t) f] = { (float) ((f * hop + window / 2) / trackRate), -1, db };
        levels.push_back (db);
    }
    if (levels.empty())
        return trace;

    std::sort (levels.begin(), levels.end());
    const float loud = levels[(size_t) ((float) (levels.size() - 1) * 0.95f)];
    const float gate = juce::jmax (quietest, loud - 34);

    // Viterbi. State 0 is "unvoiced", the others are this frame's candidates.
    constexpr float unvoicedCost = 0.38f, voicingChange = 0.15f;
    std::vector<std::vector<int>> back ((size_t) frames);
    std::vector<float> score { 0 };

    for (int f = 0; f < frames; ++f)
    {
        if (shouldStop && (f & 63) == 0 && shouldStop())
            return {};

        auto& current = candidates[(size_t) f];
        if (trace[(size_t) f].db > gate)
            current = yin (x.data() + f * hop);

        std::vector<float> nextScore (current.size() + 1);
        auto& from = back[(size_t) f];
        from.assign (current.size() + 1, 0);

        for (size_t s = 0; s < nextScore.size(); ++s)
        {
            float best = std::numeric_limits<float>::max();
            for (size_t q = 0; q < score.size(); ++q)
            {
                float move = 0;
                if ((s == 0) != (q == 0))
                    move = voicingChange;
                else if (s > 0)
                    move = juce::jmin (0.6f, 0.06f * std::abs (current[s - 1].pitch - candidates[(size_t) f - 1][q - 1].pitch));
                if (score[q] + move < best) { best = score[q] + move; from[s] = (int) q; }
            }
            nextScore[s] = best + (s == 0 ? unvoicedCost : current[s - 1].cost);
        }
        score = std::move (nextScore);
    }

    auto state = (int) (std::min_element (score.begin(), score.end()) - score.begin());
    for (int f = frames - 1; f >= 0; --f)
    {
        if (state > 0)
            trace[(size_t) f].pitch = candidates[(size_t) f][(size_t) state - 1].pitch;
        state = back[(size_t) f][(size_t) state];
    }
    return trace;
}

//==============================================================================
// Note segmentation.

// How far the singer sits from A440, as the circular mean of the pitch fractions.
// Averaging over one vibrato cycle first keeps a wide vibrato from skewing it.
static float tuningOffset (const std::vector<TraceFrame>& trace)
{
    constexpr int half = 9; // frames either side: 190 ms in all
    std::vector<float> steady, any;
    for (int f = 0; f < (int) trace.size(); ++f)
    {
        if (trace[(size_t) f].pitch < 0)
            continue;
        any.push_back (trace[(size_t) f].pitch);
        if (f < half || f + half >= (int) trace.size())
            continue;
        float low = 200, high = -1, sum = 0;
        for (int i = f - half; i <= f + half; ++i)
        {
            const float p = trace[(size_t) i].pitch;
            low = juce::jmin (low, p);
            high = juce::jmax (high, p);
            sum += p;
        }
        if (low >= 0 && high - low < 2.2f)
            steady.push_back (sum / (2 * half + 1));
    }

    const auto& pitches = steady.size() >= 15 ? steady : any;
    double re = 0, im = 0;
    for (const float p : pitches)
    {
        re += std::cos (p * juce::MathConstants<double>::twoPi);
        im += std::sin (p * juce::MathConstants<double>::twoPi);
    }
    if (pitches.empty() || std::hypot (re, im) / (double) pitches.size() < 0.2)
        return 0; // no common tuning to correct for
    return (float) (std::atan2 (im, re) / juce::MathConstants<double>::twoPi);
}

struct Segment { int begin, end; }; // frames

// Splits one voiced run into stable notes. Changing note costs as much as five frames
// of being a semitone off, so vibrato and scoops do not create extra notes.
static std::vector<Segment> splitByPitch (const std::vector<float>& pitch, int first)
{
    const auto [low, high] = std::minmax_element (pitch.begin(), pitch.end());
    const int base = (int) std::floor (*low), count = (int) std::ceil (*high) - base + 1;
    const int n = (int) pitch.size();

    std::vector<float> score ((size_t) count, 0);
    std::vector<int> back ((size_t) (n * count));
    for (int f = 0; f < n; ++f)
    {
        const auto cheapest = (int) (std::min_element (score.begin(), score.end()) - score.begin());
        const float jump = score[(size_t) cheapest] + 5;
        for (int s = 0; s < count; ++s)
        {
            const bool stay = score[(size_t) s] <= jump;
            back[(size_t) (f * count + s)] = stay ? s : cheapest;
            const float error = pitch[(size_t) f] - (float) (base + s);
            score[(size_t) s] = (stay ? score[(size_t) s] : jump) + juce::jmin (1.0f, error * error);
        }
    }

    std::vector<int> path ((size_t) n);
    auto s = (int) (std::min_element (score.begin(), score.end()) - score.begin());
    for (int f = n - 1; f >= 0; --f)
    {
        path[(size_t) f] = s;
        s = back[(size_t) (f * count + s)];
    }

    std::vector<Segment> out;
    for (int f = 0; f < n; ++f)
    {
        if (f == 0 || path[(size_t) f] != path[(size_t) f - 1])
            out.push_back ({ first + f, first + f });
        out.back().end = first + f + 1;
    }

    // Slivers between two notes are glides: give them to the note they lead into.
    for (size_t i = 0; i < out.size() && out.size() > 1;)
    {
        if (out[i].end - out[i].begin >= 6) { ++i; continue; }
        if (i + 1 < out.size()) out[i + 1].begin = out[i].begin;
        else                    out[i - 1].end = out[i].end;
        out.erase (out.begin() + (std::ptrdiff_t) i);
    }
    return out;
}

// Level per frame through a 25 ms window: short enough to see the lips close between two notes.
// The median of three neighbours takes out clicks.
static std::vector<float> fineLevels (const std::vector<float>& x, int frames)
{
    constexpr int width = 400;
    std::array<float, width> shape;
    for (int i = 0; i < width; ++i)
        shape[(size_t) i] = 1 - std::cos (juce::MathConstants<float>::twoPi * ((float) i + 0.5f) / width);

    std::vector<float> raw ((size_t) frames), out;
    for (int f = 0; f < frames; ++f)
    {
        const float* from = x.data() + f * hop + (window - width) / 2;
        float sum = 0;
        for (int i = 0; i < width; ++i) sum += from[i] * from[i] * shape[(size_t) i];
        raw[(size_t) f] = juce::Decibels::gainToDecibels (std::sqrt (sum / width), -100.0f);
    }
    out = raw;
    for (size_t f = 1; f + 1 < raw.size(); ++f)
        out[f] = juce::jmax (juce::jmin (raw[f - 1], raw[f]), juce::jmin (juce::jmax (raw[f - 1], raw[f]), raw[f + 1]));
    return out;
}

// "Da da da" on one pitch: split where the level dips and comes back.
static void splitByLevel (const Segment& segment, const std::vector<float>& level, std::vector<Segment>& out)
{
    constexpr int reach = 9, edge = 6;
    constexpr float dip = 3.2f; // vibrato moves the level too, but less
    int begin = segment.begin;
    for (int f = segment.begin + edge; f < segment.end - edge; ++f)
    {
        const auto db = [&] (int i) { return level[(size_t) i]; };
        const int from = juce::jmax (begin, f - reach), to = juce::jmin (segment.end - 1, f + reach);
        float left = -200, right = -200, lowest = 200;
        for (int i = from; i <= f; ++i) { left = juce::jmax (left, db (i)); lowest = juce::jmin (lowest, db (i)); }
        for (int i = f; i <= to; ++i)   { right = juce::jmax (right, db (i)); lowest = juce::jmin (lowest, db (i)); }
        if (db (f) <= lowest && left - db (f) > dip && right - db (f) > dip && f - begin >= edge)
        {
            out.push_back ({ begin, f });
            begin = f;
        }
    }
    out.push_back ({ begin, segment.end });
}

HumAnalysis analyseHum (const float* samples, int numSamples, double sampleRate, double zero, const std::function<bool()>& shouldStop)
{
    HumAnalysis result;
    if (numSamples < sampleRate * 0.1)
        return result;

    const auto x = toTrackRate (samples, numSamples, sampleRate);
    result.trace = track (x, shouldStop);
    auto& trace = result.trace;

    const float tuning = tuningOffset (trace);
    result.tuningCents = tuning * 100;
    for (auto& f : trace)
    {
        f.time -= (float) zero;
        if (f.pitch >= 0) f.pitch -= tuning;
    }

    std::vector<Segment> segments;
    const int frames = (int) trace.size();
    const auto level = fineLevels (x, frames);
    for (int f = 0; f < frames;)
    {
        if (trace[(size_t) f].pitch < 0) { ++f; continue; }

        // A run ends at three unvoiced frames; shorter holes are filled with the last pitch.
        std::vector<float> pitch;
        int end = f, gap = 0;
        for (int i = f; i < frames && gap < 3; ++i)
        {
            if (trace[(size_t) i].pitch >= 0) { gap = 0; end = i + 1; pitch.push_back (trace[(size_t) i].pitch); }
            else                              { ++gap; pitch.push_back (pitch.back()); }
        }
        pitch.resize ((size_t) (end - f));
        // Too short to be sung, or dying away at once: the metronome from a speaker.
        if (end - f < 7 || (end - f < 12 && level[(size_t) f] - level[(size_t) end - 1] > 20))
        {
            f = end;
            continue;
        }
        for (const auto& s : splitByPitch (pitch, f))
            splitByLevel (s, level, segments);
        f = end;
    }

    float loudest = -100;
    for (const auto& s : segments)
    {
        if (s.end - s.begin < 5) // under 50 ms: a breath or a consonant
            continue;
        std::vector<float> middle;
        float db = -100;
        const int trim = (s.end - s.begin) / 5;
        for (int f = s.begin; f < s.end; ++f)
        {
            db = juce::jmax (db, trace[(size_t) f].db);
            if (f >= s.begin + trim && f < s.end - trim && trace[(size_t) f].pitch >= 0)
                middle.push_back (trace[(size_t) f].pitch);
        }
        if (middle.empty())
            continue;
        std::nth_element (middle.begin(), middle.begin() + (std::ptrdiff_t) middle.size() / 2, middle.end());
        const float start = trace[(size_t) s.begin].time, stop = trace[(size_t) s.end - 1].time + 0.01f;
        result.notes.push_back ({ start, stop - start, middle[middle.size() / 2], db });
        loudest = juce::jmax (loudest, db);
    }
    float drift = 0; // singers slide off their starting pitch: follow slowly
    for (auto& note : result.notes)
    {
        note.pitch -= drift;
        const float change = 0.1f * (note.pitch - std::round (note.pitch));
        note.pitch -= change;
        drift += change;
    }
    for (auto& note : result.notes) // velocity held decibels until the loudest note was known
        note.velocity = juce::jlimit (0.3f, 1.0f, juce::jmap (note.velocity - loudest, -18.0f, 0.0f, 0.5f, 0.95f));
    return result;
}

//==============================================================================
// Quantising.

static bool inScale (int pitch, int root, const Scale& scale)
{
    const int degree = ((pitch - root) % 12 + 12) % 12;
    return std::find (std::begin (scale.semitones), std::end (scale.semitones), degree) != std::end (scale.semitones);
}

static std::pair<int, int> detectKey (const std::vector<RawNote>& notes, int fixedRoot, int fixedScale)
{
    std::array<float, 12> weight {};
    for (size_t i = 0; i < notes.size(); ++i)
    {
        auto& w = weight[(size_t) (((int) std::lround (notes[i].pitch) % 12 + 12) % 12)];
        w += notes[i].length;
        if (i == 0 || i + 1 == notes.size()) w += 0.3f; // phrases tend to start or rest on the root
    }

    std::pair<int, int> best { 4, 0 };
    float bestScore = -std::numeric_limits<float>::max();
    for (int s = 0; s < (int) scales().size(); ++s)
        for (int root = 0; root < 12; ++root)
        {
            if ((fixedRoot >= 0 && root != fixedRoot) || (fixedScale >= 0 && s != fixedScale))
                continue;
            float score = weight[(size_t) root] * 0.6f + weight[(size_t) ((root + 7) % 12)] * 0.2f;
            for (int pc = 0; pc < 12; ++pc)
                score += weight[(size_t) pc] * (inScale (pc, root, scales()[(size_t) s]) ? 1.0f : -1.5f);
            if (score > bestScore + 1.0e-4f) { bestScore = score; best = { root, s }; }
        }
    return best;
}

Quantised quantise (const std::vector<RawNote>& raw, const QuantiseOptions& o)
{
    Quantised result;
    if (raw.empty())
        return result;

    const double stepsPerSecond = o.bpm / 60 * 4;

    if (o.anchorToFirstNote)
    {
        result.offsetSteps = raw.front().start * stepsPerSecond;
    }
    else
    {
        // What is left of the delay, and a lazy singer, shift everything by the same amount: find it.
        // Only half a step either way can be told apart from the rhythm itself.
        const double known = o.delay * stepsPerSecond;
        double best = std::numeric_limits<double>::max();
        for (double offset = -0.5; offset <= 0.501; offset += 0.05)
        {
            double cost = 0.05 * offset * offset * (double) raw.size();
            for (const auto& n : raw)
            {
                const double x = n.start * stepsPerSecond - known - offset;
                cost += juce::square (x - std::round (x));
            }
            if (cost < best) { best = cost; result.offsetSteps = known + offset; }
        }
    }

    const bool snap = o.scale < (int) scales().size();
    const auto [root, scale] = detectKey (raw, o.root, snap ? o.scale : -1);
    auto& clip = result.clip;
    clip.root = root;
    clip.scale = snap ? scale : -1;

    double lastStart = -1;
    for (const auto& n : raw)
    {
        const double start = n.start * stepsPerSecond - result.offsetSteps;
        if (start < -0.75)
            continue; // hummed over the count-in
        double step = juce::jmax (0.0, std::round (start));
        // Two quick notes rounded to one step: move the one that is nearer to a free neighbour.
        if (! clip.notes.empty() && clip.notes.back().step >= step && start - lastStart > 0.4)
        {
            auto& last = clip.notes.back();
            const bool roomBefore = last.step == step && step > 0 && (clip.notes.size() < 2 || clip.notes[clip.notes.size() - 2].step < step - 1);
            if (roomBefore && lastStart - (step - 1) < step + 1 - start) --last.step;
            else if (last.step + 1 - start < 1.2)                        step = last.step + 1;
        }

        int pitch = (int) std::lround (n.pitch);
        if (snap)
        {
            float nearest = 100;
            for (int p = pitch - 2; p <= pitch + 2; ++p)
                if (inScale (p, root, scales()[(size_t) scale]) && std::abs ((float) p - n.pitch) < nearest)
                {
                    nearest = std::abs ((float) p - n.pitch);
                    pitch = p;
                }
        }

        const Note note { step, juce::jmax (1.0, std::round (n.length * stepsPerSecond)), pitch, juce::roundToInt (n.velocity * 127) };
        if (! clip.notes.empty() && clip.notes.back().step >= step) // two notes on one step: keep the longer
        {
            if (clip.notes.back().length < note.length) clip.notes.back() = note;
            continue;
        }
        clip.notes.push_back (note);
        lastStart = start;
    }

    // One voice: a note ends where the next begins.
    double end = 1;
    for (size_t i = 0; i < clip.notes.size(); ++i)
    {
        auto& n = clip.notes[i];
        if (i + 1 < clip.notes.size())
            n.length = juce::jmin (n.length, clip.notes[i + 1].step - n.step);
        end = juce::jmax (end, n.step + n.length);
    }
    clip.bars = juce::jmin (maxBars, juce::nextPowerOfTwo ((int) std::ceil (end / 16)));
    std::erase_if (clip.notes, [&] (const Note& n) { return n.step >= clip.bars * 16; });
    clip.title = "Hum";
    return result;
}

Clip moved (Clip clip, int steps)
{
    const double loop = clip.bars * 16.0;
    const auto end = [&clip] { double e = 0; for (const auto& n : clip.notes) e = juce::jmax (e, n.step + n.length); return e; };
    const double before = end();
    for (auto& n : clip.notes)
        n.step = std::fmod (n.step + steps + loop, loop);
    std::stable_sort (clip.notes.begin(), clip.notes.end(), [] (auto& a, auto& b) { return a.step < b.step; });
    if (clip.bars % 2 == 0 && before > loop / 2 && end() <= loop / 2)
        clip.bars /= 2; // a late hum spilled into the next bar and doubled the loop: give that back
    return clip;
}

//==============================================================================
// Clip in and out.

juce::MidiFile Clip::toMidiFile (double bpm) const
{
    constexpr int ticks = 960;
    juce::MidiMessageSequence track;
    track.addEvent (juce::MidiMessage::textMetaEvent (3, title));
    track.addEvent (juce::MidiMessage::tempoMetaEvent (juce::roundToInt (60000000.0 / bpm)));
    track.addEvent (juce::MidiMessage::timeSignatureMetaEvent (4, 4));
    for (const auto& n : notes)
    {
        const double end = juce::jmin (n.step + n.length, bars * 16.0);
        track.addEvent (juce::MidiMessage::noteOn (1, n.pitch, (juce::uint8) n.velocity), n.step * ticks / 4);
        track.addEvent (juce::MidiMessage::noteOff (1, n.pitch), end * ticks / 4);
    }
    track.addEvent (juce::MidiMessage::endOfTrack(), bars * 4.0 * ticks); // keeps the clip's full loop length
    track.updateMatchedPairs();

    juce::MidiFile file;
    file.setTicksPerQuarterNote (ticks);
    file.addTrack (track);
    return file;
}

juce::String Clip::toJson() const
{
    juce::Array<juce::var> list;
    for (const auto& n : notes)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("step", n.step);
        o->setProperty ("length", n.length);
        o->setProperty ("pitch", n.pitch);
        o->setProperty ("velocity", n.velocity);
        list.add (juce::var (o));
    }
    auto* root_ = new juce::DynamicObject();
    root_->setProperty ("title", title);
    root_->setProperty ("key", root >= 0 ? noteNames[root] : juce::String());
    root_->setProperty ("scale", scale >= 0 ? juce::String (scales()[(size_t) scale].name) : juce::String());
    root_->setProperty ("bars", bars);
    root_->setProperty ("notes", list);
    return juce::JSON::toString (juce::var (root_), true);
}

// The first complete {...} at or after `from`, or an empty string.
static juce::String nextObject (const juce::String& text, int& from)
{
    from = text.indexOfChar (from, '{');
    if (from < 0)
        return {};
    int depth = 0;
    bool quoted = false, escaped = false;
    auto p = text.getCharPointer() + from;
    for (int i = from; ! p.isEmpty(); ++i)
    {
        const auto c = p.getAndAdvance();
        if (escaped)          escaped = false;
        else if (quoted)      { if (c == '\\') escaped = true; else if (c == '"') quoted = false; }
        else if (c == '"')    quoted = true;
        else if (c == '{')    ++depth;
        else if (c == '}' && --depth == 0)
            return text.substring (from, i + 1);
    }
    return {};
}

static int parseRoot (juce::String key)
{
    key = key.trim().upToFirstOccurrenceOf (" ", false, false);
    key = key.substring (0, 1).toUpperCase() + key.substring (1);
    static const juce::StringArray flats { "C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B" };
    return juce::jmax (noteNames.indexOf (key), flats.indexOf (key));
}

std::optional<Clip> parseClip (const juce::String& reply)
{
    for (int from = 0;; ++from)
    {
        const auto text = nextObject (reply, from);
        if (from < 0)
            return {};
        const auto json = juce::JSON::parse (text);
        const auto* list = json["notes"].getArray();
        if (list == nullptr)
            continue;

        Clip clip;
        clip.title = json["title"].toString().substring (0, 60);
        clip.root = parseRoot (json["key"].toString());
        for (int s = 0; s < (int) scales().size(); ++s)
            if (json["scale"].toString().equalsIgnoreCase (scales()[(size_t) s].name))
                clip.scale = s;

        const auto number = [] (const juce::var& v) { const double d = v; return (v.isDouble() || v.isInt() || v.isInt64()) && std::isfinite (d) ? d : -1.0; };
        double end = 0;
        for (const auto& item : *list)
        {
            const double step = number (item["step"]), length = number (item["length"]), pitch = number (item["pitch"]), velocity = number (item["velocity"]);
            if (step < 0 || step >= maxBars * 16 || length <= 0 || pitch < 0 || pitch > 127 || clip.notes.size() >= 1024)
                continue;
            clip.notes.push_back ({ step, juce::jlimit (0.125, maxBars * 16.0, length), juce::roundToInt (pitch),
                                    velocity < 0 ? 100 : juce::jlimit (1, 127, juce::roundToInt (velocity)) });
            end = juce::jmax (end, step + 0.01);
        }
        if (clip.notes.empty())
            continue;

        std::stable_sort (clip.notes.begin(), clip.notes.end(), [] (auto& a, auto& b) { return a.step < b.step; });
        // One "off" ends every note on its pitch, so a note stops where the next one on that pitch starts.
        std::array<Note*, 128> last {};
        for (auto& n : clip.notes)
            if (auto* previous = std::exchange (last[(size_t) n.pitch], &n))
                previous->length = juce::jmin (previous->length, n.step - previous->step);
        std::erase_if (clip.notes, [] (const Note& n) { return n.length <= 0; });

        const int needed = (int) std::ceil (end / 16);
        clip.bars = juce::jlimit (needed, maxBars, juce::jmax (needed, juce::roundToInt (juce::jlimit (1.0, (double) maxBars, number (json["bars"])))));
        return clip;
    }
}
}
