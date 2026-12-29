#pragma once
#include "Widgets.h"

namespace hkui
{
inline float rawParam(APVTS& a, const String& id) { return *a.getRawParameterValue(id); }

// Envuelve un visual con un boton "+" que abre una version grande (editable) en un popup
struct Expandable : Component
{
    std::function<std::unique_ptr<Component>()> make; std::unique_ptr<Component> inner; TextButton btn { "+" }; int W, H;
    explicit Expandable(std::function<std::unique_ptr<Component>()> f, int bw = 960, int bh = 440) : make(std::move(f)), W(bw), H(bh)
    {
        inner = make(); addAndMakeVisible(*inner); addAndMakeVisible(btn);
        btn.setTooltip("Enlarge"); 
        btn.onClick = [this]
        {
            auto c = make(); c->setSize(W, H);
            CallOutBox::launchAsynchronously(std::move(c), getScreenBounds(), nullptr);
        };
    }
    void resized() override { inner->setBounds(getLocalBounds()); btn.setBounds(getWidth() - 20, 2, 18, 16); }
    // el clic derecho sobre el visual lo gestiona el panel que lo contiene (p. ej. el menu del oscilador)
    void mouseDown(const MouseEvent& e) override { if (e.mods.isPopupMenu()) if (auto* par = getParentComponent()) par->mouseDown(e.getEventRelativeTo(par)); }
};

// ====================================================================== OSC
// escucha cambios de nombre de los osciladores y llama a una funcion de refresco
struct NameSub : ChangeListener
{
    HardKickProcessor& p; std::function<void()> f;
    NameSub(HardKickProcessor& pr, std::function<void()> fn) : p(pr), f(std::move(fn)) { p.namesChanged.addChangeListener(this); }
    ~NameSub() override { p.namesChanged.removeChangeListener(this); }
    void changeListenerCallback(ChangeBroadcaster*) override { if (f) f(); }
};
// dialogo para renombrar un oscilador
inline void renameOscDialog(HardKickProcessor& proc, int i)
{
    auto* w = new AlertWindow("Rename oscillator", "Give it a name that tells what it does (Punch, Body, Click, Screech...). Max 14 characters. Empty = default.", MessageBoxIconType::NoIcon);
    w->addTextEditor("n", proc.oscName[i], "Name");
    w->addButton("OK", 1, KeyPress(KeyPress::returnKey)); w->addButton("Cancel", 0, KeyPress(KeyPress::escapeKey));
    HardKickProcessor* pp = &proc;
    w->enterModalState(true, ModalCallbackFunction::create([pp, i, w](int r) { if (r == 1) pp->setOscName(i, w->getTextEditorContents("n")); }), true);
}

// Forma de onda de la muestra cargada en un oscilador en modo Sampler (con el punto de inicio marcado)
struct SamplePreview : Component, Timer
{
    HardKickProcessor& proc; int o; std::shared_ptr<const hk::SampleData> cur; std::vector<std::pair<float, float>> peaks; float lastStart = -1.f; int lastW = -1;
    SamplePreview(HardKickProcessor& p, int osc) : proc(p), o(osc) { startTimerHz(10); }
    float startParam() const { return rawParam(proc.apvts, "o" + String(o + 1) + "_sstart"); }
    void timerCallback() override
    {
        if (!isShowing()) return;
        std::shared_ptr<const hk::SampleData> now; { const SpinLock::ScopedLockType l(proc.shared.lock); now = proc.shared.samples[o]; }
        const float st = startParam();
        if (now != cur || getWidth() != lastW || st != lastStart) { if (now != cur || getWidth() != lastW) rebuild(now); lastStart = st; repaint(); }
    }
    void rebuild(std::shared_ptr<const hk::SampleData> d)
    {
        cur = d; lastW = getWidth(); peaks.assign((size_t) jmax(1, getWidth() - 4), { 0.f, 0.f });
        if (cur == nullptr || cur->buf.getNumSamples() < 2) return;
        const int n = cur->buf.getNumSamples(), nc = cur->buf.getNumChannels(), w = (int) peaks.size();
        for (int x = 0; x < w; ++x)
        {
            const int a = (int) ((int64) n * x / w), b = jmax(a + 1, (int) ((int64) n * (x + 1) / w)); float mn = 0.f, mx = 0.f;
            const int step = jmax(1, (b - a) / 64);
            for (int i = a; i < b && i < n; i += step) { float v = 0.f; for (int c = 0; c < nc; ++c) v += cur->buf.getSample(c, i); v /= (float) nc; mn = jmin(mn, v); mx = jmax(mx, v); }
            peaks[(size_t) x] = { mn, mx };
        }
    }
    void paint(Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setGradientFill(ColourGradient(col::deep.darker(0.25f), 0.f, r.getY(), col::deep2.darker(0.1f), 0.f, r.getBottom(), false)); g.fillRoundedRectangle(r, 4.f);
        g.setColour(col::line.brighter(0.2f)); g.drawHorizontalLine((int) r.getCentreY(), 2.f, r.getRight() - 2.f);
        if (cur == nullptr || peaks.empty())
        { g.setColour(col::dim); g.setFont(Font(FontOptions(12.f))); g.drawText("Load a sample (.wav / .aif) to see its waveform here", getLocalBounds(), Justification::centred); return; }
        const Colour oc = o == 0 ? col::accent2 : (o == 1 ? Colour(0xff4fe0cc) : Colour(0xffff8ae0));
        const float amp = r.getHeight() * 0.44f, st = startParam(); const int sx = 2 + (int) (st * (float) peaks.size());
        for (size_t x = 0; x < peaks.size(); ++x)
        {
            const bool before = (int) x + 2 < sx; g.setColour(oc.withAlpha(before ? 0.25f : 0.9f));
            g.drawVerticalLine((int) x + 2, r.getCentreY() - peaks[x].second * amp - 0.5f, r.getCentreY() - peaks[x].first * amp + 0.5f);
        }
        g.setColour(Colours::white.withAlpha(0.85f)); g.drawVerticalLine(sx, r.getY() + 2.f, r.getBottom() - 2.f);
        g.setFont(Font(FontOptions(10.f, Font::bold))); g.drawText("START", Rectangle<int>(sx + 3, 2, 50, 12), Justification::left);
        g.setColour(col::dim); g.setFont(Font(FontOptions(10.f)));
        g.drawText(String(cur->buf.getNumSamples() / jmax(1.0, cur->sr), 2) + " s", getLocalBounds().reduced(6, 3), Justification::bottomRight);
    }
};

struct OscPanel : Panel, Timer
{
    HardKickProcessor& proc; int o;
    Toggle *on, *track, *sloop, *strack;
    Combo *mode, *w1m, *w2m, *fmsrc;
    Expandable* wave; ComboBox* waveSel; int lastWaveSel = -999;
    Toggle* pol; Knob* stretch; Combo* dtype; Label dtLbl;
    Knob *pos, *level, *pan, *phase, *rnd, *oct, *semi, *fine, *pe, *uni, *det, *blend, *spread, *w1a, *w2a, *fmratio, *sstart, *sroot, *delay;
    TextButton *load, *clear, *wtLoad, *wtClear, *wtSave, *advBtn;
    Label* sname; SamplePreview* smpPrev = nullptr;
    std::unique_ptr<FileChooser> chooser;
    int lastMode = -1, lastFm = -1, lastW1 = -1, lastW2 = -1; bool adv = false;

    std::unique_ptr<NameSub> nameSub;
    void mouseDoubleClick(const MouseEvent& e) override { if (e.y < 22 && e.x < getWidth() - 30) renameOscDialog(proc, o); }
    // clic derecho en el oscilador: editor de onda (antes pestana WAVE), cambiar nombre y volver al nombre por defecto
    void mouseDown(const MouseEvent& e) override
    {
        if (!e.mods.isPopupMenu()) { Panel::mouseDown(e); return; }
        PopupMenu m; m.addSectionHeader(proc.oscLabel(o));
        m.addItem(1, "Wave editor...  (harmonics, draw, import, save)");
        m.addItem(2, "Rename...");
        m.addItem(3, "Reset name", proc.oscName[o].isNotEmpty());
        SafePointer<OscPanel> sp(this);
        m.showMenuAsync(PopupMenu::Options().withTargetScreenArea(Rectangle<int>(e.getScreenX(), e.getScreenY(), 1, 1)), [sp](int r)
        {
            if (sp == nullptr) return;
            if (r == 1 && sp->proc.openWaveEditor) sp->proc.openWaveEditor(sp->o);
            else if (r == 2) renameOscDialog(sp->proc, sp->o);
            else if (r == 3) sp->proc.setOscName(sp->o, {});
        });
    }
    OscPanel(HardKickProcessor& p, int idx) : Panel(p.oscLabel(idx)), proc(p), o(idx)
    {
        nameSub = std::make_unique<NameSub>(p, [this] { title = proc.oscLabel(o); repaint(); });
        auto& a = p.apvts; const String s = "o" + String(idx + 1) + "_";
        on = &add<Toggle>(a, s + "on", "ON");
        mode = &add<Combo>(a, s + "mode");
        wave = &add<Expandable>([&a, idx, sh = &p.shared] { return std::make_unique<WavePreview>(a, idx, sh); });
        wtLoad = &add<TextButton>("Import WT..."); wtClear = &add<TextButton>("X"); wtSave = &add<TextButton>("Save");
        waveSel = &add<ComboBox>();
        {
            static const char* fn[] = { "Sine", "Triangle", "Saw", "Square", "Soft Sine (Tanh)", "Half Sine", "Pulse 25%", "FM Sine" };
            StringArray names; std::vector<int> ids;
            for (int i = 0; i < 8; ++i) { names.add(fn[i]); ids.push_back(i + 1); }
            for (int k = 0; k < hk::WaveTables::extraNames().size(); ++k) { names.add(hk::WaveTables::extraNames()[k]); ids.push_back(200 + k); }
            waveSel->addItem("Morph (use Position)", 100);
            for (int i : sortedOrder(names)) waveSel->addItem(names[i], ids[(size_t) i]);
            waveSel->setSelectedId(100, dontSendNotification);
            waveSel->onChange = [this]
            {
                const int id = waveSel->getSelectedId();
                if (id >= 200) { proc.loadBuiltinWave(o, id - 200); lastWaveSel = -999; }
                else if (id >= 1 && id <= 8) { proc.clearWavetable(o); proc.setParamReal("o" + String(o + 1) + "_pos", (float) (id - 1) / 7.f); lastWaveSel = -999; }
                else if (id == 100) { proc.clearWavetable(o); lastWaveSel = -999; }
            };
        }
        pos = &add<Knob>(a, s + "pos", "Position");   level = &add<Knob>(a, s + "level", "Level");
        pan = &add<Knob>(a, s + "pan", "Pan");        phase = &add<Knob>(a, s + "phase", "Phase", L"\u00b0");
        rnd = &add<Knob>(a, s + "lock", "Ph Lock", "%");
        oct = &add<Knob>(a, s + "oct", "Octave");     semi = &add<Knob>(a, s + "semi", "Semi");
        fine = &add<Knob>(a, s + "fine", "Fine");     pe = &add<Knob>(a, s + "pe", "Pitch Env");
        track = &add<Toggle>(a, s + "track", "KEY");
        pol = &add<Toggle>(a, s + "pol", "INV"); stretch = &add<Knob>(a, s + "stretch", "PE Stretch"); dtype = &add<Combo>(a, s + "dtype"); dtLbl.setText("DETUNE TYPE", dontSendNotification); dtLbl.setFont(Font(FontOptions(10.f))); dtLbl.setColour(Label::textColourId, col::dim); dtLbl.setInterceptsMouseClicks(false, false); addAndMakeVisible(dtLbl);
        delay = &add<Knob>(a, s + "delay", "Delay", " ms");
        w1m = &add<Combo>(a, s + "w1m"); w1a = &add<Knob>(a, s + "w1a", "Amount");
        w2m = &add<Combo>(a, s + "w2m"); w2a = &add<Knob>(a, s + "w2a", "Amount");
        fmsrc = &add<Combo>(a, s + "fmsrc"); fmratio = &add<Knob>(a, s + "fmratio", "FM Ratio");
        uni = &add<Knob>(a, s + "uni", "Unison");     det = &add<Knob>(a, s + "det", "Detune");
        blend = &add<Knob>(a, s + "blend", "Blend");  spread = &add<Knob>(a, s + "spread", "Stereo");
        sstart = &add<Knob>(a, s + "sstart", "Smp Start"); sroot = &add<Knob>(a, s + "sroot", "Root Note");
        sloop = &add<Toggle>(a, s + "sloop", "LOOP"); strack = &add<Toggle>(a, s + "strack", "PITCH TRACK");
        smpPrev = &add<SamplePreview>(proc, o);
        load = &add<TextButton>("Load sample..."); clear = &add<TextButton>("X");
        advBtn = &add<TextButton>("PITCH ENV / ADVANCED  v"); advBtn->setClickingTogglesState(true);
        advBtn->onClick = [this] { adv = advBtn->getToggleState(); advBtn->setButtonText(adv ? "PITCH ENV / ADVANCED  ^" : "PITCH ENV / ADVANCED  v"); lastMode = -2; timerCallback(); };
        sname = &add<Label>();
        sname->setColour(Label::textColourId, col::accent2); sname->setFont(Font(FontOptions(12.f)));

        load->onClick = [this]
        {
            chooser = std::make_unique<FileChooser>("Load sample", File(), "*.wav;*.aif;*.aiff;*.flac;*.ogg");
            Component::SafePointer<OscPanel> sp(this);
            chooser->launchAsync(FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
                                 [sp](const FileChooser& fc) { if (sp != nullptr && fc.getResult().existsAsFile()) sp->proc.loadSample(sp->o, fc.getResult()); });
        };
        clear->onClick = [this] { proc.clearSample(o); };
        wtLoad->onClick = [this]
        {
            chooser = std::make_unique<FileChooser>("Import wavetable (any WAV: 2048-sample frames, or a single cycle)", HardKickProcessor::wavetablesFolder(), "*.wav;*.aif;*.aiff;*.flac;*.ogg");
            Component::SafePointer<OscPanel> sp(this);
            chooser->launchAsync(FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
                                 [sp](const FileChooser& fc) { if (sp != nullptr && fc.getResult().existsAsFile()) sp->proc.loadWavetable(sp->o, fc.getResult()); });
        };
        wtSave->setTooltip("Save this oscillator's wavetable (including your harmonic edits) as a WAV you can import again or use in Serum / Vital");
        wtSave->onClick = [this]
        {
            chooser = std::make_unique<FileChooser>("Save wavetable as WAV", HardKickProcessor::wavetablesFolder().getChildFile("My Wavetable " + String(o + 1) + ".wav"), "*.wav");
            Component::SafePointer<OscPanel> sp(this);
            chooser->launchAsync(FileBrowserComponent::saveMode | FileBrowserComponent::canSelectFiles | FileBrowserComponent::warnAboutOverwriting,
                                 [sp](const FileChooser& fc) { if (sp != nullptr && fc.getResult() != File()) sp->proc.saveWavetable(sp->o, fc.getResult()); });
        };
        wtClear->onClick = [this] { proc.clearWavetable(o); };
        startTimerHz(10);
        timerCallback();
    }

