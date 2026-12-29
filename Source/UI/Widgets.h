#pragma once
#include "../DSP/TransientGen.h"
#include "UiCommon.h"

namespace hkui
{
// ------------------------------------------------------------------------ editor de curvas (pitch env, LFO custom)
struct CurveEditor : Component
{
    hk::CurveData* data = nullptr;
    std::function<void()> onChange;
    std::function<String(float)> xLabel, yLabel;
    Colour colour = col::accent;
    int dragPt = -1, dragMid = -1;

    explicit CurveEditor(hk::CurveData* d) : data(d) {}

    Rectangle<float> plot() const { return getLocalBounds().toFloat().reduced(10.f, 10.f); }
    Point<float> toScreen(float x, float y) const { auto p = plot(); return { p.getX() + x * p.getWidth(), p.getBottom() - y * p.getHeight() }; }
    Point<float> toData(Point<float> s) const
    {
        auto p = plot();
        return { jlimit(0.f, 1.f, (s.x - p.getX()) / p.getWidth()), jlimit(0.f, 1.f, (p.getBottom() - s.y) / p.getHeight()) };
    }
    Point<float> midHandle(size_t i) const
    {
        const auto& a = data->pts[i]; const auto& b = data->pts[i + 1];
        return toScreen(a.x + 0.5f * (b.x - a.x), a.y + (b.y - a.y) * hk::shapeCurve(0.5f, a.c));
    }

    void paint(Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour(col::panel2); g.fillRoundedRectangle(r, 5.f);
        auto p = plot();
        g.setColour(col::line);
        for (int i = 0; i <= 10; ++i) { const float x = p.getX() + p.getWidth() * (float) i / 10.f; g.drawVerticalLine((int) x, p.getY(), p.getBottom()); }
        for (int i = 0; i <= 4; ++i) { const float y = p.getY() + p.getHeight() * (float) i / 4.f; g.drawHorizontalLine((int) y, p.getX(), p.getRight()); }
        if (data == nullptr) return;

        Path path;
        const int steps = jmax(2, (int) p.getWidth());
        for (int i = 0; i <= steps; ++i)
        {
            const float x = (float) i / (float) steps;
            const auto s = toScreen(x, data->eval(x));
            if (i == 0) path.startNewSubPath(s); else path.lineTo(s);
        }
        Path fill(path);
        fill.lineTo(toScreen(1.f, 0.f)); fill.lineTo(toScreen(0.f, 0.f)); fill.closeSubPath();
        g.setColour(colour.withAlpha(0.14f)); g.fillPath(fill);
        g.setColour(colour); g.strokePath(path, PathStrokeType(2.f));

        for (size_t i = 0; i < data->pts.size(); ++i)
        {
            const auto s = toScreen(data->pts[i].x, data->pts[i].y);
            g.setColour(col::text); g.fillEllipse(s.x - 5.f, s.y - 5.f, 10.f, 10.f);
            g.setColour(colour); g.drawEllipse(s.x - 5.f, s.y - 5.f, 10.f, 10.f, 1.5f);
            if (i + 1 < data->pts.size())
            {
                const auto m = midHandle(i);
                g.setColour(colour.withAlpha(0.9f)); g.fillRect(m.x - 3.f, m.y - 3.f, 6.f, 6.f);
            }
        }
        g.setColour(col::dim); g.setFont(10.5f);
        if (xLabel)
        {
            g.drawText(xLabel(0.f), (int) p.getX(), (int) p.getBottom() - 12, 60, 12, Justification::left);
            g.drawText(xLabel(0.5f), (int) p.getCentreX() - 30, (int) p.getBottom() - 12, 60, 12, Justification::centred);
            g.drawText(xLabel(1.f), (int) p.getRight() - 60, (int) p.getBottom() - 12, 60, 12, Justification::right);
        }
        if (yLabel)
        {
            g.drawText(yLabel(1.f), (int) p.getX() + 4, (int) p.getY(), 80, 12, Justification::left);
            g.drawText(yLabel(0.5f), (int) p.getX() + 4, (int) p.getCentreY() - 6, 80, 12, Justification::left);
        }
    }

    void changed() { data->bake(); if (onChange) onChange(); repaint(); }

    void mouseDown(const MouseEvent& e) override
    {
        if (data == nullptr) return;
        dragPt = dragMid = -1;
        auto& pts = data->pts;
        for (size_t i = 0; i < pts.size(); ++i)
            if (toScreen(pts[i].x, pts[i].y).getDistanceFrom(e.position) < 9.f) { dragPt = (int) i; break; }
        if (dragPt < 0)
            for (size_t i = 0; i + 1 < pts.size(); ++i)
                if (midHandle(i).getDistanceFrom(e.position) < 8.f) { dragMid = (int) i; break; }
        if (e.mods.isPopupMenu() && dragPt > 0 && dragPt < (int) pts.size() - 1) { pts.erase(pts.begin() + dragPt); dragPt = -1; changed(); }
    }

    void mouseDoubleClick(const MouseEvent& e) override
    {
        if (data == nullptr) return;
        auto& pts = data->pts;
        for (size_t i = 1; i + 1 < pts.size(); ++i)
            if (toScreen(pts[i].x, pts[i].y).getDistanceFrom(e.position) < 9.f) { pts.erase(pts.begin() + (long) i); changed(); return; }
        const auto d = toData(e.position);
        size_t idx = 1;
        while (idx < pts.size() && pts[idx].x < d.x) ++idx;
        if (idx >= pts.size()) return;
        pts.insert(pts.begin() + (long) idx, { d.x, d.y, 0.f });
        changed();
    }

    void mouseDrag(const MouseEvent& e) override
    {
        if (data == nullptr) return;
        auto& pts = data->pts;
        const auto d = toData(e.position);
        if (dragPt >= 0 && dragPt < (int) pts.size())
        {
            auto& pt = pts[(size_t) dragPt];
            pt.y = d.y;
            if (dragPt > 0 && dragPt < (int) pts.size() - 1)
                pt.x = jlimit(pts[(size_t) dragPt - 1].x + 0.004f, pts[(size_t) dragPt + 1].x - 0.004f, d.x);
            changed();
        }
        else if (dragMid >= 0 && dragMid + 1 < (int) pts.size())
        {
            auto& a = pts[(size_t) dragMid]; const auto& b = pts[(size_t) dragMid + 1];
            if (std::abs(b.y - a.y) > 1.0e-4f)
            {
                const float s = jlimit(0.0005f, 0.9995f, (d.y - a.y) / (b.y - a.y));
                float lo = -1.f, hi = 1.f;
                for (int i = 0; i < 24; ++i) { const float m = 0.5f * (lo + hi); if (hk::shapeCurve(0.5f, m) > s) lo = m; else hi = m; }
                a.c = 0.5f * (lo + hi);
                changed();
            }
        }
    }
};

// ------------------------------------------------------------------------ espectro en tiempo real
// copia local de la grabacion estatica del ultimo kick (la hace el procesador en cada nota)
struct KickCap
{
    std::vector<float> mid, side; int len = 0, gen = -1; bool done = true; double sr = 44100.0; uint32 lastMs = 0;
    // true si hay datos nuevos: kick terminado, o (mientras graba) como mucho 4 veces por segundo
    bool refresh(HardKickProcessor& p)
    {
        const int g = p.capGen.load(); const bool d = p.capDone.load(std::memory_order_acquire); const int l = p.capLen.load(std::memory_order_acquire);
        const uint32 now = Time::getMillisecondCounter();
        const bool newKick = g != gen, finished = d && (!done || newKick || l != len), progress = !d && l > len && now - lastMs > 250;
        if (!(newKick || finished || progress)) return false;
        if (l <= 0) { gen = g; done = d; len = 0; return newKick; }
        mid.assign(p.capMid.begin(), p.capMid.begin() + l); side.assign(p.capSide.begin(), p.capSide.begin() + l);
        if (p.capGen.load() != g) return false;   // empezo otro kick mientras copiaba: lo recoge el siguiente tick
        gen = g; done = d; len = l; sr = p.getSampleRate(); lastMs = now; return true;
    }
};

// Kick de referencia (un WAV tuyo) para comparar: se carga en la pestana MASTER y se dibuja sobre el espectro y el osciloscopio, igualado en volumen
struct RefKick
{
    std::vector<float> mid, side; double sr = 44100.0; String name; int gen = 0;
    static RefKick& get() { static RefKick r; return r; }
    static File pathFile() { return hk::dataDir().getChildFile("reference_kick.txt"); }
    bool has() const { return !mid.empty(); }
    bool load(const File& f)
    {
        AudioFormatManager fm; fm.registerBasicFormats();
        std::unique_ptr<AudioFormatReader> rd(fm.createReaderFor(f));
        if (rd == nullptr || rd->lengthInSamples < 64 || rd->numChannels < 1) return false;
        const int n = (int) std::min<long long>((long long) rd->lengthInSamples, (long long) (4.0 * rd->sampleRate));
        AudioBuffer<float> b((int) jmax(2u, rd->numChannels), n); b.clear(); rd->read(&b, 0, n, 0, true, true);
        if (rd->numChannels == 1) b.copyFrom(1, 0, b, 0, 0, n);
        std::vector<float> m((size_t) n), sd((size_t) n);
        for (int i = 0; i < n; ++i) { const float l = b.getSample(0, i), r = b.getSample(1, i); m[(size_t) i] = 0.5f * (l + r); sd[(size_t) i] = 0.5f * (l - r); }
        mid.swap(m); side.swap(sd); sr = rd->sampleRate; name = f.getFileNameWithoutExtension(); ++gen;
        pathFile().replaceWithText(f.getFullPathName()); return true;
    }
    void clear() { mid.clear(); side.clear(); name = {}; ++gen; pathFile().deleteFile(); }
    void restore() { if (!has() && pathFile().existsAsFile()) { const File f(pathFile().loadFileAsString().trim()); if (f.existsAsFile()) load(f); } }
    // primer instante con sonido (1 % del pico) y RMS de los siguientes 350 ms: sirve para alinear y para igualar el volumen
    static int onsetOf(const std::vector<float>& v)
    {
        float pk = 0.f; for (float x : v) pk = jmax(pk, std::abs(x)); if (pk <= 1.0e-6f) return 0;
        for (size_t i = 0; i < v.size(); ++i) if (std::abs(v[i]) > 0.01f * pk) return (int) (i > 16 ? i - 16 : 0);
        return 0;
    }
    static float rmsFrom(const std::vector<float>& v, int from, double srate)
    {
        const int n = jmin((int) v.size() - from, (int) (0.35 * srate)); if (n <= 0) return 0.f;
        double e = 0; for (int i = 0; i < n; ++i) e += (double) v[(size_t) (from + i)] * v[(size_t) (from + i)];
        return (float) std::sqrt(e / n);
    }
};

// ------------------------------------------------------------------------ analizador de espectro del kick (estatico: pico de todo el kick, con ejes y lectura al pasar el raton)
// colores de canal: derivados de la skin activa (mid = su color principal, side = el color opuesto del circulo cromatico, mas claro) para que se distingan de un vistazo
inline Colour msMidColour()  { return col::accent; }
inline Colour msSideColour() { return col::accent.withRotatedHue(0.42f).brighter(0.2f); }

// chip de canal MID / SIDE / MID+SIDE: usa los colores de la skin activa para que el analizador se lea de un vistazo
struct MsChip : Component
{
    String text; int kind = 0;   // 0 = mid, 1 = side, 2 = mid + side
    bool on = false; std::function<void()> onClick;
    MsChip(String t, int k) : text(std::move(t)), kind(k) { setMouseCursor(MouseCursor::PointingHandCursor); }
    void mouseUp(const MouseEvent& e) override { if (getLocalBounds().contains(e.getPosition()) && onClick) onClick(); }
    void paint(Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced(1.5f);
        const Colour c1 = msMidColour(), c2 = msSideColour();
        const Colour edge = kind == 0 ? c1 : kind == 1 ? c2 : c1.interpolatedWith(c2, 0.5f);
        if (on)
        {
            if (kind == 2) g.setGradientFill(ColourGradient(c1.withAlpha(0.45f), r.getX(), 0.f, c2.withAlpha(0.45f), r.getRight(), 0.f, false)); else g.setColour(edge.withAlpha(0.42f));
            g.fillRoundedRectangle(r, 5.f);
        }
        else { g.setColour(col::panel2); g.fillRoundedRectangle(r, 5.f); }
        g.setColour(on ? edge : col::line); g.drawRoundedRectangle(r, 5.f, on ? 1.6f : 1.f);
        const float cy = r.getCentreY(), dotX = r.getX() + 10.f;   // punto(s) de color: la "leyenda" de la curva
        if (kind != 1) { g.setColour(c1); g.fillEllipse(dotX - 4.f, cy - 4.f, 8.f, 8.f); }
        if (kind != 0) { g.setColour(c2); g.fillEllipse(dotX - 4.f + (kind == 2 ? 9.f : 0.f), cy - 4.f, 8.f, 8.f); }
        g.setColour(on ? Colours::white : col::dim); g.setFont(Font(FontOptions(11.f, Font::bold)));
        g.drawText(text, r.withTrimmedLeft(kind == 2 ? 26.f : 17.f), Justification::centredLeft);
    }
};

struct SpectrumView : Component, Timer
{
    HardKickProcessor& proc;
    dsp::FFT fft { 13 };
    dsp::WindowingFunction<float> window { 8192, dsp::WindowingFunction<float>::hann };
    std::array<float, 16384> buf {};
    std::array<float, 4096> sm {}, sm2 {};
    bool drawBackground = true;
    int mode = 0; // 0 = mid, 1 = side, 2 = mid + side
    static constexpr int kN = 480;   // puntos del espectro suavizado (log 20 Hz - 20 kHz, 1/6 de octava como Voxengo SPAN)
    std::array<float, kN> d1 {}, d2 {}; float slope = 0.f;   // slope: compensacion de inclinacion en dB/oct (0 / 3 / 4.5)
    KickCap cap; float hoverX = -1.f;
    std::array<float, 4096> rs1 {}, rs2 {}; std::array<float, kN> r1 {}, r2 {}; int refGen = -1; float refGainDb = 0.f;
    std::array<float, 4096> av1 {}, av2 {}, ra1 {}, ra2 {}; std::array<float, kN> da1 {}, da2 {}, rv1 {}, rv2 {};   // espectro MEDIO (ponderado por energia): lo que se rellena; el pico queda como linea fina   // curva del kick de referencia (analisis crudo + suavizada)

    explicit SpectrumView(HardKickProcessor& p) : proc(p) { sm.fill(-100.f); sm2.fill(-100.f); rs1.fill(-100.f); rs2.fill(-100.f); startTimerHz(12); }

