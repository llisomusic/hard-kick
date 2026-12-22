#pragma once
#include <atomic>
#include <cmath>
#include <algorithm>

namespace hk
{
// Medidores en vivo del master: LUFS momentaneo (400 ms) y a corto plazo (3 s) segun ITU-R BS.1770, true peak (4x), correlacion y RMS.
struct LiveMeters
{
    std::atomic<float> lufsM { -100.f }, lufsS { -100.f }, tp { 0.f }, corr { 1.f }, rmsL { 0.f }, rmsR { 0.f };
};

struct KMeter
{
    double sb0 = 1, sb1 = 0, sb2 = 0, sa1 = 0, sa2 = 0, ha1 = 0, ha2 = 0;
    double z1[2] {}, z2[2] {}, h1[2] {}, h2[2] {};
    double acc = 0; int cnt = 0, blk = 4800; double ring[30] {}; int rp = 0, filled = 0;
    float hist[2][4] {}; double sLL = 1e-9, sRR = 1e-9, sLR = 0, rl = 0, rr = 0, sm = 0.9999;

    void prepare(double fs)
    {
        const double pi = 3.14159265358979323846;
        { const double f0 = 1681.974450955533, G = 3.999843853973347, Q = 0.7071752369554196;
          const double K = std::tan(pi * f0 / fs), Vh = std::pow(10.0, G / 20.0), Vb = std::pow(Vh, 0.4996667741545416);
          const double a0 = 1.0 + K / Q + K * K;
          sb0 = (Vh + Vb * K / Q + K * K) / a0; sb1 = 2.0 * (K * K - Vh) / a0; sb2 = (Vh - Vb * K / Q + K * K) / a0;
          sa1 = 2.0 * (K * K - 1.0) / a0; sa2 = (1.0 - K / Q + K * K) / a0; }
        { const double f0 = 38.13547087602444, Q = 0.5003270373238773, K = std::tan(pi * f0 / fs);
          ha1 = 2.0 * (K * K - 1.0) / (1.0 + K / Q + K * K); ha2 = (1.0 - K / Q + K * K) / (1.0 + K / Q + K * K); }
        blk = std::max(1, (int) (0.1 * fs)); sm = std::exp(-1.0 / (0.3 * fs));
        reset();
    }
    void reset()
    {
        for (int c = 0; c < 2; ++c) { z1[c] = z2[c] = h1[c] = h2[c] = 0; for (auto& v : hist[c]) v = 0.f; }
        acc = 0; cnt = 0; rp = 0; filled = 0; for (auto& r : ring) r = 0; sLL = sRR = 1e-9; sLR = 0; rl = rr = 0;
    }
    static double toLufs(double ms) { return -0.691 + 10.0 * std::log10(std::max(1.0e-12, ms)); }
    static float catmull(float p0, float p1, float p2, float p3, float t)
    { return 0.5f * ((2.f * p1) + (-p0 + p2) * t + (2.f * p0 - 5.f * p1 + 4.f * p2 - p3) * t * t + (-p0 + 3.f * p1 - 3.f * p2 + p3) * t * t * t); }

    void process(const float* L, const float* R, int n, LiveMeters& m)
    {
        float tpk = 0.f;
        for (int i = 0; i < n; ++i)
        {
            const float x[2] = { L[i], R[i] };
            double e = 0;
            for (int c = 0; c < 2; ++c)
            {
                const double xx = x[c]; const double y = sb0 * xx + z1[c]; z1[c] = sb1 * xx - sa1 * y + z2[c]; z2[c] = sb2 * xx - sa2 * y;
                const double w = y - ha1 * h1[c] - ha2 * h2[c]; const double o = w - 2.0 * h1[c] + h2[c]; h2[c] = h1[c]; h1[c] = w;
                e += o * o;
                // true peak: 4x con interpolacion Catmull-Rom entre las dos muestras centrales
                float* h = hist[c]; h[0] = h[1]; h[1] = h[2]; h[2] = h[3]; h[3] = x[c];
                tpk = std::max(tpk, std::abs(h[2]));
                for (int k = 1; k < 4; ++k) tpk = std::max(tpk, std::abs(catmull(h[0], h[1], h[2], h[3], 0.25f * (float) k)));
            }
            acc += e; ++cnt;
            if (cnt >= blk)
            {
                ring[rp] = acc / (double) cnt; rp = (rp + 1) % 30; filled = std::min(30, filled + 1); acc = 0; cnt = 0;
                double s4 = 0; for (int k = 1; k <= 4; ++k) s4 += ring[(rp - k + 60) % 30];
                m.lufsM.store((float) toLufs(s4 / 4.0), std::memory_order_relaxed);
                double s30 = 0; for (int k = 0; k < 30; ++k) s30 += ring[k];
                m.lufsS.store((float) toLufs(s30 / 30.0), std::memory_order_relaxed);
            }
            sLL = sLL * sm + (1.0 - sm) * x[0] * x[0]; sRR = sRR * sm + (1.0 - sm) * x[1] * x[1]; sLR = sLR * sm + (1.0 - sm) * x[0] * x[1];
            rl = rl * sm + (1.0 - sm) * x[0] * x[0]; rr = rr * sm + (1.0 - sm) * x[1] * x[1];
        }
        const float old = m.tp.load(std::memory_order_relaxed); if (tpk > old) m.tp.store(tpk, std::memory_order_relaxed);
        m.corr.store((float) (sLR / std::sqrt(sLL * sRR + 1e-18)), std::memory_order_relaxed);
        m.rmsL.store((float) std::sqrt(rl), std::memory_order_relaxed); m.rmsR.store((float) std::sqrt(rr), std::memory_order_relaxed);
    }
};
}
