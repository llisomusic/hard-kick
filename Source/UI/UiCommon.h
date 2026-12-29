#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>
#include "../PluginProcessor.h"

namespace hkui
{
// Numeracion de octavas para mostrar las notas: 3 = Ableton/Logic (C3 = MIDI 60), 5 = FL Studio (C5 = MIDI 60). El editor la fija segun el host.
inline int& middleCOctave() { static int v = 3; return v; }
inline juce::String noteName(int n) { return juce::MidiMessage::getMidiNoteName(n, true, true, middleCOctave()); }

using namespace juce;
using APVTS = AudioProcessorValueTreeState;

namespace col
{
// Colores del skin activo (se cambian con applySkin; la interfaz se reconstruye al cambiar).
inline Colour bg { 0xff131416 }, panel { 0xff1e2024 }, panel2 { 0xff2a2d33 }, line { 0xff0b0c0e }, text { 0xffdfe3ea }, dim { 0xff8d94a0 },
              accent { 0xff9b6bff }, accent2 { 0xffd2b8ff }, knobTrack { 0xff35383f }, warn { 0xffff4d5e },
              deep { 0xff15161b }, deep2 { 0xff1d1f26 }, grid { 0xff2d303a }, ink { 0xffffffff };   // ink: blanco en skins oscuros, oscuro en el claro
}

struct Skin { const char* name; juce::uint32 bg, panel, panel2, line, text, dim, accent, accent2, knobTrack, warn, deep, deep2, grid, ink; };
inline const std::vector<Skin>& skins()
{
    static const std::vector<Skin> s {
        { "Violet Night (default)", 0xff131416, 0xff1e2024, 0xff2a2d33, 0xff0b0c0e, 0xffdfe3ea, 0xff8d94a0, 0xff9b6bff, 0xffd2b8ff, 0xff35383f, 0xffff4d5e, 0xff15161b, 0xff1d1f26, 0xff2d303a, 0xffffffff },
        { "Light (white + red)",    0xffeceef2, 0xffffffff, 0xffe3e6eb, 0xffc4c8d0, 0xff1c1e23, 0xff6a7180, 0xffe0283f, 0xffff8c9a, 0xffd3d7de, 0xffb00020, 0xfff4f5f8, 0xffeceef2, 0xffd6d9e0, 0xff000000 },
        { "Ocean (navy + cyan)",    0xff0c1420, 0xff13202f, 0xff1d2e42, 0xff060b12, 0xffdbe9f5, 0xff7f97ad, 0xff27d3ee, 0xff9aeaf7, 0xff25384d, 0xffff5a6a, 0xff0e1926, 0xff122030, 0xff22344a, 0xffffffff },
        { "Toxic (black + green)",  0xff0b0d0b, 0xff151915, 0xff202620, 0xff050605, 0xffe0eadf, 0xff84938a, 0xff5dff6e, 0xffb6ffbd, 0xff2a332a, 0xffff4d5e, 0xff0f120f, 0xff131713, 0xff252d25, 0xffffffff } };
    return s;
}
inline File skinFile() { return hk::dataDir().getChildFile("skin.txt"); }
inline void applySkin(int i)
{
    const auto& s = skins()[(size_t) jlimit(0, (int) skins().size() - 1, i)];
    col::bg = Colour(s.bg); col::panel = Colour(s.panel); col::panel2 = Colour(s.panel2); col::line = Colour(s.line); col::text = Colour(s.text); col::dim = Colour(s.dim);
    col::accent = Colour(s.accent); col::accent2 = Colour(s.accent2); col::knobTrack = Colour(s.knobTrack); col::warn = Colour(s.warn);
    col::deep = Colour(s.deep); col::deep2 = Colour(s.deep2); col::grid = Colour(s.grid); col::ink = Colour(s.ink);
}
inline int loadSkinIndex() { const int i = skinFile().existsAsFile() ? skinFile().loadFileAsString().trim().getIntValue() : 0; return jlimit(0, (int) skins().size() - 1, i); }
inline void saveSkinIndex(int i) { skinFile().getParentDirectory().createDirectory(); skinFile().replaceWithText(String(i)); }


// panel con relieve (degradado, filo de luz arriba, sombra abajo y borde fino): lo usan los paneles y las zonas de macros / envelopes / LFO
inline void paintRaised(Graphics& g, Rectangle<float> r, float corner = 3.f)
{
    g.setGradientFill(ColourGradient(col::panel.brighter(0.05f), 0.f, r.getY(), col::panel.darker(0.14f), 0.f, r.getBottom(), false)); g.fillRoundedRectangle(r, corner);
    g.setColour(Colours::white.withAlpha(0.07f)); g.drawLine(r.getX() + 3.f, r.getY() + 0.8f, r.getRight() - 3.f, r.getY() + 0.8f, 1.f);
    g.setColour(Colours::black.withAlpha(0.30f)); g.drawLine(r.getX() + 3.f, r.getBottom() - 1.2f, r.getRight() - 3.f, r.getBottom() - 1.2f, 1.5f);
    g.setColour(col::line.withAlpha(0.7f)); g.drawRoundedRectangle(r.reduced(0.5f), corner, 1.f);
}


// fondo de visor "hundido" (degradado oscuro + borde interior): lo usan todas las pantallas de forma de onda / filtro
inline void paintScopeBg(Graphics& g, Rectangle<float> r)
{
    g.setGradientFill(ColourGradient(col::deep.darker(0.25f), 0.f, r.getY(), col::deep2.darker(0.1f), 0.f, r.getBottom(), false)); g.fillRoundedRectangle(r, 4.f);
    g.setGradientFill(ColourGradient(Colours::black.withAlpha(0.55f), 0.f, r.getY(), Colours::white.withAlpha(0.10f), 0.f, r.getBottom(), false));
    g.drawRoundedRectangle(r.reduced(0.5f), 4.f, 1.2f);
}

class Look : public LookAndFeel_V4
{
public:
    Look()
    {
        setColour(ResizableWindow::backgroundColourId, col::bg);
        setColour(Label::textColourId, col::text);
        setColour(Slider::textBoxTextColourId, col::text);
        setColour(Slider::textBoxOutlineColourId, Colours::transparentBlack);
        setColour(Slider::textBoxBackgroundColourId, Colours::transparentBlack);
        setColour(Slider::thumbColourId, col::accent);
        setColour(Slider::trackColourId, col::accent);
        setColour(Slider::backgroundColourId, col::knobTrack);
        setColour(ComboBox::backgroundColourId, col::panel2);
        setColour(ComboBox::textColourId, col::text);
        setColour(ComboBox::outlineColourId, col::line);
        setColour(ComboBox::arrowColourId, col::dim);
        setColour(PopupMenu::backgroundColourId, col::panel);
        setColour(PopupMenu::textColourId, col::text);
        setColour(PopupMenu::highlightedBackgroundColourId, col::accent);
        setColour(PopupMenu::highlightedTextColourId, Colours::white);
        setColour(TextButton::buttonColourId, col::panel2);
        setColour(TextButton::buttonOnColourId, col::accent);
        setColour(TextButton::textColourOffId, col::dim);
        setColour(TextButton::textColourOnId, Colours::white);
        setColour(ScrollBar::thumbColourId, col::line);
    }