    void timerCallback() override
    {
        const String s = "o" + String(o + 1) + "_";
        const int m = (int) rawParam(proc.apvts, s + "mode");
        String nm = "No sample loaded";
        { const SpinLock::ScopedLockType l(proc.shared.lock); if (proc.shared.samples[o] != nullptr) nm = proc.shared.samples[o]->name; }
        if (sname->getText() != nm) sname->setText(nm, dontSendNotification);
        String wn = "Import WT...";
        { const SpinLock::ScopedLockType l(proc.shared.lock); if (proc.shared.wts[o] != nullptr && !proc.shared.wtPath[o].startsWith("builtin:")) wn = "WT: " + proc.shared.wts[o]->name; }
        if (wtLoad->getButtonText() != wn) wtLoad->setButtonText(wn);
        const int m1 = (int) rawParam(proc.apvts, s + "w1m"), m2 = (int) rawParam(proc.apvts, s + "w2m");
        const int fmNow = (m1 == hk::W_FM || m2 == hk::W_FM) ? 1 : 0;
        const int w1 = m1 != hk::W_Off ? 1 : 0, w2 = m2 != hk::W_Off ? 1 : 0;
        {   // sincroniza el selector de forma de onda con Position
            const float pv = rawParam(proc.apvts, s + "pos") * 7.f; const int f = (int) std::lround(pv);
            int want = std::abs(pv - (float) f) < 0.04f ? f + 1 : 100;
            bool userWt = false; String path; { const SpinLock::ScopedLockType l(proc.shared.lock); path = proc.shared.wtPath[o]; userWt = proc.shared.wts[o] != nullptr; }
            if (path.startsWith("builtin:")) { want = 200 + path.fromFirstOccurrenceOf(":", false, false).getIntValue(); userWt = false; }
            waveSel->setEnabled(!userWt);
            if (want != lastWaveSel) { lastWaveSel = want; waveSel->setSelectedId(want, dontSendNotification); }
        }
        if (m != lastMode || fmNow != lastFm || w1 != lastW1 || w2 != lastW2)
        {
            lastMode = m; lastFm = fmNow; lastW1 = w1; lastW2 = w2;
            const bool smp = m == 1;
            for (auto* c : std::vector<Component*> { pos, uni, det, w1m, w2m, wave, waveSel }) c->setVisible(!smp);
            for (auto* c : std::vector<Component*> { wtLoad, wtClear, wtSave }) c->setVisible(!smp && adv);
            for (auto* c : std::vector<Component*> { pan, level, oct, semi, fine }) c->setVisible(true);
            for (auto* c : std::vector<Component*> { phase, rnd, pe, stretch, blend, spread, delay, track, dtype, &dtLbl }) c->setVisible(!smp && adv);
            pe->setVisible(adv || smp); track->setVisible(smp || adv); delay->setVisible(adv || smp);
            advBtn->setVisible(!smp);
            w1a->setVisible(!smp && w1 == 1); w2a->setVisible(!smp && w2 == 1);
            for (auto* c : std::vector<Component*> { fmsrc, fmratio }) c->setVisible(!smp && fmNow == 1);
            for (auto* c : std::vector<Component*> { sstart, sroot, sloop, strack, load, clear, sname, smpPrev }) c->setVisible(smp);
            resized();
        }
    }