    // pico (hold) de todos los fotogramas de los primeros ~1,2 s del kick: lo que ves es el contenido total del kick, no un instante
    void analysePeak(const std::vector<float>& x, std::array<float, 4096>& out, double srate = -1.0)
    {
        out.fill(-100.f);
        const int total = (int) std::min<size_t>(x.size(), (size_t) (1.2 * (srate > 0 ? srate : cap.sr)));
        for (int t0 = 0; t0 < std::max(1, total - 4096); t0 += 2048)
        {
            std::fill(buf.begin(), buf.end(), 0.f);
            for (int i = 0; i < 8192 && t0 + i < (int) x.size(); ++i) buf[(size_t) i] = x[(size_t) (t0 + i)];
            window.multiplyWithWindowingTable(buf.data(), 8192);
            fft.performFrequencyOnlyForwardTransform(buf.data());
            for (size_t i = 0; i < 4096; ++i) out[i] = std::max(out[i], 20.f * std::log10(buf[i] / (8192.f * 0.25f) + 1.0e-6f));
        }
    }
    // espectro medio de los primeros ~0,8 s: promedio de potencia de cada fotograma, ponderado por su energia (el cuerpo y el ataque mandan, la cola silenciosa no aplana la curva)
    void analyseAvg(const std::vector<float>& x, std::array<float, 4096>& out, double srate = -1.0)
    {
        out.fill(-100.f); std::array<double, 4096> acc {}; double wsum = 0.0;
        const int total = (int) std::min<size_t>(x.size(), (size_t) (0.8 * (srate > 0 ? srate : cap.sr)));
        for (int t0 = 0; t0 < std::max(1, total - 2048); t0 += 2048)
        {
            std::fill(buf.begin(), buf.end(), 0.f); double en = 0.0;
            for (int i = 0; i < 8192 && t0 + i < (int) x.size(); ++i) { buf[(size_t) i] = x[(size_t) (t0 + i)]; if (i < 4096) en += (double) buf[(size_t) i] * buf[(size_t) i]; }
            if (en < 1.0e-9) continue;
            window.multiplyWithWindowingTable(buf.data(), 8192); fft.performFrequencyOnlyForwardTransform(buf.data());
            for (size_t i = 0; i < 4096; ++i) { const double m = buf[i] / (8192.0 * 0.25); acc[i] += en * m * m; }
            wsum += en;
        }
        if (wsum > 0.0) for (size_t i = 0; i < 4096; ++i) out[i] = (float) (10.0 * std::log10(acc[i] / wsum + 1.0e-12));
    }
    float slopeAt(float f) const { return slope * std::log2(std::max(20.f, f) / 1000.f); }
    void smooth(const std::array<float, 4096>& a, std::array<float, kN>& out, double srate = -1.0) const
    {
        const float binHz = (float) (srate > 0 ? srate : cap.sr) / 8192.f;
        for (int i = 0; i < kN; ++i)
        {
            const float f = 20.f * std::exp((float) i / (float) (kN - 1) * std::log(1000.f));
            const float bl = f * 0.9439f / binHz, bh = f * 1.0595f / binHz; float db;
            if (bh - bl < 1.5f) { const float bf = jlimit(1.f, 4094.f, f / binHz); const int b0 = (int) bf; db = a[(size_t) b0] + (a[(size_t) b0 + 1] - a[(size_t) b0]) * (bf - (float) b0); }
            else { double sum = 0; int n = 0; for (int k = jmax(1, (int) std::ceil(bl)); k <= jmin(4094, (int) bh); ++k) { sum += std::pow(10.0, a[(size_t) k] / 10.0); ++n; } db = n > 0 ? 10.f * (float) std::log10(sum / n + 1e-12) : -100.f; }
            out[(size_t) i] = db + slopeAt(f);
        }
    }
    bool gotSignal = false;
    void timerCallback() override { if (isShowing()) update(); }
    void updateRef(bool reanalyse)
    {
        auto& rk = RefKick::get();
        if (!rk.has()) { refGen = rk.gen; return; }
        if (reanalyse || rk.gen != refGen) { analysePeak(rk.mid, rs1, rk.sr); analysePeak(rk.side, rs2, rk.sr); analyseAvg(rk.mid, ra1, rk.sr); analyseAvg(rk.side, ra2, rk.sr); refGen = rk.gen; }
        smooth(rs1, r1, rk.sr); smooth(rs2, r2, rk.sr); smooth(ra1, rv1, rk.sr); smooth(ra2, rv2, rk.sr);
        // igualar volumen: RMS de los primeros 350 ms del kick actual frente al de referencia
        const float a = RefKick::rmsFrom(cap.mid, RefKick::onsetOf(cap.mid), cap.sr), b = RefKick::rmsFrom(rk.mid, RefKick::onsetOf(rk.mid), rk.sr);
        refGainDb = (a > 1.0e-5f && b > 1.0e-5f) ? 20.f * std::log10(a / b) : 0.f;
    }
    void update()
    {
        auto& rk = RefKick::get();
        const bool refChanged = rk.gen != refGen;
        if (!cap.refresh(proc)) { if (refChanged) { updateRef(true); repaint(); } return; }
        analysePeak(cap.mid, sm); analysePeak(cap.side, sm2); smooth(sm, d1); smooth(sm2, d2); analyseAvg(cap.mid, av1); analyseAvg(cap.side, av2); smooth(av1, da1); smooth(av2, da2); updateRef(false);
        gotSignal = cap.len > 0 && *std::max_element(sm.begin(), sm.end()) > -80.f;
        repaint();
    }
    Path makeLine(const std::array<float, kN>& a, Rectangle<float> r, float offDb) const
    {
        Path p;
        for (int x = 0; x <= (int) r.getWidth(); x += 2)
        {
            const float u = jlimit(0.f, (float) (kN - 1), (float) x / r.getWidth() * (float) (kN - 1)); const int i0 = jmin(kN - 2, (int) u);
            const float db = a[(size_t) i0] + (a[(size_t) i0 + 1] - a[(size_t) i0]) * (u - (float) i0) + offDb;
            const float y = jmap(jlimit(-90.f, 0.f, db), -90.f, 0.f, r.getHeight(), 2.f);
            if (x == 0) p.startNewSubPath((float) x, y); else p.lineTo((float) x, y);
        }
        return p;
    }
    Path makePath(const std::array<float, kN>& a, Rectangle<float> r) const
    {
        Path p; p.startNewSubPath(0.f, r.getHeight());
        for (int x = 0; x <= (int) r.getWidth(); x += 2)
        {
            const float u = jlimit(0.f, (float) (kN - 1), (float) x / r.getWidth() * (float) (kN - 1)); const int i0 = jmin(kN - 2, (int) u);
            const float db = a[(size_t) i0] + (a[(size_t) i0 + 1] - a[(size_t) i0]) * (u - (float) i0);
            p.lineTo((float) x, jmap(jlimit(-90.f, 0.f, db), -90.f, 0.f, r.getHeight(), 2.f));
        }
        p.lineTo(r.getWidth(), r.getHeight()); p.closeSubPath();
        return p;
    }
    void mouseDown(const MouseEvent& e) override { if (drawBackground && e.x > getWidth() - 96 && e.y > getHeight() - 20) { slope = slope < 1.f ? 3.f : (slope < 4.f ? 4.5f : 0.f); if (cap.len > 0) { smooth(sm, d1); smooth(sm2, d2); smooth(av1, da1); smooth(av2, da2); } repaint(); } }
    void mouseMove(const MouseEvent& e) override { hoverX = (float) e.x; repaint(); }
    void mouseExit(const MouseEvent&) override { hoverX = -1.f; repaint(); }
    float dbAt(const std::array<float, kN>& a, float f) const { const float u = jlimit(0.f, (float) (kN - 1), std::log(std::max(20.f, f) / 20.f) / std::log(1000.f) * (float) (kN - 1)); const int i0 = jmin(kN - 2, (int) u); return a[(size_t) i0] + (a[(size_t) i0 + 1] - a[(size_t) i0]) * (u - (float) i0); }
    static String centsOf(float f) { const float n = 69.f + 12.f * std::log2(f / 440.f); const int c = (int) std::lround((n - std::round(n)) * 100.f); return (c >= 0 ? "+" : "") + String(c) + " cents"; }
    static String noteOf(float f) { const int n = (int) std::lround(69.f + 12.f * std::log2(f / 440.f)); return n >= 0 && n < 128 ? noteName(n) : String(); }
    void paint(Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        const bool big = r.getHeight() >= 90.f && r.getWidth() >= 220.f;
        if (drawBackground)
        {
            g.setColour(col::panel2); g.fillRoundedRectangle(r, 5.f);
            g.setFont(Font(FontOptions(10.f)));
            for (int db = -20; db >= -80; db -= 20)
            {
                const float y = jmap((float) db, -90.f, 0.f, r.getHeight(), 2.f);
                g.setColour(col::line.withAlpha(0.6f)); g.drawHorizontalLine((int) y, 0.f, r.getWidth());
                if (big) { g.setColour(col::dim); g.drawText(String(db) + " dB", (int) r.getWidth() - 44, (int) y - 12, 40, 11, Justification::right); }
            }
            for (float f : { 20.f, 50.f, 100.f, 200.f, 500.f, 1000.f, 2000.f, 5000.f, 10000.f, 20000.f })
            {
                const float x = freqToX(f, r.getWidth());
                g.setColour(col::line.withAlpha(0.6f)); g.drawVerticalLine((int) x, 0.f, r.getHeight());
                if (big) { g.setColour(col::dim); g.drawText(f >= 1000.f ? String((int) (f / 1000.f)) + "k" : String((int) f), jlimit(0, getWidth() - 32, (int) x - 16), (int) r.getHeight() - 12, 32, 11, Justification::centred); }
            }
            if (big) { g.setColour(col::dim); g.setFont(Font(FontOptions(9.f))); g.drawText(slope > 0.f ? "SLOPE " + String(slope, 1) + " dB/oct (click)" : "SLOPE off (click)", getLocalBounds().withTrimmedRight(34).withTrimmedBottom(12).removeFromBottom(14), Justification::bottomRight); }
        }
        if (!gotSignal && drawBackground) { g.setColour(col::dim); g.setFont(Font(FontOptions(13.f))); g.drawText("Press KICK (top bar) or play a note: the spectrum of the whole kick stays here", getLocalBounds(), Justification::centred); }
        if (mode == 0 && drawBackground) { auto p = makePath(da2, r); g.setColour(msSideColour().withAlpha(0.12f)); g.fillPath(p); }   // "underlay" oscuro: el canal lateral, como la curva secundaria de SPAN
        if (mode != 1) { auto p = makePath(drawBackground ? da1 : d1, r); if (drawBackground) { g.setColour(msMidColour().withAlpha(0.45f)); g.strokePath(makeLine(d1, r, 0.f), PathStrokeType(0.9f)); } g.setGradientFill(ColourGradient(msMidColour().withAlpha(drawBackground ? 0.40f : 0.55f), 0.f, 0.f, msMidColour().withAlpha(0.08f), 0.f, r.getHeight(), false)); g.fillPath(p); g.setColour(msMidColour().withAlpha(0.95f)); g.strokePath(p, PathStrokeType(1.5f)); }
        if (mode != 0) { auto p = makePath(drawBackground ? da2 : d2, r); if (drawBackground) { g.setColour(msSideColour().withAlpha(0.45f)); g.strokePath(makeLine(d2, r, 0.f), PathStrokeType(0.9f)); } g.setGradientFill(ColourGradient(msSideColour().withAlpha(drawBackground ? 0.36f : 0.5f), 0.f, 0.f, msSideColour().withAlpha(0.08f), 0.f, r.getHeight(), false)); g.fillPath(p); g.setColour(msSideColour().withAlpha(0.95f)); g.strokePath(p, PathStrokeType(1.5f)); }
        if (drawBackground && RefKick::get().has())
        {   // kick de referencia: linea discontinua blanca (mid) y gris claro (side), con el mismo volumen que el kick actual
            const PathStrokeType dash(1.8f); const float pat[] = { 6.f, 3.f };
            auto stroke = [&](const std::array<float, kN>& a, Colour c) { Path l = makeLine(a, r, refGainDb), d; PathStrokeType(1.8f).createDashedStroke(d, l, pat, 2); g.setColour(c); g.fillPath(d); };
            if (mode != 1) stroke(rv1, Colours::white.withAlpha(0.9f));
            if (mode != 0) stroke(rv2, Colours::lightgrey.withAlpha(0.7f));
            g.setColour(Colours::white.withAlpha(0.85f)); g.setFont(Font(FontOptions(10.5f, Font::bold)));
            g.drawText("- - -  reference kick (average, same loudness)", getLocalBounds().withTrimmedLeft(110).withTrimmedTop(19).withHeight(14), Justification::centredLeft);
        }
        if (mode == 2 && drawBackground)
        {
            g.setFont(Font(FontOptions(11.f, Font::bold)));
            g.setColour(msMidColour()); g.drawText("MID", 8, 19, 40, 14, Justification::left);
            g.setColour(msSideColour()); g.drawText("SIDE", 44, 19, 40, 14, Justification::left);
        }
        if (gotSignal && drawBackground)
        {   // lectura arriba como SPAN: izquierda = pico principal (Hz, nota, cents) o el punto bajo el raton; derecha = nivel
            const auto& raw = mode == 1 ? sm2 : sm; const auto& dd = mode == 1 ? da2 : da1;
            int pk = 2; for (int i = 2; i < 4094; ++i) if (raw[(size_t) i] > raw[(size_t) pk]) pk = i;
            const float al = raw[(size_t) pk - 1], bl = raw[(size_t) pk], cl = raw[(size_t) pk + 1], den = al - 2.f * bl + cl, off = std::abs(den) > 1e-6f ? 0.5f * (al - cl) / den : 0.f;
            const float pf = ((float) pk + jlimit(-0.5f, 0.5f, off)) * (float) cap.sr / 8192.f;
            float f = pf, db = bl; bool hov = hoverX >= 0.f;
            if (hov) { f = xToFreq(hoverX, r.getWidth()); db = dbAt(dd, f); g.setColour(Colours::white.withAlpha(0.4f)); g.drawVerticalLine((int) hoverX, 0.f, r.getHeight()); }
            g.setFont(Font(FontOptions(12.f, Font::bold))); g.setColour(Colours::white.withAlpha(0.9f));
            g.drawText((hov ? "" : "Peak  ") + String(f, f < 100.f ? 1 : 0) + " Hz   " + noteOf(f) + "  " + centsOf(f), getLocalBounds().withTrimmedLeft(8).withHeight(18), Justification::centredLeft);
            g.drawText(String(db, 1) + " dB", getLocalBounds().withTrimmedRight(36).withHeight(18), Justification::centredRight);
        }
    }
};

// ------------------------------------------------------------------------ OSCILOSCOPIO: arriba el kick entero (envolvente), abajo un zoom con la forma de onda real
struct ScopeView : Component, Timer
{
    HardKickProcessor& proc; KickCap cap; float hoverX = -1.f, hoverY = -1.f; bool gotSignal = false; int s0 = 0, s1 = 1; int mode = 2;   // mode: 0 = mid, 1 = side, 2 = mid + side
    int zoomMs = 40, zStart = -1, lastGen = -1;   // zona de zoom: duracion (ms) y primera muestra
    explicit ScopeView(HardKickProcessor& p) : proc(p) { startTimerHz(12); }

    void timerCallback() override { if (isShowing()) update(); }
    void update()
    {
        if (!cap.refresh(proc)) return;
        float pk = 0.f; for (float v : cap.mid) pk = jmax(pk, std::abs(v));
        gotSignal = pk > 1.0e-4f;
        if (gotSignal)
        {   // ventana: desde el primer sonido hasta el ultimo valor por encima del 1,5 % del pico (minimo 120 ms, + un margen)
            const int n = (int) cap.mid.size(); s0 = 0; for (int i = 0; i < n; ++i) if (std::abs(cap.mid[(size_t) i]) > 0.01f * pk) { s0 = std::max(0, i - 16); break; }
            int e = n - 1; for (; e > s0; --e) if (std::abs(cap.mid[(size_t) e]) > 0.015f * pk) break;
            s1 = std::min(n, std::max(e + (int) (0.03 * cap.sr), s0 + (int) (0.12 * cap.sr)));
            if (cap.gen != lastGen || zStart < 0) { zStart = s0; lastGen = cap.gen; }
        }
        repaint();
    }
    // reparto del espacio: arriba el kick entero, abajo el zoom
    Rectangle<float> topBox() const { auto r = getLocalBounds().toFloat(); return r.withTrimmedBottom(r.getHeight() * 0.40f + 2.f); }
    Rectangle<float> zoomBox() const { auto r = getLocalBounds().toFloat(); return r.withTop(r.getHeight() * 0.60f + 2.f); }
    static Rectangle<float> plotOf(Rectangle<float> b) { return b.withTrimmedTop(17.f).withTrimmedBottom(14.f).withTrimmedLeft(30.f).withTrimmedRight(4.f); }
    int zoomSamples() const { return std::max(16, (int) (cap.sr * zoomMs * 0.001)); }
    void setZoomFromX(float x)
    {
        auto p = plotOf(topBox()); const int len = s1 - s0; if (len <= 0) return;
        const int centre = s0 + (int) (jlimit(0.f, 1.f, (x - p.getX()) / p.getWidth()) * (float) len);
        zStart = jlimit(0, std::max(0, (int) cap.mid.size() - zoomSamples()), centre - zoomSamples() / 2);
    }
    void mouseMove(const MouseEvent& e) override { hoverX = (float) e.x; hoverY = (float) e.y; if (gotSignal && topBox().contains(e.position)) setZoomFromX((float) e.x); repaint(); }
    void mouseDown(const MouseEvent& e) override { if (gotSignal && topBox().contains(e.position)) setZoomFromX((float) e.x); repaint(); }
    void mouseDrag(const MouseEvent& e) override { hoverX = (float) e.x; hoverY = (float) e.y; if (gotSignal && topBox().expanded(0.f, 40.f).contains(e.position)) setZoomFromX((float) e.x); repaint(); }
    void mouseExit(const MouseEvent&) override { hoverX = hoverY = -1.f; repaint(); }
    void mouseWheelMove(const MouseEvent&, const MouseWheelDetails& w) override
    {
        static const int steps[] = { 5, 10, 20, 40, 80, 160, 320 }; int k = 3; for (int i = 0; i < 7; ++i) if (steps[i] == zoomMs) k = i;
        k = jlimit(0, 6, k + (w.deltaY > 0 ? -1 : 1)); const int centre = zStart + zoomSamples() / 2; zoomMs = steps[k];
        zStart = jlimit(0, std::max(0, (int) cap.mid.size() - zoomSamples()), centre - zoomSamples() / 2); repaint();
    }
    static void box(Graphics& g, Rectangle<float> b, const String& title)
    {
        g.setColour(col::panel2); g.fillRoundedRectangle(b, 5.f);
        g.setColour(col::text); g.setFont(Font(FontOptions(11.5f, Font::bold))); g.drawText(title, b.toNearestInt().withHeight(17).reduced(8, 0), Justification::centredLeft);
    }