    void drawRotarySlider(Graphics& g, int x, int y, int w, int h, float pos, float startA, float endA, Slider& s) override
    {
        auto r = Rectangle<float>((float) x, (float) y, (float) w, (float) h).reduced(2.f);
        const float d = jmin(r.getWidth(), r.getHeight());
        const auto c = r.getCentre();
        const float rad = d * 0.5f - 3.f;
        if (rad < 4.f) return;
        Path track; track.addCentredArc(c.x, c.y, rad, rad, 0.f, startA, endA, true);
        g.setColour(col::knobTrack); g.strokePath(track, PathStrokeType(3.f, PathStrokeType::curved, PathStrokeType::rounded));
        const float ang = startA + pos * (endA - startA);
        const bool bipolar = s.getMinimum() < 0.0 && s.getMaximum() > 0.0 && std::abs(s.getMinimum() + s.getMaximum()) < 1.0e-6;
        const float from = bipolar ? (startA + endA) * 0.5f : startA;
        Path val; val.addCentredArc(c.x, c.y, rad, rad, 0.f, from, ang, true);
        if (s.isEnabled() && pos > 0.002f) { g.setColour(col::accent.withAlpha(0.22f)); g.strokePath(val, PathStrokeType(7.f, PathStrokeType::curved, PathStrokeType::rounded)); }
        g.setColour(s.isEnabled() ? col::accent : col::dim);
        g.strokePath(val, PathStrokeType(3.f, PathStrokeType::curved, PathStrokeType::rounded));
        {   // cuerpo del knob en 3D: sombra, degradado radial, borde biselado y brillo
            const float br = rad - 5.f;
            if (br > 3.f)
            {
                for (int i = 3; i >= 1; --i)   // sombra suave debajo (anillos concentricos baratos)
                { const float e = (float) i * 1.4f; g.setColour(Colours::black.withAlpha(0.13f)); g.fillEllipse(c.x - br - e + 0.5f, c.y - br - e + 2.2f, (br + e) * 2.f, (br + e) * 2.f); }
                const auto base = col::panel2.interpolatedWith(col::ink, 0.10f);
                g.setGradientFill(ColourGradient(base.brighter(0.32f), c.x - br * 0.45f, c.y - br * 0.6f, base.darker(0.45f), c.x + br * 0.7f, c.y + br * 0.9f, true));
                g.fillEllipse(c.x - br, c.y - br, br * 2.f, br * 2.f);
                g.setGradientFill(ColourGradient(Colours::white.withAlpha(0.34f), c.x, c.y - br, Colours::black.withAlpha(0.45f), c.x, c.y + br, false));   // borde: luz arriba, sombra abajo
                g.drawEllipse(c.x - br + 0.5f, c.y - br + 0.5f, br * 2.f - 1.f, br * 2.f - 1.f, 1.6f);
                g.setGradientFill(ColourGradient(Colours::white.withAlpha(0.20f), c.x, c.y - br * 0.9f, Colours::transparentWhite, c.x, c.y - br * 0.15f, false));   // brillo superior
                g.fillEllipse(c.x - br * 0.62f, c.y - br * 0.92f, br * 1.24f, br * 0.8f);
            }
        }
        Path p; p.addRoundedRectangle(-1.2f, -rad + 5.f, 2.4f, rad * 0.4f, 1.f);
        g.setColour(col::text);
        g.fillPath(p, AffineTransform::rotation(ang).translated(c.x, c.y));
    }

