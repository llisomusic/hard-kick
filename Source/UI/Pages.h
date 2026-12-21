#pragma once
#include "Widgets.h"

namespace hkui
{
inline float rawParam(APVTS& a, const String& id) { return *a.getRawParameterValue(id); }

// ====================================================================== OSC
struct OscPanel : Panel, Timer
{
    HardKickProcessor& proc; int o;
    Toggle *on, *track, *sloop, *strack;
    Combo *mode, *w1m, *w2m, *fmsrc;
    WavePreview* wave;
    Toggle* pol; Knob* stretch;
    Knob *pos, *level, *pan, *phase, *rnd, *oct, *semi, *fine, *pe, *uni, *det, *blend, *spread, *w1a, *w2a, *fmratio, *sstart, *sroot;
    TextButton *load, *clear, *wtLoad, *wtClear;
    Label* sname;
    std::unique_ptr<FileChooser> chooser;
    int lastMode = -1; int lastFm = -1;

    OscPanel(HardKickProcessor& p, int idx) : Panel("OSC " + String(idx + 1)), proc(p), o(idx)
    {
        auto& a = p.apvts; const String s = "o" + String(idx + 1) + "_";
        on = &add<Toggle>(a, s + "on", "ON");
        mode = &add<Combo>(a, s + "mode");
        wave = &add<WavePreview>(a, idx, &p.shared);
        wtLoad = &add<TextButton>("Import WT..."); wtClear = &add<TextButton>("X");
        pos = &add<Knob>(a, s + "pos", "Position");   level = &add<Knob>(a, s + "level", "Level");
        pan = &add<Knob>(a, s + "pan", "Pan");        phase = &add<Knob>(a, s + "phase", "Phase", L"\u00b0");
        rnd = &add<Knob>(a, s + "rand", "Rand Ph", "%");
        oct = &add<Knob>(a, s + "oct", "Octave");     semi = &add<Knob>(a, s + "semi", "Semi");
        fine = &add<Knob>(a, s + "fine", "Fine");     pe = &add<Knob>(a, s + "pe", "Pitch Env");
        track = &add<Toggle>(a, s + "track", "KEY");
        pol = &add<Toggle>(a, s + "pol", "INV"); stretch = &add<Knob>(a, s + "stretch", "PE Stretch");
        w1m = &add<Combo>(a, s + "w1m"); w1a = &add<Knob>(a, s + "w1a", "Warp 1");
        w2m = &add<Combo>(a, s + "w2m"); w2a = &add<Knob>(a, s + "w2a", "Warp 2");
        fmsrc = &add<Combo>(a, s + "fmsrc"); fmratio = &add<Knob>(a, s + "fmratio", "FM Ratio");
        uni = &add<Knob>(a, s + "uni", "Unison");     det = &add<Knob>(a, s + "det", "Detune");
        blend = &add<Knob>(a, s + "blend", "Blend");  spread = &add<Knob>(a, s + "spread", "Stereo");
        sstart = &add<Knob>(a, s + "sstart", "Start"); sroot = &add<Knob>(a, s + "sroot", "Root Note");
        sloop = &add<Toggle>(a, s + "sloop", "LOOP"); strack = &add<Toggle>(a, s + "strack", "PITCH TRACK");
        load = &add<TextButton>("Load sample..."); clear = &add<TextButton>("X");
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
            chooser = std::make_unique<FileChooser>("Import wavetable (any WAV: 2048-sample frames, or a single cycle)", File(), "*.wav;*.aif;*.aiff;*.flac;*.ogg");
            Component::SafePointer<OscPanel> sp(this);
            chooser->launchAsync(FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
                                 [sp](const FileChooser& fc) { if (sp != nullptr && fc.getResult().existsAsFile()) sp->proc.loadWavetable(sp->o, fc.getResult()); });
        };
        wtClear->onClick = [this] { proc.clearWavetable(o); };
        startTimerHz(10);
        timerCallback();
    }

