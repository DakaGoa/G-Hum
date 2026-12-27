#include "Params.h"

namespace ghum
{
static constexpr float lfoLengths[]   = { 32, 16, 8, 4, 2, 1, 0.75f, 0.5f, 1.0f / 3, 0.25f, 1.0f / 6, 0.125f };
static constexpr float arpLengths[]   = { 0.5f, 1.0f / 3, 0.25f, 1.0f / 6, 0.125f };
static constexpr float delayLengths[] = { 0.25f, 1.0f / 3, 0.375f, 0.5f, 2.0f / 3, 0.75f, 1.0f };

template <size_t n>
static float pick (const float (&list)[n], int i) { return list[(size_t) juce::jlimit (0, (int) n - 1, i)]; }

float lfoBeats (int i)   { return pick (lfoLengths, i); }
float arpBeats (int i)   { return pick (arpLengths, i); }
float delayBeats (int i) { return pick (delayLengths, i); }

const std::vector<ParamDef>& paramDefs()
{
    static const std::vector<ParamDef> defs = []
    {
        const juce::StringArray waves { "Saw", "Pulse", "Triangle", "Sine" };
        const juce::StringArray lfoShapes { "Sine", "Triangle", "Ramp down", "Square", "Random" };
        const juce::StringArray lfoRates { "8 bars", "4 bars", "2 bars", "1 bar", "1/2", "1/4", "1/8D", "1/8", "1/8T", "1/16", "1/16T", "1/32" };

        std::vector<ParamDef> d {
            { "osc1Wave", "Osc 1 wave", 0, 3, 0, 1, 0, {}, waves },
            { "osc1Oct", "Osc 1 octave", -3, 3, 0, 1 },
            { "osc1Semi", "Osc 1 semitones", -12, 12, 0, 1, 0, "st" },
            { "osc1Fine", "Osc 1 fine", -100, 100, 0, 0.1f, 0, "ct" },
            { "osc1PW", "Osc 1 pulse width", 0.05f, 0.95f, 0.5f, 0, 0, "%" },
            { "osc2Wave", "Osc 2 wave", 0, 3, 0, 1, 0, {}, waves },
            { "osc2Oct", "Osc 2 octave", -3, 3, 0, 1 },
            { "osc2Semi", "Osc 2 semitones", -12, 12, 0, 1, 0, "st" },
            { "osc2Fine", "Osc 2 fine", -100, 100, 7, 0.1f, 0, "ct" },
            { "osc2PW", "Osc 2 pulse width", 0.05f, 0.95f, 0.5f, 0, 0, "%" },
            { "osc2Env", "Osc 2 pitch envelope", -48, 48, 0, 0.1f, 0, "st" },
            { "osc2Sync", "Osc 2 sync", 0, 1, 0, 1, 0, {}, { "Off", "On" } },
            { "level1", "Osc 1 level", 0, 1, 0.8f, 0, 0, "%" },
            { "level2", "Osc 2 level", 0, 1, 0.5f, 0, 0, "%" },
            { "levelSub", "Sub level", 0, 1, 0, 0, 0, "%" },
            { "levelNoise", "Noise level", 0, 1, 0, 0, 0, "%" },
            { "levelRing", "Ring mod level", 0, 1, 0, 0, 0, "%" },
            { "fm", "FM amount", 0, 1, 0, 0, 0, "%" },
            { "unison", "Unison voices", 1, 7, 1, 1 },
            { "detune", "Unison detune", 0, 1, 0.25f, 0, 0, "%" },
            { "spread", "Unison spread", 0, 1, 0.7f, 0, 0, "%" },
            { "fltMode", "Filter type", 0, 3, 0, 1, 0, {}, { "Low 24", "Low 12", "Band", "High" } },
            { "cutoff", "Cutoff", 20, 20000, 1200, 0, 800, "Hz" },
            { "reso", "Resonance", 0, 1, 0.35f, 0, 0, "%" },
            { "drive", "Filter drive", 0, 1, 0.2f, 0, 0, "%" },
            { "envAmount", "Filter envelope", -1, 1, 0.35f, 0, 0, "%" },
            { "keyTrack", "Key tracking", 0, 1, 0.3f, 0, 0, "%" },
            { "accent", "Accent", 0, 1, 0.5f, 0, 0, "%" },
            { "ampA", "Amp attack", 0.001f, 5, 0.003f, 0, 0.3f, "s" },
            { "ampD", "Amp decay", 0.01f, 8, 0.4f, 0, 0.6f, "s" },
            { "ampS", "Amp sustain", 0, 1, 0.7f, 0, 0, "%" },
            { "ampR", "Amp release", 0.005f, 8, 0.15f, 0, 0.6f, "s" },
            { "fltA", "Filter attack", 0.001f, 5, 0.002f, 0, 0.3f, "s" },
            { "fltD", "Filter decay", 0.01f, 8, 0.25f, 0, 0.6f, "s" },
            { "fltS", "Filter sustain", 0, 1, 0.1f, 0, 0, "%" },
            { "fltR", "Filter release", 0.005f, 8, 0.2f, 0, 0.6f, "s" },
            { "lfo1Shape", "LFO 1 shape", 0, 4, 1, 1, 0, {}, lfoShapes },
            { "lfo1Rate", "LFO 1 rate", 0, 11, 1, 1, 0, {}, lfoRates },
            { "lfo1Depth", "LFO 1 to cutoff", -1, 1, 0, 0, 0, "%" },
            { "lfo2Shape", "LFO 2 shape", 0, 4, 0, 1, 0, {}, lfoShapes },
            { "lfo2Rate", "LFO 2 rate", 0, 11, 7, 1, 0, {}, lfoRates },
            { "lfo2Depth", "LFO 2 depth", 0, 1, 0, 0, 0, "%" },
            { "lfo2Dest", "LFO 2 target", 0, 4, 0, 1, 0, {}, { "Pitch", "Pulse width", "FM", "Pan", "Volume" } },
            { "voiceMode", "Voice mode", 0, 2, 0, 1, 0, {}, { "Poly", "Mono", "Legato" } },
            { "glide", "Glide", 0, 1, 0, 0, 0.12f, "s" },
            { "arpMode", "Arp mode", 0, 5, 0, 1, 0, {}, { "Off", "Up", "Down", "Up-down", "Random", "As played" } },
            { "arpRate", "Arp rate", 0, 4, 2, 1, 0, {}, { "1/8", "1/8T", "1/16", "1/16T", "1/32" } },
            { "arpOct", "Arp octaves", 1, 4, 1, 1 },
            { "arpGate", "Arp gate", 0.05f, 1, 0.55f, 0, 0, "%" },
        };

        for (int i = 1; i <= 16; ++i)
            d.push_back ({ "step" + juce::String (i), "Step " + juce::String (i), 0, 3, 1, 1, 0, {}, { "Rest", "On", "Accent", "Slide" } });

        const std::vector<ParamDef> tail {
            { "fxDrive", "Distortion", 0, 1, 0, 0, 0, "%" },
            { "phaserMix", "Phaser mix", 0, 1, 0, 0, 0, "%" },
            { "phaserRate", "Phaser rate", 0.02f, 5, 0.2f, 0, 0.4f, "Hz" },
            { "delayMix", "Delay mix", 0, 1, 0.2f, 0, 0, "%" },
            { "delayTime", "Delay time", 0, 6, 2, 1, 0, {}, { "1/16", "1/8T", "1/16D", "1/8", "1/4T", "1/8D", "1/4" } },
            { "delayFeedback", "Delay feedback", 0, 0.95f, 0.45f, 0, 0, "%" },
            { "delayTone", "Delay tone", 400, 16000, 4500, 0, 3000, "Hz" },
            { "reverbMix", "Reverb mix", 0, 1, 0.12f, 0, 0, "%" },
            { "reverbSize", "Reverb size", 0, 1, 0.6f, 0, 0, "%" },
            { "tempo", "Tempo without host", 60, 220, 145, 0.1f, 0, "BPM" },
            { "master", "Master", -48, 6, -6, 0.1f, -12, "dB" },
        };
        d.insert (d.end(), tail.begin(), tail.end());
        jassert ((int) d.size() == numParams);
        return d;
    }();
    return defs;
}

static juce::String formatValue (const ParamDef& d, float v)
{
    if (d.unit == "%")  return juce::String (juce::roundToInt (v * 100)) + "%";
    if (d.unit == "Hz") return v >= 1000 ? juce::String (v / 1000, 2) + " kHz" : juce::String (v, v < 10 ? 2 : 0) + " Hz";
    if (d.unit == "s")  return v < 1 ? juce::String (v * 1000, v < 0.01f ? 1 : 0) + " ms" : juce::String (v, 2) + " s";
    if (d.unit == "st" || d.unit == "ct") return (v > 0 ? "+" : "") + juce::String (v, d.step >= 1 ? 0 : 1) + " " + d.unit;
    if (d.unit.isNotEmpty()) return juce::String (v, 1) + " " + d.unit;
    return juce::String (juce::roundToInt (v));
}

static float parseValue (const ParamDef& d, const juce::String& text)
{
    const auto n = text.retainCharacters ("0123456789.-").getFloatValue();
    if (d.unit == "%")  return n / 100;
    if (d.unit == "Hz") return text.containsIgnoreCase ("k") ? n * 1000 : n;
    if (d.unit == "s")  return text.containsIgnoreCase ("ms") ? n / 1000 : n;
    return n;
}

juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    for (const auto& d : paramDefs())
    {
        const juce::ParameterID id { d.id, 1 };

        if (! d.choices.isEmpty())
        {
            layout.add (std::make_unique<juce::AudioParameterChoice> (id, d.name, d.choices, (int) d.def));
            continue;
        }

        juce::NormalisableRange<float> range (d.lo, d.hi, d.step);
        if (d.centre != 0)
            range.setSkewForCentre (d.centre);

        layout.add (std::make_unique<juce::AudioParameterFloat> (id, d.name, range, d.def,
            juce::AudioParameterFloatAttributes()
                .withStringFromValueFunction ([d] (float v, int) { return formatValue (d, v); })
                .withValueFromStringFunction ([d] (const juce::String& t) { return parseValue (d, t); })));
    }
    return layout;
}

