#pragma once
#include <map>
#include "Widgets.h"
#include "../FX/FxInfo.h"
#include "TailView.h"

namespace hkui
{
// ====================================================================== controles de un parámetro de FX (sin APVTS)
struct UKnob : Component, DragAndDropTarget
{
    HardKickProcessor* proc = nullptr;
    Slider s { Slider::RotaryVerticalDrag, Slider::TextBoxBelow };
    Label cap;
    std::shared_ptr<hk::FxUnit> u; int idx;
    std::function<void()> onChange;

    UKnob(std::shared_ptr<hk::FxUnit> unit, int i, const hk::FxParamInfo& info) : u(std::move(unit)), idx(i)
    {
        addAndMakeVisible(s); addAndMakeVisible(cap);
        NormalisableRange<double> nr((double) info.mn, (double) info.mx);
        if (info.centre > info.mn && info.centre < info.mx) nr.setSkewForCentre((double) info.centre);
        s.setNormalisableRange(nr);
        s.setDoubleClickReturnValue(true, (double) info.def);
        s.setTextBoxStyle(Slider::TextBoxBelow, false, 62, 14);
        s.setRotaryParameters(MathConstants<float>::pi * 1.25f, MathConstants<float>::pi * 2.75f, true);
        const double span = (double) (info.mx - info.mn);
        const int dec = span >= 200.0 ? 0 : (span >= 20.0 ? 1 : 2);
        const String suffix = info.unit.isEmpty() ? String() : " " + info.unit;
        s.textFromValueFunction = [dec, suffix](double v) { return String(v, dec) + suffix; };
        s.valueFromTextFunction = [](const String& t) { return t.getDoubleValue(); };
        s.setValue((double) u->get(idx), dontSendNotification);
        s.updateText();
        baseName = info.name; cap.setText(info.name, dontSendNotification); cap.setJustificationType(Justification::centred);
        cap.setFont(Font(FontOptions(11.f))); cap.setColour(Label::textColourId, col::dim); updateCap();
        cap.setInterceptsMouseClicks(false, false); s.addMouseListener(this, true);
        s.setPopupDisplayEnabled(true, true, nullptr);
        s.onValueChange = [this] { u->set(idx, (float) s.getValue()); pushAuto(); if (onChange) onChange(); };
    }
    void refresh() { s.setValue((double) u->get(idx), dontSendNotification); s.updateText(); updateCap(); }
    void updateCap() { const int a = u->assign[idx].load(); cap.setText(a ? baseName + "  [A" + String(a) + "]" : baseName, dontSendNotification); cap.setColour(Label::textColourId, a ? col::accent : col::dim); }
    // --- automatizacion / modulacion facil: clic derecho -> "Automate" o "Modulate with..."; tambien se puede arrastrar una fuente encima
    float norm() const { return (float) s.getNormalisableRange().convertTo0to1(s.getValue()); }
    void pushAuto() { const int a = u->assign[idx].load(); if (a > 0 && proc != nullptr) proc->setParamReal("fxa" + String(a), norm()); }
    int ensureSlot()
    {
        int a = u->assign[idx].load(); if (a > 0) return a;
        bool used[9] {};
        if (proc != nullptr) for (auto& unit : proc->fx.snapshot()) for (int i = 0; i < hk::kFxParams; ++i) { const int k = unit->assign[i].load(); if (k >= 1 && k <= 8) used[k] = true; }
        for (int k = 1; k <= 8; ++k) if (!used[k]) { u->assign[idx].store(k); updateCap(); pushAuto(); return k; }
        AlertWindow::showMessageBoxAsync(MessageBoxIconType::WarningIcon, "Automation", "All 8 FX Auto slots are in use. Remove one first (right-click an automated knob).");
        return 0;
    }
    void modulateWith(int src) { const int k = ensureSlot(); if (k > 0 && proc != nullptr && proc->assignMod(src, hk::D_FxA1 + k - 1, 0.5f) < 0) AlertWindow::showMessageBoxAsync(MessageBoxIconType::WarningIcon, "Modulation", "All 16 modulation slots are in use."); }
    bool isInterestedInDragSource(const SourceDetails& d) override { return proc != nullptr && d.description.toString().startsWith("mod:"); }
    void itemDropped(const SourceDetails& d) override { modulateWith(d.description.toString().substring(4).getIntValue()); }
    void mouseDown(const MouseEvent& e) override
    {
        if (!e.mods.isPopupMenu()) { s.setMouseDragSensitivity((e.mods.isShiftDown() || e.mods.isCtrlDown() || e.mods.isCommandDown()) ? 1500 : 250); return; }
        PopupMenu m; const int a = u->assign[idx].load();
        if (a == 0) m.addItem(100, "Automate from the DAW  (assigns a free FX Auto slot)");
        else m.addItem(101, "Remove automation  (FX Auto " + String(a) + ")");
        if (proc != nullptr) { PopupMenu src; hkui::buildSourceMenu(*proc, src, 1000); m.addSubMenu("Modulate with  (LFO, envelope, macro...)", src); }
        m.addSeparator(); m.addItem(102, "Reset to default");
        Component::SafePointer<UKnob> sp(this);
        m.showMenuAsync(PopupMenu::Options(), [sp](int r)
        {
            if (sp == nullptr || r == 0) return;
            if (r == 100) sp->ensureSlot();
            else if (r == 101) { sp->u->assign[sp->idx].store(0); sp->updateCap(); }
            else if (r == 102) sp->s.setValue(sp->s.getDoubleClickReturnValue(), sendNotificationSync);
            else if (r >= 1000) sp->modulateWith(r - 1000);
        });
    }
    void resized() override { auto r = getLocalBounds(); cap.setBounds(r.removeFromTop(13)); s.setBounds(r); }
    String baseName;
};

struct UCombo : Component
{
    ComboBox c; Label cap;
    std::shared_ptr<hk::FxUnit> u; int idx;
    std::function<void()> onChange;
    StringArray choiceNames;
    UCombo(std::shared_ptr<hk::FxUnit> unit, int i, const hk::FxParamInfo& info, bool showCaption = true) : u(std::move(unit)), idx(i), choiceNames(info.choices)
    {
        addAndMakeVisible(c);
        fillSorted(c, info.choices);
        selectChoiceId(c, info.choices, (int) std::lround(u->get(idx)));
        if (showCaption)
        {
            addAndMakeVisible(cap);
            cap.setText(info.name, dontSendNotification); cap.setJustificationType(Justification::centred);
            cap.setFont(Font(FontOptions(11.f))); cap.setColour(Label::textColourId, col::dim);
        }
        c.onChange = [this] { u->set(idx, (float) (c.getSelectedId() - 1)); if (onChange) onChange(); };
    }
    void refresh() { selectChoiceId(c, choiceNames, (int) std::lround(u->get(idx))); }
    void resized() override
    {
        auto r = getLocalBounds();
        if (cap.isShowing() || cap.getParentComponent() != nullptr) cap.setBounds(r.removeFromTop(13));
        c.setBounds(r.removeFromTop(24).reduced(2, 0));
    }
};

struct UToggle : TextButton
{
    std::shared_ptr<hk::FxUnit> u; int idx;
    std::function<void()> onChange;
    UToggle(std::shared_ptr<hk::FxUnit> unit, int i, const String& text) : u(std::move(unit)), idx(i)
    {
        setButtonText(text); setClickingTogglesState(true);
        setToggleState(u->get(idx) > 0.5f, dontSendNotification);
        onClick = [this] { u->set(idx, getToggleState() ? 1.f : 0.f); if (onChange) onChange(); };
    }
    void refresh() { setToggleState(u->get(idx) > 0.5f, dontSendNotification); }
};

// ====================================================================== EQ visual
struct EqView : Component, Timer
{
    HardKickProcessor& proc;
    std::shared_ptr<hk::FxUnit> unit;
    SpectrumView spectrum;
    int sel = 0, drag = -1;
    std::function<void()> onSelect, onEdit;

    EqView(HardKickProcessor& p, std::shared_ptr<hk::FxUnit> u) : proc(p), unit(std::move(u)), spectrum(p)
    {
        spectrum.drawBackground = false;
        spectrum.setInterceptsMouseClicks(false, false);
        addAndMakeVisible(spectrum);
        startTimerHz(15);
    }
    void timerCallback() override { spectrum.setVisible(unit->get(hk::kEqOutIdx + 1) > 0.5f); repaint(); }
    void resized() override { spectrum.setBounds(getLocalBounds()); }

    static bool usesGain(int type) { return type <= 2; }
    float dbToY(float db) const { return jmap(db, 24.f, -24.f, 0.f, (float) getHeight()); }
    float yToDb(float y) const { return jmap(y, 0.f, (float) getHeight(), 24.f, -24.f); }
    static Colour bandColour(int b) { return Colour::fromHSV((float) b / 8.f, 0.62f, 1.f, 1.f); }

    Point<float> nodePos(int b) const
    {
        const int o = b * 6;
        const float db = usesGain((int) std::lround(unit->get(o + 1))) ? unit->get(o + 3) : 0.f;
        return { freqToX(unit->get(o + 2), (float) getWidth()), dbToY(db) };
    }
    int hit(Point<float> p) const
    {
        int best = -1; float bd = 14.f;
        for (int b = 0; b < hk::kEqBands; ++b)
        {
            if (unit->get(b * 6) < 0.5f) continue;
            const float d = nodePos(b).getDistanceFrom(p);
            if (d < bd) { bd = d; best = b; }
        }
        return best;
    }

    void paint(Graphics& g) override
    {
        const float w = (float) getWidth(), h = (float) getHeight();
        g.setColour(col::panel2); g.fillRoundedRectangle(getLocalBounds().toFloat(), 5.f);
        g.setFont(10.f);
        for (float f : { 20.f, 50.f, 100.f, 200.f, 500.f, 1000.f, 2000.f, 5000.f, 10000.f, 20000.f })
        {
            const float x = freqToX(f, w);
            g.setColour(col::line); g.drawVerticalLine((int) x, 0.f, h);
            g.setColour(col::dim); g.drawText(f >= 1000.f ? String((int) (f / 1000.f)) + "k" : String((int) f), (int) x + 2, (int) h - 13, 30, 12, Justification::left);
        }
        for (int db = -24; db <= 24; db += 6)
        {
            const float y = dbToY((float) db);
            g.setColour(db == 0 ? col::dim.withAlpha(0.6f) : col::line); g.drawHorizontalLine((int) y, 0.f, w);
            g.setColour(col::dim); g.drawText(String(db), 2, (int) y - 12, 26, 12, Justification::left);
        }
    }