    void timerCallback() override
    {
        const int m = (int) rawParam(proc.apvts, "o" + String(o + 1) + "_mode");
        String nm = "No sample loaded";
        { const SpinLock::ScopedLockType l(proc.shared.lock); if (proc.shared.samples[o] != nullptr) nm = proc.shared.samples[o]->name; }
        if (sname->getText() != nm) sname->setText(nm, dontSendNotification);
        String wn = "Import WT...";
        { const SpinLock::ScopedLockType l(proc.shared.lock); if (proc.shared.wts[o] != nullptr) wn = "WT: " + proc.shared.wts[o]->name; }
        if (wtLoad->getButtonText() != wn) wtLoad->setButtonText(wn);
        const int fmNow = (((int) rawParam(proc.apvts, "o" + String(o + 1) + "_w1m") == hk::W_FM) || ((int) rawParam(proc.apvts, "o" + String(o + 1) + "_w2m") == hk::W_FM)) ? 1 : 0;
        if (m != lastMode || fmNow != lastFm)
        {
            lastMode = m; lastFm = fmNow;
            const bool smp = m == 1;
            for (auto* c : std::vector<Component*> { pos, phase, rnd, w1m, w1a, w2m, w2a, uni, det, blend, spread, wave, wtLoad, wtClear }) c->setVisible(!smp);
            for (auto* c : std::vector<Component*> { fmsrc, fmratio }) c->setVisible(!smp && fmNow == 1);
            for (auto* c : std::vector<Component*> { sstart, sroot, sloop, strack, load, clear, sname }) c->setVisible(smp);
            resized();
        }
    }

    void resized() override
    {
        auto r = body();
        auto top = r.removeFromTop(24);
        on->setBounds(top.removeFromLeft(46).reduced(1)); pol->setBounds(top.removeFromLeft(42).reduced(1)); mode->setBounds(top.reduced(1));
        const bool smp = lastMode == 1;
        auto mid = r.removeFromTop((!smp && lastFm != 1) ? 72 : 54).reduced(2);
        { auto wr = mid; wtClear->setBounds(wr.removeFromRight(24)); wtLoad->setBounds(wr.removeFromRight(112).reduced(2, 0)); wave->setBounds(wr); }
        { auto m2 = mid; clear->setBounds(m2.removeFromRight(26)); load->setBounds(m2.removeFromRight(100).reduced(2, 0)); sname->setBounds(m2); }
        const float h = (float) r.getHeight();
        auto next = [&](float wgt, float total) { return r.removeFromTop((int) (h * wgt / total)); };
        if (!smp)
        {
            const float tot = 4.4f;
            grid(next(1.f, tot), 5, { pos, level, pan, phase, rnd }, 2);
            grid(next(1.f, tot), 6, { oct, semi, fine, pe, stretch, track }, 2);
            auto c = next(1.4f, tot);
            const bool fmOn = lastFm == 1; const int ncol = fmOn ? 3 : 2;
            const int cw = c.getWidth() / ncol;
            Component* combos[3] = { w1m, w2m, fmsrc }; Component* knobs[3] = { w1a, w2a, fmratio };
            for (int i = 0; i < ncol; ++i)
            {
                auto cell = Rectangle<int>(c.getX() + i * cw, c.getY(), cw, c.getHeight()).reduced(2);
                combos[i]->setBounds(cell.removeFromTop(22)); knobs[i]->setBounds(cell);
            }
            grid(r, 4, { uni, det, blend, spread }, 2);
        }
        else
        {
            const float tot = 3.f;
            auto a = next(1.f, tot);
            grid(a, 4, { sstart, level, pan, sroot }, 2);
            grid(next(1.f, tot), 5, { oct, semi, fine, pe, track }, 2);
            auto t = r.reduced(2);
            sloop->setBounds(t.removeFromLeft(t.getWidth() / 2).reduced(2, 6)); strack->setBounds(t.reduced(2, 6));
        }
    }
};

