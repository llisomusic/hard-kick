#pragma once
#include <vector>
#include <cmath>
#include <algorithm>
#include <complex>
#include <juce_dsp/juce_dsp.h>

namespace hk
{
// Wavetables con mipmaps (una tabla por octava) generadas por síntesis aditiva => sin aliasing en los armónicos.
class WaveTables
{
public:
    static constexpr int N = 2048, kFrames = 8, kLevels = 11, kMaxHarm = 1023;
    static const WaveTables& get() { static WaveTables w; return w; }

    inline int levelFor(float f, float sr) const noexcept
    {
        float x = f * (2.0f * (float) kMaxHarm / sr);
        if (x < 1.0f) return 0;
        return std::min(kLevels - 1, std::ilogb(x) + 1);
    }

    static inline float lookupData(const float* d, int frames, float pos, float ph, int level) noexcept
    {
        const float fp = pos * (float) (frames - 1);
        int f0 = (int) fp;
        if (f0 > frames - 2) f0 = frames - 2;
        if (f0 < 0) f0 = 0;
        const float fr = frames > 1 ? fp - (float) f0 : 0.f;
        const float* a = d + ((size_t) f0 * kLevels + (size_t) level) * N;
        const float* b = frames > 1 ? a + (size_t) kLevels * N : a;
        const float x = ph * (float) N;
        int i = (int) x;
        const float t = x - (float) i;
        i &= N - 1;
        const int j = (i + 1) & (N - 1);
        const float va = a[i] + (a[j] - a[i]) * t;
        const float vb = b[i] + (b[j] - b[i]) * t;
        return va + (vb - va) * fr;
    }

    inline float lookup(float pos, float ph, int level) const noexcept { return lookupData(data.data(), kFrames, pos, ph, level); }

    // Construye una wavetable (frames x mipmaps) desde audio mono. Un ciclo corto -> 1 frame; audio largo -> hasta 64 frames de 2048.
    static std::vector<float> fromAudio(const std::vector<float>& x, int& framesOut)
    {
        std::vector<std::vector<float>> fr;
        if ((int) x.size() < N * 2)
        {
            std::vector<float> f((size_t) N, 0.f);
            if (x.size() >= 2)
                for (int i = 0; i < N; ++i)
                {
                    const double p = (double) i * (double) (x.size() - 1) / (double) N; const size_t a = (size_t) p;
                    f[(size_t) i] = x[a] + (x[std::min(a + 1, x.size() - 1)] - x[a]) * (float) (p - (double) a);
                }
            fr.push_back(f); fr.push_back(f);
        }
        else
        {
            const int total = (int) x.size() / N, count = std::min(total, 64);
            for (int k = 0; k < count; ++k)
            {
                const int idx = count == 1 ? 0 : k * (total - 1) / (count - 1);
                fr.emplace_back(x.begin() + (long) idx * N, x.begin() + (long) idx * N + N);
            }
            if (fr.size() == 1) fr.push_back(fr[0]);
        }
        const int F = (int) fr.size(); framesOut = F;
        std::vector<float> out((size_t) F * kLevels * N, 0.f);
        juce::dsp::FFT fft(11);
        std::vector<std::complex<float>> in((size_t) N), spec((size_t) N), tmp((size_t) N), res((size_t) N);
        for (int f = 0; f < F; ++f)
        {
            for (int i = 0; i < N; ++i) in[(size_t) i] = { fr[(size_t) f][(size_t) i], 0.f };
            fft.perform(in.data(), spec.data(), false);
            double peak = 0.0;
            for (int lv = 0; lv < kLevels; ++lv)
            {
                const int H = std::max(1, kMaxHarm >> lv);
                std::fill(tmp.begin(), tmp.end(), std::complex<float>(0.f, 0.f));
                for (int k = 1; k <= H; ++k)
                {
                    const double xx = 3.141592653589793 * k / (H + 1), sg = std::sin(xx) / xx;
                    tmp[(size_t) k] = spec[(size_t) k] * (float) sg; tmp[(size_t) (N - k)] = spec[(size_t) (N - k)] * (float) sg;
                }
                fft.perform(tmp.data(), res.data(), true);
                float* o = &out[((size_t) f * kLevels + (size_t) lv) * N];
                for (int i = 0; i < N; ++i) { o[i] = res[(size_t) i].real(); if (lv == 0) peak = std::max(peak, (double) std::abs(o[i])); }
            }
            const float g = peak > 1.0e-9 ? (float) (0.95 / peak) : 0.f;
            for (int lv = 0; lv < kLevels; ++lv) { float* o = &out[((size_t) f * kLevels + (size_t) lv) * N]; for (int i = 0; i < N; ++i) o[i] *= g; }
        }
        return out;
    }

private:
    std::vector<float> data;