    void paintOverChildren(Graphics& g) override
    {
        drawNoSourceBanner(g, getLocalBounds().toFloat(), *unit);
        const float w = (float) getWidth();
        const double sr = proc.getSampleRate();
        for (int b = 0; b < hk::kEqBands; ++b)
        {
            if (unit->get(b * 6) < 0.5f) continue;
            Path bp; bp.startNewSubPath(0.f, dbToY(0.f));
            for (int x = 0; x <= (int) w; x += 3) bp.lineTo((float) x, dbToY((float) hk::eqBandResponseDb(*unit, b, xToFreq((float) x, w), sr)));
            bp.lineTo(w, dbToY(0.f)); bp.closeSubPath();
            g.setColour(bandColour(b).withAlpha(b == sel ? 0.22f : 0.09f)); g.fillPath(bp);
        }
        Path tot;
        for (int x = 0; x <= (int) w; x += 2)
        {
            const float y = dbToY((float) jlimit(-24.0, 24.0, hk::eqResponseDb(*unit, xToFreq((float) x, w), sr)));
            if (x == 0) tot.startNewSubPath((float) x, y); else tot.lineTo((float) x, y);
        }
        g.setColour(Colours::white); g.strokePath(tot, PathStrokeType(2.f));
        for (int b = 0; b < hk::kEqBands; ++b)
        {
            if (unit->get(b * 6) < 0.5f) continue;
            const auto p = nodePos(b);
            g.setColour(bandColour(b)); g.fillEllipse(p.x - 8.f, p.y - 8.f, 16.f, 16.f);
            g.setColour(b == sel ? Colours::white : Colours::black.withAlpha(0.6f)); g.drawEllipse(p.x - 8.f, p.y - 8.f, 16.f, 16.f, b == sel ? 2.f : 1.f);
            g.setColour(Colours::black); g.setFont(Font(FontOptions(10.f, Font::bold)));
            g.drawText(String(b + 1), (int) p.x - 8, (int) p.y - 8, 16, 16, Justification::centred);
            const int mode = (int) std::lround(unit->get(b * 6 + 5));
            if (mode != 0) { g.setColour(bandColour(b)); g.setFont(9.f); g.drawText(mode == 1 ? "M" : "S", (int) p.x + 8, (int) p.y - 14, 12, 10, Justification::left); }
        }
    }

    void showMenu(int b)
    {
        PopupMenu m, types, modes;
        const char* tn[] = { "Bell", "Low Shelf", "High Shelf", "High Pass", "Low Pass", "Notch", "Band Pass", "High Pass 24", "Low Pass 24", "High Pass 48", "Low Pass 48" };
        const char* mn[] = { "Stereo", "Mid", "Side" };
        for (int i = 0; i < 11; ++i) types.addItem(100 + i, tn[i], true, (int) std::lround(unit->get(b * 6 + 1)) == i);
        for (int i = 0; i < 3; ++i) modes.addItem(200 + i, mn[i], true, (int) std::lround(unit->get(b * 6 + 5)) == i);
        m.addSubMenu("Type", types); m.addSubMenu("Stereo mode", modes); m.addSeparator(); m.addItem(300, "Disable band");
        Component::SafePointer<EqView> sp(this);
        m.showMenuAsync(PopupMenu::Options(), [sp, b](int r)
        {
            if (sp == nullptr || r == 0) return;
            if (r >= 100 && r < 200) sp->unit->set(b * 6 + 1, (float) (r - 100));
            else if (r >= 200 && r < 300) sp->unit->set(b * 6 + 5, (float) (r - 200));
            else if (r == 300) sp->unit->set(b * 6, 0.f);
            if (sp->onEdit) sp->onEdit();
            sp->repaint();
        });
    }

    void mouseDown(const MouseEvent& e) override
    {
        drag = hit(e.position);
        if (drag >= 0) { sel = drag; if (onSelect) onSelect(); if (e.mods.isPopupMenu()) { showMenu(drag); drag = -1; } }
        repaint();
    }
    void mouseDoubleClick(const MouseEvent& e) override
    {
        const int b = hit(e.position);
        if (b >= 0) { unit->set(b * 6, 0.f); if (onEdit) onEdit(); repaint(); return; }
        for (int i = 0; i < hk::kEqBands; ++i)
            if (unit->get(i * 6) < 0.5f)
            {
                unit->set(i * 6, 1.f); unit->set(i * 6 + 1, 0.f);
                unit->set(i * 6 + 2, jlimit(20.f, 20000.f, xToFreq(e.position.x, (float) getWidth())));
                unit->set(i * 6 + 3, jlimit(-24.f, 24.f, yToDb(e.position.y))); unit->set(i * 6 + 4, 1.f);
                sel = i; if (onSelect) onSelect(); if (onEdit) onEdit(); repaint(); return;
            }
    }
    void mouseDrag(const MouseEvent& e) override
    {
        if (drag < 0) return;
        const int o = drag * 6;
        unit->set(o + 2, jlimit(20.f, 20000.f, xToFreq(e.position.x, (float) getWidth())));
        if (usesGain((int) std::lround(unit->get(o + 1)))) unit->set(o + 3, jlimit(-24.f, 24.f, yToDb(e.position.y)));
        if (onEdit) onEdit();
        repaint();
    }
    void mouseUp(const MouseEvent&) override { drag = -1; }
    void mouseWheelMove(const MouseEvent& e, const MouseWheelDetails& w) override
    {
        int b = hit(e.position); if (b < 0) b = sel;
        if (unit->get(b * 6) < 0.5f) return;
        unit->set(b * 6 + 4, jlimit(0.1f, 18.f, unit->get(b * 6 + 4) * std::exp(w.deltaY * 1.2f)));
        sel = b; if (onSelect) onSelect(); if (onEdit) onEdit();
        repaint();
    }
};

// ====================================================================== panel de parámetros del FX seleccionado
struct FxParamsView : Component
{
    HardKickProcessor& proc;
    std::shared_ptr<hk::FxUnit> unit;
    std::vector<std::unique_ptr<Component>> comps;
    std::vector<Component*> generic;
    // EQ
    std::unique_ptr<EqView> eq;
    std::vector<Component*> bandCtl[hk::kEqBands];
    Component *eqOut = nullptr, *eqAnalyzer = nullptr, *eqMix = nullptr;
    Label bandLabel;
    TextButton irBtn { "Load IR..." }; std::unique_ptr<FileChooser> irChooser; Label irLbl;
    TextButton envBtn { "ENVELOPE: draw when this effect is active after the note starts" }; Slider envTime { Slider::LinearHorizontal, Slider::TextBoxRight }; CurveEditor* envEd = nullptr; Label envLbl;
    std::vector<Rectangle<int>> layerCards;   // Layered Distortion: una tarjeta por capa
    TextButton srcBtn[6]; Label srcLbl; TextButton presetBtn { "PRESETS v" }, viewBtn { "VISUAL" }; bool eqVisual = true;
    struct OscNameSub : ChangeListener { FxParamsView& v; explicit OscNameSub(FxParamsView& pv) : v(pv) { v.proc.namesChanged.addChangeListener(this); } ~OscNameSub() override { v.proc.namesChanged.removeChangeListener(this); } void changeListenerCallback(ChangeBroadcaster*) override { for (int i = 0; i < 3; ++i) v.srcBtn[i].setButtonText(v.proc.oscLabel(i)); v.repaint(); } } oscNameSub { *this };   // renombrar un oscilador se ve al instante en los botones de fuentes

    template <typename T, typename... A> T* make(A&&... a)
    { auto p = std::make_unique<T>(std::forward<A>(a)...); T* r = p.get(); if constexpr (std::is_same_v<T, UKnob>) r->proc = &proc; addAndMakeVisible(*p); comps.push_back(std::move(p)); return r; }

    FxParamsView(HardKickProcessor& p, std::shared_ptr<hk::FxUnit> u) : proc(p), unit(std::move(u))
    {
        const auto& info = hk::fxParams(unit->type);
        // Mix Envelope (para cualquier efecto)
        envEd = make<CurveEditor>(&unit->envCurve); envEd->colour = col::accent2;
        envEd->xLabel = [this](float v) { return String((int) std::lround(v * unit->envTime.load())) + " ms"; };
        envEd->yLabel = [](float v) { return String((int) std::lround(v * 100.f)) + " % effect"; };
        addAndMakeVisible(envBtn); addAndMakeVisible(envTime); addAndMakeVisible(envLbl);
        {
            static const char* nm[6] = { "OSC 1", "OSC 2", "OSC 3", "NOISE", "TRANSIENT", "SUB" };
            addAndMakeVisible(srcLbl); srcLbl.setText("SOURCES (lit = goes through this effect):", dontSendNotification); srcLbl.setColour(Label::textColourId, col::text);
            for (int i = 0; i < 6; ++i)
            {
                auto& b = srcBtn[i]; addAndMakeVisible(b); b.setButtonText(i < 3 ? proc.oscLabel(i) : String(nm[i])); b.setClickingTogglesState(true);
                b.setToggleState(((unit->srcMask.load() >> i) & 1) != 0, dontSendNotification);
                b.setColour(TextButton::buttonOnColourId, col::accent); b.setColour(TextButton::textColourOnId, Colours::white);
                b.setTooltip("Off = this source skips the effect and goes straight to the output (e.g. keep the Transient out of a distortion)");
                b.onClick = [this, i] { int m = unit->srcMask.load(); m = srcBtn[i].getToggleState() ? (m | (1 << i)) : (m & ~(1 << i)); unit->srcMask.store(m & 63); proc.fx.ensureShadows(); };
            }
        }
        addAndMakeVisible(presetBtn);
        presetBtn.setTooltip("Presets for this effect");
        presetBtn.onClick = [this]
        {
            PopupMenu m; const auto names = hk::fxPresetNames(unit->type);
            if (names.isEmpty()) { m.addItem(1, "(no presets for this effect)", false); }
            for (int i : sortedOrder(names)) m.addItem(i + 1, names[i]);
            SafePointer<FxParamsView> sp(this);
            m.showMenuAsync(PopupMenu::Options().withTargetComponent(&presetBtn), [sp](int r)
            { if (sp != nullptr && r > 0) { hk::fxApplyPreset(*sp->unit, r - 1); sp->refreshAll(); } });
        };
        addChildComponent(viewBtn); viewBtn.setClickingTogglesState(true); viewBtn.setToggleState(true, dontSendNotification);
        viewBtn.setColour(TextButton::buttonOnColourId, col::accent);
        viewBtn.setTooltip("On: visual EQ graph. Off: plain table with all 8 bands");
        viewBtn.onClick = [this] { eqVisual = viewBtn.getToggleState(); showBand(); };
        envBtn.setClickingTogglesState(true); envBtn.setToggleState(unit->envOn.load(), dontSendNotification);
        envTime.setRange(20.0, 12000.0, 1.0); envTime.setSkewFactorFromMidPoint(400.0); envTime.setValue(unit->envTime.load(), dontSendNotification);
        envTime.setTextValueSuffix(" ms"); envTime.setTextBoxStyle(Slider::TextBoxRight, false, 70, 18);
        envTime.onValueChange = [this] { unit->envTime.store((float) envTime.getValue()); envEd->repaint(); };
        envLbl.setText("Curve length", dontSendNotification); envLbl.setColour(Label::textColourId, col::dim); envLbl.setFont(Font(FontOptions(11.f)));
        auto showEnv = [this] { const bool on = unit->envOn.load(); envEd->setVisible(on); envTime.setVisible(on); envLbl.setVisible(on); };
        envBtn.onClick = [this, showEnv] { unit->envOn.store(envBtn.getToggleState()); showEnv(); if (auto* par = getParentComponent()) par->resized(); resized(); };
        showEnv();
        if (unit->type != hk::FX_EQ)
        {
            for (size_t i = 0; i < info.size(); ++i)
            {
                const auto& pi = info[i];
                if (pi.kind == 0) generic.push_back(make<UKnob>(unit, (int) i, pi));
                else if (pi.kind == 1) generic.push_back(make<UCombo>(unit, (int) i, pi));
                else generic.push_back(make<UToggle>(unit, (int) i, pi.name));
            }
            if (unit->type == hk::FX_Comp && generic.size() >= 24) if (auto* cb = dynamic_cast<UCombo*>(generic[10])) { auto prev = cb->onChange; cb->onChange = [this, prev] { if (prev) prev(); resized(); }; }
            if (unit->type == hk::FX_Conv)
            {
                addAndMakeVisible(irBtn); addAndMakeVisible(irLbl);
                irLbl.setColour(Label::textColourId, col::dim); irLbl.setFont(Font(FontOptions(12.f)));
                irLbl.setText(unit->extra.isEmpty() ? "IR: built-in (choose 'Custom file' after loading a WAV)" : "IR: " + File(unit->extra).getFileName(), dontSendNotification);
                irBtn.onClick = [this]
                {
                    irChooser = std::make_unique<FileChooser>("Load impulse response", File(), "*.wav;*.aif;*.aiff;*.flac");
                    irChooser->launchAsync(FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [this](const FileChooser& fc)
                    {
                        auto f = fc.getResult();
                        if (f.existsAsFile() && unit->loadFile(f))
                        {
                            irLbl.setText("IR: " + f.getFileName(), dontSendNotification);
                            for (auto* c : generic) if (auto* cb = dynamic_cast<UCombo*>(c)) cb->refresh();
                        }
                    });
                };
            }
            return;
        }
        eq = std::make_unique<EqView>(p, unit); addAndMakeVisible(*eq);
        addAndMakeVisible(bandLabel); bandLabel.setColour(Label::textColourId, col::text); bandLabel.setFont(Font(FontOptions(13.f, Font::bold)));
        for (int b = 0; b < hk::kEqBands; ++b)
        {
            const int o = b * 6;
            auto* on = make<UToggle>(unit, o, "ON"); auto* ty = make<UCombo>(unit, o + 1, info[(size_t) o + 1], false);
            auto* fr = make<UKnob>(unit, o + 2, info[(size_t) o + 2]); auto* ga = make<UKnob>(unit, o + 3, info[(size_t) o + 3]);
            auto* q = make<UKnob>(unit, o + 4, info[(size_t) o + 4]); auto* md = make<UCombo>(unit, o + 5, info[(size_t) o + 5]);
            for (auto* c : std::vector<Component*> { on, ty, fr, ga, q, md }) bandCtl[b].push_back(c);
            auto edited = [this] { eq->repaint(); };
            on->onChange = edited; ty->onChange = edited; fr->onChange = edited; ga->onChange = edited; q->onChange = edited; md->onChange = edited;
        }
        eqOut = make<UKnob>(unit, hk::kEqOutIdx, info[(size_t) hk::kEqOutIdx]);
        eqAnalyzer = make<UToggle>(unit, hk::kEqOutIdx + 1, "ANALYZER");
        eqMix = make<UKnob>(unit, hk::kEqMixIdx, info[(size_t) hk::kEqMixIdx]);
        eq->onSelect = [this] { showBand(); };
        eq->onEdit = [this] { refreshBand(); };
        showBand();
    }