// ====================================================================== Noise / Transient / Sub
struct NoisePanel : Panel
{
    Toggle* on; Combo* type; std::vector<Component*> knobs; NoisePreview* prev;
    explicit NoisePanel(HardKickProcessor& p) : Panel("NOISE")
    {
        auto& a = p.apvts; prev = &add<NoisePreview>(a);
        on = &add<Toggle>(a, "n_on", "ON"); type = &add<Combo>(a, "n_type");
        knobs = { &add<Knob>(a, "n_level", "Level"), &add<Knob>(a, "n_att", "Attack", " ms"), &add<Knob>(a, "n_dec", "Decay", " ms"),
                  &add<Knob>(a, "n_hp", "HP", " Hz"), &add<Knob>(a, "n_lp", "LP", " Hz"), &add<Knob>(a, "n_width", "Stereo") };
    }
    void resized() override
    {
        auto r = body(); auto top = r.removeFromTop(24);
        on->setBounds(top.removeFromLeft(46).reduced(1)); type->setBounds(top.reduced(1));
        prev->setBounds(r.removeFromTop(44).reduced(1, 2));
        grid(r, 3, knobs, 2);
    }
};

struct TransientPanel : Panel
{
    HardKickProcessor& proc;
    Toggle* on; Combo* type; TextButton *load, *clear; Label* sname; std::vector<Component*> knobs; TransientPreview* prev = nullptr;
    std::unique_ptr<FileChooser> chooser;
    explicit TransientPanel(HardKickProcessor& p) : Panel("TRANSIENT"), proc(p)
    {
        auto& a = p.apvts;
        on = &add<Toggle>(a, "t_on", "ON"); type = &add<Combo>(a, "t_type");
        prev = &add<TransientPreview>(a, &p.shared);
        knobs = { &add<Knob>(a, "t_level", "Level"), &add<Knob>(a, "t_freq", "Freq", " Hz"), &add<Knob>(a, "t_dec", "Decay", " ms"),
                  &add<Knob>(a, "t_pan", "Pan"), &add<Knob>(a, "t_sstart", "Smp Start"),
                  &add<Knob>(a, "t_drop", "Pitch Drop", " st"), &add<Knob>(a, "t_drive", "Drive"), &add<Knob>(a, "t_hp", "HP", " Hz"),
                  &add<Knob>(a, "t_att", "Attack", " ms"), &add<Knob>(a, "t_delay", "Delay", " ms") };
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
        refreshName();
    }
    void refreshName()
    {
        String nm = "-";
        { const SpinLock::ScopedLockType l(proc.shared.lock); if (proc.shared.samples[3] != nullptr) nm = proc.shared.samples[3]->name; }
        sname->setText(nm, dontSendNotification);
    }
    void resized() override
    {
        auto r = body(); auto top = r.removeFromTop(24);
        on->setBounds(top.removeFromLeft(46).reduced(1)); type->setBounds(top.reduced(1));
        auto bot = r.removeFromBottom(24);
        clear->setBounds(bot.removeFromRight(26)); load->setBounds(bot.removeFromRight(80).reduced(2, 0)); sname->setBounds(bot);
        prev->setBounds(r.removeFromTop(44).reduced(1, 2));
        grid(r, 5, knobs, 2);
    }
};

struct SubPanel : Panel
{
    Toggle* on; Combo* wave; std::vector<Component*> knobs; SubPreview* prev;
    explicit SubPanel(HardKickProcessor& p) : Panel("SUB")
    {
        auto& a = p.apvts; prev = &add<SubPreview>(a);
        on = &add<Toggle>(a, "s_on", "ON"); wave = &add<Combo>(a, "s_wave");
        knobs = { &add<Knob>(a, "s_level", "Level"), &add<Knob>(a, "s_oct", "Octave"), &add<Knob>(a, "s_phase", "Phase", L"\u00b0"),
                  &add<Knob>(a, "s_dec", "Decay", " ms"), &add<Knob>(a, "s_pe", "Pitch Env") };
    }
    void resized() override
    {
        auto r = body(); auto top = r.removeFromTop(24);
        on->setBounds(top.removeFromLeft(46).reduced(1)); wave->setBounds(top.reduced(1));
        prev->setBounds(r.removeFromTop(44).reduced(1, 2));
        grid(r, 3, knobs, 2);
    }
};

