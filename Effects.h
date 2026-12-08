#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>

// Chuoi hieu ung mic: Sang tieng -> Nen -> Echo -> Vang. Num o 0 thi bo qua.
class Effects
{
public:
    void prepare (double sampleRate, int blockSize)
    {
        sr = sampleRate;
        const juce::dsp::ProcessSpec spec { sr, (juce::uint32) blockSize, 1 };
        for (int ch = 0; ch < 2; ++ch)
        {
            comp[ch].prepare (spec);
            comp[ch].setAttack (8.0f);
            comp[ch].setRelease (120.0f);
        }
        echoLine.setSize (2, (int) (sr * 0.32));   // echo 320 ms
        reverb.setSampleRate (sr);
        reset();
    }

    void reset()
    {
        for (int ch = 0; ch < 2; ++ch)
        {
            comp[ch].reset();
            low[ch] = 0.0f;
        }
        echoLine.clear();
        reverb.reset();
        pos = 0;
        limiterGain = 1.0f;
    }

    // chan dinh o -1 dB: ha ngay khi vuot, nha dan trong khoang 80 ms, khong them do tre
    void limit (juce::AudioBuffer<float>& buffer)
    {
        constexpr float ceiling = 0.891f;
        const float release = 1.0f - std::exp (-1.0f / (float) (sr * 0.08));
        const int channels = juce::jmin (2, buffer.getNumChannels());
        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            float peak = 0.0f;
            for (int ch = 0; ch < channels; ++ch)
                peak = juce::jmax (peak, std::abs (buffer.getSample (ch, i)));
            const float wanted = peak > ceiling ? ceiling / peak : 1.0f;
            limiterGain = wanted < limiterGain ? wanted : limiterGain + release * (wanted - limiterGain);
            for (int ch = 0; ch < channels; ++ch)
                buffer.setSample (ch, i, buffer.getSample (ch, i) * limiterGain);
        }
    }

    // moi tham so tu 0 den 1
    void process (juce::AudioBuffer<float>& buffer, float bright, float press, float echo, float room)
    {
        const int channels = juce::jmin (2, buffer.getNumChannels());
        const int samples = buffer.getNumSamples();
        const float coeff = 1.0f - std::exp (-6.2831853f * 4000.0f / (float) sr);
        const float makeup = juce::Decibels::decibelsToGain (press * 8.0f);

        for (int ch = 0; ch < channels; ++ch)
        {
            auto* d = buffer.getWritePointer (ch);
            comp[ch].setThreshold (-30.0f * press);
            comp[ch].setRatio (1.0f + 3.0f * press);
            for (int i = 0; i < samples; ++i)
            {
                low[ch] += coeff * (d[i] - low[ch]);
                d[i] += 2.0f * bright * (d[i] - low[ch]);   // nang dai cao
                if (press > 0.0f)
                    d[i] = comp[ch].processSample (0, d[i]) * makeup;
            }
        }

        const int length = echoLine.getNumSamples();
        for (int i = 0; i < samples; ++i)
        {
            for (int ch = 0; ch < channels; ++ch)
            {
                auto* d = buffer.getWritePointer (ch);
                const float old = echoLine.getSample (ch, pos);
                echoLine.setSample (ch, pos, d[i] + 0.35f * old);
                d[i] += 0.6f * echo * old;
            }
            pos = (pos + 1) % length;
        }

        if (room <= 0.0f)
        {
            if (wasWet)
                reverb.reset();
            wasWet = false;
            return;
        }
        wasWet = true;
        juce::Reverb::Parameters p;
        p.roomSize = 0.6f;
        p.damping = 0.4f;
        p.dryLevel = 0.5f;             // juce nhan doi: 0.5 = giu nguyen tieng goc
        p.wetLevel = 0.3f * room;
        p.width = 1.0f;
        reverb.setParameters (p);
        if (channels == 2)
            reverb.processStereo (buffer.getWritePointer (0), buffer.getWritePointer (1), samples);
        else
            reverb.processMono (buffer.getWritePointer (0), samples);
    }

private:
    double sr = 48000.0;
    juce::dsp::Compressor<float> comp[2];
    juce::AudioBuffer<float> echoLine;
    juce::Reverb reverb;
    float low[2] {};
    float limiterGain = 1.0f;
    int pos = 0;
    bool wasWet = false;
};