    void resized() override
    {
        auto r = body();
        auto top = r.removeFromTop(24);
        on->setBounds(top.removeFromLeft(28).reduced(1)); pol->setBounds(top.removeFromLeft(42).reduced(1));
        const bool smp = lastMode == 1;
        // como en Serum: el selector de forma de onda va arriba (la barra de abajo desaparece y la pantalla gana altura); el modo (Wavetable/Sampler) queda a la derecha
        if (smp) mode->setBounds(top.reduced(1)); else { mode->setBounds(top.removeFromRight(92).reduced(1)); waveSel->setBounds(top.reduced(1)); }
        int kh = jlimit(46, 62, r.getHeight() / 5);
        if (!smp)
        {
            // en ventanas pequenas los knobs se encogen para que la forma de onda siempre tenga sitio (minimo ~36 px + barra de 20)
            const int fixedRows = 22 + 22 + (adv ? 0 : 0) + (lastFm == 1 ? 0 : 0);
            const int khFit = (r.getHeight() - fixedRows - 56 - (adv ? 0 : 0)) / 2;
            kh = jlimit(40, kh, khFit);
            // de abajo hacia arriba: ADV, warp, FM, filas de knobs; el resto es para la forma de onda
            if (adv)
            {
                auto a2 = r.removeFromBottom(kh * 2 + 24 + 22);
                { auto br = a2.removeFromTop(22).reduced(2, 0); wtLoad->setBounds(br.removeFromLeft(br.getWidth() * 60 / 100).reduced(1, 0)); wtSave->setBounds(br.removeFromLeft(br.getWidth() * 65 / 100).reduced(1, 0)); wtClear->setBounds(br.reduced(1, 0)); }
                { auto dr = a2.removeFromTop(22).reduced(2, 0); dtLbl.setBounds(dr.removeFromLeft(78)); dtype->setBounds(dr); }
                grid(a2, 4, { pe, stretch, phase, rnd, blend, spread, delay, track }, 2);
            }
            advBtn->setBounds(r.removeFromBottom(22).reduced(2, 1));
            const bool fmOn = lastFm == 1;
            if (fmOn)
            {
                auto f = r.removeFromBottom(kh);
                fmsrc->setBounds(f.removeFromLeft(f.getWidth() / 2).reduced(3, (f.getHeight() - 22) / 2));
                fmratio->setBounds(f.reduced(2));
            }
            {
                const bool anyW = lastW1 == 1 || lastW2 == 1;
                auto w = r.removeFromBottom(22 + (anyW ? kh - 6 : 0));
                auto l = w.removeFromLeft(w.getWidth() / 2), rr = w;
                auto cell = [&](Rectangle<int> c, Combo* cb, Knob* k, bool on_)
                { cb->setBounds(c.removeFromTop(22).reduced(2, 0)); if (on_) k->setBounds(c.reduced(2)); };
                cell(l, w1m, w1a, lastW1 == 1); cell(rr, w2m, w2a, lastW2 == 1);
            }
            auto b = r.removeFromBottom(kh);  grid(b, 4, { oct, semi, fine, level }, 2);
            auto a = r.removeFromBottom(kh);  grid(a, 4, { pos, uni, det, pan }, 2);
            auto mid = r.reduced(2);
            wave->setBounds(mid);
        }
        else
        {
            auto mid = r.removeFromTop(30).reduced(2);
            { auto m2 = mid; clear->setBounds(m2.removeFromRight(26)); load->setBounds(m2.removeFromRight(100).reduced(2, 0)); sname->setBounds(m2); }
            auto t = r.removeFromBottom(28).reduced(2);
            sloop->setBounds(t.removeFromLeft(t.getWidth() / 3).reduced(2, 2)); strack->setBounds(t.removeFromLeft(t.getWidth() / 2).reduced(2, 2)); track->setBounds(t.reduced(2, 2));
            const int skh = jlimit(40, 62, (r.getHeight() - 50) / 2);   // la forma de onda de la muestra se queda con lo que sobra (minimo ~50 px)
            grid(r.removeFromBottom(skh), 5, { oct, semi, fine, pe, delay }, 2);
            grid(r.removeFromBottom(skh), 4, { sstart, level, pan, sroot }, 2);
            smpPrev->setBounds(r.reduced(2)); smpPrev->setVisible(lastMode == 1 && r.getHeight() >= 36);
        }
    }
};

// ====================================================================== Noise / Transient / Sub
struct NoisePanel : Panel
{
    Toggle* on; Combo* type; std::vector<Component*> knobs; Expandable* prev;
    explicit NoisePanel(HardKickProcessor& p) : Panel("NOISE")
    {
        auto& a = p.apvts; prev = &add<Expandable>([&a] { return std::make_unique<NoisePreview>(a); });
        on = &add<Toggle>(a, "n_on", "ON"); type = &add<Combo>(a, "n_type");
        knobs = { &add<Knob>(a, "n_level", "Level"), &add<Knob>(a, "n_att", "Attack", " ms"), &add<Knob>(a, "n_dec", "Decay", " ms"),
                  &add<Knob>(a, "n_hp", "HP", " Hz"), &add<Knob>(a, "n_lp", "LP", " Hz"), &add<Knob>(a, "n_width", "Stereo") };
    }
    void resized() override
    {
        auto r = body(); auto top = r.removeFromTop(24);
        on->setBounds(top.removeFromLeft(28).reduced(1)); type->setBounds(top.reduced(1));
        auto kn = r.removeFromBottom(jlimit(84, 110, r.getHeight() / 3));
        prev->setBounds(r.reduced(1, 2));
        grid(kn, 3, knobs, 2);
    }
};

struct TransientPanel : Panel, Timer
{
    HardKickProcessor& proc; int shownType = -1;
    Toggle* on; Combo* type; TextButton *load, *clear; Label* sname; std::vector<Component*> knobs; Expandable* prev = nullptr;
    std::unique_ptr<FileChooser> chooser;
    explicit TransientPanel(HardKickProcessor& p) : Panel("TRANSIENT"), proc(p)
    {
        auto& a = p.apvts;
        on = &add<Toggle>(a, "t_on", "ON"); type = &add<Combo>(a, "t_type");
        prev = &add<Expandable>([&a, sh = &p.shared] { return std::make_unique<TransientPreview>(a, sh); });
        knobs = { &add<Knob>(a, "t_level", "Level"), &add<Knob>(a, "t_freq", "Freq", " Hz"), &add<Knob>(a, "t_dec", "Decay", " ms"),
                  &add<Knob>(a, "t_pan", "Pan"), &add<Knob>(a, "t_sstart", "Smp Start"),
                  &add<Knob>(a, "t_drive", "Drive"), &add<Knob>(a, "t_lc", "Low Cut", " Hz"), &add<Knob>(a, "t_att", "Attack", " ms"), &add<Toggle>(a, "t_mono", "MONO") };
        load = &add<TextButton>("Sample..."); clear = &add<TextButton>("X");
        sname = &add<Label>(); sname->setColour(Label::textColourId, col::accent2); sname->setFont(Font(FontOptions(11.f)));
        load->onClick = [this]
        {
            chooser = std::make_unique<FileChooser>("Load transient sample", File(), "*.wav;*.aif;*.aiff;*.flac;*.ogg");
            Component::SafePointer<TransientPanel> sp(this);
            chooser->launchAsync(FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
                                 [sp](const FileChooser& fc) { if (sp != nullptr && fc.getResult().existsAsFile()) { sp->proc.loadSample(3, fc.getResult()); sp->refreshName(); } });
        };
        clear->onClick = [this] { proc.clearSample(3); refreshName(); };
        refreshName(); startTimerHz(8);
    }
    void timerCallback() override { const int t = (int) std::lround(*proc.apvts.getRawParameterValue("t_type")); if (t != shownType) { shownType = t; resized(); } }   // la fila de "Sample..." solo aparece con el tipo Sample: el grafico gana altura
    void refreshName()
    {
        String nm = "-";
        { const SpinLock::ScopedLockType l(proc.shared.lock); if (proc.shared.samples[3] != nullptr) nm = proc.shared.samples[3]->name; }
        sname->setText(nm, dontSendNotification);
    }
    void resized() override
    {
        auto r = body(); auto top = r.removeFromTop(24);
        on->setBounds(top.removeFromLeft(28).reduced(1)); type->setBounds(top.reduced(1));
        const bool smp = shownType == 4;
        load->setVisible(smp); clear->setVisible(smp); sname->setVisible(smp);
        if (smp) { auto bot = r.removeFromBottom(24); clear->setBounds(bot.removeFromRight(26)); load->setBounds(bot.removeFromRight(80).reduced(2, 0)); sname->setBounds(bot); }
        auto kn = r.removeFromBottom(jlimit(88, 140, r.getHeight() / 2));
        prev->setBounds(r.reduced(1, 2));
        grid(kn, 5, knobs, 2);
    }
};

struct SubPanel : Panel
{
    Toggle* on; Combo* wave; std::vector<Component*> knobs; Expandable* prev;
    explicit SubPanel(HardKickProcessor& p) : Panel("SUB")
    {
        auto& a = p.apvts; prev = &add<Expandable>([&a] { return std::make_unique<SubPreview>(a); });
        on = &add<Toggle>(a, "s_on", "ON"); wave = &add<Combo>(a, "s_wave");
        knobs = { &add<Knob>(a, "s_level", "Level"), &add<Knob>(a, "s_oct", "Octave"), &add<Knob>(a, "s_phase", "Phase", L"\u00b0"), &add<Knob>(a, "s_lock", "Ph Lock", "%"),
                  &add<Knob>(a, "s_dec", "Decay", " ms"), &add<Knob>(a, "s_pe", "Pitch Env") };
    }
    void resized() override
    {
        auto r = body(); auto top = r.removeFromTop(24);
        on->setBounds(top.removeFromLeft(28).reduced(1)); wave->setBounds(top.reduced(1));
        auto kn = r.removeFromBottom(jlimit(100, 140, r.getHeight() / 2));
        prev->setBounds(r.reduced(1, 2));
        grid(kn, 3, knobs, 2);
    }
};

// ====================================================================== ENV
// ------------------------------------------------------------------------ asa de arrastre: arrastra una fuente sobre un knob
struct DragHandle : Component, Timer
{
    HardKickProcessor& proc; int src; String text;
    DragHandle(HardKickProcessor& p, int s, const String& t = {}) : proc(p), src(s), text(t)
    { setMouseCursor(MouseCursor::DraggingHandCursor); startTimerHz(20); }
    void timerCallback() override { if (isShowing()) repaint(); }
    void draw(Graphics& g, Rectangle<float> r, bool live) const
    {
        const auto cl = srcColour(src);
        const float v = live ? jlimit(-1.f, 1.f, proc.shared.liveSrc[src].load(std::memory_order_relaxed)) : 0.f;
        if (text.isEmpty())
        {
            const float d = jmin(r.getWidth(), r.getHeight()) - 2.f; auto c = Rectangle<float>(d, d).withCentre(r.getCentre());
            g.setColour(cl.withAlpha(0.25f)); g.fillEllipse(c);
            g.setColour(cl.withAlpha(0.85f)); g.fillEllipse(c.reduced(d * (0.5f - 0.5f * std::abs(v))));
            g.setColour(cl); g.drawEllipse(c, 1.5f);
        }
        else
        {
            g.setColour(cl.withAlpha(0.3f)); g.fillRoundedRectangle(r, 4.f);
            g.setColour(cl.withAlpha(0.6f)); g.fillRoundedRectangle(r.withTrimmedRight(r.getWidth() * (1.f - 0.5f - 0.5f * v)), 4.f);
            g.setColour(cl); g.drawRoundedRectangle(r, 4.f, 1.2f);
            g.setColour(col::text); g.setFont(Font(FontOptions(11.f, Font::bold))); g.drawText(text, r.toNearestInt(), Justification::centred);
        }
    }
    void paint(Graphics& g) override { draw(g, getLocalBounds().toFloat().reduced(1.f), true); }
    void mouseDrag(const MouseEvent& e) override
    {
        if (e.getDistanceFromDragStart() < 4) return;
        if (auto* c = DragAndDropContainer::findParentDragContainerFor(this))
            if (!c->isDragAndDropActive())
            {
                Image img(Image::ARGB, jmax(18, getWidth()), jmax(18, getHeight()), true); Graphics g(img);
                draw(g, Rectangle<float>(0.f, 0.f, (float) img.getWidth(), (float) img.getHeight()).reduced(1.f), false);
                c->startDragging("mod:" + String(src), this, ScaledImage(img), true);
            }
    }
};

struct EnvPanel : Panel
{
    Expandable* prev; std::vector<Component*> knobs; bool compact = false; std::unique_ptr<DragHandle> handle;
    void addHandle(HardKickProcessor& p, int src) { handle = std::make_unique<DragHandle>(p, src); addAndMakeVisible(*handle); resized(); }
    EnvPanel(HardKickProcessor& p, const String& title, const StringArray& ids, bool big, bool compactMode = false) : Panel(title), compact(compactMode)
    {
        auto& a = p.apvts;
        prev = &add<Expandable>([&a, ids] { return std::make_unique<EnvPreview>(a, ids); });
        const char* names[] = { "Attack", "Hold", "Decay", "Sustain", "Release", "Curve" };
        const char* suf[] = { " ms", " ms", " ms", "", " ms", "" };
        for (int i = 0; i < 6; ++i) knobs.push_back(&add<Knob>(a, ids[i], names[i], suf[i]));
        (void) big;
    }
    void resized() override
    {
        if (handle != nullptr) handle->setBounds(getWidth() - 22, 2, 16, 16);
        auto r = body();
        { auto kn = r.removeFromBottom(jlimit(100, 150, (int) (r.getHeight() * (compact ? 0.62f : 0.5f)))); prev->setBounds(r.reduced(2)); grid(kn, 3, knobs, 2); }
    }
};

struct PitchEnvPanel : Panel
{
    CurveEditor* curve; Toggle* on; Knob *amt, *time;
    PitchEnvPanel(HardKickProcessor& p) : Panel("PITCH ENVELOPE  (double-click: add/remove point, drag square: curvature)")
    {
        auto& a = p.apvts;
        on = &add<Toggle>(a, "pe_on", "ON");
        amt = &add<Knob>(a, "pe_amt", "Amount", " st");
        time = &add<Knob>(a, "pe_time", "Time", " ms");
        curve = &add<CurveEditor>(&p.shared.pitchCurve);
        auto* tp = a.getRawParameterValue("pe_time"); auto* ap = a.getRawParameterValue("pe_amt"); auto* rp = a.getRawParameterValue("g_root");
        curve->xLabel = [tp](float v) { return String((int) std::lround(v * tp->load())) + " ms"; };
        curve->yLabel = [ap, rp](float v)
        {
            const double hz = MidiMessage::getMidiNoteInHertz((int) rp->load()) * std::pow(2.0, (double) ap->load() * (double) v / 12.0);
            return String((int) std::lround(hz)) + " Hz";
        };
    }
    void resized() override
    {
        auto r = body();
        auto side = r.removeFromLeft(110);
        on->setBounds(side.removeFromTop(28).reduced(2, 2));
        amt->setBounds(side.removeFromTop(side.getHeight() / 2)); time->setBounds(side);
        curve->setBounds(r.reduced(2));
    }
};

struct GlobalPanel : Panel
{
    std::vector<Component*> items;
    explicit GlobalPanel(HardKickProcessor& p) : Panel("VOICE")
    {
        auto& a = p.apvts;
        items = { &add<Toggle>(a, "g_mono", "MONO"), &add<Toggle>(a, "g_oneshot", "ONE-SHOT"), &add<Toggle>(a, "g_keytrack", "KEY TRACK"), &add<Toggle>(a, "g_samehit", "SAME HIT"),
                  &add<Knob>(a, "g_root", "Fixed Note"), &add<Knob>(a, "g_tune", "Tune", " st"), &add<Knob>(a, "g_velsens", "Vel Sens"), &add<Knob>(a, "g_glide", "Glide", " ms"), &add<Toggle>(a, "g_legato", "LEGATO") };
        if (auto* b = dynamic_cast<Button*>(items[8])) b->setTooltip("Legato: in MONO mode, a note played while another is still sounding does NOT restart the envelopes: only the pitch changes (combine with Glide for slides).");
        if (auto* tc = dynamic_cast<SettableTooltipClient*>(items[7])) tc->setTooltip("Glide (portamento): in MONO + KEY TRACK mode, the pitch slides from the previous note to the new one. 0 = off.");
        if (auto* b = dynamic_cast<Button*>(items[3])) b->setTooltip("Same Hit: noise, clap/hat transients and random phases sound IDENTICAL on every hit, so what you hear is what you export. Turn off for natural variation.");
    }
    void resized() override
    {
        auto r = body();
        auto t = r.removeFromTop(56);   // 2x2 interruptores para dejar sitio a los knobs
        const size_t tg[6] = { 0, 1, 2, 3, 8, 99 };   // 3 interruptores por fila
        for (int row = 0; row < 2; ++row) { auto tr = t.removeFromTop(28); const int tw3 = tr.getWidth() / 3; for (int c = 0; c < 3; ++c) { const size_t ix = tg[(size_t) row * 3 + (size_t) c]; auto cell = c == 2 ? tr : tr.removeFromLeft(tw3); if (ix < items.size()) items[ix]->setBounds(cell.reduced(2, 2)); } }
        grid(r, 4, { items[4], items[5], items[6], items[7] }, 2);
    }
};

// Un envolvente grande (editor con nodos + knobs) para la pestana ENV
struct EnvSet : Panel
{
    std::unique_ptr<EnvEditor> editor; std::vector<Component*> knobs; std::unique_ptr<DragHandle> handle;
    HardKickProcessor& proc; StringArray ids; TextButton presetBtn { "PRESETS v" }; Combo* lenCombo = nullptr;
    bool compact = false;
    struct EP { const char* name; int len; float a, h, d, s, r, c; };
    static const std::vector<EP>& presets()
    {
        static const std::vector<EP> v {
            { "Duck - Sidechain 1 beat", 1, 400, 0, 1, 1, 50, -0.3f }, { "Duck - Sidechain 2 beats", 2, 400, 0, 1, 1, 50, -0.3f }, { "Duck - Sidechain 1 bar", 3, 400, 0, 1, 1, 50, -0.3f },
            { "Gate 100 ms", 0, 0.5f, 100, 2, 0, 5, 0.f }, { "Init (decay)", 0, 0.5f, 0, 420, 0, 60, -0.45f }, { "Long Decay", 0, 0.5f, 0, 1500, 0, 100, -0.4f },
            { "Pad Swell", 0, 600, 0, 1, 1, 800, 0.f }, { "Pluck", 0, 0.5f, 0, 180, 0, 40, -0.6f },
            { "Reverse Swell - 1 bar", 3, 950, 0, 1, 1, 30, 0.f }, { "Reverse Swell - 2 bars", 4, 950, 0, 1, 1, 30, 0.f }, { "Reverse Swell - 4 bars", 5, 950, 0, 1, 1, 30, 0.f },
            { "Reverse Swell - 8 bars", 6, 950, 0, 1, 1, 30, 0.f }, { "Reverse Swell - 300 ms", 0, 300, 0, 1, 1, 20, 0.f }, { "Short Punch", 0, 0.5f, 0, 90, 0, 30, -0.5f } };
        return v;
    }
    EnvSet(HardKickProcessor& p, const String& title, const StringArray& idList, int src, Colour c, bool compactMode = false) : Panel(title), proc(p), ids(idList), compact(compactMode)
    {
        editor = std::make_unique<EnvEditor>(p.apvts, ids); editor->colour = c; addAndMakeVisible(*editor);
        const char* names[] = { "Attack", "Hold", "Decay", "Sustain", "Release", "Curve" };
        for (int i = 0; i < 6; ++i) knobs.push_back(&add<Knob>(p.apvts, ids[i], names[i], ""));
        handle = std::make_unique<DragHandle>(p, src); addAndMakeVisible(*handle); accent = c;
        if (ids.size() > 6)
        {
            lenCombo = &add<Combo>(p.apvts, ids[6]); lenCombo->setTooltip("Envelope length: Free = milliseconds. Bars/beats follow the host tempo (1000 = the whole length)");
        }
    }
    void apply(const EP& e)
    {
        auto S = [this](int i, float real) { if (auto* pr = proc.apvts.getParameter(ids[i])) { pr->beginChangeGesture(); pr->setValueNotifyingHost(pr->convertTo0to1(real)); pr->endChangeGesture(); } };
        S(6, (float) e.len); S(0, e.a); S(1, e.h); S(2, e.d); S(3, e.s); S(4, e.r); S(5, e.c);
    }
    void resized() override
    {
        handle->setBounds(getWidth() - 24, 2, 16, 16); handle->setVisible(!compact);
        auto r = body();
        if (lenCombo != nullptr) { auto top = r.removeFromTop(24); lenCombo->setBounds(top.removeFromLeft(130).reduced(1)); r.removeFromTop(2); }
        auto kn = r.removeFromBottom(compact ? 64 : jlimit(90, 120, r.getHeight() / 4));
        editor->setBounds(r.reduced(2)); grid(kn, 6, knobs, 1);
    }
};

// Pestana ENV (estilo Serum): AMP / ENV 1-3 en pestanas con editor grande; a la derecha el pitch y la voz
struct EnvPage : Component
{
    PitchEnvPanel pitch; GlobalPanel global;
    std::vector<std::unique_ptr<EnvSet>> sets; TextButton tabs[4]; int cur = 0;
    explicit EnvPage(HardKickProcessor& p) : pitch(p), global(p)
    {
        const char* ti[] = { "AMP ENVELOPE", "ENV 1", "ENV 2", "ENV 3" };
        const StringArray ids[] = { { "a_att", "a_hold", "a_dec", "a_sus", "a_rel", "a_curve", "a_len" }, { "e1_a", "e1_h", "e1_d", "e1_s", "e1_r", "e1_curve", "e1_len" },
                                    { "e2_a", "e2_h", "e2_d", "e2_s", "e2_r", "e2_curve", "e2_len" }, { "e3_a", "e3_h", "e3_d", "e3_s", "e3_r", "e3_curve", "e3_len" } };
        const int srcs[] = { hk::S_AmpEnv, hk::S_Env1, hk::S_Env1 + 1, hk::S_Env1 + 2 };
        for (int i = 0; i < 4; ++i)
        {
            sets.push_back(std::make_unique<EnvSet>(p, ti[i], ids[i], srcs[i], srcColour(srcs[i]))); addChildComponent(*sets.back());
            tabs[i].setButtonText(i == 0 ? "AMP" : "ENV " + String(i)); tabs[i].setClickingTogglesState(true); tabs[i].setRadioGroupId(5151);
            tabs[i].onClick = [this, i] { cur = i; for (int k = 0; k < 4; ++k) sets[(size_t) k]->setVisible(k == i); };
            addAndMakeVisible(tabs[i]);
        }
        tabs[0].setToggleState(true, dontSendNotification); sets[0]->setVisible(true);
        addAndMakeVisible(pitch); addAndMakeVisible(global);
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced(4);
        auto right = r.removeFromRight((int) (r.getWidth() * 0.34f));
        pitch.setBounds(right.removeFromTop((int) (right.getHeight() * 0.62f)).reduced(3)); global.setBounds(right.reduced(3));
        auto tb = r.removeFromTop(28); for (int i = 0; i < 4; ++i) tabs[i].setBounds(tb.removeFromLeft(90).reduced(3, 2));
        for (auto& s : sets) s->setBounds(r.reduced(3));
    }
};

// ====================================================================== FILTER
struct FilterPanel : Panel
{
    Toggle* on; Combo* type; FilterResponse* resp; std::vector<Component*> knobs, srcs; bool compact; std::unique_ptr<NameSub> nameSub;
    FilterPanel(HardKickProcessor& p, int f, bool compactMode = false) : Panel("FILTER " + String(f)), compact(compactMode)
    {
        auto& a = p.apvts; const String s = "f" + String(f) + "_";
        on = &add<Toggle>(a, s + "on", "ON"); type = &add<Combo>(a, s + "type");
        resp = &add<FilterResponse>(a, s);
        knobs = { &add<Knob>(a, s + "cut", "Cutoff", " Hz"), &add<Knob>(a, s + "res", "Resonance"), &add<Knob>(a, s + "drive", "Drive"),
                  &add<Knob>(a, s + "mix", "Mix") };
        if (!compact) knobs.push_back(&add<Knob>(a, s + "ktrack", "Key Track"));
        const char* ids[] = { "o1", "o2", "o3", "n", "t", "s" }; const char* nm[] = { "OSC 1", "OSC 2", "OSC 3", "NOISE", "TRANS", "SUB" };
        static const uint32 srcCol[6] = { 0xff9b7bff, 0xff4fe0cc, 0xffff8ae0, 0xffc8d0e0, 0xffffc857, 0xff6fb4ff };   // mismo color que cada oscilador en las pantallas
        for (int i = 0; i < 6; ++i) { auto* t = &add<Toggle>(a, s + "src_" + ids[i], i < 3 ? p.oscLabel(i) : String(nm[i])); t->getProperties().set("onCol", (int64) srcCol[i]); srcs.push_back(t); }
        nameSub = std::make_unique<NameSub>(p, [this, &p] { for (int i = 0; i < 3; ++i) if (auto* b = dynamic_cast<Button*>(srcs[(size_t) i])) b->setButtonText(p.oscLabel(i)); });
    }
    void resized() override
    {
        auto r = body(); auto top = r.removeFromTop(compact ? 24 : 26);
        on->setBounds(top.removeFromLeft(28).reduced(1)); type->setBounds(top.reduced(1));
        auto src = r.removeFromBottom(compact ? 22 : 30);   // 6 fuentes en UNA fila (antes 2 filas de 3 = 52 px): asi el grafico del filtro tiene altura de sobra en MAIN
        grid(src, 6, srcs, 2);
        auto kn = r.removeFromBottom(compact ? jlimit(46, 72, (int) (r.getHeight() * 0.36f)) : 90);
        grid(kn, (int) knobs.size(), knobs, 2);
        resp->setBounds(r.reduced(2));
    }
};

// Seccion de filtros para la pestana MAIN (dos filtros + ruteo)
struct FilterSection : Panel
{
    FilterPanel f1, f2; Combo* route;
    explicit FilterSection(HardKickProcessor& p) : Panel("FILTERS  (route any sound to either filter)"), f1(p, 1, true), f2(p, 2, true)
    {
        addAndMakeVisible(f1); addAndMakeVisible(f2); route = &add<Combo>(p.apvts, "f_route");
    }
    void resized() override
    {
        auto r = body();
        route->setBounds(getWidth() - 130, 1, 120, 18);
        const int w = r.getWidth() / 2;
        f1.setBounds(Rectangle<int>(r.getX(), r.getY(), w, r.getHeight()).reduced(2));
        f2.setBounds(Rectangle<int>(r.getX() + w, r.getY(), w, r.getHeight()).reduced(2));
    }
};

struct FilterPage : Component
{
    FilterPanel f1, f2; Combo* route; Label routeLbl; std::unique_ptr<Component> routeOwner;
    explicit FilterPage(HardKickProcessor& p) : f1(p, 1), f2(p, 2)
    {
        addAndMakeVisible(f1); addAndMakeVisible(f2);
        auto c = std::make_unique<Combo>(p.apvts, "f_route"); route = c.get(); addAndMakeVisible(*c); routeOwner = std::move(c);
        routeLbl.setText("Routing  (Filter 1 -> Filter 2)", dontSendNotification); routeLbl.setColour(Label::textColourId, col::dim);
        addAndMakeVisible(routeLbl);
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced(4);
        auto bar = r.removeFromTop(28);
        routeLbl.setBounds(bar.removeFromLeft(230)); route->setBounds(bar.removeFromLeft(140).reduced(0, 2));
        const int w = r.getWidth() / 2;
        f1.setBounds(Rectangle<int>(r.getX(), r.getY(), w, r.getHeight()).reduced(3));
        f2.setBounds(Rectangle<int>(r.getX() + w, r.getY(), w, r.getHeight()).reduced(3));
    }
};

// ====================================================================== MOD
struct LfoCtl : Component, Timer
{
    APVTS& a; int idx; Combo *shape, *div, *mode, *rmode; Knob *rate, *msK, *phase, *fade, *smooth, *lockK; TextButton* presetBtn; Toggle* uniBtn; HardKickProcessor& procRef;
    LfoPreview* prev; CurveEditor* curve;
    std::vector<std::unique_ptr<Component>> owned;
    int lastShape = -1, lastRm = -1;

