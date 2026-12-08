#pragma once
#include <juce_dsp/juce_dsp.h>
#include <algorithm>
#include <cmath>
#include <complex>
#include <memory>
#include <vector>

// Doi cao do va formant doc lap (phase vocoder khoa pha theo dinh pho,
// duong bao pho lay bang cepstrum). Moi kenh dung mot doi tuong.
class Shifter
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        const int order = sr > 128000 ? 13 : sr > 64000 ? 12 : 11;
        n = 1 << order;
        hop = n / 4;
        fft = std::make_unique<juce::dsp::FFT> (order);
        window.resize ((size_t) n);
        for (int i = 0; i < n; ++i)
            window[(size_t) i] = 0.5f - 0.5f * std::cos (twoPi * (float) i / (float) n);
        in.resize ((size_t) n);
        out.resize ((size_t) n);
        dry.resize ((size_t) n);
        raw.resize ((size_t) n);
        diff.resize ((size_t) n);
        for (auto* v : { &time, &spec, &cep })
            v->resize ((size_t) n);
        const auto bins = (size_t) (n / 2 + 1);
        mag.resize (bins);
        env.resize (bins);
        rot.resize (bins);
        newRot.resize (bins);
        shifted.resize (bins);
        peaks.reserve (bins);
        reset();
    }

    void reset()
    {
        std::fill (in.begin(), in.end(), 0.0f);
        std::fill (out.begin(), out.end(), 0.0f);
        std::fill (dry.begin(), dry.end(), 0.0f);
        std::fill (rot.begin(), rot.end(), 0.0f);
        pos = 0;
        correction = 0.0f;
        count = 0;
    }

    int latency() const { return n; }

    // scale: 0 = moi nua cung, 1 = truong, 2 = thu; key: 0 = C ... 11 = B
    void setTuning (int newKey, int scale, float newSpeedMs)
    {
        key = newKey;
        mask = scale == 1 ? 0xab5 : scale == 2 ? 0x5ad : 0xfff;
        speedMs = newSpeedMs;
    }

    float process (float x, float pitchRatio, float formantRatio, float mix, float tune = 0.0f)
    {
        const auto p = (size_t) pos;
        const float delayed = dry[p];   // tin hieu goc tre dung n mau
        const float wet = out[p];
        dry[p] = x;
        in[p] = x;
        out[p] = 0.0f;
        pos = (pos + 1) % n;
        if (++count >= hop)
        {
            count = 0;
            frame (pitchRatio, formantRatio, tune);
        }
        return delayed + mix * (wet - delayed);
    }

