#pragma once
#include <cmath>
#include <algorithm>
#include <vector>
#include "../Params.h"

namespace hk
{
inline float fastTanh(float x) noexcept
{
    x = std::max(-3.0f, std::min(3.0f, x));
    const float x2 = x * x;
    return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}

struct Svf
{
    float ic1 = 0.f, ic2 = 0.f;
    inline void reset() noexcept { ic1 = ic2 = 0.f; }
    inline void tick(float x, float a1, float a2, float a3, float& bp, float& lp) noexcept
    {
        const float v3 = x - ic2;
        const float v1 = a1 * ic1 + a2 * v3;
        const float v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.f * v1 - ic1;
        ic2 = 2.f * v2 - ic2;
        bp = v1; lp = v2;
    }
};

// Filtro estéreo multimodo: LP/HP 12-24, band, notch, peak, comb, formant, ladder con drive.
class StereoFilter
{
public:
    void prepare(double sampleRate)
    {
        sr = (float) sampleRate;
        for (auto& b : comb) b.assign(kCombMax, 0.f);
        reset();
    }

    void reset()
    {
        for (int c = 0; c < 2; ++c)
        {
            s1[c].reset(); s2[c].reset(); s3[c].reset(); s4[c].reset();
            for (auto& f : fm[c]) f.reset();
            for (auto& v : lad[c]) v = 0.f;
            p1[c] = apFbS[c] = rph[c] = 0.f; for (auto& v : apS[c]) v = 0.f;
            combPos[c] = 0;
        }
        for (auto& b : comb) std::fill(b.begin(), b.end(), 0.f);
    }

    void setParams(int t, float cutoff, float res, float driveAmt)
    {
        type = t;
        fc = std::max(16.f, std::min(cutoff, 0.46f * sr));
        resv = res;
        float Q = 0.5f + res * res * 18.f;
        if (t == FT_LP36 || t == FT_HP36) Q = std::max(0.5f, std::pow(Q, 1.f / 3.f));   // resonancia repartida entre etapas para no explotar
        else if (t == FT_LP48 || t == FT_HP48) Q = std::max(0.5f, std::pow(Q, 1.f / 4.f));
        else if (t == FT_BP24 || t == FT_Notch24) Q = std::max(0.5f, std::pow(Q, 0.5f));
        k = 1.f / Q;
        g = std::tan(3.14159265f * fc / sr);
        a1 = 1.f / (1.f + g * (g + k)); a2 = g * a1; a3 = g * a2;
        drive = driveAmt;
        g1 = 1.f - std::exp(-6.2831853f * fc / sr);
        { const float tg = std::tan(3.14159265f * std::min(fc, 0.45f * sr) / sr); apA = (tg - 1.f) / (tg + 1.f); apFb = res * 0.9f; }
        rInc = fc / sr;
        dg = 1.f + driveAmt * 9.f;
        dgInv = 1.f / fastTanh(dg);

        if (t == FT_CombP || t == FT_CombN)
        {
            combDelay = std::max(2.f, std::min(sr / fc, (float) (kCombMax - 4)));
            combFb = std::min(0.97f, res * 0.97f);
        }
        else if (t == FT_Ladder || t == FT_Diode || t == FT_SallenKey)
        {
            lg = 1.f - std::exp(-6.2831853f * fc / sr);
            lk = res * 4.1f;
        }
        else if (t == FT_Formant)
        {
            static const float V[5][3] = { { 800, 1150, 2900 }, { 400, 1600, 2700 }, { 350, 1700, 2700 }, { 450, 800, 2830 }, { 325, 700, 2530 } };
            float pos = std::log2(fc / 80.f) / std::log2(250.f);
            pos = std::max(0.f, std::min(1.f, pos)) * 3.999f;
            const int i0 = (int) pos; const float fr = pos - (float) i0;
            const float q = 4.f + res * 14.f, kk = 1.f / q;
            for (int b = 0; b < 3; ++b)
            {
                const float f = V[i0][b] + (V[i0 + 1][b] - V[i0][b]) * fr;
                const float gg = std::tan(3.14159265f * std::min(f, 0.45f * sr) / sr);
                fa1[b] = 1.f / (1.f + gg * (gg + kk)); fa2[b] = gg * fa1[b]; fa3[b] = gg * fa2[b]; fk[b] = kk;
            }
        }
    }

    inline void process(float& l, float& r) noexcept { l = tick(0, l); r = tick(1, r); }