    template <typename T, typename... A> T& add(A&&... args)
    { auto p = std::make_unique<T>(std::forward<A>(args)...); T& r = *p; addAndMakeVisible(r); owned.push_back(std::move(p)); return r; }

    LfoCtl(HardKickProcessor& p, int i) : a(p.apvts), idx(i), procRef(p)
    {
        const String s = "l" + String(i + 1) + "_";
        shape = &add<Combo>(a, s + "shape"); mode = &add<Combo>(a, s + "mode"); div = &add<Combo>(a, s + "div");
        rate = &add<Knob>(a, s + "rate", "Rate", " Hz"); msK = &add<Knob>(a, s + "ms", "Time", " ms"); rmode = &add<Combo>(a, s + "rmode");
        phase = &add<Knob>(a, s + "phase", "Phase"); fade = &add<Knob>(a, s + "fade", "Fade In", " ms"); smooth = &add<Knob>(a, s + "smooth", "Smooth", " ms"); lockK = &add<Knob>(a, s + "lock", "Ph Lock", "%");
        prev = &add<LfoPreview>(a, i, p.shared);
        curve = &add<CurveEditor>(&p.shared.lfoCurve[(size_t) i]);
        curve->colour = col::accent2;
        presetBtn = &add<TextButton>("SHAPES v"); uniBtn = &add<Toggle>(a, s + "uni", "0..1");
        uniBtn->setTooltip("Unipolar: the LFO goes from 0 to 1 instead of -1 to 1 (use it for ramps, sidechain, swells)");
        presetBtn->onClick = [this] { showShapes(); };
        startTimerHz(10);
    }
    struct LP { const char* name; const char* pts; int rmode, div, mode; };
    static const std::vector<LP>& shapes()
    {
        // pts: "x y curvatura;"  -  rmode: 2 Sync, 3 Triplet, 4 Dotted  -  div: 4 = 1/4 (1 beat), 3 = 1/8, 6 = 1 bar ... 9 = 8 bars  -  mode: 0 Trigger, 2 One-shot
        static const std::vector<LP> v {
            { "Duck - Sidechain 1/4", "0 0 -0.55;0.5 1 0;1 1 0;", 2, 4, 0 }, { "Duck - Sidechain 1/2", "0 0 -0.55;0.5 1 0;1 1 0;", 2, 5, 0 },
            { "Duck - Sidechain 1 bar", "0 0 -0.55;0.5 1 0;1 1 0;", 2, 6, 0 }, { "Duck - Sidechain 1/8", "0 0 -0.55;0.5 1 0;1 1 0;", 2, 3, 0 },
            { "Gate - 1/8 pulses", "0 1 0;0.45 1 0;0.46 0 0;1 0 0;", 2, 3, 0 }, { "Gate - Triplet 1/8", "0 1 0;0.45 1 0;0.46 0 0;1 0 0;", 3, 3, 0 },
            { "Pluck - Fast decay", "0 1 -0.75;1 0 0;", 2, 4, 0 }, { "Ramp Down - 1 bar", "0 1 0;1 0 0;", 2, 6, 2 },
            { "Ramp Up - 1 bar", "0 0 0;1 1 0;", 2, 6, 2 }, { "Reverse Ramp - 1 bar", "0 0 0.5;1 1 0;", 2, 6, 2 }, { "Reverse Ramp - 2 bars", "0 0 0.5;1 1 0;", 2, 7, 2 },
            { "Reverse Ramp - 4 bars", "0 0 0.5;1 1 0;", 2, 8, 2 }, { "Reverse Ramp - 8 bars", "0 0 0.5;1 1 0;", 2, 9, 2 }, { "Reverse Ramp - 1/4", "0 0 0.5;1 1 0;", 2, 4, 2 },
            { "Stairs Up - 4 steps", "0 0.25 0;0.249 0.25 0;0.25 0.5 0;0.499 0.5 0;0.5 0.75 0;0.749 0.75 0;0.75 1 0;1 1 0;", 2, 6, 2 },
            { "Triangle Pump - 1/4", "0 0 0;0.5 1 0;1 0 0;", 2, 4, 0 } };
        return v;
    }
    void showShapes()
    {
        PopupMenu m; StringArray nm; for (auto& x : shapes()) nm.add(x.name);
        for (int i : sortedOrder(nm)) m.addItem(i + 1, nm[i]);
        SafePointer<LfoCtl> sp(this);
        m.showMenuAsync(PopupMenu::Options().withTargetComponent(presetBtn), [sp](int r) { if (sp != nullptr && r > 0) sp->applyShape(shapes()[(size_t) r - 1]); });
    }
    void applyShape(const LP& s)
    {
        const String pf = "l" + String(idx + 1) + "_";
        procRef.shared.lfoCurve[(size_t) idx].fromString(s.pts);
        procRef.setParamReal(pf + "shape", 6.f); procRef.setParamReal(pf + "rmode", (float) s.rmode); procRef.setParamReal(pf + "div", (float) s.div);
        procRef.setParamReal(pf + "mode", (float) s.mode); procRef.setParamReal(pf + "uni", 1.f);
        curve->repaint(); lastShape = -1;
    }
    void placeOverlay()
    {
        auto b = curve->getBounds(); presetBtn->setBounds(b.getX() + 6, b.getY() + 4, 86, 20); uniBtn->setBounds(b.getRight() - 56, b.getY() + 4, 50, 20);
        presetBtn->toFront(false); uniBtn->toFront(false);
    }
    void timerCallback() override
    {
        const int sh = (int) rawParam(a, "l" + String(idx + 1) + "_shape");
        const int rm = (int) rawParam(a, "l" + String(idx + 1) + "_rmode");
        if (sh != lastShape || rm != lastRm)
        {
            lastShape = sh; lastRm = rm; curve->setVisible(sh == 6); prev->setVisible(sh != 6);
            rate->setVisible(rm == 0); msK->setVisible(rm == 1); div->setVisible(rm >= 2); resized();
        }
    }
    void resized() override
    {
        auto r = getLocalBounds();
        if (r.getHeight() < 200)   // modo tira inferior de MAIN
        {
            auto left = r.removeFromLeft(150); r.removeFromLeft(4);
            shape->setBounds(left.removeFromTop(24).reduced(1)); mode->setBounds(left.removeFromTop(24).reduced(1)); rmode->setBounds(left.removeFromTop(24).reduced(1));
            auto rk = left.removeFromLeft(left.getWidth() / 2); rate->setBounds(rk); msK->setBounds(rk); div->setBounds(left.withSizeKeepingCentre(left.getWidth(), 26));
            auto mid = r.removeFromLeft(60); grid(mid, 1, { phase, lockK, fade, smooth }, 2);
            prev->setBounds(r.reduced(2)); curve->setBounds(r.reduced(2)); placeOverlay();
            return;
        }
        if (r.getWidth() > 560 && r.getHeight() >= 330)   // pestana LFO: forma grande arriba (editable) y los controles en una fila debajo, como en Serum 2
        {
            auto vis = r.removeFromTop(r.getHeight() - 172); r.removeFromTop(6);
            prev->setBounds(vis.reduced(2)); curve->setBounds(vis.reduced(2)); placeOverlay();
            auto colA = r.removeFromLeft(190);
            shape->setBounds(colA.removeFromTop(30).reduced(1)); colA.removeFromTop(4);
            mode->setBounds(colA.removeFromTop(30).reduced(1)); colA.removeFromTop(4);
            rmode->setBounds(colA.removeFromTop(30).reduced(1));
            auto colB = r.removeFromLeft(130);
            rate->setBounds(colB); msK->setBounds(colB); div->setBounds(colB.withSizeKeepingCentre(colB.getWidth() - 10, 30));
            grid(r, 4, { phase, lockK, fade, smooth }, 1);
            return;
        }
        if (r.getWidth() > 650)   // modo alargado: controles a la izquierda, visual grande a la derecha
        {
            auto left = r.removeFromLeft(380); r.removeFromLeft(6);
            auto top = left.removeFromTop(26);
            shape->setBounds(top.removeFromLeft(top.getWidth() * 3 / 5).reduced(1)); mode->setBounds(top.reduced(1));
            auto row = left.removeFromTop(left.getHeight() / 2);
            auto rk = row.removeFromLeft(row.getWidth() / 3); rate->setBounds(rk); msK->setBounds(rk);
            rmode->setBounds(row.removeFromTop(row.getHeight() / 2).reduced(3, 6)); div->setBounds(row.reduced(3, 6));
            grid(left, 4, { phase, lockK, fade, smooth }, 1);
            prev->setBounds(r.reduced(2)); curve->setBounds(r.reduced(2)); placeOverlay();
            return;
        }
        auto top = r.removeFromTop(26);
        shape->setBounds(top.removeFromLeft(top.getWidth() * 3 / 5).reduced(1)); mode->setBounds(top.reduced(1));
        auto row = r.removeFromTop(92);
        auto left = row.removeFromLeft(row.getWidth() / 4);
        rate->setBounds(left); msK->setBounds(left);
        auto sc = row.removeFromLeft(row.getWidth() / 3);
        rmode->setBounds(sc.removeFromTop(30).reduced(3, 3)); div->setBounds(sc.removeFromTop(30).reduced(3, 3));
        grid(row, 2, { phase, lockK, fade, smooth }, 2);
        auto vis = r.reduced(2);
        prev->setBounds(vis); curve->setBounds(vis); placeOverlay();
    }
};

struct LfoSection : Panel
{
    std::vector<std::unique_ptr<LfoCtl>> ctl; std::vector<TextButton*> sel; int cur = 0;
    explicit LfoSection(HardKickProcessor& p) : Panel("LFO")
    {
        for (int i = 0; i < kLfo; ++i)
        {
            auto c = std::make_unique<LfoCtl>(p, i); addChildComponent(*c); ctl.push_back(std::move(c));
            auto& b = add<TextButton>(String(i + 1)); b.setClickingTogglesState(true); b.setRadioGroupId(777);
            b.onClick = [this, i] { select(i); };
            sel.push_back(&b);
        }
        sel[0]->setToggleState(true, dontSendNotification);
        select(0);
    }
    static constexpr int kLfo = hk::kNumLfo;
    void select(int i) { cur = i; for (int k = 0; k < kLfo; ++k) ctl[(size_t) k]->setVisible(k == i); resized(); }
    void resized() override
    {
        auto r = body();
        auto bar = r.removeFromTop(26);
        const int w = bar.getWidth() / kLfo;
        for (int i = 0; i < kLfo; ++i) sel[(size_t) i]->setBounds(bar.getX() + i * w, bar.getY(), w - 3, bar.getHeight());
        r.removeFromTop(4);
        for (auto& c : ctl) c->setBounds(r);
    }
};

struct MatrixRow : Component
{
    Combo src, dst; Slider amt { Slider::LinearHorizontal, Slider::TextBoxRight }, crv { Slider::LinearHorizontal, Slider::NoTextBox };
    std::unique_ptr<APVTS::SliderAttachment> att, attC;
    MatrixRow(APVTS& a, int i) : src(a, "mm" + String(i + 1) + "_src"), dst(a, "mm" + String(i + 1) + "_dst")
    {
        addAndMakeVisible(src); addAndMakeVisible(dst); addAndMakeVisible(amt); addAndMakeVisible(crv);
        crv.setTooltip("Curve of this connection (like Vital): right = slow start, then fast (exponential); left = fast start, then slow (logarithmic). Centre = linear. Double-click to reset.");
        crv.setDoubleClickReturnValue(true, 0.0);
        attC = std::make_unique<APVTS::SliderAttachment>(a, "mm" + String(i + 1) + "_curve", crv);
        amt.setTextBoxStyle(Slider::TextBoxRight, false, 56, 18); amt.setNumDecimalPlacesToDisplay(2);
        amt.setTooltip("How much the SOURCE moves the DESTINATION. Negative values invert it. Double-click for 0.");
        att = std::make_unique<APVTS::SliderAttachment>(a, "mm" + String(i + 1) + "_amt", amt);
        amt.textFromValueFunction = [](double v) { return String((int) std::lround(v * 100.0)) + " %"; };
        amt.valueFromTextFunction = [](const String& t) { return jlimit(-1.0, 1.0, t.getDoubleValue() / 100.0); };
        amt.setDoubleClickReturnValue(true, 0.0);
        amt.updateText();
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced(1);
        src.setBounds(r.removeFromLeft(r.getWidth() * 26 / 100).reduced(1));
        dst.setBounds(r.removeFromLeft(r.getWidth() * 36 / 74).reduced(1));
        crv.setBounds(r.removeFromRight(64).reduced(2, 4)); amt.setBounds(r.reduced(1));
    }
};

struct MatrixPanel : Panel
{
    std::vector<std::unique_ptr<MatrixRow>> rows; Label hdr;
    explicit MatrixPanel(HardKickProcessor& p) : Panel("MODULATION MATRIX")
    {
        for (int i = 0; i < hk::kNumMod; ++i) { rows.push_back(std::make_unique<MatrixRow>(p.apvts, i)); addAndMakeVisible(*rows.back()); }
    }
    void resized() override
    {
        auto r = body();
        r.removeFromTop(18);   // fila de cabeceras (se dibuja en paint)
        const int half = hk::kNumMod / 2;
        auto left = r.removeFromLeft(r.getWidth() / 2);
        const int rh = jmin(32, left.getHeight() / half);
        for (int i = 0; i < half; ++i)
        {
            rows[(size_t) i]->setBounds(left.getX(), left.getY() + i * rh, left.getWidth() - 4, rh);
            rows[(size_t) (i + half)]->setBounds(r.getX() + 4, r.getY() + i * rh, r.getWidth() - 4, rh);
        }
    }
    void paintOverChildren(Graphics& g) override
    {
        auto r = body(); const int hw = r.getWidth() / 2;
        g.setFont(Font(FontOptions(10.f, Font::bold))); g.setColour(col::dim);
        for (int side = 0; side < 2; ++side)
        {
            auto c = Rectangle<int>(r.getX() + side * hw + (side ? 4 : 0), r.getY(), hw - 4, 16); const int w = c.getWidth();
            auto s1 = c.removeFromLeft(w * 26 / 100); auto d1 = c.removeFromLeft((int) ((w - s1.getWidth()) * 36 / 74)); auto cv = c.removeFromRight(64);
            g.drawText("SOURCE", s1.reduced(4, 0), Justification::centredLeft); g.drawText("DESTINATION", d1.reduced(4, 0), Justification::centredLeft);
            g.drawText("AMOUNT", c.reduced(4, 0), Justification::centredLeft); g.drawText("CURVE", cv, Justification::centred);
        }
        const int half = hk::kNumMod / 2, rh = jmin(32, (r.getHeight() - 18) / half);
        auto tip = r.withTrimmedTop(18 + rh * half + 24).reduced(20, 0);
        g.setColour(col::dim.brighter(0.2f)); g.setFont(Font(FontOptions(13.f)));
        g.drawFittedText("HOW IT WORKS\n\n1.  Pick a SOURCE (an LFO, envelope, macro, velocity...).\n2.  Pick a DESTINATION (any knob you want it to move).\n3.  Set the AMOUNT: positive pushes up, negative inverts. 0 % = no effect.\n4.  CURVE bends the response: right = slow start, left = fast start.\n\nTip: for quick one-knob modulation, right-click any knob and choose \"Modulate with...\".",
                         tip, Justification::topLeft, 12);
    }
};

struct MacroPanel : Panel
{
    std::vector<Component*> k;
    explicit MacroPanel(HardKickProcessor& p) : Panel("MACROS")
    { for (int i = 1; i <= hk::kNumMacro; ++i) k.push_back(&add<Knob>(p.apvts, "mac" + String(i), "Macro " + String(i))); }
    void resized() override { grid(body(), hk::kNumMacro, k, 2); }
};

struct ModPage : Component   // pestana MATRIX (avanzado)
{
    MatrixPanel matrix;
    explicit ModPage(HardKickProcessor& p) : matrix(p) { addAndMakeVisible(matrix); }
    void resized() override { matrix.setBounds(getLocalBounds().reduced(7)); }
};

struct LfoCard : Panel
{
    LfoCtl ctl; TextButton remove { "X" }; DragHandle handle;
    LfoCard(HardKickProcessor& p, int i) : Panel("LFO " + String(i + 1)), ctl(p, i), handle(p, hk::lfoSrc(i)) { addAndMakeVisible(ctl); addAndMakeVisible(remove); addAndMakeVisible(handle); remove.setTooltip("Remove this LFO (and its routings)"); }
    void resized() override { ctl.setBounds(body()); remove.setBounds(getWidth() - 24, 1, 22, 18); handle.setBounds(getWidth() - 48, 2, 16, 16); }
};

// Fila de la lista de LFOs (como en Serum 2 / Vital): bolita para arrastrar, nombre, velocidad y miniatura de la forma. Un clic la selecciona.
struct LfoRow : Component
{
    HardKickProcessor& proc; int idx; DragHandle handle; LfoPreview thumb; TextButton remove { "X" };
    std::function<void(int)> onSelect, onRemove; bool selected = false;
    LfoRow(HardKickProcessor& p, int i) : proc(p), idx(i), handle(p, hk::lfoSrc(i)), thumb(p.apvts, i, p.shared)
    {
        addAndMakeVisible(handle); addAndMakeVisible(thumb); addAndMakeVisible(remove);
        thumb.setInterceptsMouseClicks(false, false); thumb.stopTimer(); thumb.startTimerHz(4);
        remove.setTooltip("Remove this LFO (and its connections)");
        remove.onClick = [this] { if (onRemove) onRemove(idx); };
    }
    String rateText() const
    {
        const String pf = "l" + String(idx + 1) + "_"; const int rm = (int) rawParam(proc.apvts, pf + "rmode");
        if (rm == 0) return String(rawParam(proc.apvts, pf + "rate"), 2) + " Hz";
        if (rm == 1) return String((int) rawParam(proc.apvts, pf + "ms")) + " ms";
        if (auto* pr = proc.apvts.getParameter(pf + "div")) return pr->getCurrentValueAsText();
        return {};
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced(6, 5);
        handle.setBounds(r.removeFromLeft(22).withSizeKeepingCentre(20, 20));
        remove.setBounds(r.removeFromRight(22).removeFromTop(18));
        r.removeFromLeft(4); r.removeFromTop(16); thumb.setBounds(r.reduced(0, 1));
    }
    void paint(Graphics& g) override
    {
        auto b = getLocalBounds().toFloat().reduced(2.f);
        g.setColour(selected ? col::accent.withAlpha(0.16f) : col::panel2.withAlpha(0.7f)); g.fillRoundedRectangle(b, 6.f);
        g.setColour(selected ? col::accent : col::line); g.drawRoundedRectangle(b, 6.f, selected ? 1.6f : 1.f);
        g.setColour(selected ? col::text : col::dim); g.setFont(Font(FontOptions(11.f, Font::bold)));
        g.drawText("LFO " + String(idx + 1), Rectangle<int>(34, 6, 60, 14), Justification::centredLeft);
        g.setColour(col::dim); g.setFont(Font(FontOptions(10.f)));
        g.drawText(rateText(), Rectangle<int>(getWidth() - 112, 6, 76, 14), Justification::centredRight);
    }
    void mouseDown(const MouseEvent&) override { if (onSelect) onSelect(idx); }
};

// Pestana LFO: a la izquierda la lista de LFOs (miniatura + bolita para arrastrar), a la derecha el editor grande del LFO elegido.
// Solo existen los LFO que anades con "+". Solo se dibuja uno a la vez (menos carga que una pila de tarjetas).
struct LfoPage : Component, Timer
{
    HardKickProcessor& proc;
    std::vector<std::unique_ptr<LfoCard>> cards; std::vector<std::unique_ptr<LfoRow>> rows;
    Panel listPanel { "LFOS" }; struct Content : Component { void paint(Graphics&) override {} } content; Viewport vp;
    TextButton addBtn { "+  ADD LFO" }; Label hint;
    Panel macros { "MACROS" }; std::vector<Component*> mk; int lastMask = -1, sel = 0; bool inRefresh = false, autoAdded = false;
    static constexpr int kRowH = 50;