    void drawLinearSlider(Graphics& g, int x, int y, int w, int h, float pos, float, float, Slider::SliderStyle, Slider& s) override
    {
        const float cy = (float) y + (float) h * 0.5f;
        g.setColour(col::knobTrack); g.fillRoundedRectangle((float) x, cy - 2.f, (float) w, 4.f, 2.f);
        const bool bipolar = s.getMinimum() < 0.0 && s.getMaximum() > 0.0;
        const float x0 = bipolar ? (float) x + (float) w * (float) s.valueToProportionOfLength(0.0) : (float) x;
        g.setColour(col::accent);
        g.fillRoundedRectangle(jmin(x0, pos), cy - 2.f, std::abs(pos - x0), 4.f, 2.f);
        g.setColour(col::text); g.fillEllipse(pos - 4.f, cy - 4.f, 8.f, 8.f);
    }

    void drawButtonBackground(Graphics& g, Button& b, const Colour&, bool hi, bool down) override
    {
        auto r = b.getLocalBounds().toFloat().reduced(0.5f);
        const Colour onC = b.getProperties().contains("onCol") ? Colour((uint32) (int64) b.getProperties()["onCol"]) : col::accent;
        Colour c = b.getToggleState() ? onC : col::panel2;
        if (hi) c = c.brighter(0.12f);
        if (down) c = c.brighter(0.2f);
        if (b.getToggleState()) { g.setColour(onC.withAlpha(0.25f)); g.fillRoundedRectangle(r.expanded(2.f), 6.f); }
        if (!down) { g.setColour(Colours::black.withAlpha(0.35f)); g.fillRoundedRectangle(r.translated(0.f, 1.6f), 4.f); }   // relieve: sombra inferior
        const auto top = down ? c.darker(0.22f) : c.brighter(0.16f), bot = down ? c.darker(0.05f) : c.darker(0.22f);
        const auto rr = down ? r.translated(0.f, 1.f) : r;
        g.setGradientFill(ColourGradient(top, 0.f, rr.getY(), bot, 0.f, rr.getBottom(), false)); g.fillRoundedRectangle(rr, 4.f);
        g.setColour(Colours::white.withAlpha(down ? 0.04f : 0.20f)); g.drawLine(rr.getX() + 4.f, rr.getY() + 1.2f, rr.getRight() - 4.f, rr.getY() + 1.2f, 1.f);   // filo de luz superior
        g.setColour(col::line); g.drawRoundedRectangle(rr, 4.f, 1.f);
    }