    void refreshAll()
    {
        for (auto& c : comps)
        {
            if (auto* k = dynamic_cast<UKnob*>(c.get())) k->refresh();
            else if (auto* cb = dynamic_cast<UCombo*>(c.get())) cb->refresh();
            else if (auto* t = dynamic_cast<UToggle*>(c.get())) t->refresh();
        }
        if (eq) eq->repaint();
        repaint();
    }

    void showBand()
    {
        if (!eq) return;
        for (int b = 0; b < hk::kEqBands; ++b) for (auto* c : bandCtl[b]) c->setVisible(eqVisual ? b == eq->sel : true);
        eq->setVisible(eqVisual); bandLabel.setVisible(eqVisual); eqAnalyzer->setVisible(eqVisual);
        bandLabel.setText("BAND " + String(eq->sel + 1) + "   (double-click graph: add/remove  |  wheel: Q  |  right-click: type / M-S)", dontSendNotification);
        refreshBand(); resized();
    }
    void refreshBand()
    {
        if (!eq) return;
        for (auto* c : bandCtl[eq->sel])
        {
            if (auto* k = dynamic_cast<UKnob*>(c)) k->refresh();
            else if (auto* cb = dynamic_cast<UCombo*>(c)) cb->refresh();
            else if (auto* t = dynamic_cast<UToggle*>(c)) t->refresh();
        }
    }

    void paint(Graphics& g) override
    {
        for (size_t l = 0; l < layerCards.size(); ++l)
        {
            auto c = layerCards[l].toFloat();
            g.setColour(col::panel2); g.fillRoundedRectangle(c, 6.f); g.setColour(col::line); g.drawRoundedRectangle(c.reduced(0.5f), 6.f, 1.f);
            g.setColour(col::text); g.setFont(Font(FontOptions(12.f, Font::bold))); g.drawText("LAYER " + String((int) l + 1), c.toNearestInt().withHeight(22).reduced(10, 0), Justification::centredLeft);
        }
    }
    // Layered Distortion: arriba Routing / Mix / Output, debajo 4 tarjetas (una por capa): On + tipo, y Drive Color Tone / Level Mix
    void layoutLayer(Rectangle<int> r)
    {
        layerCards.clear(); auto area = r.reduced(6);
        auto top = area.removeFromTop(jmin(104, area.getHeight() / 3));
        generic[0]->setBounds(top.removeFromLeft(270).withSizeKeepingCentre(260, 32)); generic[1]->setBounds(top.removeFromLeft(110)); generic[2]->setBounds(top.removeFromLeft(110));
        area.removeFromTop(4);
        const int cw = area.getWidth() / 4;
        for (int l = 0; l < 4; ++l)
        {
            auto card = area.removeFromLeft(cw).reduced(4, 0); layerCards.push_back(card);
            auto in = card.reduced(8, 6); in.removeFromTop(20);
            const size_t base = (size_t) (3 + 7 * l);
            auto row = in.removeFromTop(30); generic[base]->setBounds(row.removeFromLeft(row.getWidth() * 2 / 5)); generic[base + 1]->setBounds(row.reduced(4, 0));
            in.removeFromTop(4);
            const int kh = in.getHeight() / 2, kw = in.getWidth() / 3;
            for (int k = 0; k < 5; ++k) generic[base + 2 + (size_t) k]->setBounds(Rectangle<int>(in.getX() + (k % 3) * kw, in.getY() + (k / 3) * kh, kw, kh));
        }
    }

    void resized() override
    {
        auto r = getLocalBounds();
        {
            const bool on = unit->envOn.load();
            {
                auto sr_ = r.removeFromBottom(28).reduced(6, 2);
                srcLbl.setBounds(sr_.removeFromLeft(210));
                for (int i = 0; i < 6; ++i) srcBtn[i].setBounds(sr_.removeFromLeft(i == 4 ? 96 : 70).reduced(2, 0));
                sr_.removeFromLeft(12); presetBtn.setBounds(sr_.removeFromLeft(110).reduced(2, 0));
                if (eq) viewBtn.setBounds(sr_.removeFromLeft(90).reduced(2, 0));
            }
            auto strip = r.removeFromBottom(on ? 150 : 28).reduced(6, 2);
            auto head = strip.removeFromTop(24);
            envBtn.setBounds(head.removeFromLeft(jmin(420, head.getWidth() / 2)));
            if (on) { envLbl.setBounds(head.removeFromLeft(90).translated(8, 0)); envTime.setBounds(head.removeFromLeft(260)); envEd->setBounds(strip.reduced(0, 2)); }
        }
        if (!eq)
        {
            if (unit->type == hk::FX_Layer && generic.size() >= 31) { layoutLayer(r); return; }
            layerCards.clear();
            // Compressor: los parametros del modo OTT solo se ven en modo OTT (y los del compresor solo en modo compresor)
            std::vector<Component*> vis;
            for (size_t k = 0; k < generic.size(); ++k)
            {
                bool show = true;
                if (unit->type == hk::FX_Comp && generic.size() >= 24) { const bool ott = unit->get(10) > 0.5f; show = ott ? (k == 10 || k >= 11) : k <= 10; }
                generic[k]->setVisible(show); if (show) vis.push_back(generic[k]);
            }
            const int n = (int) vis.size();
            const int cols = n <= 6 ? n : (n <= 14 ? (n + 1) / 2 : 6);   // hasta 14 controles en 2 filas (con 3 filas los nombres de la fila de abajo se pegan a los valores de la de arriba)
            if (unit->type == hk::FX_Conv)
            {
                auto bar = r.removeFromBottom(28).reduced(6, 2);
                irBtn.setBounds(bar.removeFromLeft(110)); irLbl.setBounds(bar.reduced(8, 0));
            }
            {
                auto area = r.reduced(6);
                const int rows = (n + cols - 1) / jmax(1, cols);
                const int cw = area.getWidth() / jmax(1, cols), rh = area.getHeight() / jmax(1, rows);
                const int w = jmin(cw, 130), h = jmin(rh, 125);
                for (int k = 0; k < n; ++k)
                {
                    const int cx = k % cols, cy = k / cols;
                    auto cell = Rectangle<int>(area.getX() + cx * cw, area.getY() + cy * rh, cw, rh);
                    auto* c = vis[(size_t) k];
                    const bool isKnob = dynamic_cast<UKnob*>(c) != nullptr;
                    c->setBounds(isKnob ? cell.withSizeKeepingCentre(w, h).withY(cell.getY() + jmin(20, jmax(0, (cell.getHeight() - h) / 2))) : cell.withSizeKeepingCentre(w, jmin(h, 60)).withY(cell.getY() + 8));
                }
            }
            return;
        }
        if (!eqVisual)
        {
            auto area = r.reduced(6); const int rowH = area.getHeight() / hk::kEqBands;
            for (int b = 0; b < hk::kEqBands; ++b)
            {
                auto row = area.removeFromTop(rowH); auto& v = bandCtl[b];
                v[0]->setBounds(row.removeFromLeft(64).withSizeKeepingCentre(60, 28));
                v[1]->setBounds(row.removeFromLeft(120).withSizeKeepingCentre(116, 30));
                const int kw = (row.getWidth() - 150) / 3;
                v[2]->setBounds(row.removeFromLeft(kw)); v[3]->setBounds(row.removeFromLeft(kw)); v[4]->setBounds(row.removeFromLeft(kw));
                v[5]->setBounds(row.withSizeKeepingCentre(row.getWidth() - 10, 30));
            }
            eqOut->setBounds(0, 0, 0, 0); eqAnalyzer->setBounds(0, 0, 0, 0); eqMix->setBounds(0, 0, 0, 0);
            return;
        }
        auto bottom = r.removeFromBottom(112);
        eq->setBounds(r.reduced(4));
        bandLabel.setBounds(bottom.removeFromTop(18).reduced(6, 0));
        auto right = bottom.removeFromRight(140);
        { auto kr = right.removeFromTop(78); eqOut->setBounds(kr.removeFromLeft(70)); eqMix->setBounds(kr); } eqAnalyzer->setBounds(right.reduced(4, 2));
        const int b = eq->sel;
        auto& v = bandCtl[b]; // on, type, freq, gain, q, mode
        const int w = bottom.getWidth() / 6;
        auto cell = [&](int i) { return Rectangle<int>(bottom.getX() + i * w, bottom.getY(), w, bottom.getHeight()).reduced(3); };
        auto c0 = cell(0); v[0]->setBounds(c0.removeFromTop(28));
        auto c1 = cell(1); v[1]->setBounds(c1.removeFromTop(40));
        v[2]->setBounds(cell(2)); v[3]->setBounds(cell(3)); v[4]->setBounds(cell(4)); v[5]->setBounds(cell(5));
    }
};


// ====================================================================== visualizacion del efecto
// Cada efecto muestra 2 o 3 paneles con titulo, ejes con unidades y una frase que explica lo que se ve.
// Gris = antes del efecto, color = despues. Todo se calcula pasando una señal de prueba por una copia del efecto.
struct FxViz : Component, Timer
{
    std::shared_ptr<hk::FxUnit> unit, scratch;
    std::function<void()> onEdit;
    dsp::FFT fft { 12 }, fftH { 13 };
    dsp::WindowingFunction<float> window { 4096, dsp::WindowingFunction<float>::hann };
    static constexpr int kSr = 44100, kLen = kSr + kSr / 2, kTone = 8192, kWarm = 2048, kBinF0 = 20;   // seno de prueba: bin 20 de 8192 = 107,7 Hz exactos (sin fugas)
    std::vector<float> in, out;
    std::array<float, 2048> specIn {}, specOut {};
    std::vector<float> envIn, envOut;                    // amplitud maxima por columna (1,5 s)
    std::array<float, 97> curve {}; std::array<bool, 97> curveHas {};
    std::vector<float> waveIn, waveOut;                  // ventana del seno antes / despues
    std::array<float, 12> harm {};                       // dB de los armonicos 1..12 respecto a la fundamental
    float lastHash = -1.f; bool dragging = false;