    explicit LfoPage(HardKickProcessor& p) : proc(p)
    {
        for (int i = 0; i < hk::kNumLfo; ++i)
        {
            cards.push_back(std::make_unique<LfoCard>(p, i)); addChildComponent(*cards.back());
            cards.back()->remove.onClick = [this, i] { removeLfo(i); };
            rows.push_back(std::make_unique<LfoRow>(p, i)); content.addChildComponent(*rows.back());
            rows.back()->onSelect = [this](int k) { select(k); };
            rows.back()->onRemove = [this](int k) { removeLfo(k); };
        }
        addAndMakeVisible(listPanel); listPanel.addAndMakeVisible(vp); listPanel.addAndMakeVisible(addBtn); listPanel.addAndMakeVisible(hint);
        hint.setText("No LFOs yet.\nPress + to add one, then drag its coloured circle onto any knob.", dontSendNotification);
        hint.setColour(Label::textColourId, col::dim); hint.setJustificationType(Justification::centred);
        addBtn.onClick = [this] { addLfo(); };
        vp.setViewedComponent(&content, false); vp.setScrollBarsShown(true, false); vp.setScrollBarThickness(8);
        addAndMakeVisible(macros);
        for (int i = 1; i <= hk::kNumMacro; ++i) mk.push_back(&macros.add<Knob>(p.apvts, "mac" + String(i), "Macro " + String(i)));
        refresh(); startTimerHz(5);
    }
    void addLfo() { for (int i = 0; i < hk::kNumLfo; ++i) if (!proc.lfoVisible(i)) { proc.setLfoVisible(i, true); sel = i; break; } refresh(); }
    void removeLfo(int i) { proc.setLfoVisible(i, false); if (sel == i) sel = -1; refresh(); }
    void select(int i) { sel = i; refresh(); }
    int mask() const { int64 m = 0; for (int i = 0; i < hk::kNumLfo; ++i) if (proc.lfoVisible(i)) m |= (int64) 1 << i; return (int) (m ^ (m >> 32)); }
    void timerCallback() override
    {
        if (!isShowing()) return;
        if (mask() != lastMask) refresh();
        for (auto& r : rows) if (r->isVisible()) r->repaint();
    }
    void refresh()
    {
        lastMask = mask(); int n = 0, first = -1;
        for (int i = 0; i < hk::kNumLfo; ++i) if (proc.lfoVisible(i)) { ++n; if (first < 0) first = i; }
        if (n > 0 && (sel < 0 || sel >= hk::kNumLfo || !proc.lfoVisible(sel))) sel = first;
        int y = 0; const int w = jmax(120, vp.getMaximumVisibleWidth());
        for (int i = 0; i < hk::kNumLfo; ++i)
        {
            const bool v = proc.lfoVisible(i); rows[(size_t) i]->setVisible(v); rows[(size_t) i]->selected = (i == sel);
            cards[(size_t) i]->setVisible(v && i == sel);
            if (v) { rows[(size_t) i]->setBounds(0, y, w, kRowH); y += kRowH; rows[(size_t) i]->repaint(); }
        }
        content.setSize(w, y); hint.setVisible(n == 0); addBtn.setEnabled(n < hk::kNumLfo);
        resized();
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced(4);
        auto mr = r.removeFromRight(150);
        macros.setBounds(mr.removeFromTop(210).reduced(3)); grid(macros.body(), 2, mk, 2);
        auto lr = r.removeFromLeft(230); listPanel.setBounds(lr.reduced(3));
        auto lb = listPanel.body(); addBtn.setBounds(lb.removeFromBottom(34).reduced(2)); lb.removeFromBottom(4);
        vp.setBounds(lb); hint.setBounds(lb.reduced(10, 20));
        for (auto& c : cards) c->setBounds(r.reduced(3));
        if (content.getWidth() != vp.getMaximumVisibleWidth() && vp.getMaximumVisibleWidth() > 0 && !inRefresh) { inRefresh = true; refresh(); inRefresh = false; }
    }
    void visibilityChanged() override   // como en Serum: al abrir la pestana ya hay un LFO listo para usar (sin efecto hasta que arrastres su circulo a un knob)
    {
        if (!isShowing() || autoAdded) return;
        autoAdded = true; bool any = false; for (int i = 0; i < hk::kNumLfo; ++i) any |= proc.lfoVisible(i);
        if (!any) { proc.setLfoVisible(0, true); sel = 0; refresh(); }
    }
};

// ====================================================================== Timing (inicio de cada fuente)
struct TimingPanel : Panel
{
    struct Row { const char* name; const char* id; const char* on; Colour c; };
    std::vector<Row> rows;
    std::vector<std::unique_ptr<ParameterAttachment>> atts;
    APVTS& a; HardKickProcessor& pr; int drag = -1; std::unique_ptr<NameSub> nameSub;
    static constexpr float kMaxMs = 100.f;
    explicit TimingPanel(HardKickProcessor& p) : Panel("START TIME  (drag a bar: when each sound begins)"), a(p.apvts), pr(p)
    {
        nameSub = std::make_unique<NameSub>(p, [this] { repaint(); });
        rows = { { "OSC 1", "o1_delay", "o1_on", Colour(0xff9b6bff) }, { "OSC 2", "o2_delay", "o2_on", Colour(0xff4de3d0) }, { "OSC 3", "o3_delay", "o3_on", Colour(0xffff7be0) },
                 { "NOISE", "n_delay", "n_on", Colour(0xff7fb2ff) }, { "SUB", "s_delay", "s_on", Colour(0xffffb84d) }, { "TRANS", "t_delay", "t_on", Colour(0xffa8e05f) } };
        for (auto& r : rows) { auto* pr = a.getParameter(r.id); atts.push_back(std::make_unique<ParameterAttachment>(*pr, [this](float) { repaint(); })); }
    }
    Rectangle<float> area() const { auto r = body().toFloat(); r.removeFromLeft(48.f); r.removeFromRight(40.f); r.removeFromBottom(11.f); return r; }
    float val(int i) const { return rawParam(a, rows[(size_t) i].id); }
    void paint(Graphics& g) override
    {
        Panel::paint(g);
        auto ar = area(); const float rh = ar.getHeight() / (float) rows.size();
        g.setFont(Font(FontOptions(9.f)));
        for (float ms = 0.f; ms <= kMaxMs + 0.01f; ms += 10.f)
        {
            const float x = ar.getX() + ms / kMaxMs * ar.getWidth();
            g.setColour(col::dim.withAlpha(ms == 0.f ? 0.6f : 0.2f)); g.drawVerticalLine((int) x, ar.getY(), ar.getBottom());
            g.setColour(col::dim); g.drawText(String((int) ms), Rectangle<float>(x - 12.f, ar.getBottom() + 1.f, 24.f, 10.f).toNearestInt(), Justification::centred);
        }
        g.drawText("ms", Rectangle<float>(ar.getRight() + 2.f, ar.getBottom() + 1.f, 20.f, 10.f).toNearestInt(), Justification::left);
        for (int i = 0; i < (int) rows.size(); ++i)
        {
            const auto& r = rows[(size_t) i]; const bool on = rawParam(a, r.on) > 0.5f;
            auto line = Rectangle<float>(ar.getX() - 48.f, ar.getY() + rh * (float) i, ar.getWidth() + 88.f, rh);
            g.setColour(on ? col::text : col::dim); g.setFont(Font(FontOptions(10.f, Font::bold)));
            g.setFont(Font(FontOptions(i < 3 && pr.oscLabel(i).length() > 6 ? 8.f : 9.f))); g.drawText(i < 3 ? pr.oscLabel(i) : String(r.name), line.withWidth(46.f).toNearestInt(), Justification::centredLeft);
            g.setColour(col::ink.withAlpha(0.08f)); g.fillRect(ar.getX(), line.getY() + rh * 0.5f - 0.5f, ar.getWidth(), 1.f);
            const float x = ar.getX() + val(i) / kMaxMs * ar.getWidth();
            const float bw = ar.getWidth() * 0.22f;
            auto bar = Rectangle<float>(x, line.getY() + 2.f, jmin(bw, ar.getRight() - x + 4.f), rh - 4.f);
            g.setGradientFill(ColourGradient(r.c.withAlpha(on ? 0.9f : 0.3f), bar.getX(), 0.f, r.c.withAlpha(0.f), bar.getRight(), 0.f, false));
            g.fillRoundedRectangle(bar, 2.f);
            g.setColour(r.c.withAlpha(on ? 1.f : 0.4f)); g.fillRect(x - 1.f, line.getY() + 1.f, 2.5f, rh - 2.f);
            g.setColour(col::dim); g.setFont(Font(FontOptions(9.5f)));
            g.drawText(String(val(i), 1) + " ms", Rectangle<float>(ar.getRight() + 2.f, line.getY(), 44.f, rh).toNearestInt(), Justification::centredLeft);
        }
    }
    int rowAt(float y) const { auto ar = area(); return jlimit(0, (int) rows.size() - 1, (int) ((y - ar.getY()) / (ar.getHeight() / (float) rows.size()))); }
    void setFromX(int i, const MouseEvent& e)
    {
        auto ar = area(); float ms = (e.position.x - ar.getX()) / ar.getWidth() * kMaxMs;
        ms = e.mods.isAltDown() ? ms : std::round(ms * 2.f) / 2.f;
        auto* p = a.getParameter(rows[(size_t) i].id);
        p->setValueNotifyingHost(p->convertTo0to1(jlimit(0.f, kMaxMs, ms)));
    }
    void mouseDown(const MouseEvent& e) override { drag = rowAt(e.position.y); if (auto* p = a.getParameter(rows[(size_t) drag].id)) p->beginChangeGesture(); setFromX(drag, e); }
    void mouseDrag(const MouseEvent& e) override { if (drag >= 0) setFromX(drag, e); }
    void mouseUp(const MouseEvent&) override { if (drag >= 0) if (auto* p = a.getParameter(rows[(size_t) drag].id)) p->endChangeGesture(); drag = -1; }
    void mouseDoubleClick(const MouseEvent& e) override
    {
        const int i = rowAt(e.position.y); auto* p = a.getParameter(rows[(size_t) i].id);
        p->beginChangeGesture(); p->setValueNotifyingHost(0.f); p->endChangeGesture();
    }
    MouseCursor getMouseCursor() override { return MouseCursor::LeftRightResizeCursor; }
};

// ====================================================================== Barra de fuentes de modulacion (arrastrar sobre knobs)
struct ModBar : Component, Timer
{
    HardKickProcessor& proc;
    struct Chip { int src; String name; };
    std::vector<Chip> chips; int pressed = -1; bool dragging = false;
    explicit ModBar(HardKickProcessor& p) : proc(p)
    {
        rebuild();
        startTimerHz(20);
    }
    void rebuild()
    {
        std::vector<Chip> c;
        for (int i = 0; i < hk::kNumLfo; ++i) if (proc.lfoVisible(i)) c.push_back({ hk::lfoSrc(i), "LFO " + String(i + 1) });
        for (int i = 0; i < hk::kNumEnv; ++i) c.push_back({ hk::S_Env1 + i, "ENV " + String(i + 1) });
        for (int i = 0; i < hk::kNumMacro; ++i) c.push_back({ hk::S_Macro1 + i, "MACRO " + String(i + 1) });
        c.push_back({ hk::S_Vel, "VEL" }); c.push_back({ hk::S_Key, "KEY" }); c.push_back({ hk::S_Rand, "RND" });
        chips = c;
    }
    void timerCallback() override { if (isShowing()) { if (!dragging) rebuild(); repaint(); } }
    Rectangle<float> chipRect(int i) const
    {
        auto r = getLocalBounds().toFloat().withTrimmedLeft(168.f).reduced(0.f, 3.f);
        const float w = r.getWidth() / (float) chips.size();
        return Rectangle<float>(r.getX() + w * (float) i, r.getY(), w, r.getHeight()).reduced(2.f, 0.f);
    }
    bool used(int src) const
    {
        for (int i = 0; i < hk::kNumMod; ++i)
            if ((int) rawParam(proc.apvts, "mm" + String(i + 1) + "_src") == src && (int) rawParam(proc.apvts, "mm" + String(i + 1) + "_dst") > 0) return true;
        return false;
    }
    void paintChip(Graphics& g, Rectangle<float> r, int i, bool live)
    {
        const auto& c = chips[(size_t) i]; const auto cl = srcColour(c.src); const bool u = used(c.src);
        g.setGradientFill(ColourGradient(cl.withAlpha(u ? 0.45f : 0.22f), 0.f, r.getY(), cl.withAlpha(u ? 0.25f : 0.1f), 0.f, r.getBottom(), false)); g.fillRoundedRectangle(r, 4.f);
        if (live)
        {
            const float v = jlimit(-1.f, 1.f, proc.shared.liveSrc[c.src].load(std::memory_order_relaxed));
            const float h = r.getHeight() * 0.5f * std::abs(v);
            g.setColour(cl.withAlpha(0.55f)); g.fillRoundedRectangle(r.getX() + 1.f, r.getBottom() - 1.f - h, r.getWidth() - 2.f, h, 2.f);
        }
        g.setColour(cl.withAlpha(u ? 1.f : 0.6f)); g.drawRoundedRectangle(r, 4.f, u ? 1.6f : 1.f);
        g.setColour(col::text); g.setFont(Font(FontOptions(jmin(11.f, r.getWidth() * 0.19f), Font::bold)));
        g.drawText(c.name, r.toNearestInt(), Justification::centred);
    }
    void paint(Graphics& g) override
    {
        g.setColour(col::deep); g.fillRect(getLocalBounds());
        g.setColour(col::line); g.drawHorizontalLine(getHeight() - 1, 0.f, (float) getWidth());
        g.setColour(col::accent2); g.setFont(Font(FontOptions(11.f, Font::bold)));
        g.drawText("MODULATION", 12, 0, 90, getHeight(), Justification::centredLeft);
        g.setColour(col::dim); g.setFont(Font(FontOptions(10.f)));
        g.drawText("drag onto a knob", 88, 0, 80, getHeight(), Justification::centredLeft);
        for (int i = 0; i < (int) chips.size(); ++i) paintChip(g, chipRect(i), i, true);
    }
    int chipAt(Point<float> p) const { for (int i = 0; i < (int) chips.size(); ++i) if (chipRect(i).contains(p)) return i; return -1; }
    void mouseDown(const MouseEvent& e) override { pressed = chipAt(e.position); dragging = false; }
    void mouseDrag(const MouseEvent& e) override
    {
        if (pressed < 0 || dragging || e.getDistanceFromDragStart() < 5) return;
        if (auto* c = DragAndDropContainer::findParentDragContainerFor(this))
        {
            dragging = true;
            auto rr = chipRect(pressed).toNearestInt();
            Image img(Image::ARGB, rr.getWidth(), rr.getHeight(), true); Graphics g(img);
            paintChip(g, Rectangle<float>(0.f, 0.f, (float) rr.getWidth(), (float) rr.getHeight()), pressed, false);
            c->startDragging("mod:" + String(chips[(size_t) pressed].src), this, ScaledImage(img), true);
        }
    }
    void mouseUp(const MouseEvent&) override { pressed = -1; dragging = false; }
};

// ====================================================================== Pagina MAIN

// ====================================================================== Tira inferior de MAIN (como Serum): curvas siempre visibles
struct MiniStrip : Component, Timer
{
    HardKickProcessor& proc;
    TextButton envTab[5]; int envCur = 0;
    std::unique_ptr<EnvSet> envSet[4];
    std::unique_ptr<CurveEditor> pitch; std::unique_ptr<Knob> pAmt, pTime; std::unique_ptr<Toggle> pOn;
    std::unique_ptr<DragHandle> hEnv[5];
    std::vector<std::unique_ptr<LfoCtl>> lfoCtl; std::vector<std::unique_ptr<TextButton>> lfoTab; std::vector<std::unique_ptr<DragHandle>> hLfo;
    TextButton lfoAdd { "+" }; int lfoCur = -1, lastMask = -1;
    struct Macro { std::unique_ptr<Knob> k; std::unique_ptr<DragHandle> h; Label name; };
    Macro mac[4];
    static constexpr int kMacW = 176, kSrcW = 0;