    Font getTextButtonFont(TextButton&, int h) override { return Font(FontOptions(jmin(13.f, (float) h * 0.6f))); }
    Font getLabelFont(Label& l) override { return l.getFont(); }
    Font getComboBoxFont(ComboBox&) override { return Font(FontOptions(12.f)); }
    Font getPopupMenuFont() override { return Font(FontOptions(13.f)); }
};

// ------------------------------------------------------------------------ modulacion estilo Serum
inline Colour srcColour(int src)
{
    if (hk::lfoIndexOfSrc(src) >= 0) return Colour(0xffff7be0);
    if (src >= hk::S_Env1 && src < hk::S_Env1 + hk::kNumEnv) return Colour(0xff4de3d0);
    if (src >= hk::S_Macro1 && src < hk::S_Macro1 + hk::kNumMacro) return Colour(0xffffb84d);
    return Colour(0xffa8e05f);
}

// Submenus con todas las fuentes de modulacion; los ids de menu son base + id de fuente.
inline void buildSourceMenu(HardKickProcessor& p, PopupMenu& m, int base)
{
    PopupMenu mac, env, lfo, oth;
    for (int s = 1; s < hk::S_Count; ++s)
    {
        const String n = hk::srcNames()[s];
        if (s >= hk::S_Macro1 && s < hk::S_Macro1 + hk::kNumMacro) mac.addItem(base + s, n);
        else if (s >= hk::S_Env1 && s < hk::S_Env1 + hk::kNumEnv) env.addItem(base + s, n);
        else if (hk::lfoIndexOfSrc(s) >= 0) { const int l = hk::lfoIndexOfSrc(s); if (l < 8 || p.lfoVisible(l)) lfo.addItem(base + s, n); }
        else oth.addItem(base + s, n);
    }
    m.addSubMenu("Macros", mac); m.addSubMenu("Envelopes", env); m.addSubMenu("LFOs", lfo); m.addSubMenu("Other (velocity, key, random...)", oth);
}

inline int dstForParam(const String& id)
{
    using namespace hk;
    if (id.length() > 3 && id[0] == 'o' && CharacterFunctions::isDigit(id[1]) && id[2] == '_')
    {
        const int o = id.substring(1, 2).getIntValue() - 1; if (o < 0 || o >= kNumOsc) return 0;
        const String k = id.substring(3); const int base = D_OscBase + o * OD_N;
        if (k == "pos") return base + OD_Pos;
        if (k == "w1a") return base + OD_W1;
        if (k == "w2a") return base + OD_W2;
        if (k == "level") return base + OD_Level;
        if (k == "det") return base + OD_Detune;
        if (k == "blend") return base + OD_Blend;
        if (k == "pan") return base + OD_Pan;
        if (k == "semi" || k == "fine" || k == "oct") return base + OD_Pitch;
        return 0;
    }
    if (id == "n_level") return D_Noise; if (id == "t_level") return D_Trans; if (id == "s_level") return D_Sub;
    if (id == "f1_cut") return D_F1Cut; if (id == "f1_res") return D_F1Res; if (id == "f1_drive") return D_F1Drive; if (id == "f1_mix") return D_F1Mix;
    if (id == "f2_cut") return D_F2Cut; if (id == "f2_res") return D_F2Res; if (id == "f2_drive") return D_F2Drive; if (id == "f2_mix") return D_F2Mix;
    if (id == "pe_amt") return D_PEAmt; if (id == "pe_time") return D_PETime; if (id == "g_tune") return D_Tune;
    return 0;
}

// ------------------------------------------------------------------------ widgets de parámetro
struct Knob : Component, DragAndDropTarget, Timer
{
    Slider s { Slider::RotaryVerticalDrag, Slider::TextBoxBelow };
    Label cap;
    std::unique_ptr<APVTS::SliderAttachment> att;
    HardKickProcessor* proc = nullptr; int dst = 0; bool hovering = false, hover = false; String name;
    void mouseEnter(const MouseEvent&) override { hover = true; cap.setText(s.getTextFromValue(s.getValue()), dontSendNotification); cap.setColour(Label::textColourId, col::accent2); }
    void mouseExit(const MouseEvent&) override { hover = false; cap.setText(name, dontSendNotification); cap.setColour(Label::textColourId, col::dim); }
    struct ModInfo { int slot, src; float amt; };
    std::vector<ModInfo> mods;
    struct Ring : Component
    {
        Knob& k; int dragSlot = -1; float startAmt = 0.f; Rectangle<float> area;
        explicit Ring(Knob& kk) : k(kk) {}
        bool hitTest(int x, int y) override
        {
            if (k.mods.empty()) return false;
            const auto c = k.knobArea().getCentre(); const float rad = k.knobRadius();
            const float d = c.getDistanceFrom(Point<float>((float) x, (float) y));
            return d >= rad - 9.f && d <= rad + 4.f;
        }
        void mouseDown(const MouseEvent& e) override
        {
            if (k.mods.empty()) return;
            if (e.mods.isPopupMenu()) { k.showModMenu(); return; }
            dragSlot = k.mods.back().slot; startAmt = k.mods.back().amt;
        }
        void mouseDrag(const MouseEvent& e) override
        {
            if (dragSlot < 0 || k.proc == nullptr) return;
            const float v = jlimit(-1.f, 1.f, startAmt - (float) e.getDistanceFromDragStartY() / 120.f);
            k.proc->setParamReal("mm" + String(dragSlot + 1) + "_amt", v);
            k.refreshMods(); k.repaint();
        }
        void mouseUp(const MouseEvent&) override { dragSlot = -1; }
        void mouseDoubleClick(const MouseEvent&) override { if (! k.mods.empty() && k.proc != nullptr) { k.proc->removeMod(k.mods.back().slot); k.refreshMods(); k.repaint(); } }
        MouseCursor getMouseCursor() override { return MouseCursor::UpDownResizeCursor; }
    } ring { *this };

    Knob(APVTS& a, const String& id, const String& caption, const String& suffix = {})
    {
        addAndMakeVisible(s); addAndMakeVisible(cap); addAndMakeVisible(ring);
        cap.setText(caption, dontSendNotification);
        cap.setJustificationType(Justification::centred);
        cap.setFont(Font(FontOptions(11.f)));
        cap.setColour(Label::textColourId, col::dim);
        cap.setInterceptsMouseClicks(false, false);
        s.setTextBoxStyle(Slider::NoTextBox, false, 0, 0);
        s.setRotaryParameters(MathConstants<float>::pi * 1.25f, MathConstants<float>::pi * 2.75f, true);
        att = std::make_unique<APVTS::SliderAttachment>(a, id, s);
        name = caption;
        const double span = s.getMaximum() - s.getMinimum();
        int dec = span >= 200.0 ? 0 : (span >= 20.0 ? 1 : 2);
        if (dynamic_cast<AudioParameterInt*>(a.getParameter(id)) != nullptr) dec = 0;
        s.textFromValueFunction = [dec, suffix](double v) { return String(v, dec) + suffix; };
        s.valueFromTextFunction = [](const String& t) { return t.getDoubleValue(); };
        s.updateText();
        if (auto* rp = dynamic_cast<RangedAudioParameter*>(a.getParameter(id)))   // doble clic = valor por defecto (como Serum)
            s.setDoubleClickReturnValue(true, (double) rp->convertFrom0to1(rp->getDefaultValue()));
        s.setPopupDisplayEnabled(true, true, nullptr);
        s.addMouseListener(this, false);
        s.onValueChange = [this] { if (hover) cap.setText(s.getTextFromValue(s.getValue()), dontSendNotification); };
        dst = dstForParam(id);
        proc = dynamic_cast<HardKickProcessor*>(&a.processor);
        if (dst > 0 && proc != nullptr) { refreshMods(); startTimerHz(15); }
    }

