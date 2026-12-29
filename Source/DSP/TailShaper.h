#pragma once
#include <cmath>
#include <algorithm>
#include "Filters.h"

// TAIL SHAPER: etapa propia (despues de los FX, antes del master) que hace evolucionar la cola del kick con el tiempo, como en un kick de referencia:
//   REDONDEO  - la onda se va mezclando con su fundamental suavizada (la cuadrada pasa a redonda)
//   HUECO     - baja la fundamental un rato (el hueco que deja respirar al tono de medios)
//   CAMPANA   - sube un tono de medios (p. ej. 450 Hz) que aparece y se mantiene
//   BRILLO    - abre los agudos
//   GRANO     - ruido solo en los flancos de la onda (los flancos "sucios" de un kick pasado por clipper)
// Las funciones de curva estan aqui para que la grafica de la interfaz dibuje exactamente lo que hace el audio.
namespace hk
{
namespace tail
{
inline float smooth(float t, float a, float b) { if (t <= a) return 0.f; if (t >= b) return 1.f; const float x = (t - a) / std::max(1.0e-4f, b - a); return 0.5f - 0.5f * std::cos(3.14159265f * x); }
inline float roundCurve(float t, float start, float len) { return smooth(t, start, start + len); }
inline float dipCurve(float t, float start, float len)   // ventana con forma de coseno: empieza en "start", mayor profundidad al 45 % y vuelve a 0 a start + 1,2*len
{
    const float e = 1.2f * len, tm = start + 0.45f * e;
    if (t <= start || t >= start + e) return 0.f;
    return t < tm ? smooth(t, start, tm) : 1.f - smooth(t, tm, start + e);
}
inline float swellCurve(float t, float start, float len)   // sube de start - 0,5 len a start + 0,5 len, se mantiene y se apaga despacio
{
    return smooth(t, start - 0.5f * len, start + 0.5f * len) * (1.f - smooth(t, start + 1.2f * len, start + 3.f * len));
}
inline float grainCurve(float t, float start, float len) { return smooth(t, 0.08f, start + 0.5f * len) * (1.f - smooth(t, start + 2.f * len, start + 4.f * len)); }
}

struct TailShaper
{
    struct Settings { float start = 0.3f, len = 0.4f, round = 0.f, dipDb = 0.f, swellDb = 0.f, swellHz = 450.f, brightDb = 0.f, grain = 0.f; };

    void prepare(double sampleRate) { sr = sampleRate; reset(); }
    void reset()
    {
        for (int c = 0; c < 2; ++c) { lp1[c] = 0.f; edge[c] = 0.f; dip[c].reset(); swl[c].reset(); brt[c].reset(); rnd[c].reset(); }
        rng = 0x9e3779b9u; lastRoot = -1.f;
    }
    static bool anyActive(const Settings& s) { return s.round > 0.001f || s.dipDb > 0.01f || s.swellDb > 0.01f || s.brightDb > 0.01f || s.grain > 0.001f; }

    // t0 = segundos desde el note-on al inicio del bloque; rootHz = fundamental de la nota
    void process(float* L, float* R, int n, double t0, float rootHz, const Settings& s)
    {
        if (!anyActive(s) || n <= 0) return;
        float* ch[2] = { L, R };
        const int nc = L == R ? 1 : 2;   // salida mono: un solo canal (no procesar dos veces el mismo buffer)
        const float inv = 1.f / (float) sr;
        constexpr int step = 32;
        // filtro de redondeo: pasa-bajos (Butterworth 12 dB) a ~2,3 veces la fundamental = deja la fundamental y casi nada mas
        if (std::abs(rootHz - lastRoot) > 0.01f) { for (int c = 0; c < 2; ++c) rnd[c].c = BiquadCoef::make(4, sr, std::min(900.f, rootHz * 2.3f), 0.0, 0.7071); lastRoot = rootHz; }
        const float lpA = 1.f - std::exp(-6.2831853f * 400.f * inv);           // pasa-bajos de 1 polo a 400 Hz: referencia para detectar los flancos
        const float edA = 1.f - std::exp(-1.f / (0.0012f * (float) sr));       // suavizado del detector (1,2 ms)
        float wR = 0.f, gDip = 0.f, gSw = 0.f, gBr = 0.f, gGr = 0.f;
        for (int i = 0; i < n; ++i)
        {
            if ((i % step) == 0)
            {
                const float t = (float) (t0 + (double) i * inv);
                wR = s.round * tail::roundCurve(t, s.start, s.len);
                gDip = -s.dipDb * tail::dipCurve(t, s.start, s.len);
                gSw = s.swellDb * tail::swellCurve(t, s.start, s.len);
                gBr = s.brightDb * tail::swellCurve(t, s.start, s.len);
                gGr = s.grain * tail::grainCurve(t, s.start, s.len);
                for (int c = 0; c < 2; ++c)
                {
                    if (s.dipDb > 0.01f) dip[c].c = BiquadCoef::make(0, sr, rootHz, gDip, 0.9);
                    if (s.swellDb > 0.01f) swl[c].c = BiquadCoef::make(0, sr, s.swellHz, gSw, 1.2);
                    if (s.brightDb > 0.01f) brt[c].c = BiquadCoef::make(2, sr, 3000.0, gBr, 0.7);
                }
            }
            for (int c = 0; c < nc; ++c)
            {
                float x = ch[c][i];
                if (s.round > 0.001f) { const float lp = rnd[c].process(x); x += (lp - x) * wR; }
                if (s.dipDb > 0.01f) x = dip[c].process(x);
                if (s.swellDb > 0.01f) x = swl[c].process(x);
                if (s.brightDb > 0.01f) x = brt[c].process(x);
                if (gGr > 0.001f)
                {
                    lp1[c] += lpA * (x - lp1[c]);
                    edge[c] += edA * (std::abs(x - lp1[c]) - edge[c]);
                    rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
                    const float nz = (float) (int) rng * (1.f / 2147483648.f);
                    x += gGr * 0.6f * nz * edge[c];
                }
                ch[c][i] = x;
            }
        }
    }

private:
    double sr = 44100.0;
    float lp1[2] {}, edge[2] {}, lastRoot = -1.f;
    Biquad dip[2], swl[2], brt[2], rnd[2];
    unsigned rng = 0x9e3779b9u;
};
} // namespace hk