    enum Kind { K_SHAPER, K_LOFI, K_FILTER, K_DYN, K_TIME, K_TONE };
    enum PanelId { P_CURVE, P_WAVE, P_HARM, P_SPEC, P_RESP, P_ENV, P_GAIN };
    static Kind kindOf(int t)
    {
        switch (t)
        {
            case hk::FX_Dist: case hk::FX_Clip: case hk::FX_Sat: case hk::FX_Layer: return K_SHAPER;
            case hk::FX_Crush: case hk::FX_Decim: return K_LOFI;
            case hk::FX_Filter: return K_FILTER;
            case hk::FX_Comp: case hk::FX_OTT: case hk::FX_Limiter: case hk::FX_Gate: case hk::FX_Shaper: case hk::FX_Duck: return K_DYN;
            case hk::FX_Reverb: case hk::FX_Punch: case hk::FX_Delay: case hk::FX_Conv: case hk::FX_Chorus: case hk::FX_Flanger: case hk::FX_Phaser:
            case hk::FX_Hyper: case hk::FX_Trem: case hk::FX_Widen: case hk::FX_MS: return K_TIME;
            default: return K_TONE;
        }
    }
    Kind kind() const { return kindOf(unit->type); }
    std::vector<std::pair<PanelId, float>> plan() const
    {
        switch (kind())
        {
            case K_SHAPER: return { { P_CURVE, 1.f }, { P_WAVE, 1.25f }, { P_HARM, 1.25f } };
            case K_LOFI:   return { { P_WAVE, 1.2f }, { P_SPEC, 1.f } };
            case K_FILTER: return { { P_RESP, 1.5f }, { P_SPEC, 1.f } };
            case K_DYN:    return { { P_ENV, 1.5f }, { P_GAIN, 1.f } };
            case K_TIME:   return { { P_ENV, 1.5f }, { P_SPEC, 1.f } };
            default:       return { { P_WAVE, 1.f }, { P_SPEC, 1.3f } };
        }
    }
    String caption() const
    {
        switch (kind())
        {
            case K_SHAPER: return "CURVE: how each input level becomes an output level. The more it bends, the more harmonics are added.";
            case K_LOFI:   return "Fewer bits or a lower sample rate = a rougher, more digital sound. The steps show what is lost.";
            case K_FILTER: return "RESPONSE: above 0 dB the frequency gets louder, below 0 dB it gets quieter.";
            case K_DYN:    return "LEVEL: loudness over time. GAIN: how much the effect turns the sound down (below 0) or up (above 0).";
            case K_TIME:   return "LEVEL OVER TIME: tails, echoes and movement show up here. SPECTRUM: which frequencies change.";
            default:       return "WAVE: the shape of the sound. SPECTRUM: the frequencies, before and after the effect.";
        }
    }
    static Colour before() { return Colour(0xff8d949e); }
    static Colour after() { return col::accent; }

    explicit FxViz(std::shared_ptr<hk::FxUnit> u) : unit(std::move(u))
    {
        in.assign((size_t) kLen, 0.f); out.assign((size_t) kLen, 0.f);
        juce::Random rnd(7); double ph = 0;   // kick de prueba con barrido + algo de ruido
        for (int i = 0; i < kLen; ++i)
        {
            const double t = (double) i / kSr;
            ph += 6.283185307 * (45.0 + 105.0 * std::exp(-t * 30.0)) / kSr;
            const float k = (float) ((std::sin(ph) + 0.4 * std::sin(2 * ph) + 0.25 * std::sin(3 * ph)) * std::exp(-t * 4.5));
            const float n = (rnd.nextFloat() * 2.f - 1.f) * (float) (0.22 * std::exp(-t * 2.0));
            in[(size_t) i] = 0.7f * k + n;
        }
        startTimerHz(10);
    }
    ~FxViz() override { stopTimer(); }

    float paramHash() const { float h = 0; for (int i = 0; i < hk::kFxParams; ++i) h += unit->get(i) * (float) (i % 7 + 1) + (float) i * 0.001f * unit->get(i); return h; }

    // pasa un bloque de audio mono por una copia nueva del efecto con los mismos parametros
    void runThrough(const std::vector<float>& src, std::vector<float>& dst, double noteTime0 = 0.0)
    {
        auto u = hk::FxUnit::create(unit->type); u->prepare((double) kSr, 512);
        for (int i = 0; i < hk::kFxParams; ++i) u->set(i, unit->get(i));
        u->reset();
        dst.assign(src.size(), 0.f);
        std::array<float, 512> L, R;
        for (size_t s = 0; s < src.size(); s += 512)
        {
            const int n = (int) std::min<size_t>(512, src.size() - s);
            for (int i = 0; i < n; ++i) L[(size_t) i] = R[(size_t) i] = src[s + (size_t) i];
            hk::FxContext cx; cx.noteTime = noteTime0 + (double) s / kSr;
            u->process(L.data(), R.data(), n, cx);
            for (int i = 0; i < n; ++i) dst[s + (size_t) i] = 0.5f * (L[(size_t) i] + R[(size_t) i]);
        }
    }

    void recompute()
    {
        runThrough(in, out);
        auto spec = [this](const std::vector<float>& x, std::array<float, 2048>& dst)
        {
            std::array<float, 8192> b {}; const int off = 200;
            for (int i = 0; i < 4096; ++i) b[(size_t) i] = x[(size_t) (off + i)];
            window.multiplyWithWindowingTable(b.data(), 4096); fft.performFrequencyOnlyForwardTransform(b.data());
            for (int i = 0; i < 2048; ++i) dst[(size_t) i] = Decibels::gainToDecibels(b[(size_t) i] / 512.f, -120.f);
        };
        spec(in, specIn); spec(out, specOut);
        const int cols = 300; envIn.assign((size_t) cols, 0.f); envOut.assign((size_t) cols, 0.f);
        for (int c = 0; c < cols; ++c)
        {
            const int a = (int) ((int64) c * kLen / cols), b = (int) ((int64) (c + 1) * kLen / cols);
            float mi = 0, mo = 0; for (int i = a; i < b; ++i) { mi = std::max(mi, std::abs(in[(size_t) i])); mo = std::max(mo, std::abs(out[(size_t) i])); }
            envIn[(size_t) c] = mi; envOut[(size_t) c] = mo;
        }
        // seno de prueba (amplitud 0,7): onda antes / despues y armonicos
        const int total = kWarm + kTone;
        std::vector<float> sIn((size_t) total), sOut;
        for (int i = 0; i < total; ++i) sIn[(size_t) i] = 0.7f * std::sin(6.283185307f * (float) kBinF0 * (float) i / (float) kTone);
        runThrough(sIn, sOut, 0.5);
        {
            const bool lofi = kind() == K_LOFI;
            int start = kWarm + 1024; if (lofi) { while (start < total - 400 && !(sIn[(size_t) start - 1] < 0.f && sIn[(size_t) start] >= 0.f)) ++start; start -= 24; }
            const int len = lofi ? 64 : (int) std::lround(2.0 * kTone / (float) kBinF0);
            waveIn.assign((size_t) len, 0.f); waveOut.assign((size_t) len, 0.f);
            for (int i = 0; i < len && start + i < total; ++i) { waveIn[(size_t) i] = sIn[(size_t) (start + i)]; waveOut[(size_t) i] = sOut[(size_t) (start + i)]; }
        }
        {
            std::array<float, 16384> b {}; for (int i = 0; i < kTone; ++i) b[(size_t) i] = sOut[(size_t) (kWarm + i)];
            fftH.performFrequencyOnlyForwardTransform(b.data());
            const float f1 = std::max(1.0e-6f, b[(size_t) kBinF0]);
            for (int k = 1; k <= 12; ++k) harm[(size_t) (k - 1)] = Decibels::gainToDecibels(b[(size_t) (kBinF0 * k)] / f1, -90.f);
        }
        // curva de transferencia: seno de 40 Hz con amplitud creciente; se promedia la salida por tramos de entrada
        curveHas.fill(false); curve.fill(0.f);
        if (kind() == K_SHAPER)
        {
            const int n = 16384; std::vector<float> a((size_t) n), o;
            for (int i = 0; i < n; ++i) a[(size_t) i] = 1.3f * ((float) i / (float) n) * std::sin(6.283185307f * 40.f * (float) i / (float) kSr);
            runThrough(a, o, 0.5);
            std::array<float, 97> sum {}; std::array<int, 97> cnt {};
            for (int i = 2048; i < n; ++i) { const int bi = juce::jlimit(0, 96, (int) std::lround((a[(size_t) i] / 1.3f * 0.5f + 0.5f) * 96.f)); sum[(size_t) bi] += o[(size_t) i]; ++cnt[(size_t) bi]; }
            for (int i = 0; i < 97; ++i) if (cnt[(size_t) i] > 0) { curve[(size_t) i] = sum[(size_t) i] / (float) cnt[(size_t) i]; curveHas[(size_t) i] = true; }
        }
        repaint();
    }
    int lastMask = -1;
    void paintOverChildren(Graphics& g) override { drawNoSourceBanner(g, getLocalBounds().toFloat(), *unit); }
    void timerCallback() override { const int m = unit->srcMask.load(); if (m != lastMask) { lastMask = m; repaint(); } const float h = paramHash(); if (h != lastHash) { lastHash = h; recompute(); } }

