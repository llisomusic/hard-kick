#pragma once
// Pestana TAIL: la cola del kick que evoluciona con el tiempo (redondeo, hueco de la fundamental, tono de medios, brillo y grano).
// Arriba una grafica con las curvas en el tiempo (arrastra START y LENGTH), en medio los mandos y abajo el osciloscopio del kick para ver el efecto.
#include "UiCommon.h"
#include "Widgets.h"
#include "../DSP/TailShaper.h"

namespace hkui
{
struct TailGraph : Component, Timer
{
    HardKickProcessor& proc; int drag = 0;   // 1 = START, 2 = LENGTH
    static constexpr float kSpan = 1.6f;      // segundos que muestra el eje
    explicit TailGraph(HardKickProcessor& p) : proc(p) { startTimerHz(10); }
    void timerCallback() override { if (isShowing()) repaint(); }
    float v(const char* id) const { return proc.apvts.getRawParameterValue(id)->load(); }
    struct Curve { const char* name; const char* amtId; float maxAmt; Colour c; int kind; };
    std::vector<Curve> curves() const
    {   // orden alfabetico
        return { { "Brightness", "ts_bright", 12.f, Colour(0xfff5c542), 3 }, { "Fundamental dip", "ts_dip", 30.f, col::warn, 1 }, { "Grain", "ts_grain", 100.f, col::dim.brighter(0.4f), 4 },
                 { "Mid tone", "ts_swell", 18.f, col::accent2, 2 }, { "Round", "ts_round", 100.f, col::accent, 0 } };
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
        auto r = plot(); const bool on = v("ts_on") > 0.5f; const float st = v("ts_start"), ln = v("ts_len");
        g.setFont(Font(FontOptions(9.f)));
        for (float t = 0.f; t <= kSpan + 0.001f; t += 0.2f)
        {
            const float x = xOf(t, r); g.setColour(col::line.withAlpha(0.7f)); g.drawVerticalLine((int) x, r.getY(), r.getBottom());
            g.setColour(col::dim); g.drawText(String(t, 1) + " s", (int) x - 16, (int) r.getBottom() + 1, 32, 12, Justification::centred);
        }
        g.setColour(col::line); g.drawHorizontalLine((int) r.getBottom(), r.getX(), r.getRight());
        // zona de cambio (entre START y START + LENGTH)
        g.setColour(col::accent.withAlpha(on ? 0.10f : 0.04f)); g.fillRect(Rectangle<float>(xOf(st, r), r.getY(), xOf(st + ln, r) - xOf(st, r), r.getHeight()));
        // curvas
        float lx = r.getX() + 4.f;
        for (const auto& c : curves())
        {
            const float amt = jlimit(0.f, 1.f, v(c.amtId) / c.maxAmt), a = (on && amt > 0.001f) ? 1.f : 0.28f;
            const float h = 1.f;   // cada curva se dibuja a altura completa para que se lea su forma; la cantidad va en la leyenda
            Path p; const int N = 220;
            for (int i = 0; i <= N; ++i)
            {
                const float t = kSpan * (float) i / (float) N, y = r.getBottom() - r.getHeight() * 0.94f * h * shape(c.kind, t, st, ln);
                if (i == 0) p.startNewSubPath(xOf(t, r), y); else p.lineTo(xOf(t, r), y);
            }
            g.setColour(c.c.withAlpha(a)); g.strokePath(p, PathStrokeType(amt > 0.001f ? 2.2f : 1.f));
            g.setColour(c.c.withAlpha(a)); g.fillEllipse(lx, 5.f, 7.f, 7.f); g.setColour(col::text.withAlpha(a)); g.setFont(Font(FontOptions(10.f)));
            const String lab = String(c.name) + (amt > 0.001f ? "  " + String(v(c.amtId), c.maxAmt >= 100.f ? 0 : 1) + (c.maxAmt >= 100.f ? " %" : " dB") : String());
            g.drawText(lab, (int) lx + 10, 2, 150, 13, Justification::left); lx += 26.f + (float) lab.length() * 5.4f;
        }
        // asas
        auto handle = [&](float t, const char* name, bool active)
        {
            const float x = xOf(t, r); g.setColour(col::text.withAlpha(active ? 1.f : 0.75f)); g.drawVerticalLine((int) x, r.getY(), r.getBottom());
            Path tri; tri.addTriangle(x - 5.f, r.getY(), x + 5.f, r.getY(), x, r.getY() + 8.f); g.fillPath(tri);
            g.setFont(Font(FontOptions(9.f, Font::bold))); g.drawText(String(name) + " " + String((int) std::lround(t * 1000.f)) + " ms", (int) x + 4, (int) r.getY() + 8, 90, 11, Justification::left);
        };
        handle(st, "START", drag == 1); handle(st + ln, "LENGTH END", drag == 2);
        if (!on)
        {
            auto pill = Rectangle<float>(0.f, 0.f, 330.f, 24.f).withCentre(Point<float>(r.getCentreX(), r.getCentreY()));
            g.setColour(col::panel.withAlpha(0.92f)); g.fillRoundedRectangle(pill, 12.f); g.setColour(col::warn); g.drawRoundedRectangle(pill, 12.f, 1.f);
            g.setFont(Font(FontOptions(12.f, Font::bold))); g.drawText("TAIL SHAPER OFF  -  turn it on to hear the curves", pill, Justification::centred);
        }
    }
    void mouseDown(const MouseEvent& e) override
    {
        auto r = plot(); const float st = v("ts_start"), ln = v("ts_len");
        const float d1 = std::abs(e.position.x - xOf(st, r)), d2 = std::abs(e.position.x - xOf(st + ln, r));
        drag = (d1 <= d2 ? d1 : d2) < 14.f ? (d1 <= d2 ? 1 : 2) : 0;
        if (drag == 0) drag = d1 <= d2 ? 1 : 2;
        for (auto* id : { "ts_start", "ts_len" }) if (auto* p = proc.apvts.getParameter(id)) p->beginChangeGesture();
        mouseDrag(e);
    }
    void setReal(const char* id, float real)
    {
        if (auto* p = proc.apvts.getParameter(id)) p->setValueNotifyingHost(p->convertTo0to1(jlimit(p->getNormalisableRange().start, p->getNormalisableRange().end, real)));
    }
    void mouseDrag(const MouseEvent& e) override
    {
        auto r = plot(); const float t = tOf(e.position.x, r);
        if (drag == 1) { const float end = v("ts_start") + v("ts_len"); setReal("ts_start", t); setReal("ts_len", std::max(0.05f, end - v("ts_start"))); }   // START mueve el inicio y mantiene el final
        else if (drag == 2) setReal("ts_len", t - v("ts_start"));
        repaint();
    }
    void mouseUp(const MouseEvent&) override
    {
        for (auto* id : { "ts_start", "ts_len" }) if (auto* p = proc.apvts.getParameter(id)) p->endChangeGesture();
        drag = 0; repaint();
    }
    void mouseMove(const MouseEvent& e) override
    {
        auto r = plot(); const float st = v("ts_start"), ln = v("ts_len");
        setMouseCursor(std::min(std::abs(e.position.x - xOf(st, r)), std::abs(e.position.x - xOf(st + ln, r))) < 14.f ? MouseCursor::LeftRightResizeCursor : MouseCursor::NormalCursor);
    }
    void mouseDoubleClick(const MouseEvent&) override { setReal("ts_start", 0.30f); setReal("ts_len", 0.40f); }
};

struct TailPage : Component
{
    Panel graphP { "TAIL SHAPER  -  how the tail evolves in time (drag START / LENGTH END)" }, knobP { "CONTROLS" }, scopeP { "KICK WAVEFORM  (load a reference kick in MASTER to compare)" };
    TailGraph graph; ScopeView scope; Toggle* on = nullptr; std::vector<Component*> knobs; Label help;
    explicit TailPage(HardKickProcessor& p) : graph(p), scope(p)
    {
        auto& a = p.apvts;
        addAndMakeVisible(graphP); addAndMakeVisible(knobP); addAndMakeVisible(scopeP); addAndMakeVisible(graph); addAndMakeVisible(scope);
        on = &knobP.add<Toggle>(a, "ts_on", "TAIL SHAPER ON");
        // orden alfabetico
        knobs = { &knobP.add<Knob>(a, "ts_bright", "Brightness", " dB"), &knobP.add<Knob>(a, "ts_dip", "Fundamental dip", " dB"), &knobP.add<Knob>(a, "ts_grain", "Grain", " %"),
                  &knobP.add<Knob>(a, "ts_len", "Length", " s"), &knobP.add<Knob>(a, "ts_swell", "Mid tone", " dB"), &knobP.add<Knob>(a, "ts_swhz", "Mid tone freq", " Hz"),
                  &knobP.add<Knob>(a, "ts_round", "Round", " %"), &knobP.add<Knob>(a, "ts_start", "Start", " s") };
        help.setText("START = when the tail begins to change.  LENGTH = how long the change takes.  ROUND = square wave turns into a rounder one.  FUNDAMENTAL DIP = the low note ducks and lets the mid tone speak.  MID TONE = a mid note (usually ~450 Hz) swells in.  BRIGHTNESS = opens the highs.  GRAIN = dirt only on the edges of the wave.", dontSendNotification);
        help.setJustificationType(Justification::topLeft); help.setColour(Label::textColourId, col::dim); help.setFont(Font(FontOptions(11.f))); help.setMinimumHorizontalScale(1.f);
        knobP.addAndMakeVisible(help);
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced(4);
        auto top = r.removeFromTop(jmax(150, (int) (r.getHeight() * 0.40f)));
        graphP.setBounds(top); graph.setBounds(graphP.getBounds().reduced(6).withTrimmedTop(20));
        r.removeFromTop(4);
        auto mid = r.removeFromTop(jmax(130, (int) (r.getHeight() * 0.50f)));
        knobP.setBounds(mid);
        {
            auto b = knobP.getLocalBounds().reduced(6).withTrimmedTop(20);
            on->setBounds(b.removeFromTop(28).removeFromLeft(170).reduced(3, 2));
            help.setBounds(b.removeFromBottom(36).reduced(4, 0));
            grid(b, (int) knobs.size(), knobs, 2);
        }
        r.removeFromTop(4);
        scopeP.setBounds(r); scope.setBounds(scopeP.getBounds().reduced(6).withTrimmedTop(20));
    }
};
} // namespace hkui
