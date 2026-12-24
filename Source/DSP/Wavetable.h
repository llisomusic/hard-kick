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

    // ---- formas de onda extra (un solo ciclo). Se cargan como wavetable de 1 frame.
    static const juce::StringArray& extraNames()
    {
        static const juce::StringArray n { "Bell", "Buzz", "Distorted Saw", "Fold Saw", "Fold Sine", "Formant A", "Formant O", "Glass", "Growl 1", "Growl 2", "Metal 1", "Metal 2",
                                           "Monster 1", "Monster 2", "Monster 3", "Monster 4", "Monster 5", "Octave Stack", "Organ", "Pulse 10%", "Pulse 40%", "Rectified Sine",
                                           "Screech", "Stair Saw" , "Tri Stack" };
        return n;
    }
    static std::vector<float> extraCycle(int k)
    {
        std::vector<float> c((size_t) N, 0.f);
        const double tp = 6.283185307179586;
        auto hsh = [](int h, int s) { const double v = std::sin(h * 12.9898 + s * 78.233) * 43758.5453; return v - std::floor(v); };
        auto add = [&](const std::vector<std::pair<int, double>>& hs, std::vector<float>& o) { for (int i = 0; i < N; ++i) { double y = 0; const double u = (double) i / N; for (auto& p : hs) y += p.second * std::sin(tp * p.first * u); o[(size_t) i] = (float) y; } };
        const auto n = extraNames()[juce::jlimit(0, extraNames().size() - 1, k)];
        auto tri = [](double u) { u -= std::floor(u); return u < 0.25 ? 4 * u : (u < 0.75 ? 2 - 4 * u : 4 * u - 4); };
        if (n.startsWith("Monster"))
        {
            const int m = n.getTrailingIntValue() - 1;
            static const double pw[] { 0.7, 1.0, 0.5, 1.3, 0.9 }, phs[] { 0.3, 1.0, 0.6, 0.15, 1.0 };
            for (int i = 0; i < N; ++i)
            {
                double y = 0; const double u = (double) i / N;
                for (int h = 1; h <= 48; ++h) y += std::pow((double) h, -pw[m]) * (0.35 + 0.65 * hsh(h, m + 1)) * std::sin(tp * (h * u + phs[m] * hsh(h, m + 7)));
                c[(size_t) i] = (float) y;
            }
        }
        else if (n == "Bell") add({ { 1, 1.0 }, { 3, 0.7 }, { 4, 0.5 }, { 6, 0.35 }, { 9, 0.25 } }, c);
        else if (n == "Buzz") { std::vector<std::pair<int, double>> h; for (int i = 1; i <= 40; ++i) h.push_back({ i, 0.5 }); add(h, c); }
        else if (n == "Organ") add({ { 1, 1.0 }, { 2, 0.8 }, { 3, 0.6 }, { 4, 0.5 }, { 6, 0.3 }, { 8, 0.2 } }, c);
        else if (n == "Octave Stack") add({ { 1, 1.0 }, { 2, 0.7 }, { 4, 0.5 }, { 8, 0.35 }, { 16, 0.25 } }, c);
        else if (n == "Glass") add({ { 1, 1.0 }, { 5, 0.6 }, { 7, 0.5 }, { 11, 0.4 }, { 13, 0.3 } }, c);
        else if (n == "Screech") { std::vector<std::pair<int, double>> h { { 1, 0.5 } }; for (int i = 8; i <= 14; ++i) h.push_back({ i, 1.0 }); add(h, c); }
        else if (n == "Metal 2") add({ { 1, 1.0 }, { 4, 0.8 }, { 7, 0.7 }, { 11, 0.6 }, { 14, 0.5 }, { 19, 0.4 } }, c);
        else if (n == "Formant A" || n == "Formant O")
        {
            const bool a = n == "Formant A"; std::vector<std::pair<int, double>> h;
            for (int i = 1; i <= 24; ++i) { const double g = a ? std::exp(-std::pow((i - 5) / 2.0, 2)) + 0.7 * std::exp(-std::pow((i - 9) / 2.5, 2)) : std::exp(-std::pow((i - 3) / 1.6, 2)) + 0.5 * std::exp(-std::pow((i - 6) / 2.0, 2)); h.push_back({ i, g + 0.02 }); }
            add(h, c);
        }
        else for (int i = 0; i < N; ++i)
        {
            const double u = (double) i / N; double y = 0;
            if (n == "Distorted Saw") y = std::tanh(3.0 * (2 * u - 1));
            else if (n == "Fold Saw") y = std::sin(3.0 * 3.141592653589793 * (2 * u - 1));
            else if (n == "Fold Sine") y = std::sin(4.0 * std::sin(tp * u));
            else if (n == "Growl 1") y = std::sin(tp * u + 4.0 * std::sin(2 * tp * u));
            else if (n == "Growl 2") y = std::tanh(4.0 * (std::sin(tp * u) + 0.6 * std::sin(3 * tp * u + 1.0)));
            else if (n == "Metal 1") y = std::sin(tp * 3 * u) * std::sin(tp * 5 * u) + std::sin(tp * u);
            else if (n == "Pulse 10%") y = u < 0.1 ? 1.0 : -1.0;
            else if (n == "Pulse 40%") y = u < 0.4 ? 1.0 : -1.0;
            else if (n == "Rectified Sine") y = std::abs(std::sin(tp * u));
            else if (n == "Stair Saw") y = std::floor(u * 8) / 7.0 * 2 - 1;
            else if (n == "Tri Stack") y = tri(u) + 0.5 * tri(2 * u) + 0.33 * tri(3 * u);
            c[(size_t) i] = (float) y;
        }
        double mean = 0; for (float v : c) mean += v; mean /= N; for (auto& v : c) v -= (float) mean;   // sin DC
        return c;
    }

public:
    const float* rawData() const noexcept { return data.data(); }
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