    // ---------- geometria
    Rectangle<float> panelBox(int idx) const
    {
        auto pl = plan(); auto area = getLocalBounds().toFloat().reduced(8.f, 6.f).withTrimmedTop(22.f);
        float tw = 0; for (auto& p : pl) tw += p.second;
        const float gap = 8.f; const float usable = area.getWidth() - gap * (float) (pl.size() - 1);
        float x = area.getX();
        for (int i = 0; i < (int) pl.size(); ++i) { const float w = usable * pl[(size_t) i].second / tw; if (i == idx) return { x, area.getY(), w, area.getHeight() }; x += w + gap; }
        return {};
    }
    int indexOf(PanelId id) const { auto pl = plan(); for (int i = 0; i < (int) pl.size(); ++i) if (pl[(size_t) i].first == id) return i; return -1; }
    static Rectangle<float> plotOf(Rectangle<float> box, bool xLabels = true) { return box.withTrimmedTop(20.f).withTrimmedLeft(34.f).withTrimmedBottom(xLabels ? 16.f : 4.f).withTrimmedRight(6.f); }
    Rectangle<float> responseArea() const { const int i = indexOf(P_RESP); return i < 0 ? Rectangle<float>() : plotOf(panelBox(i)); }

    static float freqX(float f, Rectangle<float> r) { return r.getX() + r.getWidth() * std::log(std::max(20.f, f) / 20.f) / std::log(1000.f); }
    static void frame(Graphics& g, Rectangle<float> box, const String& title)
    {
        g.setColour(col::deep2); g.fillRoundedRectangle(box, 5.f);
        g.setColour(col::line); g.drawRoundedRectangle(box.reduced(0.5f), 5.f, 1.f);
        g.setColour(col::text); g.setFont(Font(FontOptions(12.f, Font::bold)));
        g.drawText(title, box.toNearestInt().withHeight(20).reduced(8, 0), Justification::centredLeft);
    }
    static void hLabel(Graphics& g, Rectangle<float> p, float y, const String& t) { g.setColour(col::dim); g.setFont(Font(FontOptions(10.5f))); g.drawText(t, (int) p.getX() - 34, (int) y - 7, 31, 14, Justification::right); }
    void freqAxis(Graphics& g, Rectangle<float> p) const
    {
        for (float f : { 50.f, 100.f, 200.f, 500.f, 1000.f, 2000.f, 5000.f, 10000.f })
        {
            const float x = freqX(f, p); g.setColour(col::grid.withAlpha(0.7f)); g.drawVerticalLine((int) x, p.getY(), p.getBottom());
            g.setColour(col::dim); g.setFont(Font(FontOptions(10.5f))); g.drawText(f >= 1000.f ? String((int) (f / 1000.f)) + "k" : String((int) f), (int) x - 16, (int) p.getBottom() + 2, 32, 13, Justification::centred);
        }
        g.setColour(col::dim); g.drawText("Hz", (int) p.getRight() - 24, (int) p.getBottom() + 2, 24, 13, Justification::right);
    }