    Rectangle<float> knobArea() const
    {
        return s.getBounds().toFloat().reduced(2.f);
    }
    float knobRadius() const { auto r = knobArea(); return jmin(r.getWidth(), r.getHeight()) * 0.5f - 3.f; }

    void refreshMods()
    {
        if (proc == nullptr) return;
        std::vector<ModInfo> n;
        for (int i = 0; i < hk::kNumMod; ++i)
        {
            const String b = "mm" + String(i + 1) + "_";
            if ((int) rawv(b + "dst") == dst && (int) rawv(b + "src") > 0) n.push_back({ i, (int) rawv(b + "src"), rawv(b + "amt") });
        }
        bool same = n.size() == mods.size();
        for (size_t i = 0; same && i < n.size(); ++i) same = n[i].slot == mods[i].slot && n[i].src == mods[i].src && std::abs(n[i].amt - mods[i].amt) < 1.0e-4f;
        if (!same) mods = std::move(n);
    }
    float rawv(const String& id) const { return *proc->apvts.getRawParameterValue(id); }

    void timerCallback() override { if (isShowing()) { refreshMods(); if (!mods.empty()) repaint(); } }

    void showModMenu()
    {
        PopupMenu m;
        m.addItem(1, "Enter value...");
        m.addItem(2, "Reset to default");
        if (dst > 0 && proc != nullptr) { m.addSeparator(); PopupMenu src; buildSourceMenu(*proc, src, 5000); m.addSubMenu("Modulate with  (LFO, envelope, macro...)", src); }
        if (!mods.empty()) m.addSeparator();
        for (auto& mi : mods)
        {
            m.addItem(1000 + mi.slot, "Remove  " + hk::srcNames()[mi.src] + "  (" + String((int) std::lround(mi.amt * 100.f)) + "%)");
            m.addItem(2000 + mi.slot, "Invert  " + hk::srcNames()[mi.src]);
        }
        Component::SafePointer<Knob> sp(this);
        m.showMenuAsync(PopupMenu::Options().withTargetComponent(this), [sp](int r)
        {
            if (sp == nullptr || r <= 0) return;
            if (r == 1)
            {
                auto* w = new AlertWindow(sp->name, "Type a value", MessageBoxIconType::NoIcon);
                w->addTextEditor("v", sp->s.getTextFromValue(sp->s.getValue()));
                w->addButton("OK", 1, KeyPress(KeyPress::returnKey)); w->addButton("Cancel", 0, KeyPress(KeyPress::escapeKey));
                w->enterModalState(true, ModalCallbackFunction::create([sp, w](int rr) { if (sp != nullptr && rr == 1) sp->s.setValue(sp->s.getValueFromText(w->getTextEditorContents("v")), sendNotificationSync); }), true);
                return;
            }
            if (r == 2) { sp->s.setValue(sp->s.getDoubleClickReturnValue(), sendNotificationSync); return; }
            if (sp->proc == nullptr) return;
            if (r >= 5000) { if (sp->proc->assignMod(r - 5000, sp->dst, 0.5f) < 0) AlertWindow::showMessageBoxAsync(MessageBoxIconType::WarningIcon, "Modulation", "All 16 modulation slots are in use."); sp->refreshMods(); sp->repaint(); return; }
            if (r >= 2000) sp->proc->setParamReal("mm" + String(r - 2000 + 1) + "_amt", -sp->rawv("mm" + String(r - 2000 + 1) + "_amt"));
            else sp->proc->removeMod(r - 1000);
            sp->refreshMods(); sp->repaint();
        });
    }

