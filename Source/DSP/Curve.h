#pragma once
#include <juce_core/juce_core.h>
#include <vector>
#include <atomic>
#include <cmath>

namespace hk
{
inline float shapeCurve(float t, float c) noexcept
{
    if (std::abs(c) < 1.0e-3f) return t;
    float k = c * 6.0f;
    return (std::exp(k * t) - 1.0f) / (std::exp(k) - 1.0f);
}

// Curva editable con puntos (x,y) y curvatura por segmento. Se hornea a una tabla que lee el audio thread.
class CurveData
{
public:
    static constexpr int kTable = 512;
    struct Pt { float x, y, c; };

    CurveData() { setDefault(true); }

    void setDefault(bool decaying)
    {
        pts.clear();
        if (decaying) { pts.push_back({ 0.f, 1.f, -0.8f }); pts.push_back({ 1.f, 0.f, 0.f }); }
        else { pts.push_back({ 0.f, 0.f, 0.f }); pts.push_back({ 1.f, 1.f, 0.f }); }
        bake();
    }

    float eval(float x) const
    {
        if (pts.size() < 2) return 0.f;
        x = juce::jlimit(0.f, 1.f, x);
        for (size_t i = 0; i + 1 < pts.size(); ++i)
        {
            const auto &a = pts[i], &b = pts[i + 1];
            if (x <= b.x || i + 2 == pts.size())
            {
                float span = b.x - a.x;
                float t = span > 1e-6f ? juce::jlimit(0.f, 1.f, (x - a.x) / span) : 1.f;
                return a.y + (b.y - a.y) * shapeCurve(t, a.c);
            }
        }
        return pts.back().y;
    }

    void bake()
    {
        int w = 1 - active.load();
        for (int i = 0; i < kTable; ++i) tables[w][(size_t) i] = eval((float) i / (kTable - 1));
        active.store(w);
    }

    inline float lookup(float x) const noexcept
    {
        x = x < 0.f ? 0.f : (x > 1.f ? 1.f : x);
        const auto& t = tables[active.load(std::memory_order_relaxed)];
        float p = x * (kTable - 1);
        int i = (int) p; if (i > kTable - 2) i = kTable - 2;
        float f = p - (float) i;
        return t[(size_t) i] + (t[(size_t) i + 1] - t[(size_t) i]) * f;
    }

    juce::String toString() const
    {
        juce::String s;
        for (auto& p : pts) s << p.x << " " << p.y << " " << p.c << ";";
        return s;
    }
    void fromString(const juce::String& s)
    {
        std::vector<Pt> v;
        for (auto& tok : juce::StringArray::fromTokens(s, ";", ""))
        {
            auto n = juce::StringArray::fromTokens(tok, " ", "");
            if (n.size() >= 3) v.push_back({ n[0].getFloatValue(), n[1].getFloatValue(), n[2].getFloatValue() });
        }
        if (v.size() >= 2) { pts = v; bake(); }
    }

    std::vector<Pt> pts; // solo se modifica desde el hilo de mensajes

private:
    std::array<float, kTable> tables[2] {};
    std::atomic<int> active { 0 };
};
} // namespace hk