    static double frameFn(int f, double u)
    {
        const double tp = 6.283185307179586;
        switch (f)
        {
            case 0: return std::sin(tp * u);
            case 1: return u < 0.25 ? 4 * u : (u < 0.75 ? 2 - 4 * u : 4 * u - 4);
            case 2: return u < 0.5 ? 2 * u : 2 * u - 2;
            case 3: return u < 0.5 ? 1.0 : -1.0;
            case 4: return std::tanh(3.0 * std::sin(tp * u));
            case 5: return std::max(0.0, std::sin(tp * u));
            case 6: return u < 0.25 ? 1.0 : -1.0;
            default: return std::sin(tp * u + 2.0 * std::sin(tp * u));
        }
    }

    WaveTables()
    {
        data.assign((size_t) kFrames * kLevels * N, 0.0f);
        std::vector<double> sinT(N), cosT(N);
        for (int i = 0; i < N; ++i) { sinT[(size_t) i] = std::sin(6.283185307179586 * i / N); cosT[(size_t) i] = std::cos(6.283185307179586 * i / N); }

        std::vector<double> a(kMaxHarm + 1), b(kMaxHarm + 1), w(N);
        for (int f = 0; f < kFrames; ++f)
        {
            for (int i = 0; i < N; ++i) w[(size_t) i] = frameFn(f, (double) i / N);
            for (int k = 1; k <= kMaxHarm; ++k)
            {
                double sa = 0, sb = 0;
                for (int i = 0; i < N; ++i) { int idx = (int) (((long long) k * i) & (N - 1)); sa += w[(size_t) i] * cosT[(size_t) idx]; sb += w[(size_t) i] * sinT[(size_t) idx]; }
                a[(size_t) k] = 2.0 * sa / N; b[(size_t) k] = 2.0 * sb / N;
            }
            double peak = 0;
            for (int lv = 0; lv < kLevels; ++lv)
            {
                int H = std::max(1, kMaxHarm >> lv);
                float* out = &data[((size_t) f * kLevels + (size_t) lv) * N];
                for (int i = 0; i < N; ++i) out[i] = 0.0f;
                for (int k = 1; k <= H; ++k)
                {
                    double x = 3.141592653589793 * k / (H + 1);
                    double sigma = std::sin(x) / x; // Lanczos: reduce Gibbs
                    double ak = a[(size_t) k] * sigma, bk = b[(size_t) k] * sigma;
                    for (int i = 0; i < N; ++i) { int idx = (int) (((long long) k * i) & (N - 1)); out[i] += (float) (ak * cosT[(size_t) idx] + bk * sinT[(size_t) idx]); }
                }
                if (lv == 0) for (int i = 0; i < N; ++i) peak = std::max(peak, (double) std::abs(out[i]));
            }
            float g = peak > 1e-6 ? (float) (0.95 / peak) : 1.0f;
            for (int lv = 0; lv < kLevels; ++lv)
            {
                float* out = &data[((size_t) f * kLevels + (size_t) lv) * N];
                for (int i = 0; i < N; ++i) out[i] *= g;
            }
        }
    }
};
} // namespace hk