const std::vector<Preset>& presets()
{
    static const std::vector<Preset> list {
        { "Blacklight Lead", {
            { osc2Fine, 9 }, { level2, 0.75f }, { unison, 5 }, { detune, 0.3f }, { spread, 0.8f },
            { cutoff, 950 }, { reso, 0.55f }, { drive, 0.35f }, { envAmount, 0.45f }, { fltD, 0.32f }, { fltS, 0.2f },
            { lfo1Rate, 1 }, { lfo1Depth, 0.3f }, { voiceMode, legato }, { glide, 0.05f },
            { delayMix, 0.32f }, { delayFeedback, 0.55f }, { reverbMix, 0.18f }, { master, -9 } }, nullptr },
        { "Shiva 303", {
            { level2, 0 }, { cutoff, 260 }, { reso, 0.86f }, { drive, 0.6f }, { envAmount, 0.55f }, { accent, 0.9f }, { keyTrack, 0.2f },
            { ampS, 0.85f }, { ampR, 0.03f }, { fltD, 0.22f }, { fltS, 0 }, { voiceMode, legato }, { glide, 0.07f },
            { lfo1Rate, 0 }, { lfo1Depth, 0.35f }, { arpMode, arpPlayed }, { arpOct, 2 }, { arpGate, 0.5f },
            { fxDrive, 0.45f }, { delayMix, 0.2f }, { reverbMix, 0.06f }, { master, -4 } }, "oAosoo.AosoAoo.s" },
        { "Rolling Bass", {
            { osc2Wave, sine }, { osc2Fine, 0 }, { level1, 1 }, { level2, 0.9f },
            { cutoff, 180 }, { reso, 0.25f }, { drive, 0.4f }, { envAmount, 0.5f }, { accent, 0.3f }, { keyTrack, 0.4f },
            { ampD, 0.2f }, { ampS, 0 }, { ampR, 0.03f }, { fltD, 0.11f }, { fltS, 0 }, { voiceMode, mono },
            { delayMix, 0 }, { reverbMix, 0 }, { fxDrive, 0.15f }, { master, 3 } }, nullptr },
        { "Sync Serpent", {
            { osc2Sync, 1 }, { osc2Env, 26 }, { osc2Semi, 7 }, { level1, 0.15f }, { level2, 0.9f }, { cutoff, 5200 }, { reso, 0.3f },
            { envAmount, 0.15f }, { fltA, 0.005f }, { fltD, 0.7f }, { fltS, 0.15f }, { voiceMode, legato }, { glide, 0.06f },
            { phaserMix, 0.4f }, { delayMix, 0.34f }, { delayTime, 5 }, { delayFeedback, 0.6f }, { reverbMix, 0.15f }, { master, -5 } }, nullptr },
        { "Temple Pluck", {
            { osc1Wave, pulse }, { osc1PW, 0.3f }, { osc2Wave, triangle }, { osc2Oct, 1 }, { level2, 0.4f }, { cutoff, 420 }, { reso, 0.5f },
            { envAmount, 0.55f }, { ampD, 0.35f }, { ampS, 0 }, { ampR, 0.25f }, { fltD, 0.16f }, { fltS, 0 },
            { delayMix, 0.38f }, { delayFeedback, 0.62f }, { delayTone, 3200 }, { reverbMix, 0.25f }, { master, -7.5f } }, nullptr },
        { "Anjuna Arp", {
            { osc2Oct, 1 }, { level2, 0.35f }, { unison, 3 }, { detune, 0.2f }, { cutoff, 700 }, { reso, 0.6f }, { envAmount, 0.4f },
            { ampS, 0.4f }, { ampR, 0.08f }, { fltD, 0.14f }, { fltS, 0 }, { lfo1Rate, 0 }, { lfo1Depth, 0.45f },
            { arpMode, arpUpDown }, { arpOct, 3 }, { arpGate, 0.45f }, { phaserMix, 0.25f }, { delayMix, 0.35f }, { delayFeedback, 0.55f }, { reverbMix, 0.15f }, { master, -3.5f } },
            "AooAooAoAooAooAo" },
        { "Laser Dakini", {
            { osc1Wave, sine }, { osc2Wave, sine }, { osc2Oct, 2 }, { osc2Env, 36 }, { level2, 0.1f }, { fmAmount, 0.45f }, { cutoff, 9000 }, { reso, 0.15f },
            { envAmount, 0.1f }, { fltD, 0.12f }, { fltS, 0 }, { ampD, 0.3f }, { ampS, 0.25f }, { ampR, 0.3f },
            { phaserMix, 0.35f }, { delayMix, 0.42f }, { delayTime, 2 }, { delayFeedback, 0.68f }, { reverbMix, 0.25f }, { master, -6 } }, nullptr },
        { "Hoover Sunrise", {
            { osc1Wave, pulse }, { osc2Wave, saw }, { osc2Oct, -1 }, { level2, 0.8f }, { levelSub, 0.3f }, { unison, 7 }, { detune, 0.55f }, { spread, 1 },
            { cutoff, 3200 }, { reso, 0.2f }, { envAmount, 0.1f }, { lfo2Dest, toPulseWidth }, { lfo2Rate, 5 }, { lfo2Depth, 0.6f },
            { voiceMode, mono }, { glide, 0.12f }, { ampR, 0.3f }, { phaserMix, 0.3f }, { delayMix, 0.2f }, { reverbMix, 0.25f }, { master, -10.5f } }, nullptr },
        { "Monsoon Pad", {
            { osc2Fine, 12 }, { osc2Oct, 1 }, { level2, 0.35f }, { levelNoise, 0.03f }, { unison, 7 }, { detune, 0.4f }, { spread, 1 },
            { cutoff, 750 }, { reso, 0.3f }, { drive, 0.1f }, { envAmount, 0.2f }, { ampA, 0.9f }, { ampS, 0.9f }, { ampR, 2.2f },
            { fltA, 1.8f }, { fltD, 3 }, { fltS, 0.5f }, { fltR, 2 }, { lfo1Rate, 0 }, { lfo1Shape, 0 }, { lfo1Depth, 0.25f },
            { phaserMix, 0.45f }, { phaserRate, 0.08f }, { delayMix, 0.2f }, { reverbMix, 0.45f }, { reverbSize, 0.9f }, { master, -9.5f } }, nullptr },
        { "Gated Choir", {
            { osc1Wave, pulse }, { osc1PW, 0.4f }, { osc2Fine, -11 }, { level2, 0.7f }, { unison, 5 }, { detune, 0.35f }, { spread, 1 },
            { fltMode, bandpass }, { cutoff, 1100 }, { reso, 0.45f }, { envAmount, 0 }, { lfo1Rate, 1 }, { lfo1Depth, 0.3f },
            { lfo2Dest, toVolume }, { lfo2Shape, 3 }, { lfo2Rate, 7 }, { lfo2Depth, 0.95f }, { ampA, 0.05f }, { ampS, 1 }, { ampR, 0.6f },
            { delayMix, 0.3f }, { reverbMix, 0.35f }, { reverbSize, 0.8f }, { master, -15 } }, nullptr },
        { "Ringing Bells", {
            { osc1Wave, sine }, { osc2Wave, sine }, { osc2Oct, 1 }, { osc2Semi, 7 }, { osc2Fine, 14 }, { level1, 0.35f }, { level2, 0.1f }, { levelRing, 0.8f },
            { fmAmount, 0.12f }, { cutoff, 7000 }, { reso, 0.1f }, { envAmount, 0 }, { ampD, 1.3f }, { ampS, 0 }, { ampR, 1.1f },
            { delayMix, 0.35f }, { delayTime, 5 }, { delayFeedback, 0.5f }, { reverbMix, 0.35f }, { master, -7.5f } }, nullptr },
        { "Acid Squelch", {
            { osc1Wave, pulse }, { level2, 0 }, { cutoff, 380 }, { reso, 0.95f }, { drive, 0.8f }, { envAmount, 0.5f }, { accent, 1 },
            { ampS, 0.7f }, { ampR, 0.04f }, { fltD, 0.13f }, { fltS, 0 }, { voiceMode, legato }, { glide, 0.09f },
            { lfo1Rate, 1 }, { lfo1Depth, 0.4f }, { fxDrive, 0.6f }, { delayMix, 0.25f }, { reverbMix, 0.08f }, { master, -2.5f } }, nullptr },
    };
    return list;
}

void applyPreset (juce::AudioProcessorValueTreeState& apvts, const Preset& preset)
{
    const auto& defs = paramDefs();
    std::array<float, numParams> values;
    for (int i = 0; i < numParams; ++i)
        values[(size_t) i] = defs[(size_t) i].def;
    for (const auto& [p, v] : preset.values)
        values[(size_t) p] = v;
    if (preset.steps != nullptr)
        for (int i = 0; i < 16; ++i)
            values[(size_t) (step1 + i)] = (float) juce::String (".oAs").indexOfChar (preset.steps[i]);

    for (int i = 0; i < numParams; ++i)
    {
        if (i == tempo)
            continue; // a sound must not change the song's tempo
        auto* param = apvts.getParameter (defs[(size_t) i].id);
        param->beginChangeGesture();
        param->setValueNotifyingHost (param->convertTo0to1 (values[(size_t) i]));
        param->endChangeGesture();
    }
}
}