    void paintOverChildren(Graphics& g) override
    {
        if (dst <= 0) return;
        const auto c = knobArea().getCentre(); const float rad = knobRadius();
        const float a0 = MathConstants<float>::pi * 1.25f, a1 = MathConstants<float>::pi * 2.75f;
        const float pos = (float) s.valueToProportionOfLength(s.getValue());
        float rr = rad - 3.f;
        for (auto& mi : mods)
        {
            const auto cl = srcColour(mi.src);
            const float p2 = jlimit(0.f, 1.f, pos + mi.amt);
            Path arc; arc.addCentredArc(c.x, c.y, rr, rr, 0.f, a0 + jmin(pos, p2) * (a1 - a0), a0 + jmax(pos, p2) * (a1 - a0), true);
            g.setColour(cl.withAlpha(0.28f)); g.strokePath(arc, PathStrokeType(5.f, PathStrokeType::curved, PathStrokeType::rounded));
            g.setColour(cl); g.strokePath(arc, PathStrokeType(2.4f, PathStrokeType::curved, PathStrokeType::rounded));
            const float live = proc != nullptr ? proc->shared.liveSrc[mi.src].load(std::memory_order_relaxed) : 0.f;
            const float pl = jlimit(0.f, 1.f, pos + live * mi.amt); const float an = a0 + pl * (a1 - a0);
            g.setColour(Colours::white); g.fillEllipse(c.x + std::sin(an) * rr - 2.5f, c.y - std::cos(an) * rr - 2.5f, 5.f, 5.f);
            rr -= 3.f;
        }
        if (hovering) { g.setColour(col::accent2.withAlpha(0.9f)); g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(1.f), 5.f, 2.f); g.setColour(col::accent.withAlpha(0.12f)); g.fillRoundedRectangle(getLocalBounds().toFloat().reduced(1.f), 5.f); }
    }

    bool isInterestedInDragSource(const SourceDetails& d) override { return dst > 0 && proc != nullptr && d.description.toString().startsWith("mod:"); }
    void itemDragEnter(const SourceDetails&) override { hovering = true; repaint(); }
    void itemDragExit(const SourceDetails&) override { hovering = false; repaint(); }
    void itemDropped(const SourceDetails& d) override
    {
        hovering = false;
        const int src = d.description.toString().substring(4).getIntValue();
        if (proc != nullptr && proc->assignMod(src, dst, 0.5f) < 0)
            AlertWindow::showMessageBoxAsync(MessageBoxIconType::WarningIcon, "Modulation", "All 16 modulation slots are in use.");
        refreshMods(); repaint();
    }

    // Mayus / Ctrl / Cmd al empezar a arrastrar = ajuste fino (6x mas preciso), como en Serum
    void mouseDown(const MouseEvent& e) override
    {
        if (e.mods.isPopupMenu()) { showModMenu(); return; }
        s.setMouseDragSensitivity((e.mods.isShiftDown() || e.mods.isCtrlDown() || e.mods.isCommandDown()) ? 1500 : 250);
    }
    void mouseDoubleClick(const MouseEvent&) override {}
    void resized() override { auto r = getLocalBounds(); cap.setBounds(r.removeFromBottom(14)); s.setBounds(r); ring.setBounds(r); }
};

// Orden alfabetico de listas de opciones (se conserva la numeracion interna: el id del item es indice+1).
// "Off"/"None" siempre primero; listas numericas (divisiones, 2x/4x...) no se ordenan.
inline std::vector<int> sortedOrder(const StringArray& names)
{
    std::vector<int> o; for (int i = 0; i < names.size(); ++i) o.push_back(i);
    int digits = 0; for (auto& n : names) if (n.isNotEmpty() && CharacterFunctions::isDigit(n[0])) ++digits;
    if (digits * 2 >= names.size()) return o;
    std::stable_sort(o.begin(), o.end(), [&](int a, int b)
    {
        const bool fa = names[a].equalsIgnoreCase("Off") || names[a].equalsIgnoreCase("None"), fb = names[b].equalsIgnoreCase("Off") || names[b].equalsIgnoreCase("None");
        if (fa != fb) return fa;
        return names[a].compareNatural(names[b], false) < 0;
    });
    return o;
}
// Tipos que siguen existiendo en el motor (para no romper proyectos antiguos) pero ya no se ofrecen: eran variantes de "quitar agudos/graves".
inline bool isHiddenChoice(const String& n) { return n == "LP 6" || n == "LP 36" || n == "LP 48" || n == "HP 36" || n == "HP 48"; }
inline void fillSorted(ComboBox& c, const StringArray& names) { for (int i : sortedOrder(names)) if (! isHiddenChoice(names[i])) c.addItem(names[i], i + 1); }
inline void selectChoiceId(ComboBox& c, const StringArray& names, int idx)
{
    if (c.indexOfItemId(idx + 1) < 0 && idx >= 0 && idx < names.size()) c.addItem(names[idx], idx + 1);   // valor oculto de un proyecto antiguo: se muestra igualmente
    c.setSelectedId(idx + 1, dontSendNotification);
}

struct Combo : ComboBox
{
    std::unique_ptr<ParameterAttachment> att;
    Combo(APVTS& a, const String& id)
    {
        auto* par = a.getParameter(id);
        if (auto* p = dynamic_cast<AudioParameterChoice*>(par)) fillSorted(*this, p->choices);
        StringArray ch; if (auto* p = dynamic_cast<AudioParameterChoice*>(par)) ch = p->choices;
        att = std::make_unique<ParameterAttachment>(*par, [this, ch](float v) { selectChoiceId(*this, ch, (int) std::lround(v)); });
        att->sendInitialUpdate();
        onChange = [this] { att->setValueAsCompleteGesture((float) (getSelectedId() - 1)); };
    }
};

