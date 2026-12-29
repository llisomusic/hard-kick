#pragma once
#include <cmath>
namespace hk
{
// Tipos de transient extra (indices 8..16). Compartido por el motor y la vista previa de la UI.
struct TransientGen
{
    float ph = 0.f, ph2 = 0.f, ph3 = 0.f, lp = 0.f;
    void reset() { ph = ph2 = ph3 = lp = 0.f; }
    static float fr(float x) { return x - std::floor(x); }
    // type 8..16; f = frecuencia, env = envolvente 0..1, te = tiempo desde el inicio (s), nz = ruido blanco -1..1
    float process(int type, float f, float env, float te, float invSr, float nz)
    {
        const float tp = 6.283185307f; if (te < 0.f) te = 0.f;
        switch (type)
        {
            case 8:  { const float a = 1.f - std::exp(-tp * 1800.f * invSr); lp += a * (nz - lp); return lp * (0.45f + 0.55f * std::abs(std::sin(tp * te * 95.f))) * 2.2f * env; }
            case 9:  { lp += 0.35f * (nz - lp); return (nz - lp) * 1.2f * env; }
            case 10: { ph = fr(ph + f * (1.f + 2.5f * std::exp(-te * 250.f)) * invSr); return std::sin(tp * ph) * env; }
            case 11: { ph = fr(ph + f * invSr); ph2 = fr(ph2 + f * 1.483f * invSr); ph3 = fr(ph3 + f * 1.932f * invSr);
                       return ((ph < 0.5f ? 1.f : -1.f) + (ph2 < 0.5f ? 1.f : -1.f) + (ph3 < 0.5f ? 1.f : -1.f)) * 0.4f * env; }
            case 12: { ph = fr(ph + f * (1.f + 6.f * std::exp(-te * 600.f)) * invSr); return std::sin(tp * ph) * env; }
            case 13: { ph = fr(ph + f * invSr); ph2 = fr(ph2 + f * 1.62f * invSr); return (std::sin(tp * ph) + 0.6f * std::sin(tp * ph2)) * 0.7f * env; }
            case 14: { ph = fr(ph + f * invSr); lp += 0.25f * (nz - lp); return ((nz - lp) * 0.8f + std::sin(tp * ph) * 0.5f) * env; }
            case 16:   // "Punch Click" (medido en un kick de referencia de hardstyle): chasquido de banda ancha de ~4 ms (1-16 kHz, mas energia en 1-3 kHz) + golpe tonal de 300-1000 Hz que cae y dura lo que marque Decay
            {
                lp += 0.15f * (nz - lp);                                  // paso alto ~1 kHz
                const float hpn = nz - lp; ph2 += 0.45f * (hpn - ph2);    // y un paso bajo suave: la banda 1-3 kHz domina sobre los 10-20 kHz
                const float click = (0.65f * ph2 + 0.35f * hpn) * 2.4f * std::exp(-te * 260.f);
                ph = fr(ph + f * (1.f + 0.8f * std::exp(-te * 60.f)) * invSr);
                const float s = std::sin(tp * ph), as = std::abs(s); const float punch = (s * (1.f + 1.8f * as)) / (1.f + 1.8f * as * as + as) * 1.15f * env * (1.f - std::exp(-te * 450.f));   // el golpe tonal entra tras el chasquido (~2 ms), como en la referencia
                return click + punch;
            }
            default: { ph = fr(ph + f * (1.f + 5.f * std::exp(-te * 180.f)) * invSr); return (2.f * ph - 1.f) * env; }
        }
    }
};
}
