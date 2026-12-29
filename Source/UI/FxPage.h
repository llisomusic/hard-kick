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
    TextButton srcBtn[6]; Label srcLbl; TextButton presetBtn { "PRESETS v" }, viewBtn { "VISUAL" }; bool eqVisual = true;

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
            addAndMakeVisible(srcLbl); srcLbl.setText("SOURCES that enter this effect (switch on the ones you want):", dontSendNotification); srcLbl.setColour(Label::textColourId, col::text);
            for (int i = 0; i < 6; ++i)
            {
                auto& b = srcBtn[i]; addAndMakeVisible(b); b.setButtonText(i < 3 ? proc.oscLabel(i) : String(nm[i])); b.setClickingTogglesState(true);
                b.setToggleState(((unit->srcMask.load() >> i) & 1) != 0, dontSendNotification);
                b.setColour(TextButton::buttonOnColourId, col::accent); b.setColour(TextButton::textColourOnId, Colours::white);
                b.setTooltip("Off = this source skips the effect and goes straight to the output (e.g. keep the Transient out of a distortion)");
                b.onClick = [this, i] { int m = unit->srcMask.load(); m = srcBtn[i].getToggleState() ? (m | (1 << i)) : (m & ~(1 << i)); unit->srcMask.store(m & 63); };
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
        envTime.setRange(20.0, 5000.0, 1.0); envTime.setSkewFactorFromMidPoint(400.0); envTime.setValue(unit->envTime.load(), dontSendNotification);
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
            const int n = (int) generic.size();
            const int cols = n <= 6 ? n : (n <= 12 ? (n + 1) / 2 : 6);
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
                    auto* c = generic[(size_t) k];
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


// ====================================================================== visualizacion del efecto (respuesta real + arrastre XY)
struct FxViz : Component, Timer
{
    std::shared_ptr<hk::FxUnit> unit, scratch;
    std::function<void()> onEdit;
    dsp::FFT fft { 12 };
    dsp::WindowingFunction<float> window { 4096, dsp::WindowingFunction<float>::hann };
    static constexpr int kSr = 44100, kLen = kSr + kSr / 2;
    std::vector<float> in, out;
    std::array<float, 2048> specIn {}, specOut {};
    std::vector<float> envIn, envOut;
    std::vector<std::pair<float, float>> transfer;
    float lastHash = -1.f;
    bool dragging = false;

    struct Map { int x, y; };
    static Map mapFor(int t)
    {
        switch (t)
        {
            case hk::FX_Dist: return { 3, 1 }; case hk::FX_Clip: return { 2, 0 }; case hk::FX_Comp: return { 1, 0 }; case hk::FX_Delay: return { 0, 3 };
            case hk::FX_Chorus: case hk::FX_Flanger: case hk::FX_Phaser: return { 0, 1 }; case hk::FX_Filter: return { 1, 2 }; case hk::FX_Reverb: return { 0, 3 };
            case hk::FX_Gate: return { 0, 4 }; case hk::FX_Limiter: return { 0, 1 }; case hk::FX_Trem: return { 0, 3 }; case hk::FX_MS: return { 2, 0 };
            case hk::FX_Ring: return { 0, 2 }; case hk::FX_Hyper: return { 1, 3 }; case hk::FX_Decim: return { 0, 1 }; case hk::FX_Shaper: return { 0, 1 };
            case hk::FX_Util: return { 1, 2 }; case hk::FX_Conv: return { 3, 0 }; case hk::FX_MbDist: return { 1, 3 }; case hk::FX_Pitch: return { 0, 5 };
            case hk::FX_Formant: return { 0, 2 }; case hk::FX_Sat: return { 3, 1 }; case hk::FX_Crush: return { 1, 0 }; case hk::FX_Duck: return { 4, 0 };
            case hk::FX_Widen: return { 0, 2 }; case hk::FX_Chroma: return { 1, 2 }; case hk::FX_Layer: return { 5, 1 }; default: return { -1, -1 };
        }
    }
    static bool hasTransfer(int t) { return t == hk::FX_Dist || t == hk::FX_Clip || t == hk::FX_Sat || t == hk::FX_MbDist || t == hk::FX_Crush || t == hk::FX_Decim || t == hk::FX_Chroma || t == hk::FX_Ring || t == hk::FX_Formant || t == hk::FX_Layer; }

    explicit FxViz(std::shared_ptr<hk::FxUnit> u) : unit(std::move(u))
    {
        in.assign((size_t) kLen, 0.f); out.assign((size_t) kLen, 0.f);
        scratch = hk::FxUnit::create(unit->type);
        // senal de prueba: kick con barrido + ruido, para ver filtros/colores en el espectro
        juce::Random rnd(7); double ph = 0;
        for (int i = 0; i < kLen; ++i)
        {
            const double t = (double) i / kSr;
            ph += 6.283185307 * (45.0 + 105.0 * std::exp(-t * 30.0)) / kSr;
            const float k = (float) ((std::sin(ph) + 0.4 * std::sin(2 * ph) + 0.25 * std::sin(3 * ph)) * std::exp(-t * 4.5));
            const float n = (rnd.nextFloat() * 2.f - 1.f) * (float) (0.22 * std::exp(-t * 2.0));
            in[(size_t) i] = 0.7f * k + n;
        }
        startTimerHz(14);
    }
    ~FxViz() override { stopTimer(); }

    float paramHash() const { float h = 0; for (int i = 0; i < hk::kFxParams; ++i) h += unit->get(i) * (float) (i % 7 + 1) + (float) i * 0.001f * unit->get(i); return h; }

    void recompute()
    {
        scratch = hk::FxUnit::create(unit->type);
        scratch->prepare((double) kSr, 512);
        for (int i = 0; i < hk::kFxParams; ++i) scratch->set(i, unit->get(i));
        scratch->reset();
        std::array<float, 512> L, R;
        for (int s = 0; s < kLen; s += 512)
        {
            const int n = std::min(512, kLen - s);
            for (int i = 0; i < n; ++i) L[(size_t) i] = R[(size_t) i] = in[(size_t) (s + i)];
            hk::FxContext cx; cx.noteTime = (double) s / kSr;
            scratch->process(L.data(), R.data(), n, cx);
            for (int i = 0; i < n; ++i) out[(size_t) (s + i)] = 0.5f * (L[(size_t) i] + R[(size_t) i]);
        }
        auto spec = [this](const std::vector<float>& x, std::array<float, 2048>& dst)
        {
            std::array<float, 8192> b {}; const int off = 200;
            for (int i = 0; i < 4096; ++i) b[(size_t) i] = x[(size_t) (off + i)];
            window.multiplyWithWindowingTable(b.data(), 4096); fft.performFrequencyOnlyForwardTransform(b.data());
            for (int i = 0; i < 2048; ++i) dst[(size_t) i] = Decibels::gainToDecibels(b[(size_t) i] / 512.f, -100.f);
        };
        spec(in, specIn); spec(out, specOut);
        const int cols = 600; envIn.assign((size_t) cols, 0.f); envOut.assign((size_t) cols, 0.f);
        for (int c = 0; c < cols; ++c)
        {
            const int a = (int) ((int64) c * kLen / cols), b = (int) ((int64) (c + 1) * kLen / cols);
            float mi = 0, mo = 0; for (int i = a; i < b; ++i) { mi = std::max(mi, std::abs(in[(size_t) i])); mo = std::max(mo, std::abs(out[(size_t) i])); }
            envIn[(size_t) c] = mi; envOut[(size_t) c] = mo;
        }
        transfer.clear();
        if (hasTransfer(unit->type))
        {
            scratch = hk::FxUnit::create(unit->type); scratch->prepare((double) kSr, 512);
            for (int i = 0; i < hk::kFxParams; ++i) scratch->set(i, unit->get(i));
            scratch->reset();
            std::vector<float> a(4096), b(4096);
            for (int i = 0; i < 4096; ++i) a[(size_t) i] = b[(size_t) i] = (float) i / 4096.f * 1.2f * std::sin(6.283185f * 220.f * (float) i / kSr * 6.f);
            std::vector<float> src = a;
            for (int s = 0; s < 4096; s += 512) { hk::FxContext cx; cx.noteTime = 0.5; scratch->process(a.data() + s, b.data() + s, 512, cx); }
            for (int i = 1024; i < 4096; i += 3) transfer.push_back({ src[(size_t) i], a[(size_t) i] });
        }
        repaint();
    }

    void timerCallback() override { const float h = paramHash(); if (h != lastHash) { lastHash = h; recompute(); } }

    Rectangle<float> plot() const { return getLocalBounds().toFloat().reduced(6.f); }
    Rectangle<float> specArea() const
    {
        auto p = plot(); auto left = hasTransfer(unit->type) ? p.withTrimmedRight(p.getHeight() * 0.62f + 10.f) : p;
        return left.withTrimmedBottom(left.getHeight() * 0.36f);
    }
    Rectangle<float> waveArea() const { auto p = plot(); auto left = hasTransfer(unit->type) ? p.withTrimmedRight(p.getHeight() * 0.62f + 10.f) : p; return left.removeFromBottom(left.getHeight() * 0.32f); }
    Rectangle<float> xferArea() const { auto p = plot(); const float s = p.getHeight() * 0.62f; return Rectangle<float>(p.getRight() - s, p.getY(), s, s).withY(p.getCentreY() - s * 0.5f); }

    static float freqToX(float f, Rectangle<float> r) { return r.getX() + r.getWidth() * std::log(f / 20.f) / std::log(1000.f); }

    void paint(Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour(col::deep); g.fillRoundedRectangle(r, 6.f);
        g.setColour(col::line); g.drawRoundedRectangle(r.reduced(0.5f), 6.f, 1.f);
        // espectro
        auto sa = specArea();
        g.setColour(col::grid);
        for (float f : { 50.f, 100.f, 200.f, 500.f, 1000.f, 2000.f, 5000.f, 10000.f })
        {
            const float x = freqToX(f, sa); g.drawVerticalLine((int) x, sa.getY(), sa.getBottom());
            g.setColour(col::dim); g.setFont(10.f); g.drawText(f >= 1000 ? String((int) (f / 1000)) + "k" : String((int) f), (int) x + 2, (int) sa.getBottom() - 12, 28, 12, Justification::left);
            g.setColour(col::grid);
        }
        auto path = [&](const std::array<float, 2048>& s, bool fill)
        {
            Path p; bool first = true;
            for (int px = 0; px < (int) sa.getWidth(); px += 2)
            {
                const float f = 20.f * std::pow(1000.f, (float) px / sa.getWidth());
                const int bin = juce::jlimit(1, 2047, (int) (f / (kSr * 0.5f) * 2048.f));
                float m = -100.f; for (int b = bin; b <= std::min(2047, bin + std::max(0, (int) (bin * 0.04f))); ++b) m = std::max(m, s[(size_t) b]);
                const float y = sa.getBottom() - sa.getHeight() * juce::jlimit(0.f, 1.f, (m + 100.f) / 95.f);
                if (first) { p.startNewSubPath(sa.getX() + (float) px, y); first = false; } else p.lineTo(sa.getX() + (float) px, y);
            }
            if (fill) { p.lineTo(sa.getRight(), sa.getBottom()); p.lineTo(sa.getX(), sa.getBottom()); p.closeSubPath(); }
            return p;
        };
        g.setColour(col::ink.withAlpha(0.19f)); g.fillPath(path(specIn, true));
        g.setColour(col::accent.withAlpha(0.22f)); g.fillPath(path(specOut, true));
        g.setColour(col::accent); g.strokePath(path(specOut, false), PathStrokeType(1.6f));
        // forma de onda (envolvente)
        auto wa = waveArea();
        g.setColour(col::deep2); g.fillRoundedRectangle(wa, 4.f);
        if (!envOut.empty())
        {
            const float mid = wa.getCentreY(); const float hh = wa.getHeight() * 0.46f; const int cols = (int) envOut.size();
            Path pi, po;
            for (int c = 0; c < cols; ++c) { const float x = wa.getX() + wa.getWidth() * (float) c / cols; pi.addLineSegment(Line<float>(x, mid - envIn[(size_t) c] * hh, x, mid + envIn[(size_t) c] * hh), 0.6f); po.addLineSegment(Line<float>(x, mid - juce::jmin(1.f, envOut[(size_t) c]) * hh, x, mid + juce::jmin(1.f, envOut[(size_t) c]) * hh), 0.6f); }
            g.setColour(col::ink.withAlpha(0.33f)); g.fillPath(pi); g.setColour(col::accent); g.fillPath(po);
        }
        g.setColour(col::dim); g.setFont(10.f); g.drawText("input (grey)  /  output (colour)", wa.toNearestInt().reduced(4, 1), Justification::topRight);
        // curva de transferencia
        if (hasTransfer(unit->type) && !transfer.empty())
        {
            auto xa = xferArea();
            g.setColour(col::deep2); g.fillRoundedRectangle(xa, 4.f);
            g.setColour(col::grid); g.drawLine(xa.getX(), xa.getCentreY(), xa.getRight(), xa.getCentreY()); g.drawLine(xa.getCentreX(), xa.getY(), xa.getCentreX(), xa.getBottom());
            g.setColour(col::dim.withAlpha(0.4f)); g.drawLine(xa.getX(), xa.getBottom(), xa.getRight(), xa.getY());
            Path p; bool first = true;
            std::vector<std::pair<float, float>> pts = transfer; std::sort(pts.begin(), pts.end());
            for (auto& q : pts)
            {
                const float x = xa.getCentreX() + juce::jlimit(-1.f, 1.f, q.first / 1.2f) * xa.getWidth() * 0.5f, y = xa.getCentreY() - juce::jlimit(-1.f, 1.f, q.second / 1.2f) * xa.getHeight() * 0.5f;
                if (first) { p.startNewSubPath(x, y); first = false; } else p.lineTo(x, y);
            }
            g.setColour(col::accent); g.strokePath(p, PathStrokeType(2.f));
            g.setColour(col::dim); g.setFont(10.f); g.drawText("transfer curve", xa.toNearestInt().reduced(4, 2), Justification::topLeft);
        }
        // cursor XY
        const auto m = mapFor(unit->type);
        if (m.x >= 0)
        {
            const auto& info = hk::fxParams(unit->type);
            auto cp = cursorPos(info);
            g.setColour(col::ink.withAlpha(0.2f)); g.drawVerticalLine((int) cp.x, sa.getY(), sa.getBottom()); g.drawHorizontalLine((int) cp.y, sa.getX(), sa.getRight());
            g.setColour(col::accent); g.fillEllipse(cp.x - 7, cp.y - 7, 14, 14); g.setColour(Colours::white); g.drawEllipse(cp.x - 7, cp.y - 7, 14, 14, 1.5f);
            g.setFont(Font(FontOptions(11.f))); g.setColour(col::text);
            g.drawText(info[(size_t) m.x].name + " / " + info[(size_t) m.y].name + "  -  drag the dot", sa.toNearestInt().reduced(6, 2), Justification::topLeft);
        }
    }

    static float norm(const hk::FxParamInfo& i, float v)
    {
        NormalisableRange<double> nr((double) i.mn, (double) i.mx);
        if (i.centre > i.mn && i.centre < i.mx) nr.setSkewForCentre((double) i.centre);
        return (float) nr.convertTo0to1((double) juce::jlimit(i.mn, i.mx, v));
    }
    static float denorm(const hk::FxParamInfo& i, float n)
    {
        NormalisableRange<double> nr((double) i.mn, (double) i.mx);
        if (i.centre > i.mn && i.centre < i.mx) nr.setSkewForCentre((double) i.centre);
        return (float) nr.convertFrom0to1((double) juce::jlimit(0.f, 1.f, n));
    }
    Point<float> cursorPos(const std::vector<hk::FxParamInfo>& info) const
    {
        const auto m = mapFor(unit->type); auto sa = specArea();
        return { sa.getX() + sa.getWidth() * norm(info[(size_t) m.x], unit->get(m.x)), sa.getBottom() - sa.getHeight() * norm(info[(size_t) m.y], unit->get(m.y)) };
    }
    void drag(const MouseEvent& e)
    {
        const auto m = mapFor(unit->type); if (m.x < 0) return;
        const auto& info = hk::fxParams(unit->type); auto sa = specArea();
        const float nx = (e.position.x - sa.getX()) / sa.getWidth(), ny = 1.f - (e.position.y - sa.getY()) / sa.getHeight();
        auto setp = [&](int idx, float n) { const auto& pi = info[(size_t) idx]; float v = denorm(pi, n); if (pi.kind == 1) v = std::round(v); unit->set(idx, v); };
        setp(m.x, nx); setp(m.y, ny);
        if (onEdit) onEdit();
        repaint();
    }
    void mouseDown(const MouseEvent& e) override { if (specArea().contains(e.position)) { dragging = true; drag(e); } }
    void mouseDrag(const MouseEvent& e) override { if (dragging) drag(e); }
    void mouseUp(const MouseEvent&) override { dragging = false; }
    void mouseDoubleClick(const MouseEvent&) override
    {
        const auto m = mapFor(unit->type); if (m.x < 0) return;
        const auto& info = hk::fxParams(unit->type); unit->set(m.x, info[(size_t) m.x].def); unit->set(m.y, info[(size_t) m.y].def); if (onEdit) onEdit(); repaint();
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
            if (k == 0) u->bypass.store(!u->bypass.load());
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