struct Toggle : TextButton
{
    std::unique_ptr<APVTS::ButtonAttachment> att;
    bool dot = false;
    void paintButton(Graphics& g, bool over, bool down) override
    {
        if (!dot) { TextButton::paintButton(g, over, down); return; }
        const bool on = getToggleState();
        const float d = jmin(15.f, (float) jmin(getWidth(), getHeight()) - 6.f);
        auto c = Rectangle<float>(d, d).withCentre(getLocalBounds().toFloat().getCentre());
        if (on)
        {
            for (int i = 4; i >= 1; --i) { g.setColour(col::accent.withAlpha(0.07f * (float) (5 - i))); g.fillEllipse(c.expanded((float) i * 1.6f)); }
            g.setGradientFill(ColourGradient(col::accent2, c.getCentreX(), c.getY(), col::accent, c.getCentreX(), c.getBottom(), false)); g.fillEllipse(c);
        }
        else { g.setColour(col::panel2.brighter(0.1f)); g.fillEllipse(c); g.setColour(col::dim.withAlpha(over ? 0.9f : 0.5f)); g.drawEllipse(c, 1.4f); }
    }
    Toggle(APVTS& a, const String& id, const String& text)
    {
        dot = (text == "ON"); if (dot) setTooltip("On / off");
        setButtonText(text); setClickingTogglesState(true);
        att = std::make_unique<APVTS::ButtonAttachment>(a, id, *this);
    }
};


// aviso encima del visual de un efecto cuando no tiene ninguna fuente activada (un efecto nuevo empieza asi): no suena nada hasta que se enciendan OSC 1, OSC 2...
inline void drawNoSourceBanner(juce::Graphics& g, juce::Rectangle<float> area, const hk::FxUnit& u)
{
    if (u.srcMask.load() != 0) return;
    auto b = juce::Rectangle<float>(juce::jmin(area.getWidth() - 20.f, 540.f), 50.f).withCentre(area.getCentre());
    g.setColour(juce::Colour(0xf0101010)); g.fillRoundedRectangle(b, 8.f);
    g.setColour(juce::Colour(0xffe76624)); g.drawRoundedRectangle(b, 8.f, 2.f);
    g.setColour(juce::Colours::white); g.setFont(juce::Font(juce::FontOptions(14.f, juce::Font::bold)));
    g.drawText("No SOURCES switched on: this effect does nothing yet", b.toNearestInt().removeFromTop(28), juce::Justification::centred);
    g.setFont(juce::Font(juce::FontOptions(12.f))); g.setColour(juce::Colour(0xffffb38a));
    g.drawText("Turn on OSC 1, OSC 2... in the row at the bottom of this page", b.toNearestInt().withTrimmedTop(26), juce::Justification::centred);
}

struct Panel : Component
{
    String title;
    Colour accent = col::accent;
    std::vector<std::unique_ptr<Component>> owned;
    explicit Panel(const String& t = {}) : title(t) {}

    // dado: aleatoriza la zona con una cantidad elegida en un menu
    std::function<void(float)> onDice;
    Rectangle<int> diceRect() const { return { getWidth() - 24, 2, 18, 16 }; }
    static void showDiceMenu(Component* target, std::function<void(float)> apply)
    {
        PopupMenu m; m.addSectionHeader("Randomize (around the current sound)");
        m.addItem(1, "Subtle  (10%)"); m.addItem(2, "Medium  (30%)"); m.addItem(3, "Wild  (65%)"); m.addItem(4, "Insane  (100%)");
        m.showMenuAsync(PopupMenu::Options().withTargetComponent(target), [apply](int r) { static const float a[] = { 0.f, 0.1f, 0.3f, 0.65f, 1.f }; if (r >= 1 && r <= 4 && apply) apply(a[r]); });
    }
    static void drawDice(Graphics& g, Rectangle<float> d, Colour c)
    {
        g.setColour(c.withAlpha(0.18f)); g.fillRoundedRectangle(d, 3.f);
        g.setColour(c.withAlpha(0.85f)); g.drawRoundedRectangle(d, 3.f, 1.f);
        const float s = d.getWidth() * 0.2f, cx = d.getCentreX(), cy = d.getCentreY();
        for (auto p : { Point<float>(-1, -1), Point<float>(1, -1), Point<float>(0, 0), Point<float>(-1, 1), Point<float>(1, 1) })
            g.fillEllipse(cx + p.x * s * 1.3f - 1.2f, cy + p.y * s * 1.3f - 1.2f, 2.4f, 2.4f);
    }
    void mouseUp(const MouseEvent& e) override { if (onDice && e.mouseWasClicked() && diceRect().contains(e.getPosition())) showDiceMenu(this, onDice); }
    void mouseMove(const MouseEvent& e) override { setMouseCursor(onDice && diceRect().contains(e.getPosition()) ? MouseCursor::PointingHandCursor : MouseCursor::NormalCursor); }

