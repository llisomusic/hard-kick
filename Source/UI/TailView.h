#pragma once
// Grafica del efecto Tail Shaper: las curvas de la cola en el tiempo. Arrastra START y LENGTH END (los marcadores) para cambiar cuando empieza y cuando termina el cambio.
#include "UiCommon.h"
#include "../DSP/TailShaper.h"

namespace hkui
{
struct TailView : Component, Timer
{
    std::shared_ptr<hk::FxUnit> unit; std::function<void()> onEdit; int drag = 0;   // 1 = START, 2 = LENGTH END
    static constexpr float kSpan = 1.6f;      // segundos que muestra el eje
    explicit TailView(std::shared_ptr<hk::FxUnit> u) : unit(std::move(u)) { startTimerHz(10); }
    ~TailView() override { stopTimer(); }
    void timerCallback() override { if (isShowing()) repaint(); }
    void paintOverChildren(Graphics& g) override { drawNoSourceBanner(g, getLocalBounds().toFloat(), *unit); }
    struct Curve { const char* name; int idx; float maxAmt; bool pct; Colour c; int kind; };
    static std::vector<Curve> curves()
    {   // orden alfabetico
        return { { "Brightness", 6, 12.f, false, Colour(0xfff5c542), 3 }, { "Fundamental dip", 3, 30.f, false, col::warn, 1 }, { "Grain", 7, 1.f, true, col::dim.brighter(0.4f), 4 },
                 { "Mid tone", 4, 18.f, false, col::accent2, 2 }, { "Round", 2, 1.f, true, col::accent, 0 } };
    }
    float xOf(float t, Rectangle<float> r) const { return r.getX() + r.getWidth() * t / kSpan; }
    float tOf(float x, Rectangle<float> r) const { return jlimit(0.f, kSpan, (x - r.getX()) / r.getWidth() * kSpan); }
    Rectangle<float> plot() const { return getLocalBounds().toFloat().reduced(8.f, 6.f).withTrimmedBottom(14.f).withTrimmedTop(16.f); }
    static float shape(int kind, float t, float st, float ln)
    {
        switch (kind) { case 0: return hk::tail::roundCurve(t, st, ln); case 1: return hk::tail::dipCurve(t, st, ln); case 4: return hk::tail::grainCurve(t, st, ln); default: return hk::tail::swellCurve(t, st, ln); }
    }
    void paint(Graphics& g) override
    {
        auto full = getLocalBounds().toFloat();
        g.setColour(col::panel2); g.fillRoundedRectangle(full, 5.f);
        auto r = plot(); const float st = unit->get(0), ln = unit->get(1);
        g.setFont(Font(FontOptions(9.f)));
        for (float t = 0.f; t <= kSpan + 0.001f; t += 0.2f)
        {
            const float x = xOf(t, r); g.setColour(col::line.withAlpha(0.7f)); g.drawVerticalLine((int) x, r.getY(), r.getBottom());
            g.setColour(col::dim); g.drawText(String(t, 1) + " s", (int) x - 16, (int) r.getBottom() + 1, 32, 12, Justification::centred);
        }
        g.setColour(col::line); g.drawHorizontalLine((int) r.getBottom(), r.getX(), r.getRight());
        g.setColour(col::accent.withAlpha(0.10f)); g.fillRect(Rectangle<float>(xOf(st, r), r.getY(), xOf(st + ln, r) - xOf(st, r), r.getHeight()));
        float lx = r.getX() + 4.f;
        for (const auto& c : curves())
        {
            const float v = unit->get(c.idx), amt = jlimit(0.f, 1.f, v / c.maxAmt), a = amt > 0.001f ? 1.f : 0.28f;
            Path p; const int N = 220;
            for (int i = 0; i <= N; ++i)
            {
                const float t = kSpan * (float) i / (float) N, y = r.getBottom() - r.getHeight() * 0.94f * shape(c.kind, t, st, ln);   // cada curva a altura completa: la cantidad va en la leyenda
                if (i == 0) p.startNewSubPath(xOf(t, r), y); else p.lineTo(xOf(t, r), y);
            }
            g.setColour(c.c.withAlpha(a)); g.strokePath(p, PathStrokeType(amt > 0.001f ? 2.2f : 1.f));
            g.fillEllipse(lx, 5.f, 7.f, 7.f); g.setColour(col::text.withAlpha(a)); g.setFont(Font(FontOptions(10.f)));
            const String lab = String(c.name) + (amt > 0.001f ? "  " + (c.pct ? String((int) std::lround(v * 100.f)) + " %" : String(v, 1) + " dB") : String());
            g.drawText(lab, (int) lx + 10, 2, 150, 13, Justification::left); lx += 26.f + (float) lab.length() * 5.4f;
        }
        auto handle = [&](float t, const char* name, bool active)
        {
            const float x = xOf(t, r); g.setColour(col::text.withAlpha(active ? 1.f : 0.75f)); g.drawVerticalLine((int) x, r.getY(), r.getBottom());
            Path tri; tri.addTriangle(x - 5.f, r.getY(), x + 5.f, r.getY(), x, r.getY() + 8.f); g.fillPath(tri);
            g.setFont(Font(FontOptions(9.f, Font::bold))); g.drawText(String(name) + " " + String((int) std::lround(t * 1000.f)) + " ms", (int) x + 4, (int) r.getY() + 8, 100, 11, Justification::left);
        };
        handle(st, "START", drag == 1); handle(st + ln, "LENGTH END", drag == 2);
        g.setColour(col::dim); g.setFont(Font(FontOptions(9.f))); g.drawText("time since the note starts  -  drag the markers", full.reduced(10.f, 2.f), Justification::bottomRight);
    }
    void put(int i, float real)
    {
        const auto& info = hk::fxParams(unit->type)[(size_t) i]; unit->set(i, jlimit(info.mn, info.mx, real)); if (onEdit) onEdit();
    }
    void mouseDown(const MouseEvent& e) override
    {
        auto r = plot(); const float st = unit->get(0), ln = unit->get(1);
        const float d1 = std::abs(e.position.x - xOf(st, r)), d2 = std::abs(e.position.x - xOf(st + ln, r));
        drag = d1 <= d2 ? 1 : 2; mouseDrag(e);
    }
    void mouseDrag(const MouseEvent& e) override
    {
        auto r = plot(); const float t = tOf(e.position.x, r);
        if (drag == 1) { const float end = unit->get(0) + unit->get(1); put(0, t); put(1, std::max(0.05f, end - unit->get(0))); }   // START mueve el inicio y mantiene el final
        else if (drag == 2) put(1, t - unit->get(0));
        repaint();
    }
    void mouseUp(const MouseEvent&) override { drag = 0; repaint(); }
    void mouseMove(const MouseEvent& e) override
    {
        auto r = plot(); const float st = unit->get(0), ln = unit->get(1);
        setMouseCursor(std::min(std::abs(e.position.x - xOf(st, r)), std::abs(e.position.x - xOf(st + ln, r))) < 14.f ? MouseCursor::LeftRightResizeCursor : MouseCursor::NormalCursor);
    }
    void mouseDoubleClick(const MouseEvent&) override { put(0, 0.30f); put(1, 0.40f); repaint(); }
};
} // namespace hkui