private:
    using Cpx = juce::dsp::Complex<float>;
    static constexpr float twoPi = 6.283185307179586f;

    void frame (float pitch, float formant, float tune)
    {
        const int half = n / 2;
        for (int i = 0; i < n; ++i)
            time[(size_t) i] = { in[(size_t) ((pos + i) % n)] * window[(size_t) i], 0.0f };
        fft->perform (time.data(), spec.data(), false);

        for (int k = 0; k <= half; ++k)
            mag[(size_t) k] = std::abs (spec[(size_t) k]);

        // "chat AI": keo cao do dau ra ve dung not (ban cung)
        const float f0 = tune > 0.0f ? detect() : 0.0f;
        if (f0 > 0.0f)
        {
            const float note = 69.0f + 12.0f * std::log2 (f0 * pitch / 440.0f);
            const float target = tune * (snap (note) - note);
            const float alpha = speedMs > 0.0f
                                    ? 1.0f - std::exp (-1000.0f * (float) hop / (float) (sr * speedMs))
                                    : 1.0f;
            correction += alpha * (target - correction);
            pitch *= std::pow (2.0f, correction / 12.0f);
        }

        // duong bao pho: lam muot log-bien do bang cach cat cepstrum
        for (int i = 0; i < n; ++i)
            time[(size_t) i] = { std::log (mag[(size_t) (i <= half ? i : n - i)] + 1.0e-6f), 0.0f };
        fft->perform (time.data(), cep.data(), true);
        const int lifter = std::max (8, (int) (sr * 0.0016));
        for (int i = lifter + 1; i < n - lifter; ++i)
            cep[(size_t) i] = { 0.0f, 0.0f };
        fft->perform (cep.data(), time.data(), false);
        for (int k = 0; k <= half; ++k)
            env[(size_t) k] = std::exp (time[(size_t) k].real());

        peaks.clear();
        for (int k = 2; k < half - 1; ++k)
        {
            const float m = mag[(size_t) k];
            if (m > mag[(size_t) (k - 1)] && m > mag[(size_t) (k - 2)]
                && m >= mag[(size_t) (k + 1)] && m >= mag[(size_t) (k + 2)])
                peaks.push_back (k);
        }

        std::fill (shifted.begin(), shifted.end(), Cpx {});
        std::fill (newRot.begin(), newRot.end(), 0.0f);

        for (size_t i = 0; i < peaks.size(); ++i)
        {
            const int k = peaks[i];
            const int lo = i == 0 ? 0 : (peaks[i - 1] + k) / 2 + 1;
            const int hi = i + 1 == peaks.size() ? half : (k + peaks[i + 1]) / 2;

            // noi suy parabol de lay tan so dinh chinh xac
            const float a = std::log (mag[(size_t) (k - 1)] + 1.0e-9f);
            const float b = std::log (mag[(size_t) k] + 1.0e-9f);
            const float c = std::log (mag[(size_t) (k + 1)] + 1.0e-9f);
            const float den = a - 2.0f * b + c;
            const float frac = std::abs (den) > 1.0e-9f ? 0.5f * (a - c) / den : 0.0f;
            const float delta = ((float) k + frac) * (pitch - 1.0f);   // tinh theo bin
            const int move = (int) std::lround (delta);
            const float phase = std::remainder (rot[(size_t) k] + twoPi * delta * (float) hop / (float) n, twoPi);
            const Cpx turn = std::polar (1.0f, phase);

            for (int j = lo; j <= hi; ++j)
            {
                newRot[(size_t) j] = phase;
                const int t = j + move;
                if (t >= 0 && t <= half)
                    shifted[(size_t) t] += spec[(size_t) j] / env[(size_t) j] * turn;
            }
        }
        rot.swap (newRot);

        for (int k = 0; k <= half; ++k)
        {
            const float src = std::min ((float) k / formant, (float) half);
            const int i0 = (int) src;
            const int i1 = std::min (i0 + 1, half);
            const float e = env[(size_t) i0] + (src - (float) i0) * (env[(size_t) i1] - env[(size_t) i0]);
            time[(size_t) k] = shifted[(size_t) k] * e;
            if (k > 0 && k < half)
                time[(size_t) (n - k)] = std::conj (time[(size_t) k]);
        }
        fft->perform (time.data(), spec.data(), true);

        // cong chong lap: cua so Hann binh phuong voi 4x overlap co tong = 1.5
        for (int i = 0; i < n; ++i)
            out[(size_t) ((pos + i) % n)] += spec[(size_t) i].real() * window[(size_t) i] / 1.5f;
    }

    // tan so co ban bang thuat toan YIN tren mien thoi gian; 0 = khong co giong
    float detect()
    {
        const int w = n / 2;
        const int first = (int) (sr / 900.0);
        const int last = std::min ((int) (sr / 70.0), n - w - 2);
        const int start = (n - w - last - 1) / 2;
        for (int i = 0; i < n; ++i)
            raw[(size_t) i] = in[(size_t) ((pos + i) % n)];

        float sum = 0.0f;
        diff[0] = 1.0f;
        for (int lag = 1; lag <= last + 1; ++lag)
        {
            float d = 0.0f;
            for (int i = 0; i < w; ++i)
            {
                const float e = raw[(size_t) (start + i)] - raw[(size_t) (start + i + lag)];
                d += e * e;
            }
            sum += d;
            diff[(size_t) lag] = sum > 1.0e-6f ? d * (float) lag / sum : 1.0f;
        }
        for (int lag = first; lag <= last; ++lag)
        {
            if (diff[(size_t) lag] >= 0.15f)
                continue;
            while (lag < last && diff[(size_t) (lag + 1)] < diff[(size_t) lag])
                ++lag;
            const float a = diff[(size_t) (lag - 1)], b = diff[(size_t) lag], c = diff[(size_t) (lag + 1)];
            const float den = a - 2.0f * b + c;
            const float frac = std::abs (den) > 1.0e-9f ? 0.5f * (a - c) / den : 0.0f;
            return (float) sr / ((float) lag + frac);
        }
        return 0.0f;
    }

    // not gan nhat (so MIDI) nam trong gam da chon
    float snap (float note) const
    {
        float best = std::round (note), dist = 100.0f;
        const int centre = (int) std::lround (note);
        for (int m = centre - 3; m <= centre + 3; ++m)
            if ((mask >> (((m - key) % 12 + 12) % 12)) & 1)
                if (std::abs ((float) m - note) < dist)
                {
                    dist = std::abs ((float) m - note);
                    best = (float) m;
                }
        return best;
    }

    int key = 0, mask = 0xfff;
    float speedMs = 0.0f, correction = 0.0f;
    std::vector<float> raw, diff;
    double sr = 48000.0;
    int n = 2048, hop = 512, pos = 0, count = 0;
    std::unique_ptr<juce::dsp::FFT> fft;
    std::vector<float> window, in, out, dry, mag, env, rot, newRot;
    std::vector<Cpx> time, spec, cep, shifted;
    std::vector<int> peaks;
};