    explicit MiniStrip(HardKickProcessor& p) : proc(p)
    {
        const char* ti[] = { "AMP", "ENV 1", "ENV 2", "ENV 3", "PITCH" };
        const StringArray ids[] = { { "a_att", "a_hold", "a_dec", "a_sus", "a_rel", "a_curve", "a_len" }, { "e1_a", "e1_h", "e1_d", "e1_s", "e1_r", "e1_curve", "e1_len" },
                                    { "e2_a", "e2_h", "e2_d", "e2_s", "e2_r", "e2_curve", "e2_len" }, { "e3_a", "e3_h", "e3_d", "e3_s", "e3_r", "e3_curve", "e3_len" } };
        const int srcs[] = { hk::S_AmpEnv, hk::S_Env1, hk::S_Env1 + 1, hk::S_Env1 + 2, hk::S_PitchEnv };
        for (int i = 0; i < 5; ++i)
        {
            if (i < 4) { envSet[i] = std::make_unique<EnvSet>(p, "", ids[i], srcs[i], srcColour(srcs[i]), true); addChildComponent(*envSet[i]); }
            envTab[i].setButtonText(ti[i]); envTab[i].setClickingTogglesState(true); envTab[i].setRadioGroupId(6161);
            envTab[i].onClick = [this, i] { envCur = i; updateVis(); resized(); };
            addAndMakeVisible(envTab[i]);
            hEnv[i] = std::make_unique<DragHandle>(p, srcs[i]); addChildComponent(*hEnv[i]);
        }
        envTab[0].setToggleState(true, dontSendNotification);
        pitch = std::make_unique<CurveEditor>(&p.shared.pitchCurve); pitch->colour = col::accent2; addChildComponent(*pitch);
        pAmt = std::make_unique<Knob>(p.apvts, "pe_amt", "Amount"); pTime = std::make_unique<Knob>(p.apvts, "pe_time", "Time", " ms"); pOn = std::make_unique<Toggle>(p.apvts, "pe_on", "ON");
        for (auto* c : { (Component*) pAmt.get(), (Component*) pTime.get(), (Component*) pOn.get() }) addChildComponent(*c);
        for (int i = 0; i < hk::kNumLfo; ++i)
        {
            lfoCtl.push_back(nullptr);
            auto b = std::make_unique<TextButton>(String(i + 1)); b->setClickingTogglesState(true); b->setRadioGroupId(6262);
            b->onClick = [this, i] { selectLfo(i); }; addChildComponent(*b); lfoTab.push_back(std::move(b));
            hLfo.push_back(std::make_unique<DragHandle>(p, hk::lfoSrc(i))); addChildComponent(*hLfo.back());
        }
        lfoAdd.setTooltip("Add an LFO");
        lfoAdd.onClick = [this] { for (int i = 0; i < hk::kNumLfo; ++i) if (!proc.lfoVisible(i)) { proc.setLfoVisible(i, true); selectLfo(i); break; } rebuild(); };
        addAndMakeVisible(lfoAdd);
        for (int i = 0; i < 4; ++i)
        {
            auto& m = mac[i];
            m.k = std::make_unique<Knob>(p.apvts, "mac" + String(i + 1), " "); addAndMakeVisible(*m.k);
            m.h = std::make_unique<DragHandle>(p, hk::S_Macro1 + i); addAndMakeVisible(*m.h);
            m.name.setText(p.macroNames[i], dontSendNotification); m.name.setEditable(true, true, false);
            m.name.setJustificationType(Justification::centred); m.name.setFont(Font(FontOptions(10.f))); m.name.setColour(Label::textColourId, col::dim);
            m.name.setTooltip("Click and type a name for this macro"); m.name.setColour(Label::backgroundColourId, col::deep); m.name.setColour(Label::outlineColourId, col::line); m.name.setColour(Label::textColourId, col::text); m.name.setColour(Label::backgroundWhenEditingColourId, col::panel2); m.name.setColour(Label::textWhenEditingColourId, col::text);
            m.name.onTextChange = [this, i] { auto t = mac[i].name.getText().trim(); if (t.isEmpty()) t = "Macro " + String(i + 1); proc.macroNames[i] = t; mac[i].name.setText(t, dontSendNotification); };
            addAndMakeVisible(m.name);
        }
        rebuild(); startTimerHz(5);
    }
    int mask() const { int64 m = 0; for (int i = 0; i < hk::kNumLfo; ++i) if (proc.lfoVisible(i)) m |= (int64) 1 << i; return (int) (m ^ (m >> 32)); }
    void selectLfo(int i)
    {
        lfoCur = i;
        if (lfoCtl[(size_t) i] == nullptr) { lfoCtl[(size_t) i] = std::make_unique<LfoCtl>(proc, i); addChildComponent(*lfoCtl[(size_t) i]); }
        lfoTab[(size_t) i]->setToggleState(true, dontSendNotification); updateVis(); resized();
    }
    void updateVis()
    {
        for (int i = 0; i < 4; ++i) envSet[i]->setVisible(envCur == i);
        pitch->setVisible(envCur == 4); pAmt->setVisible(envCur == 4); pTime->setVisible(envCur == 4); pOn->setVisible(envCur == 4);
        for (int i = 0; i < 5; ++i) hEnv[i]->setVisible(envCur == i);
        for (int i = 0; i < hk::kNumLfo; ++i)
        {
            const bool v = proc.lfoVisible(i); lfoTab[(size_t) i]->setVisible(v); hLfo[(size_t) i]->setVisible(v && i == lfoCur);
            if (lfoCtl[(size_t) i] != nullptr) lfoCtl[(size_t) i]->setVisible(v && i == lfoCur);
        }
    }
    void rebuild()
    {
        lastMask = mask();
        if (lfoCur < 0 || !proc.lfoVisible(lfoCur)) { lfoCur = -1; for (int i = 0; i < hk::kNumLfo; ++i) if (proc.lfoVisible(i)) { selectLfo(i); break; } }
        lfoAdd.setVisible(true); updateVis(); resized(); repaint();
    }
    void timerCallback() override
    {
        if (!isShowing()) return;
        if (mask() != lastMask) rebuild();
        for (int i = 0; i < 4; ++i) if (!mac[i].name.isBeingEdited() && mac[i].name.getText() != proc.macroNames[i]) mac[i].name.setText(proc.macroNames[i], dontSendNotification);
    }
    Rectangle<int> envArea() const { auto a = getLocalBounds().withTrimmedLeft(kMacW).withTrimmedRight(kSrcW); return a.removeFromLeft((int) (a.getWidth() * 0.5f)).reduced(3); }
    Rectangle<int> lfoArea() const { auto a = getLocalBounds().withTrimmedLeft(kMacW).withTrimmedRight(kSrcW); a.removeFromLeft((int) (a.getWidth() * 0.5f)); return a.reduced(3); }
    void resized() override
    {
        {   auto a = envArea(); auto tr = a.removeFromTop(22);
            hEnv[envCur]->setBounds(tr.removeFromRight(22).reduced(2));
            const int tw = jmin(62, tr.getWidth() / 5); for (int i = 0; i < 5; ++i) envTab[i].setBounds(tr.removeFromLeft(tw).reduced(1, 1));
            a.removeFromTop(2);
            for (int i = 0; i < 4; ++i) envSet[i]->setBounds(a);
            auto kn = a.removeFromBottom(64); pitch->setBounds(a.reduced(4)); pOn->setBounds(kn.removeFromLeft(30).reduced(2, 18)); auto k2 = kn; pAmt->setBounds(k2.removeFromLeft(80)); pTime->setBounds(k2.removeFromLeft(80));
        }
        {   auto a = lfoArea(); auto tr = a.removeFromTop(22);
            int n = 0; for (int i = 0; i < hk::kNumLfo; ++i) if (proc.lfoVisible(i)) ++n;
            if (lfoCur >= 0) hLfo[(size_t) lfoCur]->setBounds(tr.removeFromRight(22).reduced(2));
            const int tw = jlimit(22, 34, (tr.getWidth() - 34) / jmax(1, n));
            for (int i = 0; i < hk::kNumLfo; ++i) if (proc.lfoVisible(i)) lfoTab[(size_t) i]->setBounds(tr.removeFromLeft(tw).reduced(1, 1));
            lfoAdd.setBounds(tr.removeFromLeft(30).reduced(1, 1));
            a.removeFromTop(2);
            if (lfoCur >= 0 && lfoCtl[(size_t) lfoCur] != nullptr) lfoCtl[(size_t) lfoCur]->setBounds(a);
        }
        auto m = getLocalBounds().removeFromLeft(kMacW).reduced(3); const int cw = m.getWidth() / 4;
        for (int i = 0; i < 4; ++i)
        {
            auto c = Rectangle<int>(m.getX() + i * cw, m.getY(), cw, m.getHeight());
            mac[i].name.setBounds(c.removeFromBottom(16)); mac[i].h->setBounds(c.removeFromTop(16).withSizeKeepingCentre(16, 16));
            mac[i].k->setBounds(c);
        }
    }
    void paint(Graphics& g) override
    {
        paintRaised(g, getLocalBounds().removeFromLeft(kMacW).reduced(3).toFloat());
        paintRaised(g, envArea().toFloat()); paintRaised(g, lfoArea().toFloat());
        if (lfoCur < 0) { g.setColour(col::dim); g.setFont(Font(FontOptions(12.f))); g.drawText("No LFOs yet: press + to add one", lfoArea().withTrimmedTop(30), Justification::centred); }
    }
};

// ====================================================================== MIX: que suena, cuanto y a que filtro va
struct MixPage : Component
{
    Panel panel { "MIX   what plays, how loud, and where it goes" };
    struct Row { String name; Colour c; Toggle* on = nullptr; Slider lv { Slider::LinearHorizontal, Slider::NoTextBox }; std::unique_ptr<APVTS::SliderAttachment> att; Toggle *f1 = nullptr, *f2 = nullptr; Label lbl; };
    std::vector<std::unique_ptr<Row>> rows; Toggle *fon1, *fon2; Combo* route; Label info, h1, h2, h3; std::unique_ptr<NameSub> nameSub;
    explicit MixPage(HardKickProcessor& p)
    {
        addAndMakeVisible(panel); auto& a = p.apvts;
        struct D { const char* nm; const char* on; const char* lv; const char* sid; Colour c; };
        const D d[] = { { "OSC 1", "o1_on", "o1_level", "o1", Colour(0xff9b6bff) }, { "OSC 2", "o2_on", "o2_level", "o2", Colour(0xff4de3d0) }, { "OSC 3", "o3_on", "o3_level", "o3", Colour(0xffff7be0) },
                        { "NOISE", "n_on", "n_level", "n", Colour(0xff7fb2ff) }, { "SUB", "s_on", "s_level", "s", Colour(0xffffb84d) }, { "TRANSIENT", "t_on", "t_level", "t", Colour(0xffa8e05f) } };
        for (auto& x : d)
        {
            auto r = std::make_unique<Row>(); r->name = x.nm; r->c = x.c;
            r->on = &panel.add<Toggle>(a, x.on, "ON");
            panel.addAndMakeVisible(r->lv); r->att = std::make_unique<APVTS::SliderAttachment>(a, x.lv, r->lv); r->lv.setPopupDisplayEnabled(true, true, nullptr);
            r->lv.setColour(Slider::trackColourId, x.c); r->lv.setColour(Slider::thumbColourId, x.c);
            r->f1 = &panel.add<Toggle>(a, String("f1_src_") + x.sid, "FILTER 1"); r->f2 = &panel.add<Toggle>(a, String("f2_src_") + x.sid, "FILTER 2");
            rows.push_back(std::move(r));
        }
        fon1 = &panel.add<Toggle>(a, "f1_on", "FILTER 1  ON"); fon2 = &panel.add<Toggle>(a, "f2_on", "FILTER 2  ON"); route = &panel.add<Combo>(a, "f_route");
        panel.addAndMakeVisible(info);
        for (auto& r : rows) { r->lbl.setText(r->name, dontSendNotification); r->lbl.setFont(Font(FontOptions(14.f, Font::bold))); r->lbl.setColour(Label::textColourId, col::text); panel.addAndMakeVisible(r->lbl); }
        for (auto* l : { &h1, &h2, &h3 }) { l->setFont(Font(FontOptions(11.f, Font::bold))); l->setColour(Label::textColourId, col::dim); panel.addAndMakeVisible(*l); }
        h1.setText("SOURCE", dontSendNotification); h2.setText("LEVEL", dontSendNotification); h3.setText("GOES THROUGH", dontSendNotification); h3.setJustificationType(Justification::centred);
        nameSub = std::make_unique<NameSub>(p, [this, &p] { for (int i = 0; i < 3; ++i) rows[(size_t) i]->lbl.setText(p.oscLabel(i), dontSendNotification); });
        for (int i = 0; i < 3; ++i) rows[(size_t) i]->lbl.setText(p.oscLabel(i), dontSendNotification);
        info.setText("Pick which filter each sound goes through (none selected = straight to the output). Filter routing: Serie or Parallel.", dontSendNotification);
        info.setColour(Label::textColourId, col::dim); info.setFont(Font(FontOptions(12.f)));
    }
    void resized() override
    {
        panel.setBounds(getLocalBounds().reduced(8));
        auto r = panel.getLocalBounds().reduced(12); r.removeFromTop(24);
        auto hdr = r.removeFromTop(22); h1.setBounds(hdr.getX() + 4, hdr.getY(), 100, 22); h2.setBounds(hdr.getX() + 210, hdr.getY(), 100, 22); h3.setBounds(hdr.getRight() - 230, hdr.getY(), 230, 22);
        const int rh = jmin(64, (r.getHeight() - 90) / (int) rows.size());
        for (auto& row : rows)
        {
            auto l = r.removeFromTop(rh).reduced(0, 4); { auto nb = l.removeFromLeft(130); row->lbl.setBounds(nb.withTrimmedLeft(14)); }
            row->on->setBounds(l.removeFromLeft(36).reduced(2)); l.removeFromLeft(10);
            row->f2->setBounds(l.removeFromRight(110).reduced(2)); row->f1->setBounds(l.removeFromRight(110).reduced(2)); l.removeFromRight(14);
            row->lv.setBounds(l);
        }
        r.removeFromTop(14);
        auto b = r.removeFromTop(30);
        fon1->setBounds(b.removeFromLeft(150).reduced(2)); fon2->setBounds(b.removeFromLeft(150).reduced(2)); b.removeFromLeft(20); route->setBounds(b.removeFromLeft(180).reduced(2));
        r.removeFromTop(6); info.setBounds(r.removeFromTop(24));
    }
};

// ====================================================================== GLOBAL: panic, tamano, ayuda
struct GlobalPage : Component
{
    Panel panel { "GLOBAL" };
    TextButton panic { "PANIC  -  stop all sound" }, tour { "Replay introduction tour" }, folder { "Open presets folder" }, wizard { "Kick wizard..." }, sz[6];
    std::function<void()> onWizard;
    Label szLbl, note, srcLbl, srcHelp; std::unique_ptr<DragHandle> hVel, hKey, hRnd;
    std::function<void()> onPanic, onTour; std::function<void(int)> onSize, onSkin;
    ComboBox skinBox; Label skinLbl;
    explicit GlobalPage(HardKickProcessor& p)
    {
        hVel = std::make_unique<DragHandle>(p, hk::S_Vel, "VELOCITY"); hKey = std::make_unique<DragHandle>(p, hk::S_Key, "KEY"); hRnd = std::make_unique<DragHandle>(p, hk::S_Rand, "RANDOM");
        for (auto* h : { hVel.get(), hKey.get(), hRnd.get() }) panel.addAndMakeVisible(*h);
        srcLbl.setText("EXTRA MODULATION SOURCES  (drag onto any knob)", dontSendNotification); srcLbl.setColour(Label::textColourId, col::dim); panel.addAndMakeVisible(srcLbl);
        srcHelp.setText("VELOCITY = how hard the note is played  |  KEY = pitch of the note  |  RANDOM = a new random value on every note", dontSendNotification); srcHelp.setColour(Label::textColourId, col::dim.darker(0.1f)); srcHelp.setFont(Font(FontOptions(12.f))); panel.addAndMakeVisible(srcHelp);
        addAndMakeVisible(panel);
        const char* n[] = { "50%", "75%", "100%", "125%", "150%", "200%" };
        for (int i = 0; i < 6; ++i) { sz[i].setButtonText(n[i]); panel.addAndMakeVisible(sz[i]); sz[i].onClick = [this, i] { if (onSize) onSize(i); }; }
        for (auto* b : { &panic, &tour, &folder, &wizard }) panel.addAndMakeVisible(*b);
        wizard.setTooltip("Answer 5 questions (style, punch, distortion, tail, key) and get a kick tuned to your track"); wizard.onClick = [this] { if (onWizard) onWizard(); };
        panic.setColour(TextButton::buttonColourId, col::warn.darker(0.5f)); panic.setColour(TextButton::textColourOffId, Colours::white);
        panic.onClick = [this] { if (onPanic) onPanic(); }; tour.onClick = [this] { if (onTour) onTour(); };
        folder.onClick = [] { HardKickProcessor::presetsRoot().revealToUser(); };
        szLbl.setText("PLUGIN SIZE  (or drag the window corner: any custom size is remembered)", dontSendNotification); szLbl.setColour(Label::textColourId, col::dim); panel.addAndMakeVisible(szLbl);
        skinLbl.setText("SKIN  (colour theme)", dontSendNotification); skinLbl.setColour(Label::textColourId, col::dim); panel.addAndMakeVisible(skinLbl);
        panel.addAndMakeVisible(skinBox);
        for (size_t i = 0; i < skins().size(); ++i) skinBox.addItem(skins()[i].name, (int) i + 1);
        skinBox.setSelectedId(loadSkinIndex() + 1, dontSendNotification);
        skinBox.onChange = [this] { if (onSkin) onSkin(skinBox.getSelectedId() - 1); };
        note.setText("Buffer size and audio device are controlled by your DAW (plugin) or by the Options menu (Standalone).", dontSendNotification);
        note.setColour(Label::textColourId, col::dim); panel.addAndMakeVisible(note);
    }
    void resized() override
    {
        panel.setBounds(getLocalBounds().reduced(8));
        auto r = panel.getLocalBounds().reduced(20); r.removeFromTop(28);
        panic.setBounds(r.removeFromTop(48).removeFromLeft(320)); r.removeFromTop(24);
        szLbl.setBounds(r.removeFromTop(20));
        auto row = r.removeFromTop(36); for (int i = 0; i < 6; ++i) sz[i].setBounds(row.removeFromLeft(110).reduced(2));
        r.removeFromTop(24);
        skinLbl.setBounds(r.removeFromTop(20)); skinBox.setBounds(r.removeFromTop(32).removeFromLeft(320).reduced(2)); r.removeFromTop(24);
        auto row2 = r.removeFromTop(36); tour.setBounds(row2.removeFromLeft(220).reduced(2)); folder.setBounds(row2.removeFromLeft(220).reduced(2)); wizard.setBounds(row2.removeFromLeft(220).reduced(2));
        r.removeFromTop(24); srcLbl.setBounds(r.removeFromTop(20));
        auto row3 = r.removeFromTop(36); hVel->setBounds(row3.removeFromLeft(140).reduced(2)); hKey->setBounds(row3.removeFromLeft(140).reduced(2)); hRnd->setBounds(row3.removeFromLeft(140).reduced(2));
        r.removeFromTop(4); srcHelp.setBounds(r.removeFromTop(20)); r.removeFromTop(24); note.setBounds(r.removeFromTop(24));
    }
};

struct SoundPage : Component
{
    std::vector<std::unique_ptr<Component>> kids;
    OscPanel* osc[3]; NoisePanel* noise; TransientPanel* trans; SubPanel* sub; FilterSection* filt;
    explicit SoundPage(HardKickProcessor& p)
    {
        for (int i = 0; i < 3; ++i) { auto c = std::make_unique<OscPanel>(p, i); osc[i] = c.get(); addAndMakeVisible(*c); kids.push_back(std::move(c)); }
        { auto c = std::make_unique<NoisePanel>(p); noise = c.get(); addAndMakeVisible(*c); kids.push_back(std::move(c)); }
        { auto c = std::make_unique<TransientPanel>(p); trans = c.get(); addAndMakeVisible(*c); kids.push_back(std::move(c)); }
        { auto c = std::make_unique<SubPanel>(p); sub = c.get(); addAndMakeVisible(*c); kids.push_back(std::move(c)); }
        { auto c = std::make_unique<FilterSection>(p); filt = c.get(); addAndMakeVisible(*c); kids.push_back(std::move(c)); }
        // dado de cada panel: aleatoriza solo esa zona (el historial permite deshacer)
        auto dice = [&p](Panel& pn, std::vector<String> zones)
        { pn.onDice = [&p, zones](float amt) { p.historyTick(); for (auto& z : zones) p.randomizeZone(z, amt); p.historyTick(); }; };
        for (int i = 0; i < 3; ++i) dice(*osc[i], { "o" + String(i + 1) + "_" });
        dice(*noise, { "n_" }); dice(*trans, { "t_" }); dice(*sub, { "s_" }); dice(filt->f1, { "f1_" }); dice(filt->f2, { "f2_" });
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced(4);
        const int H = r.getHeight();
        auto top = r.removeFromTop((int) (H * (H < 520 ? 0.55f : 0.505f)));
        const int w = top.getWidth() / 4;
        for (int i = 0; i < 3; ++i) osc[i]->setBounds(Rectangle<int>(top.getX() + i * w, top.getY(), w, top.getHeight()).reduced(3));
        noise->setBounds(Rectangle<int>(top.getX() + 3 * w, top.getY(), w, top.getHeight()).reduced(3));
        const int W = r.getWidth();
        const int ws = (int) (W * 0.21f), wt = (int) (W * 0.27f);
        int x = r.getX();
        sub->setBounds(Rectangle<int>(x, r.getY(), ws, r.getHeight()).reduced(3)); x += ws;
        trans->setBounds(Rectangle<int>(x, r.getY(), wt, r.getHeight()).reduced(3)); x += wt;
        filt->setBounds(Rectangle<int>(x, r.getY(), r.getRight() - x, r.getHeight()).reduced(3));
    }
};

// ====================================================================== WAVE: editor de wavetable (armonicos, perfiles, guardar / importar)
struct WavePage : Component, Timer
{
    HardKickProcessor& proc; int osc = 0;
    TextButton oscBtn[3] { TextButton("OSC 1"), TextButton("OSC 2"), TextButton("OSC 3") };
    WavePreview view; HarmonicEditor harm; WaveDraw draw; TextButton drawBtn { "Draw wave" }, dSmooth { "Smooth" }, dNorm { "Normalise" }, dFlat { "Clear" }, dUndo { "Undo" }, dRedo { "Redo" }, phaseBtn { "Phase" };
    TextButton reset { "Reset all" }, odd { "Odd only" }, even { "Even only" }, saw { "Saw  1/n" }, square { "Square  1/n odd" }, tilt { "Soften highs" }, bright { "Brighten" }, rnd { "Random" }, save { "Save WT..." }, load { "Import WT..." };
    Label hint, wtName;
    std::unique_ptr<FileChooser> chooser;
    std::unique_ptr<Knob> posKnob; std::unique_ptr<NameSub> nameSub;
    explicit WavePage(HardKickProcessor& p) : proc(p), view(p.apvts, 0, &p.shared), harm(p.shared), draw(p.shared, p.apvts)
    {
        view.allowToggle = false; view.forcedMode = 0; harm.apvts = &p.apvts;
        addAndMakeVisible(view); addAndMakeVisible(harm); addChildComponent(draw);
        drawBtn.setClickingTogglesState(true); addAndMakeVisible(drawBtn);
        for (auto* b : { &dSmooth, &dNorm, &dFlat, &dUndo, &dRedo }) addChildComponent(*b);
        phaseBtn.setClickingTogglesState(true); addAndMakeVisible(phaseBtn);
        phaseBtn.setTooltip("Edit the PHASE of each harmonic instead of its level (changes the shape of the wave without changing its tone)");
        phaseBtn.onClick = [this] { harm.setPhaseMode(phaseBtn.getToggleState()); hint.setText(phaseBtn.getToggleState() ? String("PHASE: drag the bars up or down to rotate each harmonic (+-180 degrees). Same level, different wave shape: great for punchier kick attacks. Double-click to reset the phases.") : String("Drag across the bars to raise or lower each harmonic (100% = original, 0% = removed, 200% = +6 dB). Double-click the bars to reset. Works on any wavetable."), dontSendNotification); };
        drawBtn.setTooltip("Paint your own single-cycle waveform with the mouse (starts from the sound you hear now)");
        drawBtn.onClick = [this] { setDrawMode(drawBtn.getToggleState()); };
        dSmooth.onClick = [this] { draw.smooth(); }; dNorm.onClick = [this] { draw.normalise(); }; dFlat.onClick = [this] { draw.clearFlat(); }; dUndo.onClick = [this] { draw.undo(); }; dRedo.onClick = [this] { draw.redo(); };
        for (int i = 0; i < 3; ++i) { oscBtn[i].setClickingTogglesState(true); oscBtn[i].setRadioGroupId(7001); oscBtn[i].onClick = [this, i] { select(i); }; addAndMakeVisible(oscBtn[i]); }
        oscBtn[0].setToggleState(true, dontSendNotification);
        nameSub = std::make_unique<NameSub>(p, [this] { for (int i = 0; i < 3; ++i) oscBtn[i].setButtonText(proc.oscLabel(i)); });
        for (int i = 0; i < 3; ++i) oscBtn[i].setButtonText(p.oscLabel(i));
        for (auto* b : { &reset, &odd, &even, &saw, &square, &tilt, &bright, &rnd, &save, &load }) addAndMakeVisible(*b);
        hint.setText("Drag across the bars to raise or lower each harmonic (100% = original, 0% = removed, 200% = +6 dB). Double-click the bars to reset. Works on any wavetable.", dontSendNotification);
        hint.setColour(Label::textColourId, col::dim); hint.setFont(Font(FontOptions(12.f))); addAndMakeVisible(hint);
        wtName.setColour(Label::textColourId, col::text); wtName.setFont(Font(FontOptions(13.f, Font::bold))); addAndMakeVisible(wtName);
        auto setAll = [this](std::function<float(int)> f) { for (int k = 0; k < hk::Shared::kHarm; ++k) proc.shared.harm[osc][k] = jlimit(0.f, 2.f, f(k + 1)); proc.shared.applyHarm(osc); repaint(); harm.repaint(); view.repaint(); };
        reset.onClick = [this, setAll] { for (auto& v : proc.shared.harmPh[osc]) v = 0.f; setAll([](int) { return 1.f; }); };
        odd.onClick = [setAll] { setAll([](int h) { return (h & 1) ? 1.f : 0.f; }); };
        even.onClick = [setAll] { setAll([](int h) { return (h == 1 || !(h & 1)) ? 1.f : 0.f; }); };
        saw.onClick = [setAll] { setAll([](int h) { return 2.f / (float) h; }); };
        square.onClick = [setAll] { setAll([](int h) { return (h & 1) ? 2.f / (float) h : 0.f; }); };
        tilt.onClick = [this, setAll] { auto cur = std::vector<float>(proc.shared.harm[osc], proc.shared.harm[osc] + hk::Shared::kHarm); setAll([cur](int h) { return cur[(size_t) h - 1] * (1.f - 0.035f * (float) (h - 1)); }); };
        bright.onClick = [this, setAll] { auto cur = std::vector<float>(proc.shared.harm[osc], proc.shared.harm[osc] + hk::Shared::kHarm); setAll([cur](int h) { return cur[(size_t) h - 1] * (1.f + 0.03f * (float) (h - 1)); }); };
        rnd.onClick = [setAll] { juce::Random r; setAll([&r](int h) { return h == 1 ? 1.f : r.nextFloat() * 1.6f; }); };
        save.onClick = [this]
        {
            chooser = std::make_unique<FileChooser>("Save wavetable as WAV", HardKickProcessor::wavetablesFolder().getChildFile("My Wavetable " + String(osc + 1) + ".wav"), "*.wav");
            Component::SafePointer<WavePage> sp(this);
            chooser->launchAsync(FileBrowserComponent::saveMode | FileBrowserComponent::canSelectFiles | FileBrowserComponent::warnAboutOverwriting,
                                 [sp](const FileChooser& fc) { if (sp != nullptr && fc.getResult() != File()) sp->proc.saveWavetable(sp->osc, fc.getResult()); });
        };
        load.onClick = [this]
        {
            chooser = std::make_unique<FileChooser>("Import wavetable (any WAV: 2048-sample frames, or a single cycle)", HardKickProcessor::wavetablesFolder(), "*.wav;*.aif;*.aiff;*.flac;*.ogg");
            Component::SafePointer<WavePage> sp(this);
            chooser->launchAsync(FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
                                 [sp](const FileChooser& fc) { if (sp != nullptr && fc.getResult().existsAsFile()) sp->proc.loadWavetable(sp->osc, fc.getResult()); });
        };
        save.setTooltip("Save this oscillator's wavetable (with your harmonic edits) as a WAV: re-import it later or use it in Serum / Vital");
        posKnob = std::make_unique<Knob>(p.apvts, "o1_pos", "Position");
        addAndMakeVisible(*posKnob);
        startTimerHz(4);
    }
    void setDrawMode(bool on)
    {
        draw.setVisible(on); dSmooth.setVisible(on); dNorm.setVisible(on); dFlat.setVisible(on); dUndo.setVisible(on); dRedo.setVisible(on); phaseBtn.setVisible(!on);
        harm.setVisible(!on); for (auto* b : { &reset, &odd, &even, &saw, &square, &tilt, &bright, &rnd }) b->setVisible(!on);
        hint.setText(on ? String("Paint one cycle with the mouse. Smooth rounds sharp edges, Normalise fills the full height, Clear flattens. Save WT... keeps it as a WAV. Your drawing is stored in the project.")
                        : String("Drag across the bars to raise or lower each harmonic (100% = original, 0% = removed, 200% = +6 dB). Double-click the bars to reset. Works on any wavetable."), dontSendNotification);
        if (on) draw.setOsc(osc);
        resized();
    }
    void select(int i)
    {
        osc = i; view.setOsc(i); harm.setOsc(i); draw.setOsc(i);
        posKnob.reset(); posKnob = std::make_unique<Knob>(proc.apvts, "o" + String(i + 1) + "_pos", "Position"); addAndMakeVisible(*posKnob); resized();
        timerCallback(); repaint();
    }
    void timerCallback() override
    {
        String n = "Built-in morph table"; { const SpinLock::ScopedLockType l(proc.shared.lock); if (proc.shared.wtOrig[osc] != nullptr) n = proc.shared.wtOrig[osc]->name; }
        wtName.setText(proc.oscLabel(osc) + ":  " + n + (proc.shared.harmNeutral(osc) ? "" : "   (harmonics edited)"), dontSendNotification);
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced(8);
        auto top = r.removeFromTop(30);
        for (int i = 0; i < 3; ++i) oscBtn[i].setBounds(top.removeFromLeft(84).reduced(2, 2));
        top.removeFromLeft(10); wtName.setBounds(top.removeFromLeft(top.getWidth() - 490)); phaseBtn.setBounds(top.removeFromLeft(120).reduced(2, 2)); drawBtn.setBounds(top.removeFromLeft(120).reduced(2, 2));
        load.setBounds(top.removeFromLeft(120).reduced(2, 2)); save.setBounds(top.removeFromLeft(120).reduced(2, 2));
        auto mid = r.removeFromTop((int) (r.getHeight() * 0.42f));
        posKnob->setBounds(mid.removeFromRight(90));
        view.setBounds(mid.reduced(0, 2));
        hint.setBounds(r.removeFromBottom(22));
        auto row = r.removeFromBottom(32); const auto rowFull = row;
        { const int n = 8; const int w = row.getWidth() / n; TextButton* bs[] = { &reset, &odd, &even, &saw, &square, &tilt, &bright, &rnd }; for (auto* b : bs) b->setBounds(row.removeFromLeft(w).reduced(2, 2)); }
        harm.setBounds(r.reduced(0, 2)); draw.setBounds(harm.getBounds());
        { auto rw = rowFull; const int w = rw.getWidth() / 8; for (auto* b : { &dSmooth, &dNorm, &dFlat, &dUndo, &dRedo }) b->setBounds(rw.removeFromLeft(w).reduced(2, 2)); }
    }
    void paint(Graphics& g) override { paintRaised(g, getLocalBounds().toFloat().reduced(2.f)); }
};
} // namespace hkui