    // ---------- paneles
    void paintCurve(Graphics& g, Rectangle<float> box)
    {
        frame(g, box, "CURVE   (in -> out)");
        auto q = plotOf(box); const float s = std::min(q.getWidth(), q.getHeight()); auto p = Rectangle<float>(s, s).withCentre(q.getCentre());
        g.setColour(col::grid); for (float v : { -1.f, -0.5f, 0.5f, 1.f }) { g.drawVerticalLine((int) (p.getCentreX() + v * p.getWidth() * 0.5f / 1.2f), p.getY(), p.getBottom()); g.drawHorizontalLine((int) (p.getCentreY() - v * p.getHeight() * 0.5f / 1.2f), p.getX(), p.getRight()); }
        g.setColour(col::line.brighter(0.3f)); g.drawLine(p.getX(), p.getCentreY(), p.getRight(), p.getCentreY()); g.drawLine(p.getCentreX(), p.getY(), p.getCentreX(), p.getBottom());
        { Path d, diag; diag.startNewSubPath(p.getX(), p.getBottom()); diag.lineTo(p.getRight(), p.getY()); const float pat[] = { 4.f, 4.f }; PathStrokeType(1.2f).createDashedStroke(d, diag, pat, 2); g.setColour(before()); g.fillPath(d); }   // sin efecto = diagonal
        Path c; bool first = true;
        for (int i = 0; i < 97; ++i)
        {
            if (!curveHas[(size_t) i]) continue;
            const float xin = ((float) i / 96.f * 2.f - 1.f) * 1.3f;
            const float x = p.getCentreX() + juce::jlimit(-1.2f, 1.2f, xin) / 1.2f * p.getWidth() * 0.5f, y = p.getCentreY() - juce::jlimit(-1.2f, 1.2f, curve[(size_t) i]) / 1.2f * p.getHeight() * 0.5f;
            if (first) { c.startNewSubPath(x, y); first = false; } else c.lineTo(x, y);
        }
        g.setColour(after()); g.strokePath(c, PathStrokeType(2.6f, PathStrokeType::curved, PathStrokeType::rounded));
        g.setColour(col::dim); g.setFont(Font(FontOptions(10.5f)));
        g.drawText("in", (int) p.getRight() - 24, (int) p.getCentreY() + 2, 22, 12, Justification::right); g.drawText("out", (int) p.getCentreX() + 3, (int) p.getY(), 28, 12, Justification::left);
        g.drawText("dashed = no effect", box.toNearestInt().withTrimmedLeft(8).removeFromBottom(14), Justification::left);
    }
    void paintWave(Graphics& g, Rectangle<float> box)
    {
        const bool lofi = kind() == K_LOFI;
        frame(g, box, lofi ? "WAVE  (very zoomed in: each step is one sample)" : "WAVE  (2 cycles of a test tone)");
        auto p = plotOf(box); const float mid = p.getCentreY();
        float yTop = 1.f; if (lofi) { float m = 0.f; for (float v : waveIn) m = std::max(m, std::abs(v)); yTop = std::max(0.02f, m * 1.15f); }   // lo-fi: zoom vertical para ver los escalones
        const float hh = p.getHeight() * 0.5f / (lofi ? 1.0f : 1.15f) / yTop;
        g.setColour(col::grid); for (float v : { -yTop, yTop }) g.drawHorizontalLine((int) (mid - v * hh), p.getX(), p.getRight());
        g.setColour(col::line.brighter(0.3f)); g.drawHorizontalLine((int) mid, p.getX(), p.getRight());
        { const String top = lofi ? "+" + String(yTop, 2) : String("+1"); hLabel(g, p, mid - yTop * hh, top); hLabel(g, p, mid, "0"); hLabel(g, p, mid + yTop * hh, "-" + top.substring(1)); }
        const double msTotal = 1000.0 * (double) waveIn.size() / kSr;
        g.setColour(col::dim); g.setFont(Font(FontOptions(10.5f)));
        const double stepMs = msTotal > 12 ? 5.0 : (msTotal > 3 ? 1.0 : 0.5);
        for (double t = 0; t <= msTotal; t += stepMs) { const float x = p.getX() + (float) (t / msTotal) * p.getWidth(); g.drawText(String(t, 0) + (t == 0 ? " ms" : ""), (int) x - 2, (int) p.getBottom() + 2, 34, 13, Justification::left); }
        auto path = [&](const std::vector<float>& w, bool steps)
        {
            Path pa; const int n = (int) w.size();
            for (int i = 0; i < n; ++i)
            {
                const float x = p.getX() + p.getWidth() * (float) i / (float) std::max(1, n - 1), x1 = p.getX() + p.getWidth() * (float) (i + 1) / (float) std::max(1, n - 1), y = mid - juce::jlimit(-1.3f * yTop, 1.3f * yTop, w[(size_t) i]) * hh;
                if (i == 0) pa.startNewSubPath(x, y); else if (steps) pa.lineTo(x, y); else pa.lineTo(x, y);
                if (steps && i + 1 < n) pa.lineTo(x1, y);   // mantiene el valor hasta la muestra siguiente: se ven los escalones
            }
            return pa;
        };
        g.setColour(before()); g.strokePath(path(waveIn, false), PathStrokeType(1.6f));
        g.setColour(after()); g.strokePath(path(waveOut, lofi), PathStrokeType(2.4f, PathStrokeType::curved, PathStrokeType::rounded));
        if (lofi)
        {
            g.setColour(col::text); g.setFont(Font(FontOptions(11.5f, Font::bold)));
            String t;
            if (unit->type == hk::FX_Crush) { const int ds = (int) std::lround(unit->get(1)); t = String((int) std::lround(unit->get(0))) + " bits = " + String((int) std::pow(2.0, std::round(unit->get(0)))) + " levels   |   " + (ds <= 1 ? String("every sample kept") : "1 of every " + String(ds) + " samples kept"); }
            else t = String((int) std::lround(unit->get(0))) + " Hz sample rate   |   " + String((int) std::lround(unit->get(1))) + " bits";
            g.drawText(t, box.toNearestInt().withTrimmedTop(20).reduced(8, 2).withHeight(16), Justification::centredRight);
        }
    }
    void paintHarm(Graphics& g, Rectangle<float> box)
    {
        frame(g, box, "HARMONICS  (dB, bar 1 = original tone)");
        auto p = plotOf(box); const float lo = -60.f;
        for (float d : { 0.f, -20.f, -40.f, -60.f }) { const float y = p.getBottom() - p.getHeight() * (d - lo) / -lo; g.setColour(col::grid); g.drawHorizontalLine((int) y, p.getX(), p.getRight()); hLabel(g, p, y, String((int) d)); }
        const float bw = p.getWidth() / 12.f; bool any = false;
        for (int k = 0; k < 12; ++k)
        {
            const float db = harm[(size_t) k]; const float h = p.getHeight() * juce::jlimit(0.f, 1.f, (db - lo) / -lo);
            auto b = Rectangle<float>(p.getX() + bw * (float) k + 2.f, p.getBottom() - h, bw - 4.f, h);
            if (k > 0 && db > -45.f) any = true;
            g.setColour(k == 0 ? before() : after()); g.fillRoundedRectangle(b, 2.f);
            g.setColour(col::dim); g.setFont(Font(FontOptions(10.5f))); g.drawText(String(k + 1), (int) (p.getX() + bw * (float) k), (int) p.getBottom() + 2, (int) bw, 13, Justification::centred);
            if (k > 0 && db > -42.f) { g.setColour(col::text); g.setFont(Font(FontOptions(9.5f))); g.drawText(String((int) std::lround(db)), (int) (p.getX() + bw * (float) k) - 2, (int) b.getY() - 12, (int) bw + 4, 11, Justification::centred); }
        }
        if (!any) { g.setColour(col::dim); g.setFont(Font(FontOptions(12.f))); g.drawText("no harmonics added  (raise Drive)", p.toNearestInt(), Justification::centred); }
    }
    void paintSpec(Graphics& g, Rectangle<float> box)
    {
        frame(g, box, "SPECTRUM  (dB)");
        auto p = plotOf(box); float top = -200.f; for (int i = 4; i < 2048; ++i) top = std::max(top, std::max(specIn[(size_t) i], specOut[(size_t) i]));
        const float rng = 70.f;
        for (float d : { 0.f, -20.f, -40.f, -60.f }) { const float y = p.getY() + p.getHeight() * (-d / rng); g.setColour(col::grid); g.drawHorizontalLine((int) y, p.getX(), p.getRight()); hLabel(g, p, y, String((int) d)); }
        freqAxis(g, p);
        auto path = [&](const std::array<float, 2048>& s, bool fill)
        {
            Path pa; bool first = true;
            for (int px = 0; px <= (int) p.getWidth(); px += 2)
            {
                const float f = 20.f * std::pow(1000.f, (float) px / p.getWidth());
                const int bin = juce::jlimit(1, 2047, (int) (f / (kSr * 0.5f) * 2048.f));
                float m = -200.f; for (int b = std::max(1, (int) (bin * 0.93f)); b <= std::min(2047, (int) (bin * 1.07f) + 1); ++b) m = std::max(m, s[(size_t) b]);
                const float y = p.getY() + p.getHeight() * juce::jlimit(0.f, 1.f, (top - m) / rng);
                if (first) { pa.startNewSubPath(p.getX() + (float) px, y); first = false; } else pa.lineTo(p.getX() + (float) px, y);
            }
            if (fill) { pa.lineTo(p.getRight(), p.getBottom()); pa.lineTo(p.getX(), p.getBottom()); pa.closeSubPath(); }
            return pa;
        };
        Graphics::ScopedSaveState ss(g); g.reduceClipRegion(p.toNearestInt());
        g.setColour(before().withAlpha(0.35f)); g.fillPath(path(specIn, true));
        g.setColour(before()); g.strokePath(path(specIn, false), PathStrokeType(1.3f));
        g.setColour(after().withAlpha(0.18f)); g.fillPath(path(specOut, true));
        g.setColour(after()); g.strokePath(path(specOut, false), PathStrokeType(2.2f));
    }
    float responseDb(float f) const   // diferencia salida - entrada en dB, suavizada ~1/3 de octava
    {
        const float binHz = (float) kSr / 4096.f; int lo = std::max(2, (int) (f * 0.84f / binHz)), hi = std::min(2046, (int) (f * 1.19f / binHz) + 1); if (hi < lo) hi = lo;
        double a = 0, b = 0; for (int k = lo; k <= hi; ++k) { a += std::pow(10.0, specIn[(size_t) k] / 10.0); b += std::pow(10.0, specOut[(size_t) k] / 10.0); }
        return (float) (10.0 * std::log10((b + 1e-14) / (a + 1e-14)));
    }
    void paintResp(Graphics& g, Rectangle<float> box)
    {
        frame(g, box, "RESPONSE  (dB per frequency)");
        auto p = plotOf(box); const float rng = 24.f;
        for (float d : { 24.f, 12.f, 0.f, -12.f, -24.f }) { const float y = p.getCentreY() - p.getHeight() * 0.5f * d / rng; g.setColour(d == 0.f ? col::line.brighter(0.4f) : col::grid); g.drawHorizontalLine((int) y, p.getX(), p.getRight()); hLabel(g, p, y, (d > 0 ? "+" : "") + String((int) d)); }
        freqAxis(g, p);
        Path pa, fillP; bool first = true;
        for (int px = 0; px <= (int) p.getWidth(); px += 2)
        {
            const float f = 20.f * std::pow(1000.f, (float) px / p.getWidth());
            const float y = p.getCentreY() - p.getHeight() * 0.5f * juce::jlimit(-rng, rng, responseDb(f)) / rng;
            if (first) { pa.startNewSubPath(p.getX() + (float) px, y); fillP.startNewSubPath(p.getX() + (float) px, p.getCentreY()); first = false; } else pa.lineTo(p.getX() + (float) px, y);
            fillP.lineTo(p.getX() + (float) px, y);
        }
        fillP.lineTo(p.getRight(), p.getCentreY()); fillP.closeSubPath();
        g.setColour(after().withAlpha(0.2f)); g.fillPath(fillP); g.setColour(after()); g.strokePath(pa, PathStrokeType(2.4f));
        const auto& info = hk::fxParams(unit->type);
        if (info.size() > 2)
        {   // punto arrastrable: Cutoff (horizontal) y Res (vertical)
            const float cf = unit->get(1);
            const float x = freqX(cf, p), y = p.getCentreY() - p.getHeight() * 0.5f * juce::jlimit(-rng, rng, responseDb(cf)) / rng;
            g.setColour(Colours::white.withAlpha(0.25f)); g.drawVerticalLine((int) x, p.getY(), p.getBottom());
            g.setColour(after()); g.fillEllipse(x - 7, y - 7, 14, 14); g.setColour(Colours::white); g.drawEllipse(x - 7, y - 7, 14, 14, 1.5f);
            g.setColour(col::dim); g.setFont(Font(FontOptions(11.f))); g.drawText("drag the dot left / right = cutoff", box.toNearestInt().withHeight(20).reduced(8, 0), Justification::centredRight);
        }
    }
    float envDb(float a) const { return Decibels::gainToDecibels(a, -90.f); }
    void paintEnv(Graphics& g, Rectangle<float> box)
    {
        frame(g, box, "LEVEL OVER TIME  (dB)");
        auto p = plotOf(box); const float rng = 48.f; const int cols = (int) envOut.size(); if (cols < 3) return;
        for (float d : { 0.f, -12.f, -24.f, -36.f, -48.f }) { const float y = p.getY() + p.getHeight() * (-d / rng); g.setColour(col::grid); g.drawHorizontalLine((int) y, p.getX(), p.getRight()); hLabel(g, p, y, String((int) d)); }
        g.setColour(col::dim); g.setFont(Font(FontOptions(10.5f)));
        for (int ms = 0; ms <= 1500; ms += 250) { const float x = p.getX() + p.getWidth() * (float) ms / 1500.f; g.setColour(col::grid.withAlpha(0.6f)); g.drawVerticalLine((int) x, p.getY(), p.getBottom()); g.setColour(col::dim); g.drawText(String(ms) + (ms == 0 ? " ms" : ""), (int) x - 2, (int) p.getBottom() + 2, 40, 13, Justification::left); }
        auto mk = [&](const std::vector<float>& e, bool fill)
        {
            Path pa;
            for (int c = 0; c < cols; ++c) { const float x = p.getX() + p.getWidth() * (float) c / (float) (cols - 1), y = p.getY() + p.getHeight() * juce::jlimit(0.f, 1.f, -envDb(e[(size_t) c]) / rng); if (c == 0) pa.startNewSubPath(x, y); else pa.lineTo(x, y); }
            if (fill) { pa.lineTo(p.getRight(), p.getBottom()); pa.lineTo(p.getX(), p.getBottom()); pa.closeSubPath(); }
            return pa;
        };
        g.setColour(before().withAlpha(0.35f)); g.fillPath(mk(envIn, true)); g.setColour(before()); g.strokePath(mk(envIn, false), PathStrokeType(1.3f));
        g.setColour(after().withAlpha(0.18f)); g.fillPath(mk(envOut, true)); g.setColour(after()); g.strokePath(mk(envOut, false), PathStrokeType(2.2f));
    }
    void paintGain(Graphics& g, Rectangle<float> box)
    {
        frame(g, box, "GAIN  (dB)");
        auto p = plotOf(box); const float hi = 12.f, lo = -24.f; const int cols = (int) envOut.size(); if (cols < 3) return;
        auto yOf = [&](float d) { return p.getY() + p.getHeight() * (hi - d) / (hi - lo); };
        for (float d : { 12.f, 0.f, -12.f, -24.f }) { g.setColour(d == 0.f ? col::line.brighter(0.4f) : col::grid); g.drawHorizontalLine((int) yOf(d), p.getX(), p.getRight()); hLabel(g, p, yOf(d), (d > 0 ? "+" : "") + String((int) d)); }
        g.setColour(col::dim); g.setFont(Font(FontOptions(10.5f)));
        for (int ms = 0; ms <= 1500; ms += 500) { const float x = p.getX() + p.getWidth() * (float) ms / 1500.f; g.drawText(String(ms) + (ms == 0 ? " ms" : ""), (int) x - 2, (int) p.getBottom() + 2, 40, 13, Justification::left); }
        Path pa, fp; bool first = true;
        for (int c = 0; c < cols; ++c)
        {
            const float x = p.getX() + p.getWidth() * (float) c / (float) (cols - 1);
            const float gdb = envDb(envIn[(size_t) c]) > -50.f ? juce::jlimit(lo, hi, envDb(envOut[(size_t) c]) - envDb(envIn[(size_t) c])) : 0.f;
            if (first) { pa.startNewSubPath(x, yOf(gdb)); fp.startNewSubPath(x, yOf(0.f)); first = false; } else pa.lineTo(x, yOf(gdb));
            fp.lineTo(x, yOf(gdb));
        }
        fp.lineTo(p.getRight(), yOf(0.f)); fp.closeSubPath();
        g.setColour(after().withAlpha(0.22f)); g.fillPath(fp); g.setColour(after()); g.strokePath(pa, PathStrokeType(2.2f));
    }

    void paint(Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour(col::deep); g.fillRoundedRectangle(r, 6.f);
        g.setColour(col::line); g.drawRoundedRectangle(r.reduced(0.5f), 6.f, 1.f);
        // cabecera: explicacion + leyenda
        g.setColour(col::text.withAlpha(0.9f)); g.setFont(Font(FontOptions(12.5f)));
        g.drawText(caption(), r.toNearestInt().withTrimmedLeft(10).withTrimmedRight(150).withHeight(24), Justification::centredLeft);
        { auto lg = r.toNearestInt().withTrimmedRight(10).withHeight(24).removeFromRight(140); g.setFont(Font(FontOptions(11.5f, Font::bold)));
          g.setColour(before()); g.fillRoundedRectangle((float) lg.getX() + 4.f, (float) lg.getCentreY() - 5.f, 10.f, 10.f, 2.f); g.setColour(col::text); g.drawText("before", lg.getX() + 18, lg.getY(), 50, lg.getHeight(), Justification::centredLeft);
          g.setColour(after()); g.fillRoundedRectangle((float) lg.getX() + 72.f, (float) lg.getCentreY() - 5.f, 10.f, 10.f, 2.f); g.setColour(col::text); g.drawText("after", lg.getX() + 86, lg.getY(), 50, lg.getHeight(), Justification::centredLeft); }
        if (envOut.empty()) return;
        auto pl = plan();
        for (int i = 0; i < (int) pl.size(); ++i)
        {
            const auto box = panelBox(i);
            switch (pl[(size_t) i].first)
            {
                case P_CURVE: paintCurve(g, box); break; case P_WAVE: paintWave(g, box); break; case P_HARM: paintHarm(g, box); break;
                case P_SPEC: paintSpec(g, box); break; case P_RESP: paintResp(g, box); break; case P_ENV: paintEnv(g, box); break; case P_GAIN: paintGain(g, box); break;
            }
        }
    }