// ====================================================================== ENV
struct EnvPanel : Panel
{
    EnvPreview* prev; std::vector<Component*> knobs; bool compact = false;
    EnvPanel(HardKickProcessor& p, const String& title, const StringArray& ids, bool big, bool compactMode = false) : Panel(title), compact(compactMode)
    {
        auto& a = p.apvts;
        prev = &add<EnvPreview>(a, ids);
        const char* names[] = { "Attack", "Hold", "Decay", "Sustain", "Release", "Curve" };
        const char* suf[] = { " ms", " ms", " ms", "", " ms", "" };
        for (int i = 0; i < 6; ++i) knobs.push_back(&add<Knob>(a, ids[i], names[i], suf[i]));
        (void) big;
    }
    void resized() override
    {
        auto r = body();
        prev->setBounds(r.removeFromTop((int) (r.getHeight() * (compact ? 0.30f : 0.42f))).reduced(2));
        grid(r, 3, knobs, 2);
    }
};

struct SoundPage : Component
{
    std::vector<std::unique_ptr<Component>> kids;
    OscPanel* osc[3]; NoisePanel* noise; TransientPanel* trans; SubPanel* sub; std::unique_ptr<Component> ampOwner; Component* amp = nullptr;
    explicit SoundPage(HardKickProcessor& p)
    {
        for (int i = 0; i < 3; ++i) { auto c = std::make_unique<OscPanel>(p, i); osc[i] = c.get(); addAndMakeVisible(*c); kids.push_back(std::move(c)); }
        { auto c = std::make_unique<NoisePanel>(p); noise = c.get(); addAndMakeVisible(*c); kids.push_back(std::move(c)); }
        { auto c = std::make_unique<TransientPanel>(p); trans = c.get(); addAndMakeVisible(*c); kids.push_back(std::move(c)); }
        { auto c = std::make_unique<SubPanel>(p); sub = c.get(); addAndMakeVisible(*c); kids.push_back(std::move(c)); }
        { auto c = std::make_unique<EnvPanel>(p, "AMP ENV", StringArray { "a_att", "a_hold", "a_dec", "a_sus", "a_rel", "a_curve" }, false, true); amp = c.get(); addAndMakeVisible(*c); ampOwner = std::move(c); }
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced(4);
        auto top = r.removeFromTop((int) (r.getHeight() * 0.60f));
        const int w = top.getWidth() / 3;
        for (int i = 0; i < 3; ++i) osc[i]->setBounds(Rectangle<int>(top.getX() + i * w, top.getY(), w, top.getHeight()).reduced(3));
        const int w2 = r.getWidth() / 4;
        noise->setBounds(Rectangle<int>(r.getX(), r.getY(), w2, r.getHeight()).reduced(3));
        trans->setBounds(Rectangle<int>(r.getX() + w2, r.getY(), w2, r.getHeight()).reduced(3));
        sub->setBounds(Rectangle<int>(r.getX() + 2 * w2, r.getY(), w2, r.getHeight()).reduced(3));
        amp->setBounds(Rectangle<int>(r.getX() + 3 * w2, r.getY(), w2, r.getHeight()).reduced(3));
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
        items = { &add<Toggle>(a, "g_mono", "MONO"), &add<Toggle>(a, "g_oneshot", "ONE-SHOT"), &add<Toggle>(a, "g_keytrack", "KEY TRACK"),
                  &add<Knob>(a, "g_root", "Fixed Note"), &add<Knob>(a, "g_tune", "Tune", " st"), &add<Knob>(a, "g_velsens", "Vel Sens") };
    }
    void resized() override
    {
        auto r = body();
        auto t = r.removeFromTop(86);
        const int w = t.getWidth();
        items[0]->setBounds(t.removeFromTop(26).reduced(2, 2)); items[1]->setBounds(t.removeFromTop(26).reduced(2, 2)); items[2]->setBounds(t.removeFromTop(26).reduced(2, 2));
        (void) w;
        grid(r, 1, { items[3], items[4], items[5] }, 2);
    }
};

