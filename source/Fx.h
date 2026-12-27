#pragma once
#include "Synth.h"
#include <juce_dsp/juce_dsp.h>

namespace ghum
{
class Fx
{
public:
    void prepare (double sampleRate, int maxBlock)
    {
        rate = (float) sampleRate;
        phaser.prepare ({ sampleRate, (juce::uint32) maxBlock, 2 });
        phaser.setCentreFrequency (900);
        phaser.setDepth (0.7f);
        phaser.setFeedback (0.55f);
        reverb.setSampleRate (sampleRate);
        // Longest delay: one beat at 40 BPM.
        for (auto& line : delay) line.assign ((size_t) (sampleRate * 1.5) + 4, 0.0f);
        masterGain.reset (sampleRate, 0.02);
        delayMixSmooth.reset (sampleRate, 0.02);
        reset();
    }

    void reset()
    {
        phaser.reset();
        reverb.reset();
        for (auto& line : delay) std::fill (line.begin(), line.end(), 0.0f);
        for (auto& x : low) x = 0;
        for (auto& x : high) x = 0;
        write = 0;
        delaySamples = -1;
    }

    void process (juce::AudioBuffer<float>& buffer, int n, const Patch& p, double bpm)
    {
        auto* left = buffer.getWritePointer (0);
        auto* right = buffer.getWritePointer (1);

        if (p[phaserMix] > 0.001f)
        {
            phaser.setRate (p[phaserRate]);
            phaser.setMix (p[phaserMix] * 0.5f); // an even blend gives the deepest notches
            juce::dsp::AudioBlock<float> block (buffer);
            auto part = block.getSubsetChannelBlock (0, 2).getSubBlock (0, (size_t) n);
            phaser.process (juce::dsp::ProcessContextReplacing<float> (part));
        }

        processDelay (left, right, n, p, bpm);

        // Zero wet still runs so the tail survives a sweep of the mix knob.
        juce::Reverb::Parameters r;
        r.roomSize = 0.4f + 0.58f * p[reverbSize];
        r.damping = 0.45f;
        r.wetLevel = p[reverbMix] * 0.35f;
        r.dryLevel = 0.5f * (1 - 0.3f * p[reverbMix]); // juce::Reverb scales dry by 2
        reverb.setParameters (r);
        reverb.processStereo (left, right, n);

        masterGain.setTargetValue (juce::Decibels::decibelsToGain (p[master]));
        for (int i = 0; i < n; ++i)
        {
            const float gain = masterGain.getNextValue();
            left[i]  = ceiling (left[i] * gain);
            right[i] = ceiling (right[i] * gain);
        }
    }

    // Transparent below -3.5 dBFS, then bends smoothly towards full scale.
    static float ceiling (float x)
    {
        constexpr float knee = 0.67f;
        const float size = std::abs (x);
        if (size <= knee)
            return x;
        return std::copysign (knee + (1 - knee) * std::tanh ((size - knee) / (1 - knee)), x);
    }

private:
    float rate = 44100;
    juce::dsp::Phaser<float> phaser;
    juce::Reverb reverb;
    std::vector<float> delay[2];
    float low[2] {}, high[2] {};
    size_t write = 0;
    float delaySamples = -1;
    juce::SmoothedValue<float> masterGain, delayMixSmooth;

    float read (const std::vector<float>& line, float samples) const
    {
        const auto size = (float) line.size();
        float position = (float) write - samples;
        if (position < 0) position += size;
        const auto i = juce::jmin ((size_t) position, line.size() - 1);
        const float frac = position - (float) i;
        const float next = line[i + 1 == line.size() ? 0 : i + 1];
        return line[i] + (next - line[i]) * frac;
    }

    // Ping-pong: the input enters on the left and each repeat crosses over.
    void processDelay (float* left, float* right, int n, const Patch& p, double bpm)
    {
        const float wanted = juce::jlimit (8.0f, (float) delay[0].size() - 4,
                                           delayBeats (p.choice (delayTime)) * 60.0f / (float) bpm * rate);
        if (delaySamples < 0)
            delaySamples = wanted;
        const float follow = 1 - std::exp (-1 / (0.05f * rate));
        const float lowCoef = 1 - std::exp (-juce::MathConstants<float>::twoPi * juce::jmin (p[delayTone], rate * 0.45f) / rate);
        const float highCoef = 1 - std::exp (-juce::MathConstants<float>::twoPi * 180 / rate);
        delayMixSmooth.setTargetValue (p[delayMix]);

        for (int i = 0; i < n; ++i)
        {
            delaySamples += (wanted - delaySamples) * follow;
            float wet[2];
            for (int c = 0; c < 2; ++c)
            {
                low[c] += (read (delay[c], delaySamples) - low[c]) * lowCoef;
                high[c] += (low[c] - high[c]) * highCoef;
                wet[c] = low[c] - high[c]; // repeats lose lows and highs, so they sit behind the lead
            }
            delay[0][write] = 0.5f * (left[i] + right[i]) + fastTanh (wet[1] * p[delayFeedback]);
            delay[1][write] = fastTanh (wet[0]);
            if (++write == delay[0].size()) write = 0;

            const float mix = delayMixSmooth.getNextValue();
            left[i]  += wet[0] * mix;
            right[i] += wet[1] * mix;
        }
    }
};
}