    static float norm(const hk::FxParamInfo& i, float v)
    {
        NormalisableRange<double> nr((double) i.mn, (double) i.mx);
        if (i.centre > i.mn && i.centre < i.mx) nr.setSkewForCentre((double) i.centre);
        return (float) nr.convertTo0to1((double) juce::jlimit(i.mn, i.mx, v));
    }
    void dragDot(const MouseEvent& e)
    {
        auto p = responseArea(); if (p.isEmpty()) return;
        const auto& info = hk::fxParams(unit->type);
        juce::ignoreUnused(info);
        const float fx = juce::jlimit(0.f, 1.f, (e.position.x - p.getX()) / p.getWidth());
        unit->set(1, 20.f * std::pow(1000.f, fx));
        if (onEdit) onEdit();
        repaint();
    }
    void mouseDown(const MouseEvent& e) override { if (kind() == K_FILTER && responseArea().expanded(8.f).contains(e.position)) { dragging = true; dragDot(e); } }
    void mouseDrag(const MouseEvent& e) override { if (dragging) dragDot(e); }
    void mouseUp(const MouseEvent&) override { dragging = false; }
    void mouseDoubleClick(const MouseEvent&) override
    {
        if (kind() != K_FILTER) return;
        const auto& info = hk::fxParams(unit->type); unit->set(1, info[1].def); if (onEdit) onEdit(); repaint();
    }
};

// ====================================================================== lista de efectos (reordenable, ilimitada)
struct FxList : Component
{
    HardKickProcessor& proc;
    hk::FxChain::Vec items;
    std::shared_ptr<hk::FxUnit> selected;
    int dragFrom = -1;
    std::function<void()> onSelect, onStructure;
    static constexpr int kRow = 36;

    explicit FxList(HardKickProcessor& p) : proc(p) {}

    int indexOf(const std::shared_ptr<hk::FxUnit>& u) const { for (size_t i = 0; i < items.size(); ++i) if (items[i] == u) return (int) i; return -1; }

    void refresh()
    {
        items = proc.fx.snapshot();
        if (indexOf(selected) < 0) selected = items.empty() ? nullptr : items[0];
        const int h = jmax(kRow * (int) items.size() + 4, 60);
        if (getHeight() != h) setSize(getWidth(), h);
        repaint();
    }

    void paint(Graphics& g) override
    {
        if (items.empty())
        {
            g.setColour(col::dim); g.setFont(12.f);
            g.drawFittedText("Chain is empty.\nUse  + ADD FX  to add as many effects as you want.", getLocalBounds().reduced(10), Justification::centred, 3);
            return;
        }
        for (int i = 0; i < (int) items.size(); ++i)
        {
            auto r = Rectangle<int>(0, i * kRow, getWidth(), kRow).reduced(3, 2);
            const bool isSel = items[(size_t) i] == selected;
            const bool byp = items[(size_t) i]->bypass.load();
            g.setColour(isSel ? col::panel2.brighter(0.08f) : col::panel2); g.fillRoundedRectangle(r.toFloat(), 5.f);
            if (isSel) { g.setColour(col::accent); g.drawRoundedRectangle(r.toFloat().reduced(0.5f), 5.f, 1.5f); }
            g.setColour(byp ? col::dim : col::accent2); g.fillEllipse((float) r.getX() + 8.f, (float) r.getCentreY() - 4.f, 8.f, 8.f);
            g.setColour(byp ? col::dim : col::text); g.setFont(Font(FontOptions(13.f, isSel ? Font::bold : Font::plain)));
            g.drawText(String(i + 1) + ". " + hk::fxName(items[(size_t) i]->type), r.getX() + 22, r.getY(), r.getWidth() - 140, r.getHeight(), Justification::centredLeft);
            g.setColour(col::dim); g.setFont(12.f);
            const char* lbl[] = { "B", "\xe2\x96\xb2", "\xe2\x96\xbc", "\xc3\x97" };
            for (int k = 0; k < 4; ++k)
            {
                auto b = Rectangle<int>(r.getRight() - 112 + k * 28, r.getY() + 5, 26, r.getHeight() - 10);
                g.setColour(k == 0 && byp ? col::accent : col::panel); g.fillRoundedRectangle(b.toFloat(), 4.f);
                g.setColour(k == 0 && byp ? Colours::white : col::dim); g.drawText(String::fromUTF8(lbl[k]), b, Justification::centred);
            }
        }
    }

    void mouseDown(const MouseEvent& e) override
    {
        const int row = e.y / kRow;
        if (row < 0 || row >= (int) items.size()) return;
        const int rx = e.x - (getWidth() - 3 - 112);
        if (rx >= 0)
        {
            const int k = rx / 28;
            auto u = items[(size_t) row];
            if (k == 0) { u->bypass.store(!u->bypass.load()); proc.fx.ensureShadows(); }
            else if (k == 1) proc.fx.move(row, row - 1);
            else if (k == 2) proc.fx.move(row, row + 1);
            else if (k == 3) { proc.fx.remove(row); selected = nullptr; }
            if (k >= 0 && k <= 3) { refresh(); if (onStructure) onStructure(); return; }
        }
        selected = items[(size_t) row]; dragFrom = row;
        repaint(); if (onSelect) onSelect();
    }
    void mouseDrag(const MouseEvent& e) override
    {
        if (dragFrom < 0) return;
        const int target = jlimit(0, (int) items.size() - 1, e.y / kRow);
        if (target != dragFrom) { proc.fx.move(dragFrom, target); dragFrom = target; items = proc.fx.snapshot(); repaint(); }
    }
    void mouseUp(const MouseEvent&) override { dragFrom = -1; }
};

// ====================================================================== página FX
struct FxPage : Component, Timer
{
    HardKickProcessor& proc;
    FxList list;
    Viewport vp;
    std::vector<std::unique_ptr<TextButton>> quick;   // accesos rapidos cuando la cadena esta vacia
    TextButton addBtn { "+ ADD FX" }, saveChainBtn { "SAVE CHAIN..." }, chainsBtn { "CHAINS  v" };
    std::unique_ptr<FileChooser> chainChooser;
    static File chainDir() { return hk::dataDir().getChildFile("FX Chains"); }
    SpectrumView spectrum;
    std::unique_ptr<FxParamsView> params;
    std::unique_ptr<FxViz> viz; std::unique_ptr<TailView> tailView;
    TextButton learnBtn { "LEARN" }, diceBtn { "DICE" }, cmpBtn { "FX OFF" }; TextEditor info;
    Label title;
    int lastRev = -1;
    std::shared_ptr<hk::FxUnit> shown;

    explicit FxPage(HardKickProcessor& p) : proc(p), list(p), spectrum(p)
    {
        addAndMakeVisible(vp); vp.setViewedComponent(&list, false); vp.setScrollBarsShown(true, false);
        addAndMakeVisible(addBtn); addAndMakeVisible(saveChainBtn); addAndMakeVisible(chainsBtn); addAndMakeVisible(spectrum); addAndMakeVisible(title);
        saveChainBtn.onClick = [this]
        {
            auto* w = new AlertWindow("Save FX chain", "Name for this effect chain (it is saved in Documents/GetAKick/FX Chains):", MessageBoxIconType::NoIcon);
            w->addTextEditor("n", "My Chain");
            w->addButton("Save", 1, KeyPress(KeyPress::returnKey)); w->addButton("Cancel", 0, KeyPress(KeyPress::escapeKey));
            Component::SafePointer<FxPage> sp(this);
            w->enterModalState(true, ModalCallbackFunction::create([sp, w](int r)
            {
                if (sp == nullptr || r != 1) return;
                auto name = File::createLegalFileName(w->getTextEditorContents("n").trim()); if (name.isEmpty()) return;
                auto dir = chainDir(); dir.createDirectory();
                auto f = dir.getChildFile(name).withFileExtension("hkfx");
                if (auto xml = sp->proc.fx.toValueTree().createXml()) xml->writeTo(f);
            }), true);
        };
        chainsBtn.onClick = [this]
        {
            PopupMenu m; auto files = chainDir().findChildFiles(File::findFiles, false, "*.hkfx");
            struct Cmp { static int cmp(const File& a, const File& b) { return a.getFileNameWithoutExtension().compareNatural(b.getFileNameWithoutExtension(), false); } };
            std::sort(files.begin(), files.end(), [](const File& a, const File& b) { return Cmp::cmp(a, b) < 0; });
            m.addSectionHeader("Factory chains");
            for (int i = 0; i < (int) factoryChains().size(); ++i) m.addItem(2000 + i, factoryChains()[(size_t) i].name);
            m.addSeparator(); m.addSectionHeader("Your chains");
            for (int i = 0; i < files.size(); ++i) m.addItem(1000 + i, files[i].getFileNameWithoutExtension());
            if (files.isEmpty()) m.addItem(1, "(no saved chains yet)", false);
            m.addSeparator(); m.addItem(2, "Load chain from file..."); m.addItem(3, "Clear chain");
            Component::SafePointer<FxPage> sp(this);
            m.showMenuAsync(PopupMenu::Options().withTargetComponent(&chainsBtn), [sp, files](int r)
            {
                if (sp == nullptr || r == 0) return;
                auto load = [sp](const File& f)
                { if (auto xml = XmlDocument::parse(f)) { sp->proc.fx.fromValueTree(ValueTree::fromXml(*xml)); sp->list.selected = nullptr; sp->list.refresh(); sp->rebuild(); } };
                if (r >= 2000) { sp->loadFactory(r - 2000); }
                else if (r >= 1000) load(files[r - 1000]);
                else if (r == 3) { sp->proc.fx.clear(); sp->list.selected = nullptr; sp->list.refresh(); sp->rebuild(); }
                else if (r == 2)
                {
                    sp->chainChooser = std::make_unique<FileChooser>("Load FX chain", chainDir(), "*.hkfx");
                    sp->chainChooser->launchAsync(FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [sp, load](const FileChooser& fc) { if (sp != nullptr && fc.getResult().existsAsFile()) load(fc.getResult()); });
                }
            });
        };
        addAndMakeVisible(cmpBtn); cmpBtn.setClickingTogglesState(true);
        cmpBtn.setTooltip("Gain match: turns ALL effects off and matches the loudness, so you hear if your FX really improve the kick or just make it louder. Click again to restore. Export always includes the effects.");
        cmpBtn.onClick = [this]
        {
            const float db = proc.setFxCompare(cmpBtn.getToggleState());
            cmpBtn.setButtonText(cmpBtn.getToggleState() ? "FX OFF " + String(db, 1) + " dB" : "FX OFF");
            refreshState();
        };
        addAndMakeVisible(diceBtn); diceBtn.setTooltip("Randomize this effect's parameters (around the current values). Ctrl+Z undoes it.");
        diceBtn.onClick = [this]
        {
            if (shown == nullptr) return;
            Panel::showDiceMenu(&diceBtn, [this](float amt)
            {
                proc.historyTick();
                randomizeShown(amt);
                proc.historyTick();
                if (params) params->refreshAll();
                if (viz) viz->repaint();
                if (tailView) tailView->repaint();
            });
        };
        addAndMakeVisible(learnBtn); learnBtn.setClickingTogglesState(true); learnBtn.setColour(TextButton::buttonOnColourId, col::accent);
        learnBtn.setTooltip("LEARN mode: explains, technically, what this effect does and what each control means");
        learnBtn.onClick = [this] { updateLearn(); resized(); };
        addChildComponent(info); info.setMultiLine(true, true); info.setReadOnly(true); info.setScrollbarsShown(true); info.setFont(Font(FontOptions(14.f)));
        info.setColour(TextEditor::backgroundColourId, col::deep); info.setColour(TextEditor::textColourId, col::text); info.setColour(TextEditor::outlineColourId, col::line);
        info.setColour(TextEditor::highlightColourId, col::accent.withAlpha(0.4f)); info.setIndents(14, 12);
        title.setFont(Font(FontOptions(15.f, Font::bold))); title.setColour(Label::textColourId, col::accent);
        list.onSelect = [this] { rebuild(); };
        list.onStructure = [this] { rebuild(); };
        addBtn.onClick = [this]
        {
            PopupMenu m;
            {
                std::vector<int> all;
                for (int t = 0; t < hk::FX_Count; ++t) if (t != hk::FX_Punch && t != hk::FX_OTT) all.push_back(t);
                std::sort(all.begin(), all.end(), [](int a, int b) { return hk::fxName(a).compareIgnoreCase(hk::fxName(b)) < 0; });
                for (int t : all) m.addItem(t + 1, hk::fxName(t));
            }
            Component::SafePointer<FxPage> sp(this);
            m.showMenuAsync(PopupMenu::Options().withTargetComponent(&addBtn), [sp](int r)
            {
                if (sp == nullptr || r == 0) return;
                auto u = sp->proc.fx.add(r - 1); u->srcMask.store(0);   // un efecto nuevo empieza sin ninguna fuente enlazada
                sp->list.refresh(); sp->list.selected = u; sp->rebuild();
            });
        };
        for (int t : { (int) hk::FX_Dist, (int) hk::FX_Sat, (int) hk::FX_Clip, (int) hk::FX_Comp, (int) hk::FX_EQ, (int) hk::FX_Reverb, (int) hk::FX_Delay, (int) hk::FX_Layer })
        {
            auto b = std::make_unique<TextButton>(hk::fxName(t)); b->setTooltip("Add " + hk::fxName(t) + " to the chain");
            Component::SafePointer<FxPage> sp(this);
            b->onClick = [sp, t] { if (sp == nullptr) return; auto u = sp->proc.fx.add(t); u->srcMask.store(0); sp->list.refresh(); sp->list.selected = u; sp->rebuild(); };
            addChildComponent(*b); quick.push_back(std::move(b));
        }
        startTimerHz(6);
        timerCallback();
    }