struct EnvPage : Component
{
    PitchEnvPanel pitch; EnvPanel amp; GlobalPanel global; EnvPanel e1, e2, e3;
    explicit EnvPage(HardKickProcessor& p)
        : pitch(p),
          amp(p, "AMP ENVELOPE", { "a_att", "a_hold", "a_dec", "a_sus", "a_rel", "a_curve" }, true),
          global(p),
          e1(p, "ENV 1", { "e1_a", "e1_h", "e1_d", "e1_s", "e1_r", "e1_curve" }, false),
          e2(p, "ENV 2", { "e2_a", "e2_h", "e2_d", "e2_s", "e2_r", "e2_curve" }, false),
          e3(p, "ENV 3", { "e3_a", "e3_h", "e3_d", "e3_s", "e3_r", "e3_curve" }, false)
    {
        for (auto* c : std::vector<Component*> { &pitch, &amp, &global, &e1, &e2, &e3 }) addAndMakeVisible(*c);
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced(4);
        auto top = r.removeFromTop((int) (r.getHeight() * 0.54f));
        pitch.setBounds(top.removeFromLeft((int) (top.getWidth() * 0.6f)).reduced(3)); amp.setBounds(top.reduced(3));
        const int gw = (int) (r.getWidth() * 0.16f);
        global.setBounds(r.removeFromLeft(gw).reduced(3));
        const int w = r.getWidth() / 3;
        e1.setBounds(Rectangle<int>(r.getX(), r.getY(), w, r.getHeight()).reduced(3));
        e2.setBounds(Rectangle<int>(r.getX() + w, r.getY(), w, r.getHeight()).reduced(3));
        e3.setBounds(Rectangle<int>(r.getX() + 2 * w, r.getY(), w, r.getHeight()).reduced(3));
    }
};