    void paint(Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        const auto tb = topBox(), zb = zoomBox();
        box(g, tb, "WHOLE KICK   (move the mouse here to choose the zoom area)"); box(g, zb, "ZOOM   " + String(zoomMs) + " ms   (mouse wheel = zoom in / out)");
        if (!gotSignal)
        {
            g.setColour(col::line); g.drawHorizontalLine((int) tb.getCentreY() + 8, 30.f, r.getWidth() - 4); g.drawHorizontalLine((int) zb.getCentreY() + 2, 30.f, r.getWidth() - 4);
            g.setColour(col::dim); g.setFont(Font(FontOptions(13.f))); g.drawText("Press KICK (top bar) or play a note: the whole kick stays here, frozen", getLocalBounds(), Justification::centred); return;
        }
        const double sr = cap.sr; const int len = s1 - s0; const double ms = 1000.0 * len / sr;
        const auto side = [&](const std::vector<float>& v, int i) { return i < (int) v.size() ? v[(size_t) i] : 0.f; };
        // ---------------- arriba: kick entero
        {
            auto p = plotOf(tb); const float W = p.getWidth(), midY = p.getCentreY(), half = p.getHeight() * 0.5f;
            g.setFont(Font(FontOptions(10.f)));
            for (float a : { 1.f, 0.5f, 0.f, -0.5f, -1.f })
            {
                const float y = midY - a * half * 0.95f; g.setColour(a == 0.f ? col::line.brighter(0.3f) : col::line.withAlpha(0.55f)); g.drawHorizontalLine((int) y, p.getX(), p.getRight());
                g.setColour(col::dim); g.drawText(a == 0.f ? "0" : String(a, 1), (int) p.getX() - 30, (int) y - 6, 27, 12, Justification::right);
            }
            const double steps[] = { 10, 20, 25, 50, 100, 200, 250, 500, 1000 }; double step = 1000; for (double s : steps) if (ms / s <= 8.0) { step = s; break; }
            for (double t = 0; t <= ms + 0.01; t += step)
            {
                const float x = p.getX() + (float) (t / ms) * W; g.setColour(col::line.withAlpha(0.5f)); g.drawVerticalLine((int) x, p.getY(), p.getBottom());
                g.setColour(col::dim); g.drawText(String((int) t) + (t == 0 ? " ms" : ""), (int) x - 2, (int) p.getBottom() + 1, 40, 12, Justification::left);
            }
            const int Wi = (int) W;
            const int hw = jmax((int) (0.5 * len / jmax(1, Wi)), (int) (0.007 * sr));   // semiventana: al menos 7 ms (un ciclo completo de 70 Hz) para que la envolvente sea lisa
            auto envPath = [&](const std::vector<float>& v, bool rms)
            {
                Path pa;
                for (int x = 0; x < Wi; ++x)
                {
                    const int c = s0 + (int) (((double) x + 0.5) / Wi * len), a = jmax(0, c - hw), b = jmin((int) v.size(), c + hw + 1);
                    float pk = 0.f; double sq = 0.0; int n = 0; for (int i = a; i < b; ++i) { pk = jmax(pk, std::abs(v[(size_t) i])); sq += (double) v[(size_t) i] * v[(size_t) i]; ++n; }
                    const float h = rms ? (n > 0 ? (float) std::sqrt(sq / n) * 1.41f : 0.f) : pk;   // RMS x1,41: un seno limpio llega al mismo valor que su pico
                    const float hh = jlimit(0.f, 1.f, h) * half * 0.95f;
                    pa.addRectangle(p.getX() + (float) x, midY - hh, 1.f, jmax(1.f, 2.f * hh));
                }
                return pa;
            };
            Graphics::ScopedSaveState ss(g); g.reduceClipRegion(p.toNearestInt().expanded(0, 2));
            if (mode != 1) { g.setColour(msMidColour().withAlpha(0.30f)); g.fillPath(envPath(cap.mid, false)); g.setColour(msMidColour()); g.fillPath(envPath(cap.mid, true)); }
            if (mode != 0 && cap.side.size() == cap.mid.size()) { g.setColour(msSideColour().withAlpha(mode == 2 ? 0.85f : 0.4f)); if (mode == 1) g.fillPath(envPath(cap.side, false)); g.setColour(msSideColour()); g.fillPath(envPath(cap.side, true)); }
            auto& rk = RefKick::get();
            if (rk.has())
            {   // contorno blanco: pico del kick de referencia (alineado con el inicio y con el mismo volumen)
                const std::vector<float>& rv = mode == 1 ? rk.side : rk.mid;
                const int on0 = RefKick::onsetOf(cap.mid), on1 = RefKick::onsetOf(rk.mid);
                const float a = RefKick::rmsFrom(cap.mid, on0, sr), b = RefKick::rmsFrom(rk.mid, on1, rk.sr), gain = (a > 1.0e-5f && b > 1.0e-5f) ? a / b : 1.f;
                const double ratio = rk.sr / sr; Path top, bot; bool started = false;
                for (int x = 0; x < Wi; ++x)
                {
                    const double i0 = (double) (s0 + (int) ((double) x / Wi * len) - on0), i1 = (double) (s0 + (int) ((double) (x + 1) / Wi * len) - on0 + 1);
                    const int a0 = on1 + (int) std::floor(i0 * ratio), a1 = on1 + (int) std::ceil(i1 * ratio);
                    float pk = 0.f; bool any = false; for (int i = jmax(0, a0); i < jmin((int) rv.size(), a1 + 1); ++i) { pk = jmax(pk, std::abs(rv[(size_t) i])); any = true; }
                    if (!any) continue; const float hh = jlimit(0.f, 1.f, pk * gain) * half * 0.95f;
                    if (!started) { started = true; top.startNewSubPath(p.getX() + (float) x, midY - hh); bot.startNewSubPath(p.getX() + (float) x, midY + hh); } else { top.lineTo(p.getX() + (float) x, midY - hh); bot.lineTo(p.getX() + (float) x, midY + hh); }
                }
                g.setColour(Colours::white.withAlpha(0.9f)); g.strokePath(top, PathStrokeType(1.3f)); g.strokePath(bot, PathStrokeType(1.3f));
            }
            // zona de zoom
            const float zx0 = p.getX() + (float) ((double) (zStart - s0) / len) * W, zx1 = p.getX() + (float) ((double) (zStart + zoomSamples() - s0) / len) * W;
            g.setColour(Colours::white.withAlpha(0.14f)); g.fillRect(Rectangle<float>(zx0, p.getY(), jmax(2.f, zx1 - zx0), p.getHeight()));
            g.setColour(Colours::white.withAlpha(0.8f)); g.drawVerticalLine((int) zx0, p.getY(), p.getBottom()); g.drawVerticalLine((int) jmax(zx1, zx0 + 2.f), p.getY(), p.getBottom());
        }
        g.setColour(Colours::white.withAlpha(0.75f)); g.setFont(Font(FontOptions(11.f)));
        g.drawText("filled = average loudness, faint = peaks   |   " + String((int) std::lround(ms)) + " ms", tb.toNearestInt().withTrimmedRight(8).withHeight(17), Justification::centredRight);
        // ---------------- abajo: zoom, forma de onda real
        {
            auto p = plotOf(zb); const float midY = p.getCentreY(), half = p.getHeight() * 0.5f * 0.95f; const int zn = zoomSamples();
            for (float a : { 1.f, 0.f, -1.f })
            { const float y = midY - a * half; g.setColour(a == 0.f ? col::line.brighter(0.3f) : col::line.withAlpha(0.55f)); g.drawHorizontalLine((int) y, p.getX(), p.getRight()); g.setColour(col::dim); g.setFont(Font(FontOptions(10.f))); g.drawText(a == 0.f ? "0" : String(a, 1), (int) p.getX() - 30, (int) y - 6, 27, 12, Justification::right); }
            const double zms = 1000.0 * zn / sr; const double steps[] = { 1, 2, 5, 10, 20, 50, 100 }; double step = 100; for (double s : steps) if (zms / s <= 8.0) { step = s; break; }
            for (double t = 0; t <= zms + 0.01; t += step)
            {
                const float x = p.getX() + (float) (t / zms) * p.getWidth(); g.setColour(col::line.withAlpha(0.5f)); g.drawVerticalLine((int) x, p.getY(), p.getBottom());
                g.setColour(col::dim); g.setFont(Font(FontOptions(10.f))); g.drawText(String(1000.0 * (zStart - s0) / sr + t, zms < 10 ? 1 : 0) + (t == 0 ? " ms" : ""), (int) x - 2, (int) p.getBottom() + 1, 52, 12, Justification::left);
            }
            auto wave = [&](const std::vector<float>& v)
            {
                Path pa; const int Wi = (int) p.getWidth();
                if (zn <= Wi * 2) { for (int i = 0; i < zn; ++i) { const float x = p.getX() + p.getWidth() * (float) i / (float) (zn - 1), y = midY - jlimit(-1.2f, 1.2f, side(v, zStart + i)) * half; if (i == 0) pa.startNewSubPath(x, y); else pa.lineTo(x, y); } }
                else for (int x = 0; x < Wi; ++x)
                {
                    const int a = zStart + (int) ((double) x / Wi * zn), b = zStart + (int) ((double) (x + 1) / Wi * zn) + 1; float mn = 1.f, mx = -1.f; for (int i = a; i < std::min(b, (int) v.size()); ++i) { mn = jmin(mn, v[(size_t) i]); mx = jmax(mx, v[(size_t) i]); }
                    if (mn > mx) continue; pa.addRectangle(p.getX() + (float) x, midY - jlimit(-1.2f, 1.2f, mx) * half, 1.f, jmax(1.f, (mx - mn) * half));
                }
                return pa;
            };
            Graphics::ScopedSaveState ss(g); g.reduceClipRegion(p.toNearestInt().expanded(0, 2));
            const bool thick = zn <= p.getWidth() * 2;
            if (mode != 0 && cap.side.size() == cap.mid.size()) { g.setColour(msSideColour()); if (thick) g.strokePath(wave(cap.side), PathStrokeType(1.4f)); else g.fillPath(wave(cap.side)); }
            if (mode != 1) { g.setColour(msMidColour()); if (thick) g.strokePath(wave(cap.mid), PathStrokeType(2.f, PathStrokeType::curved, PathStrokeType::rounded)); else g.fillPath(wave(cap.mid)); }
            auto& rk = RefKick::get();
            if (rk.has() && thick)
            {
                const std::vector<float>& rv = mode == 1 ? rk.side : rk.mid; const int on0 = RefKick::onsetOf(cap.mid), on1 = RefKick::onsetOf(rk.mid);
                const float a = RefKick::rmsFrom(cap.mid, on0, sr), b = RefKick::rmsFrom(rk.mid, on1, rk.sr), gain = (a > 1.0e-5f && b > 1.0e-5f) ? a / b : 1.f; const double ratio = rk.sr / sr;
                Path pa; bool st = false; for (int i = 0; i < zn; ++i) { const int ri = on1 + (int) std::lround((double) (zStart + i - on0) * ratio); if (ri < 0 || ri >= (int) rv.size()) continue; const float x = p.getX() + p.getWidth() * (float) i / (float) (zn - 1), y = midY - jlimit(-1.2f, 1.2f, rv[(size_t) ri] * gain) * half; if (!st) { pa.startNewSubPath(x, y); st = true; } else pa.lineTo(x, y); }
                g.setColour(Colours::white.withAlpha(0.85f)); g.strokePath(pa, PathStrokeType(1.2f));
            }
        }
        if (RefKick::get().has()) { g.setFont(Font(FontOptions(10.5f, Font::bold))); g.setColour(Colours::white.withAlpha(0.9f)); g.drawText("REF: " + RefKick::get().name + "  (white line)", zb.toNearestInt().withTrimmedRight(8).withHeight(17), Justification::centredRight); }
        else { g.setFont(Font(FontOptions(10.5f))); g.setColour(col::dim); g.drawText(mode == 2 ? "colour 1 = mid, colour 2 = side" : (mode == 0 ? "mid" : "side"), zb.toNearestInt().withTrimmedRight(8).withHeight(17), Justification::centredRight); }
        if (hoverX >= 0.f && hoverY >= 0.f)
        {
            const bool inTop = tb.contains(Point<float>(hoverX, hoverY)); auto p = plotOf(inTop ? tb : zb);
            if (p.getX() <= hoverX && hoverX <= p.getRight())
            {
                const double u = (hoverX - p.getX()) / p.getWidth();
                const int idx = jlimit(0, (int) cap.mid.size() - 1, inTop ? s0 + (int) (u * len) : zStart + (int) (u * zoomSamples()));
                g.setColour(Colours::white.withAlpha(0.4f)); g.drawVerticalLine((int) hoverX, p.getY(), p.getBottom());
                const String t = String(1000.0 * (idx - s0) / sr, 1) + " ms   M " + String(cap.mid[(size_t) idx], 2) + (cap.side.size() == cap.mid.size() ? "   S " + String(cap.side[(size_t) idx], 2) : String());
                g.setFont(Font(FontOptions(11.f, Font::bold))); const int tw = (int) g.getCurrentFont().getStringWidthFloat(t) + 10; const int tx = jlimit(2, getWidth() - tw - 2, (int) hoverX + 8);
                const int ty = inTop ? 18 : (int) zb.getY() + 18;
                g.setColour(col::deep.withAlpha(0.92f)); g.fillRoundedRectangle((float) tx, (float) ty, (float) tw, 16.f, 3.f); g.setColour(Colours::white); g.drawText(t, tx, ty, tw, 16, Justification::centred);
            }
        }
    }
};

struct MeterView : Component, Timer
{
    HardKickProcessor& proc;
    float l = 0.f, r = 0.f;
    explicit MeterView(HardKickProcessor& p) : proc(p) { startTimerHz(30); }
    void timerCallback() override
    {
        l = jmax(proc.peakL.load(), l * 0.88f); r = jmax(proc.peakR.load(), r * 0.88f);
        repaint();
    }
    void paint(Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        g.setColour(col::panel2); g.fillRoundedRectangle(b, 4.f);
        auto bar = [&](float v, Rectangle<float> a)
        {
            const float db = Decibels::gainToDecibels(v, -60.f);
            const float fillw = jmap(db, -60.f, 0.f, 0.f, a.getHeight());
            g.setColour(db > -1.f ? col::warn : (db > -9.f ? Colour(0xffffc233) : col::accent2));
            g.fillRect(a.withTop(a.getBottom() - fillw));
        };
        auto in = b.reduced(3.f);
        bar(l, in.removeFromLeft(in.getWidth() * 0.5f - 1.f));
        in.removeFromLeft(2.f);
        bar(r, in);
    }
};

// ------------------------------------------------------------------------ preview de wavetable
// ------------------------------------------------------------------------ arrastre directo sobre previews (estilo Serum)
struct ParamDrag
{
    APVTS* a = nullptr; String xId, yId; float sx = 0.f, sy = 0.f;
    void setIds(APVTS& ap, const String& x, const String& y) { a = &ap; xId = x; yId = y; }
    float norm(const String& id) const { if (auto* p = a->getParameter(id)) return p->getValue(); return 0.f; }
    void set(const String& id, float v) { if (auto* p = a->getParameter(id)) { p->beginChangeGesture(); p->setValueNotifyingHost(jlimit(0.f, 1.f, v)); p->endChangeGesture(); } }
    void down() { if (xId.isNotEmpty()) sx = norm(xId); if (yId.isNotEmpty()) sy = norm(yId); }
    void drag(const MouseEvent& e, float w, float h)
    {
        if (xId.isNotEmpty()) set(xId, sx + (float) (e.x - e.getMouseDownX()) / jmax(1.f, w) * 0.9f);
        if (yId.isNotEmpty()) set(yId, sy - (float) (e.y - e.getMouseDownY()) / jmax(1.f, h) * 1.2f);
    }
};

struct WavePreview : Component, Timer
{
    APVTS& apvts; int osc; hk::Shared* shared;
    float key = -1.f; int ver = -1; std::vector<float> disp; bool anim = false;
    ParamDrag drag;
    WavePreview(APVTS& a, int o, hk::Shared* sh = nullptr) : apvts(a), osc(o), shared(sh) { startTimerHz(20); drag.setIds(a, {}, "o" + String(o + 1) + "_pos"); setMouseCursor(MouseCursor::UpDownResizeCursor); }
    static int& viewMode(int o) { static int v[3] = { 1, 1, 1 }; return v[jlimit(0, 2, o)]; }   // 0 = waterfall de la tabla, 1 = salida real, 2 = armonicos
    bool dirtyHarm = false; float lastBar = -1.f; bool allowToggle = true; int forcedMode = -1;   // forcedMode: la pestana WAVE fuerza el waterfall
    void setOsc(int o) { osc = jlimit(0, 2, o); drag.setIds(apvts, {}, "o" + String(osc + 1) + "_pos"); key = -1.f; disp.clear(); repaint(); }
    bool canView() const { return getHeight() >= 44 && getWidth() >= 200; }
    Rectangle<int> harmArea() const { return getLocalBounds().reduced(10, 4).withTrimmedTop(14).withTrimmedBottom(8); }
    void setHarmAt(Point<float> p, bool fromDown)
    {
        if (shared == nullptr) return;
        const auto a = harmArea().toFloat(); const float bw = a.getWidth() / (float) hk::Shared::kHarm;
        const int k = jlimit(0, hk::Shared::kHarm - 1, (int) ((p.x - a.getX()) / bw));
        float g = jlimit(0.f, 2.f, 2.f * (1.f - (p.y - a.getY()) / a.getHeight()));
        if (std::abs(g - 1.f) < 0.05f) g = 1.f;
        const int from = (fromDown || lastBar < 0.f) ? k : (int) lastBar;   // rellena las barras que el raton se salto al arrastrar rapido
        for (int j = std::min(from, k); j <= std::max(from, k); ++j) shared->harm[osc][j] = g;
        lastBar = (float) k; dirtyHarm = true; repaint();
    }
    void mouseDown(const MouseEvent& e) override
    {
        if (e.mods.isPopupMenu()) { for (auto* c = getParentComponent(); c != nullptr; c = c->getParentComponent()) if (dynamic_cast<Panel*>(c) != nullptr) { c->mouseDown(e.getEventRelativeTo(c)); return; } }   // clic derecho: menu del oscilador (editor de onda...)
        lastBar = -1.f;
        if (false && canView() && !(e.x < 120 && e.y < 16)) { setHarmAt(e.position, true); return; }
        drag.down();
    }
    void mouseDrag(const MouseEvent& e) override
    {
        if (false && canView() && !(e.getMouseDownX() < 120 && e.getMouseDownY() < 16)) { setHarmAt(e.position, false); return; }
        drag.drag(e, (float) getWidth(), (float) getHeight());
    }
    void mouseDoubleClick(const MouseEvent&) override { if (viewMode(osc) == 2 && shared != nullptr) { for (auto& v : shared->harm[osc]) v = 1.f; dirtyHarm = true; repaint(); } }
    void mouseUp(const MouseEvent& e) override
    {
        if (e.mods.isPopupMenu() || e.mouseWasDraggedSinceMouseDown() || !canView()) return;
        if (viewMode(osc) == 2 && !(e.getMouseDownX() < 120 && e.getMouseDownY() < 16)) return;   // en la vista de armonicos un clic en las barras no cambia de vista
        if (allowToggle) { viewMode(osc) = (viewMode(osc) + 1) % 2; key = -1.f; repaint(); }   // clic = cambia de vista (como Serum)
    }
    float prm(const char* n) const { return *apvts.getRawParameterValue("o" + String(osc + 1) + "_" + n); }
    float hashParams() const
    {
        float k = 0.f, m = 1.f;
        for (auto* n : { "pos", "w1m", "w1a", "w2m", "w2a", "uni", "det", "dtype", "blend", "fmratio" }) { k += prm(n) * m; m += 1.37f; }
        if (shared != nullptr) for (int h = 0; h < hk::Shared::kHarm; ++h) { k += shared->harm[osc][h] * m; m += 0.77f; }
        return k;
    }
    void timerCallback() override
    {
        if (dirtyHarm && shared != nullptr) { dirtyHarm = false; shared->applyHarm(osc); }   // reconstruye la tabla (FFT) como mucho 20 veces por segundo
        int v = 0;
        if (shared != nullptr) { const SpinLock::ScopedLockType l(shared->lock); v = shared->wts[osc] != nullptr ? (int) (((uintptr_t) shared->wts[osc].get() >> 4) & 0x7fffffff) : 0; }   // identidad de la tabla: detecta tambien dibujos nuevos de igual tamano
        const float k = hashParams();
        if (std::abs(k - key) > 1.0e-5f || v != ver || anim) { key = k; ver = v; repaint(); }
    }
    static float frc(float x) { return x - std::floor(x); }
    static float wPhase(int mode, float a, float ph)
    {
        if (a < 1.0e-4f && mode != hk::W_Quant) return ph;
        switch (mode)
        {
            case hk::W_BendP:  return std::pow(ph, 1.f + 3.f * a);
            case hk::W_BendM:  return std::pow(ph, 1.f / (1.f + 3.f * a));
            case hk::W_BendPM: return ph < 0.5f ? 0.5f * std::pow(2.f * ph, 1.f + 3.f * a) : 1.f - 0.5f * std::pow(2.f * (1.f - ph), 1.f + 3.f * a);
            case hk::W_Sync:   return frc(ph * (1.f + 7.f * a));
            case hk::W_Mirror: return ph < 0.5f ? ph : ph + (1.f - 2.f * ph) * a;
            case hk::W_Quant:  { const float st = std::max(2.f, 256.f * std::pow(0.0078125f, a)); return std::floor(ph * st) / st; }
            case hk::W_Skew:   { const float w = 0.5f + 0.49f * a; return ph < w ? 0.5f * ph / w : 0.5f + 0.5f * (ph - w) / (1.f - w); }
            case hk::W_Twist:  return frc(ph - a * 0.15f * std::sin(6.2831853f * ph));
            default: return ph;
        }
    }
    static float wOut(int mode, float a, float y)
    {
        if (a < 1.0e-4f) return y;
        switch (mode)
        {
            case hk::W_Fold: { const float f = std::sin(y * (1.f + 5.f * a) * 1.5708f); return y + (f - y) * std::min(1.f, a * 8.f); }
            case hk::W_Bits: { const float lv = std::exp2(1.f + (1.f - a) * 7.f); return std::round(y * lv) / lv; }
            default: return y;
        }
    }
    void paint(Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        // fondo oscuro con rejilla y viñeta (estilo visor de wavetable)
        g.setGradientFill(ColourGradient(col::deep.darker(0.25f), 0.f, r.getY(), col::deep2.darker(0.1f), 0.f, r.getBottom(), false)); g.fillRoundedRectangle(r, 4.f);
        g.setColour(col::grid.withAlpha(0.55f));
        for (int i = 1; i < 8; ++i) g.drawVerticalLine((int) (r.getWidth() * (float) i / 8.f), r.getY() + 2.f, r.getBottom() - 2.f);
        g.drawHorizontalLine((int) (r.getCentreY() - r.getHeight() * 0.25f), 0.f, r.getWidth());
        g.drawHorizontalLine((int) (r.getCentreY() + r.getHeight() * 0.25f), 0.f, r.getWidth());
        g.setColour(col::line.brighter(0.2f)); g.drawHorizontalLine((int) r.getCentreY(), 0.f, r.getWidth());
        const auto& wt = hk::WaveTables::get();
        std::shared_ptr<const hk::CustomWT> cw;
        if (shared != nullptr) { const SpinLock::ScopedLockType l(shared->lock); cw = shared->wts[osc]; }
        const float pos = jmax(0.f, prm("pos"));
        const int m1 = (int) std::lround(prm("w1m")), m2 = (int) std::lround(prm("w2m"));
        const float a1 = prm("w1a"), a2 = prm("w2a");
        const int uni = jlimit(1, 16, (int) std::lround(prm("uni")));
        const float det = prm("det"), blend = prm("blend"); const int dtype = (int) std::lround(prm("dtype"));
        const float fmAmt = m1 == hk::W_FM ? a1 : (m2 == hk::W_FM ? a2 : 0.f), fmRatio = prm("fmratio");
        float curPos = pos;
        auto look = [&](float ph) { return cw != nullptr ? hk::WaveTables::lookupData(cw->data.data(), cw->frames, curPos, ph, 6) : wt.lookup(curPos, ph, 6); };
        auto wave = [&](float ph)
        {
            float p = frc(ph);
            p = wPhase(m1, a1, p); p = wPhase(m2, a2, p);
            if (fmAmt > 0.f) p = frc(p + fmAmt * 3.f * std::sin(6.2831853f * fmRatio * ph));
            float y = look(p);
            y = wOut(m1, a1, y); y = wOut(m2, a2, y);
            if (m1 == hk::W_PWM || m2 == hk::W_PWM) { const float a = m1 == hk::W_PWM ? a1 : a2; y = (y - look(frc(p + 0.5f * a))) * 0.7f; }
            return y;
        };
        const int W = (int) r.getWidth(); const float cycles = 2.f, amp = r.getHeight() * 0.40f;
        const Colour oc0 = osc == 0 ? col::accent2 : (osc == 1 ? Colour(0xff4fe0cc) : Colour(0xffff8ae0));
        const Colour oc = col::bg.getBrightness() > 0.55f ? oc0.darker(0.55f) : oc0;   // skin claro: lineas mas oscuras para que se vean
        const bool canWf = r.getHeight() >= 44.f && r.getWidth() >= 200.f;
        const bool split = canWf && (forcedMode >= 0 ? forcedMode == 0 : viewMode(osc) == 0);   // waterfall de la tabla (clic: cambia a la salida real del oscilador)
        if (canWf && viewMode(osc) == 2 && shared != nullptr)
        {   // vista de armonicos: una barra por armonico (1 = original, 0 = quitado, 2 = +6 dB)
            const auto a = harmArea().toFloat(); const float bw = a.getWidth() / (float) hk::Shared::kHarm;
            g.setColour(col::line); g.drawHorizontalLine((int) (a.getY() + a.getHeight() * 0.5f), a.getX(), a.getRight());   // linea de ganancia 1
            for (int k = 0; k < hk::Shared::kHarm; ++k)
            {
                const float gain = shared->harm[osc][k], h = gain * 0.5f * a.getHeight();
                Rectangle<float> b(a.getX() + (float) k * bw + 1.5f, a.getBottom() - h, bw - 3.f, h);
                const bool changed = std::abs(gain - 1.f) > 1.0e-3f;
                g.setGradientFill(ColourGradient(oc.withAlpha(changed ? 0.95f : 0.55f), 0.f, b.getY(), oc.withAlpha(changed ? 0.35f : 0.15f), 0.f, a.getBottom(), false));
                g.fillRoundedRectangle(b, 1.5f);
                if (k < 12 || (k & 1) == 0) { g.setColour(col::dim.withAlpha(0.7f)); g.setFont(Font(FontOptions(8.f))); g.drawText(String(k + 1), Rectangle<float>(a.getX() + (float) k * bw, a.getBottom() + 0.f, bw, 9.f), Justification::centred); }
            }
        }
        if (split)
        {   // "waterfall" de la wavetable como en Serum: todos los fotogramas apilados en 3D, el fotograma activo resaltado
            const int N = 20;
            const float x0 = r.getWidth() * 0.04f, pw = r.getWidth() * 0.66f;               // ancho de un fotograma
            const float totDX = r.getWidth() * 0.26f, totDY = r.getHeight() * 0.48f;       // desplazamiento del primero al ultimo
            const float fh = r.getHeight() * 0.17f;                                         // altura de un fotograma
            const float baseY = r.getBottom() - r.getHeight() * 0.22f;                      // linea base del fotograma frontal
            const int sel = jlimit(0, N - 1, (int) std::lround(pos * (float) (N - 1)));
            for (int k = N - 1; k >= 0; --k)   // de atras (pos 1) hacia delante (pos 0): los frontales tapan a los traseros
            {
                const float fpos = (float) k / (float) (N - 1);
                curPos = fpos;
                const float ox = x0 + totDX * fpos, oy = baseY - totDY * fpos;
                Path wp; const int steps = 64;
                for (int i = 0; i <= steps; ++i)
                {
                    const float ph = (float) i / (float) steps;
                    const float px = ox + pw * ph, py = oy - look(ph) * fh;
                    if (i == 0) wp.startNewSubPath(px, py); else wp.lineTo(px, py);
                }
                Path fp(wp); fp.lineTo(ox + pw, oy + fh * 0.9f); fp.lineTo(ox, oy + fh * 0.9f); fp.closeSubPath();
                g.setGradientFill(ColourGradient(col::deep.darker(0.25f), 0.f, r.getY(), col::deep2.darker(0.1f), 0.f, r.getBottom(), false)); g.fillPath(fp);   // oculta lo que queda detras, con el mismo degradado que el fondo (sin escalones)
                const bool isSel = k == sel;
                const float depth = 1.f - fpos;                                       // 1 = frontal
                g.setColour(isSel ? oc : oc.withAlpha(0.22f + 0.38f * depth)); g.strokePath(wp, PathStrokeType(isSel ? 2.2f : 1.f));
                if (isSel) { g.setColour(oc.withAlpha(0.18f)); g.strokePath(wp, PathStrokeType(6.f)); }
            }
            curPos = pos;
        }
        if (!split && !(canWf && viewMode(osc) == 2)) {
        std::vector<float> sum((size_t) W, 0.f);
        for (int v = 0; v < uni; ++v)
        {
            const float t = uni > 1 ? ((float) v / (float) (uni - 1) - 0.5f) * 2.f : 0.f;
            float sh = t;   // forma del reparto, igual que en el motor
            switch (dtype)
            {
                case 1: sh = (t < 0.f ? -1.f : 1.f) * t * t; break;
                case 2: { static const float st[8] = { 0.f, 7.f, -7.f, 12.f, 5.f, -5.f, 19.f, -12.f }; sh = (st[v & 7] + t * det * det * 1.5f * 0.12f) / jmax(0.05f, det * det * 1.5f) ; break; }
                case 3: sh = (t < 0.f ? -1.f : 1.f) * std::sqrt(std::abs(t)); break;
                case 4: { static const float st[8] = { 0.f, 12.f, -12.f, 24.f, -24.f, 12.f, -12.f, 0.f }; sh = (st[v & 7] + t * det * det * 1.5f * 0.12f) / jmax(0.05f, det * det * 1.5f); break; }
                case 5: { const uint32_t hh = (uint32_t) (v + 1) * 2654435761u; sh = (float) ((hh >> 8) & 0xffff) / 32767.5f - 1.f; break; }
                case 6: { const float ax = std::abs(t); sh = (t < 0.f ? -1.f : 1.f) * (0.35f * ax + 0.65f * ax * ax * ax); break; }
                default: break;
            }
            const float off = jlimit(-3.f, 3.f, sh) * det * 0.14f, gain = uni > 1 ? (std::abs(t) < 1.0e-4f ? 1.f : 0.35f + 0.65f * blend) : 1.f;
            Path p;
            for (int x = 0; x < W; ++x)
            {
                const float y = wave((float) x / (float) W * cycles + off) * gain;
                sum[(size_t) x] += y / (float) uni * (uni > 1 ? 1.f : 1.f);
                const float py = r.getCentreY() - y * amp;
                if (x == 0) p.startNewSubPath(0.f, py); else p.lineTo((float) x, py);
            }
            if (uni > 1) { g.setColour(col::accent.withAlpha(0.18f + 0.1f * blend)); g.strokePath(p, PathStrokeType(1.f)); }
        }
        Path sp; float mx = 0.001f; for (float v : sum) mx = jmax(mx, std::abs(v));
        const float norm = uni > 1 ? jmax(1.f, mx) : 1.f;
        for (auto& v : sum) v /= norm;
        if (disp.size() != (size_t) W) disp = sum;
        else { float diff = 0.f; for (int x = 0; x < W; ++x) { diff = jmax(diff, std::abs(sum[(size_t) x] - disp[(size_t) x])); disp[(size_t) x] += (sum[(size_t) x] - disp[(size_t) x]) * 0.35f; } anim = diff > 0.003f; }
        for (int x = 0; x < W; ++x) { const float py = r.getCentreY() - disp[(size_t) x] * amp; if (x == 0) sp.startNewSubPath(0.f, py); else sp.lineTo((float) x, py); }
        { Path fillP(sp); fillP.lineTo(r.getWidth(), r.getCentreY()); fillP.lineTo(0.f, r.getCentreY()); fillP.closeSubPath();
          g.setGradientFill(ColourGradient(oc.withAlpha(0.28f), 0.f, r.getY(), oc.withAlpha(0.02f), 0.f, r.getCentreY(), false)); g.fillPath(fillP); }
        g.setColour(oc.withAlpha(0.22f)); g.strokePath(sp, PathStrokeType(5.f));
        g.setColour(oc); g.strokePath(sp, PathStrokeType(1.8f));
        }   // fin salida real
        if (canWf && allowToggle) { g.setColour(col::dim.withAlpha(0.8f)); g.setFont(Font(FontOptions(9.f))); g.drawText(viewMode(osc) == 0 ? "TABLE  (click: output)" : "OUTPUT  (click: table)", getLocalBounds().reduced(5, 2), Justification::bottomLeft); }
        if (uni > 1) { g.setColour(col::dim); g.setFont(Font(FontOptions(10.f))); g.drawText(String(uni) + " voices", getLocalBounds().reduced(4, 2), Justification::topRight); }
        g.setGradientFill(ColourGradient(Colours::black.withAlpha(0.55f), 0.f, r.getY(), Colours::white.withAlpha(0.10f), 0.f, r.getBottom(), false));   // borde hundido
        g.drawRoundedRectangle(r.reduced(0.5f), 4.f, 1.2f);
    }
};


// ------------------------------------------------------------------------ editor de armonicos grande (pestana WAVE)
struct HarmonicEditor : Component, Timer
{
    hk::Shared& shared; int osc = 0; bool dirty = false, phaseMode = false; int lastBar = -1, hoverBar = -1;
    void setPhaseMode(bool m) { phaseMode = m; repaint(); }
    APVTS* apvts = nullptr; std::array<float, hk::Shared::kHarm> spec {}, specO {}, specPh {}; const void* specTab = nullptr; float specPos = -1.f;
    // espectro real (magnitud de cada armonico): tabla editada (spec) y original (specO), misma escala, en la posicion actual
    void updateSpec()
    {
        std::shared_ptr<const hk::CustomWT> o, orig; { const SpinLock::ScopedLockType l(shared.lock); o = shared.wts[osc]; orig = shared.wtOrig[osc]; }
        const float pos = apvts != nullptr ? apvts->getRawParameterValue("o" + String(osc + 1) + "_pos")->load() : 0.f;
        if (o.get() == specTab && std::abs(pos - specPos) < 1.0e-4f) return;
        specTab = o.get(); specPos = pos;
        auto analyse = [&](const std::shared_ptr<const hk::CustomWT>& t, std::array<float, hk::Shared::kHarm>& out, std::array<float, hk::Shared::kHarm>* ph)
        {
            const float* d = t != nullptr ? t->data.data() : hk::WaveTables::get().rawData();
            const int F = t != nullptr ? t->frames : hk::WaveTables::kFrames, N = hk::WaveTables::N;
            const int f = jlimit(0, F - 1, (int) std::lround(pos * (float) (F - 1)));
            const float* cyc = d + ((size_t) f * hk::WaveTables::kLevels) * (size_t) N;
            for (int k = 1; k <= hk::Shared::kHarm; ++k)
            {
                double re = 0, im = 0; for (int n = 0; n < N; ++n) { const double w = 6.283185307179586 * k * n / N; re += cyc[n] * std::cos(w); im += cyc[n] * std::sin(w); }
                out[(size_t) k - 1] = (float) std::sqrt(re * re + im * im);
                if (ph != nullptr) { double a = std::atan2(-im, re) / 6.283185307179586 + 0.25; a -= std::floor(a + 0.5); (*ph)[(size_t) k - 1] = (float) a; }   // fase en vueltas; una senoide pura = 0
            }
        };
        analyse(o, spec, &specPh); analyse(orig, specO, nullptr);
        float mx = 1.0e-9f; for (float v : specO) mx = jmax(mx, v);   // escala comun: el armonico mas fuerte del original = 100 %
        for (auto& v : spec) v /= mx; for (auto& v : specO) v /= mx;
    }
    explicit HarmonicEditor(hk::Shared& s) : shared(s) { startTimerHz(20); setMouseCursor(MouseCursor::CrosshairCursor); }
    void setOsc(int o) { osc = jlimit(0, 2, o); repaint(); }
    Rectangle<float> area() const { return getLocalBounds().toFloat().reduced(34.f, 12.f).withTrimmedBottom(14.f); }
    void timerCallback() override { if (dirty) { dirty = false; shared.applyHarm(osc); } if (isShowing()) { const void* t0 = specTab; const float p0 = specPos; updateSpec(); if (t0 != specTab || p0 != specPos) repaint(); } }
    void edit(Point<float> p, bool first)
    {
        const auto a = area(); const float bw = a.getWidth() / (float) hk::Shared::kHarm;
        const int k = jlimit(0, hk::Shared::kHarm - 1, (int) ((p.x - a.getX()) / bw));
        float g = jlimit(0.f, 2.f, 2.f * (1.f - (p.y - a.getY()) / a.getHeight()));
        if (phaseMode) { g = jlimit(-0.5f, 0.5f, 0.5f - (p.y - a.getY()) / a.getHeight()); if (std::abs(g) < 0.02f) g = 0.f; }
        else if (std::abs(g - 1.f) < 0.04f) g = 1.f;
        const int from = (first || lastBar < 0) ? k : lastBar;
        for (int j = std::min(from, k); j <= std::max(from, k); ++j) (phaseMode ? shared.harmPh[osc][j] : shared.harm[osc][j]) = g;
        lastBar = k; hoverBar = k; dirty = true; repaint();
    }
    void mouseDown(const MouseEvent& e) override { lastBar = -1; edit(e.position, true); }
    void mouseDrag(const MouseEvent& e) override { edit(e.position, false); }
    void mouseMove(const MouseEvent& e) override { const auto a = area(); hoverBar = a.contains(e.position) ? jlimit(0, hk::Shared::kHarm - 1, (int) ((e.position.x - a.getX()) / (a.getWidth() / (float) hk::Shared::kHarm))) : -1; repaint(); }
    void mouseExit(const MouseEvent&) override { hoverBar = -1; repaint(); }
    void mouseDoubleClick(const MouseEvent&) override { if (phaseMode) for (auto& v : shared.harmPh[osc]) v = 0.f; else for (auto& v : shared.harm[osc]) v = 1.f; dirty = true; repaint(); }
    void paintPhase(Graphics& g)
    {
        auto r = getLocalBounds().toFloat(); paintScopeBg(g, r);
        const auto a = area(); const float bw = a.getWidth() / (float) hk::Shared::kHarm;
        const Colour oc0 = osc == 0 ? col::accent2 : (osc == 1 ? Colour(0xff4fe0cc) : Colour(0xffff8ae0));
        const Colour oc = col::bg.getBrightness() > 0.55f ? oc0.darker(0.55f) : oc0;
        g.setFont(Font(FontOptions(10.f)));
        const char* lab[] = { "+180", "+90", "0", "-90", "-180" };
        for (int i = 0; i <= 4; ++i)
        {
            const float y = a.getY() + a.getHeight() * (float) i / 4.f;
            g.setColour(i == 2 ? col::line.brighter(0.3f) : col::grid.withAlpha(0.6f)); g.drawHorizontalLine((int) y, a.getX(), a.getRight());
            g.setColour(col::dim); g.drawText(lab[i], Rectangle<float>(0.f, y - 7.f, 32.f, 14.f), Justification::centredRight);
        }
        const float cy = a.getCentreY();
        for (int k = 0; k < hk::Shared::kHarm; ++k)
        {
            const float ph = shared.harmPh[osc][k], h = ph * a.getHeight();
            Rectangle<float> b(a.getX() + (float) k * bw + 2.f, ph >= 0.f ? cy - h : cy, bw - 4.f, std::abs(h));
            const bool changed = std::abs(ph) > 1.0e-3f, hov = k == hoverBar;
            g.setColour(oc.withAlpha(hov ? 1.f : changed ? 0.9f : 0.3f)); g.fillRoundedRectangle(b.withHeight(jmax(2.f, b.getHeight())), 2.f);
            g.setColour(col::dim); g.drawText(String(k + 1), Rectangle<float>(a.getX() + (float) k * bw, a.getBottom() + 1.f, bw, 12.f), Justification::centred);
        }
        {   // fase real de cada armonico del sonido actual (solo si tiene energia)
            for (int k = 0; k < hk::Shared::kHarm; ++k)
            {
                if (spec[(size_t) k] < 0.03f) continue;
                const float x = a.getX() + ((float) k + 0.5f) * bw, y = cy - specPh[(size_t) k] * a.getHeight();
                g.setColour(Colours::white.withAlpha(0.25f)); g.fillEllipse(x - 6.f, y - 6.f, 12.f, 12.f);
                g.setColour(Colours::white); g.fillEllipse(x - 3.f, y - 3.f, 6.f, 6.f);
            }
            g.setColour(col::dim); g.setFont(Font(FontOptions(10.f))); g.drawText("white dots = real phase of the sound now", getLocalBounds().reduced(8, 3), Justification::topRight);
        }
        if (hoverBar >= 0) { g.setColour(col::text); g.setFont(Font(FontOptions(12.f, Font::bold))); g.drawText("Harmonic " + String(hoverBar + 1) + " phase:  " + String((int) std::lround(shared.harmPh[osc][hoverBar] * 360.f)) + " deg", Rectangle<float>(a.getX() + 6.f, r.getY() + 2.f, 260.f, 14.f), Justification::centredLeft); }
    }
    void paint(Graphics& g) override
    {
        if (phaseMode) { paintPhase(g); return; }
        auto r = getLocalBounds().toFloat(); paintScopeBg(g, r);
        const auto a = area(); const float bw = a.getWidth() / (float) hk::Shared::kHarm;
        const Colour oc0 = osc == 0 ? col::accent2 : (osc == 1 ? Colour(0xff4fe0cc) : Colour(0xffff8ae0));
        const Colour oc = col::bg.getBrightness() > 0.55f ? oc0.darker(0.55f) : oc0;
        g.setFont(Font(FontOptions(10.f)));
        for (int i = 0; i <= 4; ++i)   // rejilla horizontal: 0 / 50 / 100 / 150 / 200 %
        {
            const float y = a.getBottom() - a.getHeight() * (float) i / 4.f;
            g.setColour(i == 2 ? col::line.brighter(0.3f) : col::grid.withAlpha(0.6f)); g.drawHorizontalLine((int) y, a.getX(), a.getRight());
            g.setColour(col::dim); g.drawText(String(i * 50) + "%", Rectangle<float>(2.f, y - 7.f, 30.f, 14.f), Justification::centredRight);
        }
        for (int k = 0; k < hk::Shared::kHarm; ++k)
        {
            const float gain = shared.harm[osc][k], h = gain * 0.5f * a.getHeight();
            Rectangle<float> b(a.getX() + (float) k * bw + 2.f, a.getBottom() - h, bw - 4.f, h);
            const bool changed = std::abs(gain - 1.f) > 1.0e-3f, hov = k == hoverBar;
            g.setGradientFill(ColourGradient(oc.withAlpha(hov ? 1.f : changed ? 0.95f : 0.6f), 0.f, b.getY(), oc.withAlpha(changed ? 0.35f : 0.18f), 0.f, a.getBottom(), false));
            g.fillRoundedRectangle(b, 2.f);
            if (hov) { g.setColour(Colours::white.withAlpha(0.8f)); g.drawRoundedRectangle(b, 2.f, 1.f); }
            g.setColour(col::dim); g.drawText(String(k + 1), Rectangle<float>(a.getX() + (float) k * bw, a.getBottom() + 1.f, bw, 12.f), Justification::centred);
        }
        {   // analizador: espectro real del ciclo actual (relativo al armonico mas fuerte), sobre las barras
            Path sp; for (int k = 0; k < hk::Shared::kHarm; ++k)
            {
                const float x = a.getX() + ((float) k + 0.5f) * bw, y = a.getBottom() - jlimit(0.f, 2.f, spec[(size_t) k]) * a.getHeight() * 0.5f;
                if (k == 0) sp.startNewSubPath(x, y); else sp.lineTo(x, y);
            }
            Path so; for (int k = 0; k < hk::Shared::kHarm; ++k)
            {
                const float x = a.getX() + ((float) k + 0.5f) * bw, y = a.getBottom() - jlimit(0.f, 2.f, specO[(size_t) k]) * a.getHeight() * 0.5f;
                if (k == 0) so.startNewSubPath(x, y); else so.lineTo(x, y);
            }
            if (!shared.harmNeutral(osc)) { Path dash; const float dl[] = { 4.f, 4.f }; PathStrokeType(1.2f).createDashedStroke(dash, so, dl, 2); g.setColour(Colours::white.withAlpha(0.4f)); g.fillPath(dash); }
            g.setColour(Colours::white.withAlpha(0.18f)); g.strokePath(sp, PathStrokeType(4.f));
            g.setColour(Colours::white.withAlpha(0.85f)); g.strokePath(sp, PathStrokeType(1.5f));
            for (int k = 0; k < hk::Shared::kHarm; ++k) { const float x = a.getX() + ((float) k + 0.5f) * bw, y = a.getBottom() - jlimit(0.f, 2.f, spec[(size_t) k]) * a.getHeight() * 0.5f; g.fillEllipse(x - 2.5f, y - 2.5f, 5.f, 5.f); }
            g.setColour(col::dim); g.setFont(Font(FontOptions(10.f))); g.drawText("white = real spectrum now  -  dashed = original", getLocalBounds().reduced(8, 3), Justification::topRight);
        }
        if (hoverBar >= 0) { g.setColour(col::text); g.setFont(Font(FontOptions(12.f, Font::bold))); g.drawText("Harmonic " + String(hoverBar + 1) + ":  " + String((int) std::lround(shared.harm[osc][hoverBar] * 100.f)) + " %", Rectangle<float>(a.getX() + 6.f, r.getY() + 2.f, 220.f, 14.f), Justification::centredLeft); }
    }
};

// ------------------------------------------------------------------------ lienzo para dibujar la forma de onda a mano
struct WaveDraw : Component, Timer
{
    hk::Shared& shared; APVTS& apvts; int osc = 0; static constexpr int NP = 256;
    std::vector<float> pts; bool dirty = false; int lastI = -1; float lastV = 0.f; bool loaded = false;
    std::vector<std::vector<float>> undoSt, redoSt;
    void snap() { undoSt.push_back(pts); if (undoSt.size() > 60) undoSt.erase(undoSt.begin()); redoSt.clear(); }
    void undo() { if (undoSt.empty()) return; redoSt.push_back(pts); pts = undoSt.back(); undoSt.pop_back(); dirty = true; repaint(); }
    void redo() { if (redoSt.empty()) return; undoSt.push_back(pts); pts = redoSt.back(); redoSt.pop_back(); dirty = true; repaint(); }
    WaveDraw(hk::Shared& s, APVTS& a) : shared(s), apvts(a) { pts.assign(NP, 0.f); startTimerHz(15); setMouseCursor(MouseCursor::CrosshairCursor); setWantsKeyboardFocus(true); }
    void setOsc(int o) { osc = jlimit(0, 2, o); undoSt.clear(); redoSt.clear(); loadCurrent(); repaint(); }
    // empieza desde el ciclo que se esta oyendo ahora (fotograma de la posicion actual)
    void loadCurrent()
    {
        std::shared_ptr<const hk::CustomWT> o; { const SpinLock::ScopedLockType l(shared.lock); o = shared.wts[osc]; }
        const float* d = o != nullptr ? o->data.data() : hk::WaveTables::get().rawData();
        const int F = o != nullptr ? o->frames : hk::WaveTables::kFrames, N = hk::WaveTables::N;
        const float pos = *apvts.getRawParameterValue("o" + String(osc + 1) + "_pos");
        const int f = jlimit(0, F - 1, (int) std::lround(pos * (float) (F - 1)));
        const float* cyc = d + ((size_t) f * hk::WaveTables::kLevels) * (size_t) N;
        float mx = 1.0e-4f; for (int n = 0; n < N; ++n) mx = jmax(mx, std::abs(cyc[n]));
        for (int i = 0; i < NP; ++i) pts[(size_t) i] = jlimit(-1.f, 1.f, cyc[i * (N / NP)] / mx);
        loaded = true;
    }
    void visibilityChanged() override { if (isVisible()) { loadCurrent(); repaint(); } }
    bool keyPressed(const KeyPress& k) override
    {
        if (k.getModifiers().isCommandDown() && k.getKeyCode() == 'Z') { if (k.getModifiers().isShiftDown()) redo(); else undo(); return true; }
        if (k.getModifiers().isCommandDown() && k.getKeyCode() == 'Y') { redo(); return true; }
        return false;
    }
    Rectangle<float> area() const { return getLocalBounds().toFloat().reduced(10.f, 14.f); }
    void commit() { shared.setDrawn(osc, pts); }
    void timerCallback() override { if (dirty) { dirty = false; commit(); } }
    void put(Point<float> p, bool first)
    {
        const auto a = area();
        const int i = jlimit(0, NP - 1, (int) ((p.x - a.getX()) / a.getWidth() * (float) NP));
        float v = jlimit(-1.f, 1.f, 1.f - 2.f * (p.y - a.getY()) / a.getHeight());
        if (std::abs(v) < 0.03f) v = 0.f;
        if (first || lastI < 0) { pts[(size_t) i] = v; }
        else
        {
            const int a0 = std::min(lastI, i), b0 = std::max(lastI, i);
            for (int j = a0; j <= b0; ++j) { const float t = b0 == a0 ? 1.f : (float) (j - lastI) / (float) (i - lastI); pts[(size_t) j] = lastV + (v - lastV) * t; }
        }
        lastI = i; lastV = v; dirty = true; repaint();
    }
    void mouseDown(const MouseEvent& e) override { grabKeyboardFocus(); snap(); lastI = -1; put(e.position, true); }
    void mouseDrag(const MouseEvent& e) override { put(e.position, false); }
    void mouseUp(const MouseEvent&) override { lastI = -1; if (dirty) { dirty = false; commit(); } }
    void mouseDoubleClick(const MouseEvent&) override { snap(); for (int i = 0; i < NP; ++i) pts[(size_t) i] = std::sin(6.2831853f * (float) i / (float) NP); dirty = true; repaint(); }
    void smooth() { snap(); auto c = pts; for (int i = 0; i < NP; ++i) pts[(size_t) i] = 0.25f * c[(size_t) ((i + NP - 1) % NP)] + 0.5f * c[(size_t) i] + 0.25f * c[(size_t) ((i + 1) % NP)]; dirty = true; repaint(); }
    void normalise() { snap(); float mx = 1.0e-4f; for (float v : pts) mx = jmax(mx, std::abs(v)); for (auto& v : pts) v /= mx; dirty = true; repaint(); }
    void clearFlat() { snap(); std::fill(pts.begin(), pts.end(), 0.f); dirty = true; repaint(); }
    void paint(Graphics& g) override
    {
        auto r = getLocalBounds().toFloat(); paintScopeBg(g, r);
        const auto a = area();
        const Colour oc0 = osc == 0 ? col::accent2 : (osc == 1 ? Colour(0xff4fe0cc) : Colour(0xffff8ae0));
        const Colour oc = col::bg.getBrightness() > 0.55f ? oc0.darker(0.55f) : oc0;
        g.setColour(col::line); for (int i = 1; i < 8; ++i) g.drawVerticalLine((int) (a.getX() + a.getWidth() * (float) i / 8.f), a.getY(), a.getBottom());
        g.setColour(col::line.brighter(0.3f)); g.drawHorizontalLine((int) a.getCentreY(), a.getX(), a.getRight());
        Path p, fill;
        for (int i = 0; i < NP; ++i)
        {
            const float x = a.getX() + a.getWidth() * (float) i / (float) (NP - 1), y = a.getCentreY() - pts[(size_t) i] * a.getHeight() * 0.5f;
            if (i == 0) { p.startNewSubPath(x, y); fill.startNewSubPath(x, a.getCentreY()); fill.lineTo(x, y); } else { p.lineTo(x, y); fill.lineTo(x, y); }
        }
        fill.lineTo(a.getRight(), a.getCentreY()); fill.closeSubPath();
        g.setColour(oc.withAlpha(0.2f)); g.fillPath(fill);
        g.setColour(oc.withAlpha(0.25f)); g.strokePath(p, PathStrokeType(5.f));
        g.setColour(oc); g.strokePath(p, PathStrokeType(2.f));
        g.setColour(col::dim); g.setFont(Font(FontOptions(11.f)));
        g.drawText("DRAW: click and drag to paint one cycle  -  double-click: sine  -  Ctrl+Z: undo", getLocalBounds().reduced(8, 2), Justification::topLeft);
    }
};

// ------------------------------------------------------------------------ preview del transient
struct TransientPreview : Component, Timer
{
    APVTS& apvts; hk::Shared* shared; float key = -1.f;
    ParamDrag drag;
    TransientPreview(APVTS& a, hk::Shared* sh) : apvts(a), shared(sh) { startTimerHz(20); drag.setIds(a, "t_dec", "t_level"); setMouseCursor(MouseCursor::DraggingHandCursor); }
    float xDelay = -100.f, xDecay = -100.f, durMs = 10.f; int dmode = 0;
    std::vector<float> dmx, dmn, den; float durShown = 0.f; bool animating = false;
    void setMs(const char* id, float ms) { if (auto* p = apvts.getParameter(id)) { p->beginChangeGesture(); p->setValueNotifyingHost(p->convertTo0to1(jlimit(p->getNormalisableRange().start, p->getNormalisableRange().end, ms))); p->endChangeGesture(); } }
    void mouseDown(const MouseEvent& e) override
    {
        dmode = std::abs((float) e.x - xDecay) < 8.f ? 2 : 0;
        if (dmode == 0) drag.down();
    }
    void mouseDrag(const MouseEvent& e) override
    {
        const float ms = (float) e.x / jmax(1.f, (float) getWidth()) * durMs;
        if (dmode == 1) setMs("t_delay", ms);
        else if (dmode == 2) setMs("t_dec", ms - prm("t_delay") - prm("t_att"));
        else drag.drag(e, (float) getWidth(), (float) getHeight());
    }
    MouseCursor getMouseCursor() override { return MouseCursor::DraggingHandCursor; }
    float prm(const char* n) const { return *apvts.getRawParameterValue(n); }
    float hashParams() const { float k = 0.f, m = 1.f; for (auto* n : { "t_type", "t_level", "t_freq", "t_dec", "t_drive", "t_lc", "t_att", "t_on" }) { k += prm(n) * m; m += 1.31f; } return k; }
    void timerCallback() override { const float k = hashParams(); if (std::abs(k - key) > 1.0e-5f || animating) { key = k; repaint(); } }
    void paint(Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        paintScopeBg(g, r);
        g.setColour(col::line); g.drawHorizontalLine((int) r.getCentreY(), 0.f, r.getWidth());
        const bool on = prm("t_on") > 0.5f;
        const int type = (int) std::lround(prm("t_type"));
        const float freq = prm("t_freq"), decS = std::max(0.0003f, prm("t_dec") * 0.001f), drop = 0.f, drive = prm("t_drive"), hpHz = prm("t_lc"), attS = prm("t_att") * 0.001f, dly = 0.f, lvl = prm("t_level");
        const double sr = 48000.0; const float dur = jlimit(0.0015f, 0.25f, dly + attS + decS * 1.7f);
        const int N = (int) (dur * (float) sr), W = jmax(2, (int) r.getWidth());
        float ph = 0.f, lp = 0.f, hps = 0.f; bool imp = true; juce::Random rng(5); hk::TransientGen tgen;
        std::shared_ptr<const hk::SampleData> sd; if (shared != nullptr) { const SpinLock::ScopedLockType l(shared->lock); sd = shared->samples[3]; }
        Path top, bot; std::vector<float> mx((size_t) W, 0.f), mn((size_t) W, 0.f), en((size_t) W, 0.f);
        for (int i = 0; i < N; ++i)
        {
            const float t = (float) i / (float) sr, te = t - dly;
            const float env = te < 0.f ? 0.f : std::exp(-te / decS) * (attS > 0.f ? jmin(1.f, te / attS) : 1.f);
            const float f = freq * std::exp2(-drop * (1.f - env) / 12.f);
            const float inc = f / (float) sr; float y = 0.f;
            switch (type)
            {
                case 0: ph = ph + inc; ph -= std::floor(ph); y = std::sin(6.2831853f * ph) * env; break;
                case 1: { const float a = 1.f - std::exp(-6.2831853f * inc); lp += a * ((imp ? 1.f : 0.f) - lp); imp = false; y = lp / jmax(a, 0.1f) * env; break; }
                case 2: { const float a = 1.f - std::exp(-6.2831853f * inc); lp += a * ((rng.nextFloat() * 2.f - 1.f) - lp); y = lp * 1.5f * env; break; }
                case 3: ph = ph + inc; ph -= std::floor(ph); y = (ph < 0.5f ? -1.f + 4.f * ph : 3.f - 4.f * ph) * env; break;
                case 5: ph = ph + inc; ph -= std::floor(ph); y = (2.f * ph - 1.f) * env; break;
                case 6: ph = ph + inc; ph -= std::floor(ph); y = (ph < 0.5f ? 1.f : -1.f) * env * 0.7f; break;
                case 7: ph = ph + inc; ph -= std::floor(ph); y = std::sin(6.2831853f * ph + 2.5f * env * std::sin(12.566371f * ph)) * env; break;
                case 8: case 9: case 10: case 11: case 12: case 13: case 14: case 15: case 16: y = tgen.process(type, f, env, te, 1.f / (float) sr, rng.nextFloat() * 2.f - 1.f); break;
                default: if (sd != nullptr) { const int j = (int) ((double) i * sd->sr / sr); if (j < sd->buf.getNumSamples()) y = sd->buf.getSample(0, j); } break;
            }
            if (drive > 0.001f) { const float k = 1.f + drive * 8.f; y = std::tanh(y * k) / std::tanh(k * 0.7f); }
            hps += (1.f - std::exp(-6.2831853f * hpHz / (float) sr)) * (y - hps); y -= hps;
            y *= lvl * 2.f;
            const int x = jmin(W - 1, (int) ((double) i / (double) N * W));
            mx[(size_t) x] = jmax(mx[(size_t) x], y); mn[(size_t) x] = jmin(mn[(size_t) x], y); en[(size_t) x] = jmax(en[(size_t) x], env * lvl * 2.f);
        }
        // animacion: las curvas mostradas se acercan suavemente a las nuevas (se ve "moverse" al cambiar parametros)
        if (dmx.size() != (size_t) W || durShown <= 0.f || std::abs(durShown - dur) > 0.5f * durShown) { dmx = mx; dmn = mn; den = en; durShown = dur; }
        else
        {
            float diff = 0.f;
            for (size_t i = 0; i < (size_t) W; ++i) { diff = jmax(diff, std::abs(mx[i] - dmx[i]) + std::abs(mn[i] - dmn[i])); dmx[i] += (mx[i] - dmx[i]) * 0.4f; dmn[i] += (mn[i] - dmn[i]) * 0.4f; den[i] += (en[i] - den[i]) * 0.4f; }
            durShown += (dur - durShown) * 0.4f; animating = diff > 0.004f;
        }
        mx = dmx; mn = dmn; en = den;
        const float amp = r.getHeight() * 0.42f, cy = r.getCentreY();
        Path fill; fill.startNewSubPath(0.f, cy);
        for (int x = 0; x < W; ++x) fill.lineTo((float) x, cy - jlimit(-1.2f, 1.2f, mx[(size_t) x]) * amp);
        for (int x = W - 1; x >= 0; --x) fill.lineTo((float) x, cy - jlimit(-1.2f, 1.2f, mn[(size_t) x]) * amp);
        fill.closeSubPath();
        { const Colour tc = on ? col::accent2 : col::dim; g.setGradientFill(ColourGradient(tc.withAlpha(0.75f), 0.f, cy - amp, tc.withAlpha(0.25f), 0.f, cy, false)); g.fillPath(fill); g.setColour(tc.withAlpha(0.35f)); g.strokePath(fill, PathStrokeType(3.f)); g.setColour(tc); g.strokePath(fill, PathStrokeType(1.1f)); }
        Path e; for (int x = 0; x < W; ++x) { const float py = cy - jmin(1.2f, en[(size_t) x]) * amp; if (x == 0) e.startNewSubPath(0.f, py); else e.lineTo((float) x, py); }
        g.setColour(col::accent.withAlpha(on ? 0.9f : 0.3f)); g.strokePath(e, PathStrokeType(1.2f));
        // regla de tiempo (ms)
        const float totMs = dur * 1000.f; const float steps[] = { 0.5f, 1.f, 2.f, 5.f, 10.f, 20.f, 50.f, 100.f };
        float step = steps[7]; for (float st : steps) if (totMs / st <= 6.f) { step = st; break; }
        g.setFont(Font(FontOptions(9.f)));
        for (float t = 0.f; t <= totMs + 0.001f; t += step)
        {
            const float x = t / totMs * (float) W;
            g.setColour(col::dim.withAlpha(0.35f)); g.drawVerticalLine((int) x, r.getBottom() - 12.f, r.getBottom());
            g.setColour(col::dim); g.drawText(String(t, step < 1.f ? 1 : 0), Rectangle<float>(x + 2.f, r.getBottom() - 12.f, 28.f, 11.f).toNearestInt(), Justification::left);
        }
        // marcadores: inicio (delay) y constante de decay
        const float xd = dly * 1000.f / totMs * (float) W, xt = (dly + attS + decS) * 1000.f / totMs * (float) W;
        xDelay = xd; xDecay = jmin((float) W - 1.f, xt); durMs = totMs;
        g.setColour(col::accent.withAlpha(0.8f)); g.drawVerticalLine((int) xd, r.getY(), r.getBottom());
        g.setColour(col::accent2.withAlpha(0.8f)); g.drawVerticalLine((int) jmin((float) W - 1.f, xt), r.getY(), r.getBottom());
        g.setFont(Font(FontOptions(9.f, Font::bold))); g.setColour(col::accent2);
        g.drawText("decay " + String(decS * 1000.f, decS < 0.01f ? 1 : 0) + " ms", Rectangle<float>(jmin(xt + 3.f, (float) W - 62.f), r.getY() + 1.f, 60.f, 11.f).toNearestInt(), Justification::left);
    }
};

// ------------------------------------------------------------------------ preview de noise y sub
struct NoisePreview : Component, Timer
{
    APVTS& apvts; float key = -1.f; ParamDrag drag;
    explicit NoisePreview(APVTS& a) : apvts(a) { startTimerHz(20); drag.setIds(a, "n_dec", "n_level"); setMouseCursor(MouseCursor::DraggingHandCursor); }
    float prm(const char* n) const { return *apvts.getRawParameterValue(n); }
    void mouseDown(const MouseEvent&) override { drag.down(); }
    void mouseDrag(const MouseEvent& e) override { drag.drag(e, (float) getWidth(), (float) getHeight()); }
    void timerCallback() override { float k = 0.f, m = 1.f; for (auto* n : { "n_on", "n_type", "n_level", "n_att", "n_dec", "n_hp", "n_lp", "n_width" }) { k += prm(n) * m; m += 1.29f; } if (std::abs(k - key) > 1.0e-5f) { key = k; repaint(); } }
    void paint(Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        paintScopeBg(g, r);
        g.setColour(col::line); g.drawHorizontalLine((int) r.getCentreY(), 0.f, r.getWidth());
        const bool on = prm("n_on") > 0.5f; const float lvl = prm("n_level"), att = prm("n_att") * 0.001f, dec = prm("n_dec") * 0.001f;
        const float hp = prm("n_hp"), lp = prm("n_lp"); const int type = (int) std::lround(prm("n_type"));
        const float dur = jlimit(0.05f, 3.f, att + dec * 3.f); const int W = jmax(2, (int) r.getWidth());
        juce::Random rng(11); float pk = 0.f, br = 0.f, prv = 0.f, prv2 = 0.f, hold = 0.f, rum = 0.f; Path env; std::vector<float> mx((size_t) W, 0.f), mn((size_t) W, 0.f);
        const float lpA = jlimit(0.02f, 1.f, lp / 20000.f * 2.f), hpA = jlimit(0.f, 0.9f, hp / 20000.f * 3.f); float lps = 0.f, hps = 0.f;
        const int N = W * 6;
        for (int i = 0; i < N; ++i)
        {
            const float t = (float) i / (float) N * dur;
            const float e = (att > 0.f ? jmin(1.f, t / att) : 1.f) * std::exp(-t / jmax(0.005f, dec));
            float w = rng.nextFloat() * 2.f - 1.f;
            if (type == 0) { pk = 0.97f * pk + 0.03f * w; w = pk * 4.f; } else if (type == 2) { br = (br + 0.1f * w) / 1.1f; w = br * 4.f; }
            else if (type == 3) { const float y0 = (w - prv) * 0.7f; prv = w; w = y0; }
            else if (type == 4) { const float d1 = w - prv, nw = (d1 - prv2) * 0.5f; prv = w; prv2 = d1; w = nw; }
            else if (type == 5) w = rng.nextFloat() < 0.012f ? w * 2.5f : 0.f;
            else if (type == 6) { if (i % 6 == 0) hold = w; w = hold; }
            else if (type == 7) w = std::tanh(w * 5.f) * 0.8f;
            else if (type == 8) { br = (br + 0.1f * w) / 1.1f; rum += 0.08f * (br - rum); w = rum * 12.f; }
            else if (type == 9) { rum += 0.4f * (w - rum); w = (w - rum) * 1.1f; }
            lps += lpA * (w - lps); hps += (hpA + 0.001f) * (lps - hps); const float y = (lps - hps * (hp > 30.f ? 1.f : 0.f)) * e * lvl * 2.2f;
            const int x = jmin(W - 1, i / 6); mx[(size_t) x] = jmax(mx[(size_t) x], y); mn[(size_t) x] = jmin(mn[(size_t) x], y);
            if (i % 6 == 0) { const float py = r.getCentreY() - e * lvl * r.getHeight() * 0.42f * 2.f; if (i == 0) env.startNewSubPath(0.f, py); else env.lineTo((float) x, py); }
        }
        const float amp = r.getHeight() * 0.42f, cy = r.getCentreY();
        Path fill; fill.startNewSubPath(0.f, cy);
        for (int x = 0; x < W; ++x) fill.lineTo((float) x, cy - jlimit(-1.2f, 1.2f, mx[(size_t) x]) * amp);
        for (int x = W - 1; x >= 0; --x) fill.lineTo((float) x, cy - jlimit(-1.2f, 1.2f, mn[(size_t) x]) * amp);
        fill.closeSubPath();
        g.setColour((on ? col::accent2 : col::dim).withAlpha(0.55f)); g.fillPath(fill);
        g.setColour(col::accent.withAlpha(on ? 0.9f : 0.3f)); g.strokePath(env, PathStrokeType(1.2f));
        g.setColour(col::dim); g.setFont(Font(FontOptions(10.f))); g.drawText(String((int) (dur * 1000.f)) + " ms", getLocalBounds().reduced(4, 2), Justification::bottomRight);
    }
};

struct SubPreview : Component, Timer
{
    APVTS& apvts; float key = -1.f; ParamDrag drag; std::vector<float> dw, de; bool anim = false; float cycShown = 0.f;
    explicit SubPreview(APVTS& a) : apvts(a) { startTimerHz(30); drag.setIds(a, "s_dec", "s_level"); setMouseCursor(MouseCursor::DraggingHandCursor); }
    float prm(const char* n) const { return *apvts.getRawParameterValue(n); }
    void mouseDown(const MouseEvent&) override { drag.down(); }
    void mouseDrag(const MouseEvent& e) override { drag.drag(e, (float) getWidth(), (float) getHeight()); }
    void timerCallback() override { float k = 0.f, m = 1.f; for (auto* n : { "s_on", "s_wave", "s_level", "s_oct", "s_dec", "s_phase" }) { k += prm(n) * m; m += 1.29f; } if (std::abs(k - key) > 1.0e-5f || anim) { key = k; repaint(); } }
    void paint(Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        paintScopeBg(g, r);
        g.setColour(col::grid); for (int i = 1; i < 8; ++i) g.drawVerticalLine((int) (r.getWidth() * i / 8.f), r.getY(), r.getBottom());
        g.setColour(col::line); g.drawHorizontalLine((int) r.getCentreY(), 0.f, r.getWidth());
        const bool on = prm("s_on") > 0.5f; const int wv = (int) std::lround(prm("s_wave")); const float lvl = prm("s_level"), dec = prm("s_dec") * 0.001f, phs = prm("s_phase") / 360.f;
        const int oct = (int) std::lround(prm("s_oct")); const float cycles = 3.f * std::exp2((float) oct + 1.f) * 0.5f + 1.f;
        const float amp = r.getHeight() * 0.44f, cy = r.getCentreY(); const int W = jmax(2, (int) r.getWidth());
        std::vector<float> tw((size_t) W), te((size_t) W);
        for (int x = 0; x < W; ++x)
        {
            const float u = (float) x / (float) W; float p = u * cycles + phs; p -= std::floor(p);
            float y = std::sin(6.2831853f * p);
            if (wv == 1) y = p < 0.5f ? -1.f + 4.f * p : 3.f - 4.f * p; else if (wv == 2) y = std::tanh(4.f * y) * 0.95f;
            const float e = std::exp(-u / jmax(0.05f, jmin(1.f, dec / 5.f)) * 0.6f);
            te[(size_t) x] = e * jmin(1.f, lvl); tw[(size_t) x] = y * te[(size_t) x];
        }
        if (dw.size() != (size_t) W) { dw = tw; de = te; }
        else { float d = 0.f; for (int x = 0; x < W; ++x) { d = jmax(d, std::abs(tw[(size_t) x] - dw[(size_t) x])); dw[(size_t) x] += (tw[(size_t) x] - dw[(size_t) x]) * 0.35f; de[(size_t) x] += (te[(size_t) x] - de[(size_t) x]) * 0.35f; } anim = d > 0.003f; }
        Path w, env;
        for (int x = 0; x < W; ++x)
        {
            const float py = cy - dw[(size_t) x] * amp, ey = cy - de[(size_t) x] * amp;
            if (x == 0) { w.startNewSubPath(0.f, py); env.startNewSubPath(0.f, ey); } else { w.lineTo((float) x, py); env.lineTo((float) x, ey); }
        }
        const Colour oc = on ? col::accent2 : col::dim;
        { Path f(w); f.lineTo(r.getWidth(), cy); f.lineTo(0.f, cy); f.closeSubPath();
          g.setGradientFill(ColourGradient(oc.withAlpha(0.45f), 0.f, cy - amp, oc.withAlpha(0.04f), 0.f, cy, false)); g.fillPath(f); }
        g.setColour(col::accent.withAlpha(on ? 0.55f : 0.2f)); g.strokePath(env, PathStrokeType(1.f, PathStrokeType::curved));
        g.setColour(oc.withAlpha(0.25f)); g.strokePath(w, PathStrokeType(5.f));
        g.setColour(oc); g.strokePath(w, PathStrokeType(1.8f));
    }
};

// ------------------------------------------------------------------------ editor grande de envolvente (estilo Serum): nodos arrastrables
struct EnvEditor : Component, Timer
{
    APVTS& apvts; StringArray ids;   // a, h, d, s, r, curve
    float key = -1.f; int drag = -1, hover = -1; float kPx = 1.f; Colour colour = col::accent;
    float v(int i) const { return *apvts.getRawParameterValue(ids[i]); }
    EnvEditor(APVTS& a, StringArray i) : apvts(a), ids(std::move(i)) { startTimerHz(20); }
    void timerCallback() override { float k = 0.f; for (int i = 0; i < ids.size(); ++i) k += v(i) * (float) (i + 1); if (std::abs(k - key) > 1.0e-4f) { key = k; repaint(); } }
    static float susMs(float a, float h, float d) { return jmax(30.f, 0.25f * (a + h + d)); }
    Rectangle<float> area() const { return getLocalBounds().toFloat().reduced(14.f, 18.f); }
    float autoScale() const
    {
        const float a = v(0), h = v(1), d = v(2), rl = v(4);
        const float tot = (std::sqrt(a + 4.f) - 2.f) + (std::sqrt(h + 4.f) - 2.f) + (std::sqrt(d + 4.f) - 2.f) + std::sqrt(susMs(a, h, d)) + (std::sqrt(rl + 4.f) - 2.f);
        return area().getWidth() / jmax(30.f, tot);
    }
    float px(float ms, float k) const { return std::sqrt(jmax(0.f, ms)) * k; }
    struct Nodes { Point<float> a, h, d, s, r, c; };
    Nodes nodes(float k) const
    {
        auto ar = area(); const float A = v(0), H = v(1), D = v(2), S = v(3), R = v(4), cv = v(5);
        const float yB = ar.getBottom(), yT = ar.getY(), x0 = ar.getX();
        auto Y = [&](float lv) { return yB - lv * (yB - yT); };
        Nodes n; auto sg = [&](float t) { return (std::sqrt(t + 4.f) - 2.f) * k; };
        const float xa = x0 + sg(A), xh = xa + sg(H), xd = xh + sg(D), xs = xd + px(susMs(A, H, D), k), xr = xs + sg(R);
        n.a = { xa, Y(1.f) }; n.h = { xh, Y(1.f) }; n.d = { xd, Y(S) }; n.s = { xs, Y(S) }; n.r = { xr, Y(0.f) };
        const float tm = 0.5f; n.c = { xh + (xd - xh) * tm, Y(1.f - (1.f - S) * hk::shapeCurve(tm, cv)) };
        return n;
    }
    void paint(Graphics& g) override
    {
        g.setColour(col::panel2); g.fillRoundedRectangle(getLocalBounds().toFloat(), 4.f);
        auto ar = area(); const float k = drag >= 0 ? kPx : autoScale();
        g.setColour(col::ink.withAlpha(0.08f)); for (int i = 0; i <= 4; ++i) g.drawHorizontalLine((int) (ar.getY() + ar.getHeight() * (float) i / 4.f), ar.getX(), ar.getRight());
        const auto n = nodes(k); const float A = v(0), H = v(1), D = v(2), S = v(3), R = v(4), cv = v(5);
        auto Y = [&](float lv) { return ar.getBottom() - lv * ar.getHeight(); };
        Path p; p.startNewSubPath(ar.getX(), ar.getBottom()); p.lineTo(n.a);
        p.lineTo(n.h);
        for (int i = 1; i <= 40; ++i) { const float u = (float) i / 40.f; p.lineTo(n.h.x + (n.d.x - n.h.x) * u, Y(1.f - (1.f - S) * hk::shapeCurve(u, cv))); }
        p.lineTo(n.s);
        for (int i = 1; i <= 40; ++i) { const float u = (float) i / 40.f; p.lineTo(n.s.x + (n.r.x - n.s.x) * u, Y(S * (1.f - hk::shapeCurve(u, cv)))); }
        Path f(p); f.lineTo(n.r.x, ar.getBottom()); f.closeSubPath();
        g.setGradientFill(ColourGradient(colour.withAlpha(0.35f), 0.f, ar.getY(), colour.withAlpha(0.03f), 0.f, ar.getBottom(), false)); g.fillPath(f);
        g.setColour(colour); g.strokePath(p, PathStrokeType(2.f));
        g.setColour(col::ink.withAlpha(0.19f)); for (auto pt : { n.a, n.h, n.d, n.s, n.r }) g.drawVerticalLine((int) pt.x, ar.getY(), ar.getBottom());
        auto dot = [&](Point<float> pt, bool sq, int id) { const float d2 = drag == id ? 12.f : 9.f; g.setColour(Colours::white); if (sq) g.fillRect(Rectangle<float>(d2, d2).withCentre(pt)); else g.fillEllipse(Rectangle<float>(d2, d2).withCentre(pt)); g.setColour(colour); g.drawEllipse(Rectangle<float>(d2 + 4.f, d2 + 4.f).withCentre(pt), 1.f); };
        dot(n.a, false, 0); dot(n.h, false, 1); dot(n.d, false, 2); dot(n.s, false, 3); dot(n.r, false, 4); dot(n.c, true, 5);
        g.setColour(col::dim); g.setFont(Font(FontOptions(10.f)));
        const int lenIdx = ids.size() > 6 ? (int) v(6) : 0; const double lb = hk::envLenBeats(lenIdx);
        auto fmt = [lb](float ms) { if (lb > 0.0) return String((double) ms / 1000.0 * lb, 2) + " bt"; return ms >= 1000.f ? String(ms / 1000.f, 2) + " s" : String(ms, ms < 10.f ? 1 : 0) + " ms"; };
        g.drawText("ATK " + fmt(A) + "     HOLD " + fmt(H) + "     DEC " + fmt(D) + "     SUS " + String((int) (S * 100.f)) + "%     REL " + fmt(R), getLocalBounds().reduced(8, 2), Justification::bottomLeft);
        g.drawText("drag the dots: A attack, H hold, D decay + level, S sustain level, R release, square = curve  -  double-click: reset", getLocalBounds().reduced(8, 2), Justification::topRight);
        // nombre de cada punto y, al pasar el raton o arrastrar, una burbuja con su valor
        const Point<float> pts[] = { n.a, n.h, n.d, n.s, n.r, n.c };
        static const char* nm[] = { "A", "H", "D", "S", "R", "~" };
        static const char* full[] = { "Attack", "Hold", "Decay", "Sustain", "Release", "Curve" };
        const int active = drag >= 0 ? drag : hover;
        for (int i : { 0, 1, 2, 3, 4, 5 })
        {
            if (i == 1 && H <= 0.f && active != 1) continue;
            g.setColour((i == active ? Colours::white : col::dim).withAlpha(i == active ? 1.f : 0.8f)); g.setFont(Font(FontOptions(i == active ? 12.f : 10.f, Font::bold)));
            if (i != 3 || active == 3) g.drawText(nm[i], Rectangle<float>(16.f, 12.f).withCentre({ pts[i].x, pts[i].y - 15.f }).toNearestInt(), Justification::centred);
        }
        if (active >= 0)
        {
            const String val = active == 0 ? fmt(A) : active == 1 ? fmt(H) : active == 2 ? fmt(D) + "  level " + String((int) (S * 100.f)) + "%" : active == 3 ? "level " + String((int) (S * 100.f)) + "%" : active == 4 ? fmt(R) : String(cv, 2);
            const String txt = String(full[active]) + "  " + val;
            const float tw = (float) txt.length() * 6.4f + 12.f;
            Rectangle<float> bub(tw, 18.f); bub.setCentre({ jlimit(tw * 0.5f + 2.f, (float) getWidth() - tw * 0.5f - 2.f, pts[active].x), jmax(12.f, pts[active].y - 36.f) });
            g.setColour(Colours::black.withAlpha(0.85f)); g.fillRoundedRectangle(bub, 4.f);
            g.setColour(Colours::white); g.setFont(Font(FontOptions(11.f))); g.drawText(txt, bub.toNearestInt(), Justification::centred);
        }
    }
    void mouseMove(const MouseEvent& e) override { const int h = hit(e.position, nodes(autoScale())); if (h != hover) { hover = h; setMouseCursor(h >= 0 ? MouseCursor::PointingHandCursor : MouseCursor::NormalCursor); repaint(); } }
    void mouseExit(const MouseEvent&) override { if (hover != -1) { hover = -1; repaint(); } }
    int hit(Point<float> m, const Nodes& n) const
    {
        const Point<float> pts[] = { n.a, n.h, n.d, n.s, n.r, n.c };
        int best = -1; float bd = 14.f;
        const int order[] = { 5, 2, 4, 1, 0, 3 };
        for (int i : order) { const float dd = m.getDistanceFrom(pts[i]); if (dd < bd) { bd = dd; best = i; } }
        return best;
    }
    void mouseDown(const MouseEvent& e) override { kPx = autoScale(); drag = hit(e.position, nodes(kPx)); if (drag >= 0 && drag < 6) { for (auto& id : ids) if (auto* p = apvts.getParameter(id)) p->beginChangeGesture(); } repaint(); }
    void set(int i, float real) { if (auto* p = apvts.getParameter(ids[i])) p->setValueNotifyingHost(p->convertTo0to1(real)); }
    float inv(float dx) const { const float s = jmax(0.f, dx) / jmax(0.0001f, kPx) + 2.f; return jmax(0.f, s * s - 4.f); }   // px -> ms (inversa de sqrt(t+4)-2)
    void mouseDrag(const MouseEvent& e) override
    {
        if (drag < 0) return;
        auto ar = area(); const auto n = nodes(kPx); const float x = e.position.x;
        switch (drag)
        {
            case 0: set(0, jlimit(0.f, 500.f, inv(x - ar.getX()))); break;
            case 1: set(1, jlimit(0.f, 2000.f, inv(x - n.a.x))); break;
            case 2: set(2, jlimit(1.f, 30000.f, inv(x - n.h.x))); set(3, jlimit(0.f, 1.f, (ar.getBottom() - e.position.y) / ar.getHeight())); break;
            case 3: set(3, jlimit(0.f, 1.f, (ar.getBottom() - e.position.y) / ar.getHeight())); break;
            case 4: set(4, jlimit(1.f, 30000.f, inv(x - n.s.x))); break;
            case 5: set(5, jlimit(-1.f, 1.f, v(5) + (e.position.y - n.c.y) / 60.f)); break;
            default: break;
        }
    }
    void mouseUp(const MouseEvent&) override { if (drag >= 0) for (auto& id : ids) if (auto* p = apvts.getParameter(id)) p->endChangeGesture(); drag = -1; repaint(); }
    void mouseDoubleClick(const MouseEvent& e) override
    {
        const int h = hit(e.position, nodes(autoScale())); if (h < 0) return;
        auto reset = [&](int i) { if (auto* p = apvts.getParameter(ids[i])) p->setValueNotifyingHost(p->getDefaultValue()); };
        if (h == 0) reset(0); else if (h == 1) reset(1); else if (h == 2) { reset(2); reset(3); } else if (h == 3) reset(3); else if (h == 4) reset(4); else if (h == 5) reset(5);
    }
};

// ------------------------------------------------------------------------ preview de envolvente ADHSR
struct EnvPreview : Component, Timer
{
    APVTS& apvts; StringArray ids; // a,h,d,s,r,curve
    float key = -1.f;
    ParamDrag drag;
    EnvPreview(APVTS& a, StringArray i) : apvts(a), ids(std::move(i)) { startTimerHz(15); drag.setIds(a, ids[2], ids[3]); setMouseCursor(MouseCursor::DraggingHandCursor); }
    void mouseDown(const MouseEvent&) override { drag.down(); }
    void mouseDrag(const MouseEvent& e) override { drag.drag(e, (float) getWidth(), (float) getHeight()); }
    float v(int i) const { return *apvts.getRawParameterValue(ids[i]); }
    void timerCallback() override
    {
        float k = 0.f; for (int i = 0; i < 6; ++i) k += v(i) * (float) (i + 1);
        if (std::abs(k - key) > 1.0e-4f) { key = k; repaint(); }
    }
    void paint(Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced(2.f);
        g.setColour(col::panel2); g.fillRoundedRectangle(getLocalBounds().toFloat(), 4.f);
        const float a = v(0), h = v(1), d = v(2), s = v(3), rel = v(4), c = v(5);
        const float sus = jmax(30.f, 0.25f * (a + h + d));
        const float total = a + h + d + sus + rel;
        Path p;
        const int w = (int) r.getWidth();
        for (int x = 0; x <= w; ++x)
        {
            const float t = (float) x / (float) w * total;
            float y;
            if (t < a) y = a > 0.f ? t / a : 1.f;
            else if (t < a + h) y = 1.f;
            else if (t < a + h + d) y = 1.f - (1.f - s) * hk::shapeCurve((t - a - h) / jmax(0.01f, d), c);
            else if (t < a + h + d + sus) y = s;
            else y = s * (1.f - hk::shapeCurve((t - a - h - d - sus) / jmax(0.01f, rel), c));
            const float py = r.getBottom() - 3.f - y * (r.getHeight() - 6.f);
            if (x == 0) p.startNewSubPath(r.getX() + (float) x, py); else p.lineTo(r.getX() + (float) x, py);
        }
        Path f(p); f.lineTo(r.getRight(), r.getBottom()); f.lineTo(r.getX(), r.getBottom()); f.closeSubPath();
        g.setColour(col::accent.withAlpha(0.15f)); g.fillPath(f);
        g.setColour(col::accent); g.strokePath(p, PathStrokeType(1.8f));
        g.setColour(col::dim); g.setFont(10.f);
        g.drawText(String((int) total) + " ms", getLocalBounds().reduced(5), Justification::bottomRight);
    }
};

// ------------------------------------------------------------------------ preview de LFO
struct LfoPreview : Component, Timer
{
    APVTS& apvts; int idx; hk::Shared& shared;
    float key = -1.f;
    LfoPreview(APVTS& a, int i, hk::Shared& s) : apvts(a), idx(i), shared(s) { startTimerHz(15); setMouseCursor(MouseCursor::LeftRightResizeCursor); }
    float dragAcc = 0.f; int lastX = 0;
    void mouseDown(const MouseEvent& e) override { lastX = e.x; dragAcc = 0.f; }
    void mouseDrag(const MouseEvent& e) override
    {
        const int dx = e.x - lastX; lastX = e.x;
        const String p = "l" + String(idx + 1) + "_";
        const int rm = (int) *apvts.getRawParameterValue(p + "rmode");
        auto setv = [this](const String& id, float real) { if (auto* pr = apvts.getParameter(id)) pr->setValueNotifyingHost(pr->convertTo0to1(real)); };
        if (rm == 0) setv(p + "rate", jlimit(0.01f, 100.f, *apvts.getRawParameterValue(p + "rate") * std::exp((float) dx * 0.012f)));
        else if (rm == 1) setv(p + "ms", jlimit(1.f, 5000.f, *apvts.getRawParameterValue(p + "ms") * std::exp((float) -dx * 0.012f)));
        else { dragAcc += (float) dx; if (std::abs(dragAcc) > 30.f) { const int d = dragAcc > 0 ? -1 : 1; dragAcc = 0.f; setv(p + "div", (float) jlimit(0, 9, (int) *apvts.getRawParameterValue(p + "div") + d)); } }
    }
    void timerCallback() override
    {
        const float k = *apvts.getRawParameterValue("l" + String(idx + 1) + "_shape") + 10.f * *apvts.getRawParameterValue("l" + String(idx + 1) + "_uni");
        if (k != key) { key = k; repaint(); }
    }
    void paint(Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced(3.f);
        g.setColour(col::panel2); g.fillRoundedRectangle(getLocalBounds().toFloat(), 4.f);
        g.setColour(col::line); g.drawHorizontalLine((int) r.getCentreY(), r.getX(), r.getRight());
        const int shape = (int) *apvts.getRawParameterValue("l" + String(idx + 1) + "_shape"); const bool uniOn = *apvts.getRawParameterValue("l" + String(idx + 1) + "_uni") > 0.5f;
        Path p;
        const int w = (int) r.getWidth();
        for (int x = 0; x <= w; ++x)
        {
            const float ph = frac2((float) x / (float) w * 2.f);
            float y = 0.f;
            switch (shape)
            {
                case 0: y = std::sin(MathConstants<float>::twoPi * ph); break;
                case 1: y = ph < 0.5f ? -1.f + 4.f * ph : 3.f - 4.f * ph; break;
                case 2: y = 2.f * ph - 1.f; break;
                case 3: y = 1.f - 2.f * ph; break;
                case 4: y = ph < 0.5f ? 1.f : -1.f; break;
                case 5: y = std::sin(ph * 40.f) * std::cos(ph * 13.f); y = (y > 0.f ? 0.6f : -0.3f); break;
                default: y = shared.lfoCurve[(size_t) idx].lookup(ph) * 2.f - 1.f; break;
            }
            if (uniOn) y = y * 0.5f + 0.5f;
            const float py = uniOn ? r.getBottom() - 4.f - y * (r.getHeight() - 8.f) : r.getCentreY() - y * r.getHeight() * 0.45f;
            if (x == 0) p.startNewSubPath(r.getX() + (float) x, py); else p.lineTo(r.getX() + (float) x, py);
        }
        g.setColour(col::accent2); g.strokePath(p, PathStrokeType(1.8f));
    }
    static float frac2(float x) { return x - std::floor(x); }
};

// ------------------------------------------------------------------------ respuesta de filtro (medida con impulso)
struct FilterResponse : Component, Timer
{
    APVTS& apvts; String pfx;
    std::array<float, 256> mag {};
    float key = -1.f;
    FilterResponse(APVTS& a, const String& prefix) : apvts(a), pfx(prefix) { startTimerHz(15); mag.fill(0.f); }
    float v(const char* id) const { return *apvts.getRawParameterValue(pfx + id); }
    void timerCallback() override
    {
        const float k = v("type") * 1.0e6f + v("cut") + v("res") * 977.f + v("drive") * 313.f;
        if (std::abs(k - key) > 1.0e-3f) { key = k; compute(); repaint(); }
    }
    void compute()
    {
        const double sr = 48000.0;
        hk::StereoFilter f; f.prepare(sr);
        f.setParams((int) v("type"), v("cut"), v("res"), v("drive"));
        constexpr int N = 4096;
        std::vector<float> h(N);
        for (int i = 0; i < N; ++i) { h[(size_t) i] = f.tick(0, i == 0 ? 0.01f : 0.f) * 100.f; }
        for (int b = 0; b < 256; ++b)
        {
            const double fr = 20.0 * std::pow(1000.0, (double) b / 255.0), w = 6.283185307179586 * fr / sr;
            double re = 0, im = 0;
            for (int n = 0; n < N; ++n) { re += h[(size_t) n] * std::cos(w * n); im -= h[(size_t) n] * std::sin(w * n); }
            mag[(size_t) b] = (float) (20.0 * std::log10(std::max(1.0e-6, std::sqrt(re * re + im * im))));
        }
    }
    ParamDrag pd; bool dragging = false, hover = false;
    void mouseEnter(const MouseEvent&) override { hover = true; repaint(); }
    void mouseExit(const MouseEvent&) override { hover = false; repaint(); }
    void mouseDown(const MouseEvent&) override { pd.setIds(apvts, pfx + "cut", pfx + "res"); pd.down(); dragging = true; setMouseCursor(MouseCursor::NoCursor); }
    void mouseDrag(const MouseEvent& e) override { pd.drag(e, (float) getWidth(), (float) getHeight()); }
    void mouseUp(const MouseEvent&) override { dragging = false; setMouseCursor(MouseCursor::NormalCursor); repaint(); }
    void mouseDoubleClick(const MouseEvent&) override
    {
        for (auto* id : { "cut", "res" }) if (auto* p = apvts.getParameter(pfx + id)) { p->beginChangeGesture(); p->setValueNotifyingHost(p->getDefaultValue()); p->endChangeGesture(); }
    }
    float magAt(float x, float w) const
    {
        const float b = jlimit(0.f, 255.f, x / w * 255.f); const int b0 = jlimit(0, 254, (int) b);
        return mag[(size_t) b0] + (mag[(size_t) b0 + 1] - mag[(size_t) b0]) * (b - (float) b0);
    }
    void paint(Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        paintScopeBg(g, r);
        const float W = r.getWidth(), H = r.getHeight();
        auto yOf = [&](float db) { return jmap(jlimit(-36.f, 24.f, db), -36.f, 24.f, H - 2.f, 2.f); };
        // rejilla: decadas y lineas de dB con etiquetas
        g.setFont(Font(FontOptions(9.f)));
        for (float db : { -24.f, -12.f, 0.f, 12.f })
        {
            const float y = yOf(db);
            g.setColour(col::line.withAlpha(db == 0.f ? 0.9f : 0.45f)); g.drawHorizontalLine((int) y, 0.f, W);
            if (H > 70.f) { g.setColour(col::dim.withAlpha(0.8f)); g.drawText(String((int) db) + " dB", 3, (int) y - 11, 40, 10, Justification::left); }
        }
        for (float f : { 50.f, 100.f, 200.f, 500.f, 1000.f, 2000.f, 5000.f, 10000.f })
        {
            const float x = freqToX(f, W); const bool major = f == 100.f || f == 1000.f || f == 10000.f;
            g.setColour(col::line.withAlpha(major ? 0.9f : 0.35f)); g.drawVerticalLine((int) x, 0.f, H);
            if (major && H > 70.f) { g.setColour(col::dim.withAlpha(0.8f)); g.drawText(f >= 1000.f ? String((int) (f / 1000.f)) + "k" : String((int) f), (int) x + 2, (int) H - 11, 30, 10, Justification::left); }
        }
        // solo se dibuja lo que pasa: donde el filtro lo elimina todo (fondo) no hay linea ni relleno
        Path p, fill; bool open = false; float x0 = 0.f, lastX = 0.f, lastY = 0.f;
        auto closeSeg = [&] { if (open) { fill.lineTo(lastX, H); fill.lineTo(x0, H); fill.closeSubPath(); open = false; } };
        for (int x = 0; x < (int) W; ++x)
        {
            const float db = magAt((float) x, W);
            if (db < -34.f) { closeSeg(); continue; }
            const float y = yOf(db);
            if (!open) { p.startNewSubPath((float) x, y); fill.startNewSubPath((float) x, y); x0 = (float) x; open = true; }
            else { p.lineTo((float) x, y); fill.lineTo((float) x, y); }
            lastX = (float) x; lastY = y;
        }
        closeSeg();
        g.setGradientFill(ColourGradient(col::accent.withAlpha(0.45f), 0.f, 0.f, col::accent.withAlpha(0.03f), 0.f, H, false)); g.fillPath(fill);
        g.setColour(col::accent.withAlpha(0.18f)); g.strokePath(p, PathStrokeType(5.f));   // brillo
        g.setColour(col::accent); g.strokePath(p, PathStrokeType(2.f));
        // marcador de corte: arrastra X = cutoff, Y = resonancia
        const float cx = freqToX(v("cut"), W), cy = yOf(jmax(-34.f, magAt(cx, W)));
        g.setColour(col::accent.withAlpha(0.5f)); g.drawVerticalLine((int) cx, 0.f, H);
        const float rad = (hover || dragging) ? 6.5f : 5.f;
        g.setColour(col::accent.withAlpha(0.3f)); g.fillEllipse(cx - rad - 3.f, cy - rad - 3.f, 2.f * (rad + 3.f), 2.f * (rad + 3.f));
        g.setColour(Colours::white); g.fillEllipse(cx - rad, cy - rad, 2.f * rad, 2.f * rad);
        g.setColour(col::accent); g.drawEllipse(cx - rad, cy - rad, 2.f * rad, 2.f * rad, 2.f);
        if ((hover || dragging) && H > 50.f)
        {
            const float f = v("cut");
            const String t = (f >= 1000.f ? String(f / 1000.f, 2) + " kHz" : String((int) f) + " Hz") + "   Res " + String((int) std::lround(v("res") * 100.f)) + "%";
            g.setColour(col::dim); g.setFont(Font(FontOptions(10.f)));
            g.drawText(t, getLocalBounds().reduced(5, 3), cx > W * 0.5f ? Justification::topLeft : Justification::topRight);
        }
    }
};
} // namespace hkui