    void timerCallback() override
    {
        if (cmpBtn.getToggleState() != proc.fxCompare.load()) { cmpBtn.setToggleState(proc.fxCompare.load(), dontSendNotification); cmpBtn.setButtonText("FX OFF"); }
        const int rev = proc.fx.revision.load();
        if (rev != lastRev) { lastRev = rev; list.refresh(); rebuild(); }
    }

    struct FChain { const char* name; std::vector<std::pair<int, const char*>> fx; };
    static const std::vector<FChain>& factoryChains()
    {
        static const std::vector<FChain> v {
            { "Clean Punchy Kick", { { hk::FX_Comp, "Punch Glue" }, { hk::FX_Shaper, "More Punch" }, { hk::FX_EQ, "Low Cut 30" }, { hk::FX_Util, "Mono Bass" }, { hk::FX_Limiter, "Transparent" } } },
            { "Euphoric Kick + Tail", { { hk::FX_Sat, "Warm Tube" }, { hk::FX_Reverb, "Punch - Euphoric" }, { hk::FX_EQ, "Kick Sub Boost" }, { hk::FX_Clip, "Soft Glue" } } },
            { "Rawstyle Screech", { { hk::FX_MbDist, "Screech Highs" }, { hk::FX_Formant, "Screech Morph" }, { hk::FX_Chroma, "Rawstyle Edge" }, { hk::FX_EQ, "Kick Mid Scoop" }, { hk::FX_Clip, "Loud Hardstyle" } } },
            { "Raw Hardstyle Master", { { hk::FX_Dist, "Hardstyle Raw" }, { hk::FX_EQ, "Kick Mid Scoop" }, { hk::FX_Comp, "Kick Squash" }, { hk::FX_Clip, "Loud Hardstyle" } } },
            { "Wide & Dirty Top", { { hk::FX_Dist, "Gritty Diode" }, { hk::FX_Hyper, "Hyper Wide" }, { hk::FX_Widen, "Mono Bass, Wide Top" }, { hk::FX_Limiter, "Loud" } } } };
        return v;
    }
    void loadFactory(int i)
    {
        proc.fx.clear();
        for (auto& e : factoryChains()[(size_t) i].fx)
        {
            auto u = proc.fx.add(e.first); const auto names = hk::fxPresetNames(e.first);
            for (int k = 0; k < names.size(); ++k) if (names[k] == e.second) hk::fxApplyPreset(*u, k);
        }
        list.selected = nullptr; list.refresh(); rebuild();
    }
    void updateLearn()
    {
        const bool on = learnBtn.getToggleState() && shown != nullptr;
        info.setVisible(on);
        if (on) { info.setText(hk::fxInfo(shown->type), false); info.moveCaretToTop(false); }
        if (params != nullptr) params->setVisible(!on);
    }

    // dado del efecto seleccionado: mueve sus parametros continuos alrededor del valor actual (no toca mezcla ni niveles)
    void randomizeShown(float amount)
    {
        static juce::Random rnd;
        const auto& ps = hk::fxParams(shown->type);
        for (int i = 0; i < (int) ps.size(); ++i)
        {
            const auto& pi = ps[(size_t) i];
            if (pi.kind != 0 || shown->assign[i].load() != 0) continue;
            const juce::String nm = pi.name.toLowerCase();
            if (nm.contains("output") || nm.contains("gain") || nm.contains("mix") || nm.contains("volume") || nm.contains("level") || nm.contains("makeup")) continue;
            const float span = pi.mx - pi.mn; if (span <= 0.f) continue;
            const float v = (shown->get(i) - pi.mn) / span;
            shown->set(i, pi.mn + juce::jlimit(0.f, 1.f, v + (rnd.nextFloat() * 2.f - 1.f) * amount * 0.5f) * span);
        }
    }
    void refreshState() { rebuild(); if (params) params->refreshAll(); }
    void demoSelect(int idx) { list.refresh(); if (idx >= 0 && idx < (int) list.items.size()) { list.selected = list.items[(size_t) idx]; rebuild(); } }

    void rebuild()
    {
        list.refresh();
        if (list.selected == shown && params != nullptr) { list.repaint(); return; }
        shown = list.selected;
        params.reset(); viz.reset(); tailView.reset();
        if (shown != nullptr)
        {
            params = std::make_unique<FxParamsView>(proc, shown);
            addAndMakeVisible(*params);
            if (shown->type == hk::FX_Tail) { tailView = std::make_unique<TailView>(shown); addAndMakeVisible(*tailView); tailView->onEdit = [this] { if (params) params->refreshAll(); }; }
            else if (shown->type != hk::FX_EQ) { viz = std::make_unique<FxViz>(shown); addAndMakeVisible(*viz); viz->onEdit = [this] { if (params) params->refreshAll(); }; }
            title.setText(hk::fxName(shown->type), dontSendNotification);
        }
        else title.setText("", dontSendNotification);
        updateLearn(); resized(); repaint();
    }

    void paint(Graphics& g) override
    {
        auto r = getLocalBounds().reduced(4).withTrimmedLeft(290).toFloat();
        g.setColour(col::panel); g.fillRoundedRectangle(r, 6.f);
        g.setColour(col::line); g.drawRoundedRectangle(r.reduced(0.5f), 6.f, 1.f);
        if (shown == nullptr)
        {
            auto c = r.reduced(20.f);
            g.setColour(col::text); g.setFont(Font(FontOptions(20.f, Font::bold)));
            g.drawText("Build your effects chain", c.withY(c.getCentreY() - 90.f).withHeight(28.f).toNearestInt(), Justification::centred);
            g.setColour(col::dim); g.setFont(Font(FontOptions(13.f)));
            g.drawFittedText("Start with one of these, or use  + ADD FX  for all of them. Effects run from top to bottom: drag them in the list to reorder.\nTip for hardstyle kicks: Distortion, then Clipper, then EQ.", c.withY(c.getCentreY() - 60.f).withHeight(48.f).reduced(40, 0).toNearestInt(), Justification::centred, 3);
        }
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced(4);
        {   // accesos rapidos: 4 x 2, centrados en el panel derecho
            const bool emptyNow = shown == nullptr; auto area = r.withTrimmedLeft(290).reduced(40, 0);
            const int bw = jmin(150, area.getWidth() / 4 - 8), bh = 34; const int x0 = area.getCentreX() - (bw + 8) * 2 + 4, y0 = area.getCentreY() - 10;
            for (size_t i = 0; i < quick.size(); ++i) { quick[i]->setVisible(emptyNow); quick[i]->setBounds(x0 + (int) (i % 4) * (bw + 8), y0 + (int) (i / 4) * (bh + 8), bw, bh); }
        }
        auto left = r.removeFromLeft(280);
        addBtn.setBounds(left.removeFromTop(30).reduced(2, 0));
        { auto row = left.removeFromTop(26).reduced(2, 1); saveChainBtn.setBounds(row.removeFromLeft(row.getWidth() / 2).reduced(0, 0).withTrimmedRight(2)); chainsBtn.setBounds(row.withTrimmedLeft(2)); }
        left.removeFromTop(4);
        vp.setBounds(left);
        list.setSize(vp.getMaximumVisibleWidth(), list.getHeight());
        r.removeFromLeft(10);
        auto inner = r.reduced(8);
        { auto tr = inner.removeFromTop(24); learnBtn.setBounds(tr.removeFromRight(90).reduced(0, 1)); diceBtn.setBounds(tr.removeFromRight(64).reduced(2, 1)); cmpBtn.setBounds(tr.removeFromRight(110).reduced(2, 1)); title.setBounds(tr); }
        const bool isEq = shown != nullptr && shown->type == hk::FX_EQ;
        spectrum.setVisible(false);
        if (viz != nullptr) viz->setBounds(inner.removeFromTop(jmax(160, inner.getHeight() * 45 / 100)).reduced(0, 2));
        if (tailView != nullptr) tailView->setBounds(inner.removeFromTop(jmax(160, inner.getHeight() * 45 / 100)).reduced(0, 2));
        if (params != nullptr) params->setBounds(inner);
        info.setBounds(inner);
    }
};
} // namespace hkui