    template <typename T, typename... Args>
    T& add(Args&&... args)
    {
        auto p = std::make_unique<T>(std::forward<Args>(args)...);
        T& ref = *p;
        addAndMakeVisible(ref);
        owned.push_back(std::move(p));
        return ref;
    }

    void paint(Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setGradientFill(ColourGradient(col::panel.brighter(0.05f), 0.f, r.getY(), col::panel.darker(0.14f), 0.f, r.getBottom(), false)); g.fillRoundedRectangle(r, 3.f);   // panel con relieve
        g.setColour(Colours::white.withAlpha(0.07f)); g.drawLine(r.getX() + 3.f, r.getY() + 0.8f, r.getRight() - 3.f, r.getY() + 0.8f, 1.f);
        g.setColour(Colours::black.withAlpha(0.30f)); g.drawLine(r.getX() + 3.f, r.getBottom() - 1.2f, r.getRight() - 3.f, r.getBottom() - 1.2f, 1.5f);
        if (title.isNotEmpty())
        {
            auto h = r.withHeight(20.f);
            g.setGradientFill(ColourGradient(col::panel2.interpolatedWith(col::ink, 0.03f), 0.f, h.getY(), col::panel2, 0.f, h.getBottom(), false));
            g.fillRoundedRectangle(h, 3.f); g.fillRect(h.withTrimmedTop(10.f));
            g.setColour(accent); g.fillRect(h.getX() + 6.f, h.getY() + 6.f, 2.f, 9.f);
            g.setColour(col::text.withAlpha(0.85f)); g.setFont(Font(FontOptions(11.f, Font::bold)));
            g.drawText(title.toUpperCase(), 14, 2, getWidth() - 24, 16, Justification::left);
            if (onDice) drawDice(g, diceRect().toFloat(), accent);
        }
        g.setColour(col::line); g.drawRoundedRectangle(r.reduced(0.5f), 3.f, 1.f);
        g.setColour(col::ink.withAlpha(0.06f)); g.drawLine(r.getX() + 2.f, r.getY() + 1.5f, r.getRight() - 2.f, r.getY() + 1.5f, 1.f);
    }
    Rectangle<int> body() const { return getLocalBounds().reduced(6).withTrimmedTop(title.isNotEmpty() ? 20 : 0); }
};


// asistente de kick: 5 preguntas y deja un punto de partida afinado a la nota elegida
inline void runKickWizard(HardKickProcessor& proc, std::function<void()> done = {})
{
    auto* w = new AlertWindow("Kick wizard", "Answer 5 quick questions and GetAKick builds a starting point, tuned to your key.", MessageBoxIconType::NoIcon);
    w->addComboBox("style", HardKickProcessor::wizardStyles(), "1. Style");
    w->addComboBox("punch", { "Soft click", "Medium click", "Hard click" }, "2. Punch (transient click)");
    w->addComboBox("dirt", { "Clean", "Warm", "Dirty", "Destroyed" }, "3. Distortion");
    w->addComboBox("tail", { "Short", "Medium", "Long", "Huge" }, "4. Tail length");
    w->addComboBox("key", { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }, "5. Key of your track");
    w->getComboBoxComponent("punch")->setSelectedItemIndex(1); w->getComboBoxComponent("dirt")->setSelectedItemIndex(2);
    w->getComboBoxComponent("tail")->setSelectedItemIndex(1); w->getComboBoxComponent("key")->setSelectedItemIndex(5);
    w->addButton("Create kick", 1); w->addButton("Cancel", 0);
    w->enterModalState(true, ModalCallbackFunction::create([&proc, w, done](int r)
    {
        if (r == 1)
        {
            MouseCursor::showWaitCursor(); proc.historyTick();
            proc.applyWizard(w->getComboBoxComponent("style")->getSelectedItemIndex(), w->getComboBoxComponent("punch")->getSelectedItemIndex(),
                             w->getComboBoxComponent("dirt")->getSelectedItemIndex(), w->getComboBoxComponent("tail")->getSelectedItemIndex(),
                             w->getComboBoxComponent("key")->getSelectedItemIndex());
            proc.historyTick(); MouseCursor::hideWaitCursor();
            if (done) done();
        }
        delete w;
    }), false);
}

inline void grid(Rectangle<int> r, int cols, const std::vector<Component*>& cs, int gap = 4)
{
    if (cs.empty() || cols <= 0) return;
    const int rows = ((int) cs.size() + cols - 1) / cols;
    const float cw = (float) r.getWidth() / (float) cols, rh = (float) r.getHeight() / (float) rows;
    for (size_t i = 0; i < cs.size(); ++i)
    {
        const int cx = (int) i % cols, cy = (int) i / cols;
        cs[i]->setBounds(Rectangle<int>(r.getX() + (int) (cx * cw), r.getY() + (int) (cy * rh), (int) cw, (int) rh).reduced(gap / 2));
    }
}

inline float freqToX(float f, float w) { return w * std::log(f / 20.f) / std::log(1000.f); }
inline float xToFreq(float x, float w) { return 20.f * std::exp(x / w * std::log(1000.f)); }
} // namespace hkui