    inline float tick(int c, float x) noexcept
    {
        if (drive > 0.0005f && type != FT_Ladder && type != FT_Diode && type != FT_SallenKey) x = fastTanh(x * dg) * dgInv;
        float bp = 0.f, lp = 0.f;
        switch (type)
        {
            case FT_LP12: s1[c].tick(x, a1, a2, a3, bp, lp); return lp;
            case FT_LP24: s1[c].tick(x, a1, a2, a3, bp, lp); s2[c].tick(lp, a1, a2, a3, bp, lp); return lp;
            case FT_HP12: s1[c].tick(x, a1, a2, a3, bp, lp); return x - k * bp - lp;
            case FT_HP24: { s1[c].tick(x, a1, a2, a3, bp, lp); const float h = x - k * bp - lp;
                            s2[c].tick(h, a1, a2, a3, bp, lp); return h - k * bp - lp; }
            case FT_BP:   s1[c].tick(x, a1, a2, a3, bp, lp); return k * bp;
            case FT_Notch:s1[c].tick(x, a1, a2, a3, bp, lp); return x - k * bp;
            case FT_Peak: s1[c].tick(x, a1, a2, a3, bp, lp); return x + k * bp * (resv * 4.f);
            case FT_CombP:
            case FT_CombN:
            {
                auto& b = comb[c]; int& w = combPos[c];
                float rp = (float) w - combDelay; if (rp < 0.f) rp += (float) kCombMax;
                const int i0 = (int) rp; const int i1 = (i0 + 1) % kCombMax; const float fr = rp - (float) i0;
                const float d = b[(size_t) i0] + (b[(size_t) i1] - b[(size_t) i0]) * fr;
                const float y = x + (type == FT_CombP ? combFb : -combFb) * d;
                b[(size_t) w] = std::max(-8.f, std::min(8.f, y));
                w = (w + 1) % kCombMax;
                return y * (1.f - combFb * 0.5f);
            }
            case FT_Formant:
            {
                float o = 0.f;
                for (int bnd = 0; bnd < 3; ++bnd) { fm[c][bnd].tick(x, fa1[bnd], fa2[bnd], fa3[bnd], bp, lp); o += fk[bnd] * bp; }
                return o * 0.8f;
            }
            case FT_Ladder:
            {
                float u = x * (1.f + drive * 4.f) - lk * lad[c][3];
                u = fastTanh(u);
                for (int i = 0; i < 4; ++i) { lad[c][i] += lg * (u - fastTanh(lad[c][i])); u = lad[c][i]; }
                return lad[c][3] * (1.f + lk * 0.18f) / (1.f + drive * 0.8f);
            }
            case FT_LP36: s1[c].tick(x, a1, a2, a3, bp, lp); s2[c].tick(lp, a1, a2, a3, bp, lp); s3[c].tick(lp, a1, a2, a3, bp, lp); return lp;
            case FT_LP48: s1[c].tick(x, a1, a2, a3, bp, lp); s2[c].tick(lp, a1, a2, a3, bp, lp); s3[c].tick(lp, a1, a2, a3, bp, lp); s4[c].tick(lp, a1, a2, a3, bp, lp); return lp;
            case FT_HP36: { s1[c].tick(x, a1, a2, a3, bp, lp); float h = x - k * bp - lp;
                            s2[c].tick(h, a1, a2, a3, bp, lp); h = h - k * bp - lp; s3[c].tick(h, a1, a2, a3, bp, lp); return h - k * bp - lp; }
            case FT_HP48: { s1[c].tick(x, a1, a2, a3, bp, lp); float h = x - k * bp - lp;
                            s2[c].tick(h, a1, a2, a3, bp, lp); h = h - k * bp - lp; s3[c].tick(h, a1, a2, a3, bp, lp); h = h - k * bp - lp;
                            s4[c].tick(h, a1, a2, a3, bp, lp); return h - k * bp - lp; }
            case FT_BP24: { s1[c].tick(x, a1, a2, a3, bp, lp); const float y = k * bp; s2[c].tick(y, a1, a2, a3, bp, lp); return k * bp; }
            case FT_Notch24: { s1[c].tick(x, a1, a2, a3, bp, lp); const float y = x - k * bp; s2[c].tick(y, a1, a2, a3, bp, lp); return y - k * bp; }
            case FT_LowShelf: s1[c].tick(x, a1, a2, a3, bp, lp); return x + lp * resv * 3.5f;
            case FT_HighShelf: s1[c].tick(x, a1, a2, a3, bp, lp); return x + (x - k * bp - lp) * resv * 3.5f;
            case FT_AllPass: s1[c].tick(x, a1, a2, a3, bp, lp); return x - 2.f * k * bp;
            case FT_Diode:
            {
                auto dio = [](float v) noexcept { return v >= 0.f ? fastTanh(v) : 0.6f * fastTanh(v * 1.6f); };
                float u = dio(x * (1.f + drive * 4.f) - lk * 0.9f * lad[c][3]);
                for (int i = 0; i < 4; ++i) { lad[c][i] += lg * (u - dio(lad[c][i])); u = lad[c][i]; }
                return lad[c][3] * (1.f + lk * 0.2f) / (1.f + drive * 0.8f);
            }
            case FT_SallenKey:
            {
                float u = fastTanh(x * (1.f + drive * 4.f) - resv * 2.2f * lad[c][1]);
                for (int i = 0; i < 2; ++i) { lad[c][i] += lg * (u - fastTanh(lad[c][i])); u = lad[c][i]; }
                return lad[c][1] * (1.f + resv * 0.6f) / (1.f + drive * 0.8f);
            }
            case FT_LP6: p1[c] += g1 * (x - p1[c]); return p1[c];
            case FT_HP6: p1[c] += g1 * (x - p1[c]); return x - p1[c];
            case FT_Phaser:
            {
                float y = x + apFb * apFbS[c];
                for (int i = 0; i < 4; ++i) { const float o = apA * y + apS[c][i]; apS[c][i] = y - apA * o; y = o; }
                apFbS[c] = y;
                return 0.5f * (x + y);
            }
            case FT_Ring:
            {
                rph[c] += rInc; if (rph[c] >= 1.f) rph[c] -= 1.f;
                const float m = std::sin(6.2831853f * rph[c]);
                return x * (1.f - resv * 0.5f * 0.f) * m * 1.4f;
            }
            default: return x;
        }
    }

private:
    float g1 = 0.f, apA = 0.f, apFb = 0.f, rInc = 0.f, p1[2] {}, apS[2][4] {}, apFbS[2] {}, rph[2] {};
    static constexpr int kCombMax = 4096;
    float sr = 44100.f, fc = 1000.f, resv = 0.f, k = 1.f, g = 0.f, a1 = 0.f, a2 = 0.f, a3 = 0.f;
    float drive = 0.f, dg = 1.f, dgInv = 1.f, lg = 0.f, lk = 0.f, combDelay = 100.f, combFb = 0.f;
    int type = FT_LP24;
    Svf s1[2], s2[2], s3[2], s4[2], fm[2][3];
    float fa1[3] {}, fa2[3] {}, fa3[3] {}, fk[3] {};
    float lad[2][4] {};
    std::vector<float> comb[2];
    int combPos[2] { 0, 0 };
};

// Biquad RBJ (para el EQ visual)
struct BiquadCoef
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;