// ====================================================================== FILTER
struct FilterPanel : Panel
{
    Toggle* on; Combo* type; FilterResponse* resp; std::vector<Component*> knobs, srcs;
    FilterPanel(HardKickProcessor& p, int f) : Panel("FILTER " + String(f))
    {
        auto& a = p.apvts; const String s = "f" + String(f) + "_";
        on = &add<Toggle>(a, s + "on", "ON"); type = &add<Combo>(a, s + "type");
        resp = &add<FilterResponse>(a, s);
        knobs = { &add<Knob>(a, s + "cut", "Cutoff", " Hz"), &add<Knob>(a, s + "res", "Resonance"), &add<Knob>(a, s + "drive", "Drive"),
                  &add<Knob>(a, s + "mix", "Mix"), &add<Knob>(a, s + "ktrack", "Key Track") };
        const char* ids[] = { "o1", "o2", "o3", "n", "t", "s" }; const char* nm[] = { "OSC 1", "OSC 2", "OSC 3", "NOISE", "TRANS", "SUB" };
        for (int i = 0; i < 6; ++i) srcs.push_back(&add<Toggle>(a, s + "src_" + ids[i], nm[i]));
    }
    void resized() override
    {
        auto r = body(); auto top = r.removeFromTop(26);
        on->setBounds(top.removeFromLeft(46).reduced(1)); type->setBounds(top.reduced(1));
        auto src = r.removeFromBottom(30);
        grid(src, 6, srcs, 3);
        auto kn = r.removeFromBottom(90);
        grid(kn, 5, knobs, 2);
        resp->setBounds(r.reduced(2));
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
    APVTS& a; int idx; Combo *shape, *div, *mode; Knob *rate, *phase, *fade, *smooth; Toggle* sync;
    LfoPreview* prev; CurveEditor* curve;
    std::vector<std::unique_ptr<Component>> owned;
    int lastShape = -1;

    template <typename T, typename... A> T& add(A&&... args)
    { auto p = std::make_unique<T>(std::forward<A>(args)...); T& r = *p; addAndMakeVisible(r); owned.push_back(std::move(p)); return r; }

    LfoCtl(HardKickProcessor& p, int i) : a(p.apvts), idx(i)
    {
        const String s = "l" + String(i + 1) + "_";
        shape = &add<Combo>(a, s + "shape"); mode = &add<Combo>(a, s + "mode"); div = &add<Combo>(a, s + "div");
        rate = &add<Knob>(a, s + "rate", "Rate", " Hz"); sync = &add<Toggle>(a, s + "sync", "BPM SYNC");
        phase = &add<Knob>(a, s + "phase", "Phase"); fade = &add<Knob>(a, s + "fade", "Fade In", " ms"); smooth = &add<Knob>(a, s + "smooth", "Smooth", " ms");
        prev = &add<LfoPreview>(a, i, p.shared);
        curve = &add<CurveEditor>(&p.shared.lfoCurve[(size_t) i]);
        curve->colour = col::accent2;
        startTimerHz(10);
    }
    void timerCallback() override
    {
        const int sh = (int) rawParam(a, "l" + String(idx + 1) + "_shape");
        if (sh != lastShape) { lastShape = sh; curve->setVisible(sh == 6); prev->setVisible(sh != 6); resized(); }
    }
    void resized() override
    {
        auto r = getLocalBounds();
        auto top = r.removeFromTop(26);
        shape->setBounds(top.removeFromLeft(top.getWidth() * 3 / 5).reduced(1)); mode->setBounds(top.reduced(1));
        auto row = r.removeFromTop(92);
        auto left = row.removeFromLeft(row.getWidth() / 4);
        rate->setBounds(left);
        auto sc = row.removeFromLeft(row.getWidth() / 3);
        sync->setBounds(sc.removeFromTop(30).reduced(3, 3)); div->setBounds(sc.removeFromTop(30).reduced(3, 3));
        grid(row, 3, { phase, fade, smooth }, 2);
        auto vis = r.reduced(2);
        prev->setBounds(vis); curve->setBounds(vis);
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
    Combo src, dst; Slider amt { Slider::LinearHorizontal, Slider::TextBoxRight };
    std::unique_ptr<APVTS::SliderAttachment> att;
    MatrixRow(APVTS& a, int i) : src(a, "mm" + String(i + 1) + "_src"), dst(a, "mm" + String(i + 1) + "_dst")
    {
        addAndMakeVisible(src); addAndMakeVisible(dst); addAndMakeVisible(amt);
        amt.setTextBoxStyle(Slider::TextBoxRight, false, 56, 18);
        amt.setNumDecimalPlacesToDisplay(2);
        att = std::make_unique<APVTS::SliderAttachment>(a, "mm" + String(i + 1) + "_amt", amt);
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced(1);
        src.setBounds(r.removeFromLeft(r.getWidth() * 3 / 10).reduced(1));
        dst.setBounds(r.removeFromLeft(r.getWidth() * 4 / 7).reduced(1));
        amt.setBounds(r.reduced(1));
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
        const int half = hk::kNumMod / 2;
        auto left = r.removeFromLeft(r.getWidth() / 2);
        const int rh = jmin(32, left.getHeight() / half);
        for (int i = 0; i < half; ++i)
        {
            rows[(size_t) i]->setBounds(left.getX(), left.getY() + i * rh, left.getWidth() - 4, rh);
            rows[(size_t) (i + half)]->setBounds(r.getX() + 4, r.getY() + i * rh, r.getWidth() - 4, rh);
        }
    }
};

struct MacroPanel : Panel
{
    std::vector<Component*> k;
    explicit MacroPanel(HardKickProcessor& p) : Panel("MACROS")
    { for (int i = 1; i <= hk::kNumMacro; ++i) k.push_back(&add<Knob>(p.apvts, "mac" + String(i), "Macro " + String(i))); }
    void resized() override { grid(body(), hk::kNumMacro, k, 2); }
};

struct ModPage : Component
{
    LfoSection lfo; MacroPanel macros; MatrixPanel matrix;
    explicit ModPage(HardKickProcessor& p) : lfo(p), macros(p), matrix(p)
    { addAndMakeVisible(lfo); addAndMakeVisible(macros); addAndMakeVisible(matrix); }
    void resized() override
    {
        auto r = getLocalBounds().reduced(4);
        lfo.setBounds(r.removeFromLeft((int) (r.getWidth() * 0.38f)).reduced(3));
        macros.setBounds(r.removeFromTop(104).reduced(3));
        matrix.setBounds(r.reduced(3));
    }
};
} // namespace hkui