    static BiquadCoef make(int type, double fs, double f0, double gainDb, double Q)
    {
        BiquadCoef c;
        f0 = std::max(10.0, std::min(f0, 0.49 * fs));
        Q = std::max(0.1, Q);
        const double A = std::pow(10.0, gainDb / 40.0), w0 = 6.283185307179586 * f0 / fs;
        const double cw = std::cos(w0), sw = std::sin(w0), al = sw / (2.0 * Q);
        double b0, b1, b2, a0, a1, a2;
        switch (type)
        {
            case 1: { const double s = 2.0 * std::sqrt(A) * al; // low shelf
                b0 = A * ((A + 1) - (A - 1) * cw + s); b1 = 2 * A * ((A - 1) - (A + 1) * cw); b2 = A * ((A + 1) - (A - 1) * cw - s);
                a0 = (A + 1) + (A - 1) * cw + s; a1 = -2 * ((A - 1) + (A + 1) * cw); a2 = (A + 1) + (A - 1) * cw - s; break; }
            case 2: { const double s = 2.0 * std::sqrt(A) * al; // high shelf
                b0 = A * ((A + 1) + (A - 1) * cw + s); b1 = -2 * A * ((A - 1) + (A + 1) * cw); b2 = A * ((A + 1) + (A - 1) * cw - s);
                a0 = (A + 1) - (A - 1) * cw + s; a1 = 2 * ((A - 1) - (A + 1) * cw); a2 = (A + 1) - (A - 1) * cw - s; break; }
            case 3: b0 = (1 + cw) / 2; b1 = -(1 + cw); b2 = (1 + cw) / 2; a0 = 1 + al; a1 = -2 * cw; a2 = 1 - al; break; // HP
            case 4: b0 = (1 - cw) / 2; b1 = 1 - cw; b2 = (1 - cw) / 2; a0 = 1 + al; a1 = -2 * cw; a2 = 1 - al; break;   // LP
            case 5: b0 = 1; b1 = -2 * cw; b2 = 1; a0 = 1 + al; a1 = -2 * cw; a2 = 1 - al; break;                          // notch
            case 6: b0 = al; b1 = 0; b2 = -al; a0 = 1 + al; a1 = -2 * cw; a2 = 1 - al; break;                             // band
            default: b0 = 1 + al * A; b1 = -2 * cw; b2 = 1 - al * A; a0 = 1 + al / A; a1 = -2 * cw; a2 = 1 - al / A; break; // bell
        }
        c.b0 = b0 / a0; c.b1 = b1 / a0; c.b2 = b2 / a0; c.a1 = a1 / a0; c.a2 = a2 / a0;
        return c;
    }

    double magnitude(double f, double fs) const
    {
        const double w = 6.283185307179586 * f / fs;
        const double c1 = std::cos(w), s1 = std::sin(w), c2 = std::cos(2 * w), s2 = std::sin(2 * w);
        const double nr = b0 + b1 * c1 + b2 * c2, ni = -(b1 * s1 + b2 * s2);
        const double dr = 1 + a1 * c1 + a2 * c2, di = -(a1 * s1 + a2 * s2);
        return std::sqrt((nr * nr + ni * ni) / std::max(1e-20, dr * dr + di * di));
    }
};

struct Biquad
{
    BiquadCoef c; double z1 = 0, z2 = 0;
    inline float process(float x) noexcept
    {
        const double y = c.b0 * x + z1;
        z1 = c.b1 * x - c.a1 * y + z2;
        z2 = c.b2 * x - c.a2 * y;
        return (float) y;
    }
    void reset() { z1 = z2 = 0; }
};
} // namespace hk
