#include "PluginEditor.h"
#include "Pages.h"
#include "FxPage.h"
#include "PresetBrowser.h"

namespace hkui
{
struct UtilityPanel : Panel
{
    std::vector<Component*> knobs;
    explicit UtilityPanel(HardKickProcessor& p) : Panel("UTILITY")
    {
        auto& a = p.apvts;
        knobs = { &add<Knob>(a, "m_gain", "Volume", " dB"), &add<Knob>(a, "m_pan", "Pan"), &add<Knob>(a, "m_width", "Width"),
                  &add<Knob>(a, "m_mid", "Mid", " dB"), &add<Knob>(a, "m_side", "Side", " dB"), &add<Knob>(a, "m_mono", "Mono below", " Hz") };
    }
    void resized() override { grid(body(), 3, knobs, 4); }
};

struct LimiterPanel : Panel
{
    Toggle* limit; MeterView* meter; Knob* ceil;
    explicit LimiterPanel(HardKickProcessor& p) : Panel("LIMITER  (last stage)")
    {
        auto& a = p.apvts;
        limit = &add<Toggle>(a, "m_limit", "LIMITER ON");
        ceil = &add<Knob>(a, "m_ceil", "Ceiling", " dB");
        meter = &add<MeterView>(p);
    }
    void resized() override
    {
        auto r = body();
        meter->setBounds(r.removeFromRight(30).reduced(2));
        limit->setBounds(r.removeFromTop(30).reduced(4, 3)); ceil->setBounds(r);
    }
};

struct InflatorPanel : Panel
{
    Toggle* on; Toggle* clip; std::vector<Component*> knobs;
    explicit InflatorPanel(HardKickProcessor& p) : Panel("INFLATOR  (soft clipper: louder, thicker kick)")
    {
        auto& a = p.apvts;
        on = &add<Toggle>(a, "m_infl_on", "INFLATOR ON"); clip = &add<Toggle>(a, "m_infl_clip", "CLIP 0 dB");
        knobs = { &add<Knob>(a, "m_infl_in", "Input", " dB"), &add<Knob>(a, "m_infl_eff", "Effect", " %"), &add<Knob>(a, "m_infl_curve", "Curve"), &add<Knob>(a, "m_infl_out", "Output", " dB") };
    }
    void resized() override
    {
        auto r = body(); auto top = r.removeFromTop(30);
        on->setBounds(top.removeFromLeft(top.getWidth() / 2).reduced(3, 2)); clip->setBounds(top.reduced(3, 2));
        grid(r, 4, knobs, 2);
    }
};

struct KickInfoPanel : Panel
{
    HardKickProcessor& proc; TextButton btn { "ANALYZE" }, tuneBtn { "TUNE TO NOTE  v" }; Label key, freq, len, peak, lufsI, lufsM; Label cap[6];
    explicit KickInfoPanel(HardKickProcessor& p) : Panel("KICK ANALYSIS"), proc(p)
    {
        addAndMakeVisible(btn);
        const char* names[] = { "KEY", "FREQUENCY", "LENGTH", "PEAK", "LUFS (INTEGRATED)", "LUFS (MAX 400 ms)" };
        Label* v[] = { &key, &freq, &len, &peak, &lufsI, &lufsM };
        for (int i = 0; i < 6; ++i)
        {
            addAndMakeVisible(*v[i]); addAndMakeVisible(cap[i]);
            v[i]->setFont(Font(FontOptions(24.f, Font::bold))); v[i]->setColour(Label::textColourId, col::accent2); v[i]->setJustificationType(Justification::centred); v[i]->setText("-", dontSendNotification);
            cap[i].setText(names[i], dontSendNotification); cap[i].setFont(Font(FontOptions(10.f, Font::bold))); cap[i].setColour(Label::textColourId, col::dim); cap[i].setJustificationType(Justification::centred);
        }
        btn.onClick = [this] { analyse(); };
        addAndMakeVisible(tuneBtn);
        tuneBtn.setTooltip("Tunes the kick (Master Tune) so its body lands exactly on a note. Hardstyle kicks should be in key with the track.");
        tuneBtn.onClick = [this]
        {
            PopupMenu m; m.addItem(100, "Nearest note (fix the cents)"); m.addSeparator();
            static const char* nn[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
            for (int i = 0; i < 12; ++i) m.addItem(1 + i, String("Tune to ") + nn[i]);
            m.showMenuAsync(PopupMenu::Options().withTargetComponent(&tuneBtn), [this](int r)
            {
                if (r == 0) return;
                MouseCursor::showWaitCursor(); proc.historyTick();
                const float err = proc.tuneToNote(r == 100 ? -1 : r - 1);
                proc.historyTick(); MouseCursor::hideWaitCursor(); analyse();
                if (err > 9000.f) AlertWindow::showMessageBoxAsync(MessageBoxIconType::WarningIcon, "Tune", "Could not detect the pitch of this kick (is it silent?).");
            });
        };
    }
    void analyse()
    {
        const auto a = proc.analyseKick();
        if (!a.valid) { for (auto* l : { &key, &freq, &len, &peak, &lufsI, &lufsM }) l->setText("-", dontSendNotification); return; }
        key.setText(a.note.isEmpty() ? "-" : a.note + (a.cents >= 0 ? " +" : " ") + String((int) std::lround(a.cents)) + "c", dontSendNotification);
        freq.setText(String(a.f0, 1) + " Hz", dontSendNotification);
        len.setText(String(a.seconds, 2) + " s", dontSendNotification);
        peak.setText(String(a.peakDb, 1) + " dB", dontSendNotification);
        lufsI.setText(String(a.lufsI, 1), dontSendNotification);
        lufsM.setText(String(a.lufsM, 1), dontSendNotification);
    }
    void resized() override
    {
        auto r = body(); { auto side = r.removeFromRight(130); btn.setBounds(side.removeFromTop(side.getHeight() / 2).reduced(4, 2)); tuneBtn.setBounds(side.reduced(4, 2)); }
        Label* v[] = { &key, &freq, &len, &peak, &lufsI, &lufsM };
        const int w = r.getWidth() / 6;
        for (int i = 0; i < 6; ++i) { auto c = Rectangle<int>(r.getX() + i * w, r.getY(), w, r.getHeight()); cap[i].setBounds(c.removeFromTop(16)); v[i]->setBounds(c); }
    }
};

// medidores en vivo + escucha Mid/Side
struct MeterPanel : Panel, Timer
{
    HardKickProcessor& proc; TextButton mon[3] { TextButton("STEREO"), TextButton("MID"), TextButton("SIDE") }, resetBtn { "RESET PEAK" };
    explicit MeterPanel(HardKickProcessor& p) : Panel("LIVE METERS  /  LISTEN"), proc(p)
    {
        for (int i = 0; i < 3; ++i)
        {
            mon[i].setClickingTogglesState(true); mon[i].setRadioGroupId(5151); mon[i].setToggleState(i == p.monitorMode.load(), dontSendNotification);
            mon[i].setColour(TextButton::buttonOnColourId, i == 0 ? col::accent : col::warn); addAndMakeVisible(mon[i]);
            mon[i].onClick = [this, i] { proc.monitorMode = i; repaint(); };
        }
        mon[0].setTooltip("Normal stereo output"); mon[1].setTooltip("Listen to the MID only (L+R)/2 - mono content, where the kick lives");
        mon[2].setTooltip("Listen to the SIDE only (L-R)/2 - what makes the sound wide. Only for monitoring: export is not affected.");
        addAndMakeVisible(resetBtn); resetBtn.onClick = [this] { proc.resetTruePeak(); };
        startTimerHz(20);
    }
    ~MeterPanel() override { proc.monitorMode = 0; }   // nunca dejar el plugin en Mid/Side al cerrar la ventana
    void timerCallback() override { if (isShowing()) repaint(); }
    void resized() override
    {
        auto r = body(); auto row = r.removeFromBottom(26);
        for (auto& b : mon) b.setBounds(row.removeFromLeft(80).reduced(2, 2));
        resetBtn.setBounds(row.removeFromRight(100).reduced(2, 2));
    }
    static String db(float v) { return v <= -99.f ? String("-inf") : String(v, 1); }
    void paintOverChildren(Graphics& g) override
    {
        auto r = body().withTrimmedBottom(28).toFloat();
        const float lm = proc.meters.lufsM.load(), ls = proc.meters.lufsS.load(), corr = proc.meters.corr.load();
        const float tp = Decibels::gainToDecibels(proc.meters.tp.load(), -100.f);
        auto cell = [&](Rectangle<float> c, const String& cap, const String& val, Colour colr)
        {
            g.setColour(col::dim); g.setFont(Font(FontOptions(10.f, Font::bold))); g.drawText(cap, c.removeFromTop(13.f), Justification::centred);
            g.setColour(col::bg.getBrightness() > 0.55f ? colr.darker(0.6f) : colr);   // skin claro: cifras mas oscuras para que se lean
            g.setFont(Font(FontOptions(19.f, Font::bold))); g.drawText(val, c, Justification::centred);
        };
        const float w = r.getWidth() * 0.55f / 3.f;
        cell(r.removeFromLeft(w), "LUFS MOMENTARY", db(lm), col::accent2);
        cell(r.removeFromLeft(w), "LUFS SHORT (3 s)", db(ls), col::accent2);
        cell(r.removeFromLeft(w), "TRUE PEAK dBTP", db(tp), tp > -0.1f ? col::warn : col::accent2);
        // correlacion + barras RMS
        auto c = r.reduced(10.f, 0.f);
        g.setColour(col::dim); g.setFont(Font(FontOptions(10.f, Font::bold)));
        g.drawText("-1      PHASE CORRELATION      +1", c.removeFromTop(13.f), Justification::centred);
        auto cb = c.removeFromTop(13.f);
        g.setColour(col::knobTrack); g.fillRoundedRectangle(cb, 3.f);
        const float cx = cb.getCentreX(); const float px = cx + juce::jlimit(-1.f, 1.f, corr) * cb.getWidth() * 0.5f;
        g.setColour(corr < 0.f ? col::warn : col::accent); g.fillRect(Rectangle<float>(jmin(cx, px), cb.getY(), std::abs(px - cx), cb.getHeight()));
        g.setColour(col::text); g.drawVerticalLine((int) cx, cb.getY(), cb.getBottom());
        c.removeFromTop(4.f);
        g.setColour(col::dim); g.drawText("LEVEL  L / R (RMS)", c.removeFromTop(13.f), Justification::centred);
        const float rl = Decibels::gainToDecibels(proc.meters.rmsL.load(), -80.f), rr = Decibels::gainToDecibels(proc.meters.rmsR.load(), -80.f);
        for (int k = 0; k < 2; ++k)
        {
            auto b = c.removeFromTop(10.f); c.removeFromTop(2.f);
            g.setColour(col::knobTrack); g.fillRoundedRectangle(b, 2.f);
            const float f = jlimit(0.f, 1.f, ((k == 0 ? rl : rr) + 60.f) / 60.f);
            g.setColour(f > 0.95f ? col::warn : col::accent2.withAlpha(0.85f)); g.fillRoundedRectangle(b.withWidth(b.getWidth() * f), 2.f);
        }
        if (proc.monitorMode.load() != 0)
        {
            g.setColour(col::warn); g.setFont(Font(FontOptions(11.f, Font::bold)));
            g.drawText(proc.monitorMode.load() == 1 ? "LISTENING TO MID ONLY" : "LISTENING TO SIDE ONLY", getLocalBounds().withTrimmedTop(2).withTrimmedRight(30), Justification::topRight);
        }
    }
};

struct MasterPage : Component
{
    UtilityPanel util; InflatorPanel infl; LimiterPanel lim; KickInfoPanel info; MeterPanel meters;
    ScopeView scope; SpectrumView spec; MsChip mB { "MID", 0 }, sB { "SIDE", 1 }, bB { "MID + SIDE", 2 };
    Panel scopeP { "OSCILLOSCOPE" }, specP { "SPECTRUM" };
    TextButton refLoad { "LOAD REFERENCE KICK" }, refClear { "X" };   // kick de referencia (WAV propio) para comparar espectro y forma de onda
    std::shared_ptr<FileChooser> chooser;
    bool analysed = false;
    explicit MasterPage(HardKickProcessor& p) : util(p), infl(p), lim(p), info(p), meters(p), scope(p), spec(p)
    {
        addAndMakeVisible(util); addAndMakeVisible(infl); addAndMakeVisible(lim); addAndMakeVisible(info); addAndMakeVisible(meters); addAndMakeVisible(scopeP); addAndMakeVisible(specP);
        addAndMakeVisible(scope); addAndMakeVisible(spec);
        spec.mode = 2;
        int k = 0; for (auto* b : { &mB, &sB, &bB })
        { addAndMakeVisible(*b); const int mode = k++; b->onClick = [this, mode] { spec.mode = mode; scope.mode = mode; scope.repaint(); mB.on = mode == 0; sB.on = mode == 1; bB.on = mode == 2; mB.repaint(); sB.repaint(); bB.repaint(); spec.repaint(); }; }
        bB.on = true;
        addAndMakeVisible(refLoad); addAndMakeVisible(refClear);
        refLoad.setTooltip("Load a WAV of the kick you want to match: its spectrum (dashed) and waveform (white outline) are drawn over yours at the same loudness. Play KICK to compare.");
        refClear.setTooltip("Remove the reference kick");
        RefKick::get().restore(); refreshRef();
        refLoad.onClick = [this]
        {
            chooser = std::make_shared<FileChooser>("Reference kick (WAV / AIFF / FLAC)", File::getSpecialLocation(File::userMusicDirectory), "*.wav;*.aif;*.aiff;*.flac;*.mp3");
            chooser->launchAsync(FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [this](const FileChooser& fc)
            {
                const File f = fc.getResult(); if (f == File()) return;
                if (!RefKick::get().load(f)) AlertWindow::showMessageBoxAsync(MessageBoxIconType::WarningIcon, "Reference kick", "That file could not be read as audio.");
                refreshRef(); spec.update(); scope.repaint(); spec.repaint();
            });
        };
        refClear.onClick = [this] { RefKick::get().clear(); refreshRef(); spec.repaint(); scope.repaint(); };
    }
    void refreshRef()
    {
        const bool h = RefKick::get().has();
        refLoad.setButtonText(h ? "REF: " + RefKick::get().name : "LOAD REFERENCE KICK"); refClear.setVisible(h); resized();
    }
    void visibilityChanged() override
    {
        if (isVisible() && !analysed) { analysed = true; MessageManager::callAsync([sp = SafePointer<MasterPage>(this)] { if (sp != nullptr) sp->info.analyse(); }); }
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced(4);
        auto left = r.removeFromLeft(400);
        const int h = left.getHeight();
        util.setBounds(left.removeFromTop((int) (h * 0.32f)).reduced(3));
        infl.setBounds(left.removeFromTop((int) (h * 0.30f)).reduced(3));
        lim.setBounds(left.reduced(3));
        info.setBounds(r.removeFromTop(78).reduced(3));
        meters.setBounds(r.removeFromTop(118).reduced(3));
        auto top = r.removeFromTop((int) (r.getHeight() * 0.5f)).reduced(3);
        scopeP.setBounds(top); scope.setBounds(top.reduced(6).withTrimmedTop(20));
        auto bot = r.reduced(3);
        specP.setBounds(bot);
        auto inner = bot.reduced(6).withTrimmedTop(20);
        auto bar = inner.removeFromTop(26);
        mB.setBounds(bar.removeFromLeft(74).reduced(2)); sB.setBounds(bar.removeFromLeft(74).reduced(2)); bB.setBounds(bar.removeFromLeft(124).reduced(2));
        if (refClear.isVisible()) refClear.setBounds(bar.removeFromRight(28).reduced(2));
        refLoad.setBounds(bar.removeFromRight(jmin(260, bar.getWidth())).reduced(2));
        spec.setBounds(inner);
    }
};

struct IntroOverlay : Component
{
    struct Step { const char* title; const char* text; int tab; Rectangle<float> hl; };
    std::vector<Step> steps;
    int cur = 0;
    TextButton prev { "Back" }, next { "Next" }, skip { "Skip" };
    std::function<void(int)> onTab;

    IntroOverlay()
    {
        steps = {
            { "Welcome to GetAKick", "A synthesizer built for crafting hardstyle kicks.\nTabs: MAIN (sound design), ENV (pitch and volume curves), LFO and MATRIX (modulation, they go together), FX and MASTER (final level, analysis).\nThis tour takes less than a minute.", 0, {} },
            { "1. Top bar", "Pick a preset (listed alphabetically), save or load your own, and press KICK to hear the sound without MIDI.\nVOL is the master volume. Export WAV opens the export options.", 0, { 0.f, 0.f, 1.f, 0.06f } },
            { "2. Modulation strip", "At the bottom: pitch curve, amp envelope, ENV 1-3, your LFOs, 4 macro knobs (double-click a name to rename it) and VEL / KEY / RND. Drag the coloured circle of any source onto any knob to modulate it, like in Serum. A coloured ring appears on the knob: drag the ring up/down to change the amount, double-click it to remove. Right-click a knob to type a value.", 0, { 0.f, 0.86f, 1.f, 0.13f } },
            { "3. Oscillators", "Position, Unison, Detune and Pan on top; Octave, Semi, Fine and Level below. Drag on the waveform to change Position. Warp slots only show an amount knob when they are active. Press + on any visual to enlarge it.", 0, { 0.f, 0.1f, 0.75f, 0.45f } },
            { "MIX tab", "A simple overview for beginners: which sounds are on, their level, and which filter each one goes through.", 1, { 0.f, 0.07f, 1.f, 0.9f } },
            { "4. Sub, Transient and Filters", "Sub for low end. Transient for the click: drag the lines on its waveform. Two filters: switch on the sources you want to send to each one.", 0, { 0.f, 0.67f, 1.f, 0.33f } },
            { "5. Envelopes and Pitch", "The pitch curve defines the classic kick drop: double-click to add or remove points and drag the squares to bend it. AMP ENVELOPE shapes the volume; ENV 1-3 are modulation envelopes.", 2, { 0.f, 0.07f, 1.f, 0.5f } },
            { "6. LFOs", "Press + to add an LFO (up to eight, scroll down to see them all). Pick a shape, set the rate (or BPM sync) and drag its coloured circle (top right of the LFO) onto any knob. Macros are on the right.", 3, { 0.f, 0.07f, 1.f, 0.9f } },
            { "7. Matrix", "Everything you drag onto a knob also shows up here, where you can fine-tune sources, destinations and amounts. Done! Replay this tour with the ? button.", 4, { 0.f, 0.07f, 1.f, 0.9f } },
            { "8. Effects", "Unlimited FX chain, listed alphabetically in the Add menu: drag to reorder, B = bypass. Distortion (with Zero Square), OTT, compressors, reverbs, convolver with kick tails, delays, Hyper / Dimension, 8-band EQ and more. Turn on ENV in any FX to draw when it is active after the note starts.", 5, { 0.f, 0.07f, 0.26f, 0.9f } },
            { "9. Master", "Utility, Inflator (soft clipper to get louder), limiter (off by default), oscilloscope, Mid/Side spectrum and kick analysis: note, LUFS, peak and length.", 6, { 0.f, 0.07f, 1.f, 0.9f } } ,
            { "10. Wave editor", "Right-click any oscillator and choose Wave editor: a 3D view of the wavetable and 24 harmonics you can raise, lower or remove. PHASE rotates each harmonic, DRAW WAVE lets you paint your own cycle (Ctrl+Z undoes), and you can import or save wavetables. The white line is the real spectrum of the sound. In the same menu you can rename the oscillator (the name changes everywhere). You can also drop an audio file or a preset on the window.", 0, { 0.f, 0.07f, 1.f, 0.9f } } };
        for (auto* b : { &prev, &next, &skip }) addAndMakeVisible(*b);
        prev.onClick = [this] { go(cur - 1); };
        next.onClick = [this] { if (cur + 1 >= (int) steps.size()) setVisible(false); else go(cur + 1); };
        skip.onClick = [this] { setVisible(false); };
    }
    void start() { setVisible(true); toFront(false); go(0); }
    void go(int i)
    {
        cur = jlimit(0, (int) steps.size() - 1, i);
        if (onTab) onTab(steps[(size_t) cur].tab);
        next.setButtonText(cur + 1 >= (int) steps.size() ? "Start" : "Next");
        prev.setEnabled(cur > 0);
        resized(); repaint();
    }
    Rectangle<int> cardRect() const
    {
        const int w = jmin(640, getWidth() - 40), h = 190;
        const auto& hl = steps[(size_t) cur].hl;
        const bool low = !hl.isEmpty() && hl.getCentreY() > 0.5f;
        return Rectangle<int>((getWidth() - w) / 2, low ? (int) (getHeight() * 0.16f) : getHeight() - h - 90, w, h);
    }
    void resized() override
    {
        auto c = cardRect().reduced(16);
        auto row = c.removeFromBottom(30);
        skip.setBounds(row.removeFromLeft(80)); next.setBounds(row.removeFromRight(110)); prev.setBounds(row.removeFromRight(100).reduced(4, 0));
    }
    void paint(Graphics& g) override
    {
        const auto& st = steps[(size_t) cur];
        auto all = getLocalBounds().toFloat();
        Path dim; dim.setUsingNonZeroWinding(false); dim.addRectangle(all);
        Rectangle<float> hr;
        if (!st.hl.isEmpty()) { hr = Rectangle<float>(st.hl.getX() * all.getWidth(), st.hl.getY() * all.getHeight(), st.hl.getWidth() * all.getWidth(), st.hl.getHeight() * all.getHeight()).reduced(3.f); dim.addRoundedRectangle(hr, 6.f); }
        g.setColour(Colour(0xd0000000)); g.fillPath(dim);
        if (!hr.isEmpty())
        {
            for (int k = 3; k >= 1; --k) { g.setColour(col::accent.withAlpha(0.10f * (float) (4 - k))); g.drawRoundedRectangle(hr.expanded((float) k * 2.f), 8.f, 2.f); }
            g.setColour(col::accent); g.drawRoundedRectangle(hr, 6.f, 2.5f);
        }
        auto card = cardRect().toFloat();
        g.setColour(col::panel); g.fillRoundedRectangle(card, 10.f);
        g.setGradientFill(ColourGradient(col::accent.withAlpha(0.35f), card.getX(), card.getY(), Colours::transparentBlack, card.getX(), card.getY() + 60.f, false));
        g.fillRoundedRectangle(card.withHeight(60.f), 10.f);
        g.setColour(col::accent); g.drawRoundedRectangle(card, 10.f, 1.5f);
        g.setColour(col::text); g.setFont(Font(FontOptions(19.f, Font::bold)));
        g.drawText(String::fromUTF8(st.title), card.reduced(18.f, 12.f).withHeight(26.f), Justification::left);
        g.setColour(col::text.withAlpha(0.88f)); g.setFont(Font(FontOptions(13.5f)));
        g.drawFittedText(String::fromUTF8(st.text), card.reduced(18.f, 0.f).withTrimmedTop(46.f).withTrimmedBottom(48.f).toNearestInt(), Justification::topLeft, 5);
        const int n = (int) steps.size(); const float dx = 12.f; float x0 = card.getCentreX() - dx * (float) n * 0.5f;
        for (int i = 0; i < n; ++i) { g.setColour(i == cur ? col::accent : col::knobTrack); g.fillEllipse(x0 + dx * (float) i + 2.f, card.getBottom() - 38.f, 7.f, 7.f); }
    }
};


// Editor de onda (antes pestana WAVE): se abre con clic derecho en un oscilador > "Wave editor...", encima de la ventana
struct WaveOverlay : Component
{
    WavePage page; TextButton closeBtn { "CLOSE" }; Label title;
    explicit WaveOverlay(HardKickProcessor& p) : page(p)
    {
        addAndMakeVisible(page); addAndMakeVisible(closeBtn); addAndMakeVisible(title);
        title.setFont(Font(FontOptions(16.f, Font::bold))); title.setColour(Label::textColourId, col::text);
        closeBtn.onClick = [this] { setVisible(false); };
        setWantsKeyboardFocus(true);
    }
    Rectangle<int> card() const { return getLocalBounds().reduced(jmax(10, getWidth() / 16), jmax(8, getHeight() / 16)); }
    void open(int osc, const String& name)
    {
        page.select(osc); for (int i = 0; i < 3; ++i) page.oscBtn[i].setToggleState(i == osc, dontSendNotification);
        juce::ignoreUnused(name); title.setText("WAVE EDITOR   (pick the oscillator with the buttons below)", dontSendNotification);
        setVisible(true); toFront(true); grabKeyboardFocus();
    }
    void paint(Graphics& g) override
    {
        g.fillAll(Colour(0xcc000000));
        auto c = card().toFloat();
        g.setColour(col::bg); g.fillRoundedRectangle(c, 10.f);
        g.setColour(col::accent); g.drawRoundedRectangle(c, 10.f, 1.5f);
    }
    void resized() override
    {
        auto c = card().reduced(10, 8); auto top = c.removeFromTop(28);
        closeBtn.setBounds(top.removeFromRight(80)); title.setBounds(top);
        page.setBounds(c);
    }
    void mouseDown(const MouseEvent& e) override { if (!card().contains(e.getPosition())) setVisible(false); }
    bool keyPressed(const KeyPress& k) override { if (k == KeyPress::escapeKey) { setVisible(false); return true; } return false; }
};

class MainView : public Component, public Timer, public DragAndDropContainer, public FileDragAndDropTarget
{
public:
    explicit MainView(HardKickProcessor& p)
        : proc(p), sound(p), env(p), lfoPg(p), mod(p), fxPage(p), masterPg(p), mixPg(p), globalPg(p), strip(p), keys(p.keyState, MidiKeyboardComponent::horizontalKeyboard)
    {
        setLookAndFeel(&lnf);
        titleLbl.setText("GETAKICK", dontSendNotification);
        titleLbl.setFont(Font(FontOptions(22.f, Font::bold))); titleLbl.setColour(Label::textColourId, col::accent);
        addAndMakeVisible(titleLbl);

        presetOrder = sortedOrder(HardKickProcessor::factoryPresetNames());
        for (int i : presetOrder) presetBox.addItem(HardKickProcessor::factoryPresetNames()[i], i + 1);
        presetBox.onChange = [this] { const int i = presetBox.getSelectedId() - 1; if (i >= 0) proc.applyFactoryPreset(i); };
        addAndMakeVisible(presetBox);
        prevBtn.onClick = [this] { stepPreset(-1); }; nextBtn.onClick = [this] { stepPreset(1); };
        saveBtn.onClick = [this] { openBrowser(); }; loadBtn.onClick = [this] { openBrowser(); };
        saveBtn.setTooltip("Open the preset browser: save into your own folders, add info (note, BPM, description)");
        exportBtn.onClick = [this] { exportWav(); };
        loopBtn.setTooltip("Audition loop: re-triggers the kick every 1 / 2 / 4 / 8 beats (host tempo, or 140 BPM in Standalone). Click to cycle: Off, 1, 2, 4, 8 beats.");
        loopBtn.onClick = [this]
        {
            static const int opts[] = { 0, 1, 2, 4, 8 };
            int cur = proc.loopBeats.load(); int idx = 0; for (int i = 0; i < 5; ++i) if (opts[i] == cur) idx = i;
            proc.loopBeats.store(opts[(idx + 1) % 5]); updateLoopText();
        };
        addAndMakeVisible(dragHandle);
        dragHandle.onDrag = [this] { dragKickToDaw(); };
        for (auto* b : { &prevBtn, &loopBtn, &nextBtn, &loadBtn, &exportBtn, &kickBtn, &regenBtn, &undoBtn, &redoBtn, &abBtn[0], &abBtn[1], &abCopyBtn }) addAndMakeVisible(*b);
        regenBtn.setTooltip("Creates a similar variation of your sound. UNDO (Ctrl+Z) goes back, REDO (Ctrl+Y) forward.");
        undoBtn.setTooltip("Undo the last change (Ctrl+Z). Works for every knob, FX and preset change."); redoBtn.setTooltip("Redo (Ctrl+Y)");
        undoBtn.setEnabled(false); redoBtn.setEnabled(false);
        regenBtn.onClick = [this] { proc.historyTick(); proc.regenerate(0.18f); proc.historyTick(); };
        undoBtn.onClick = [this] { proc.undo(); refreshAfterState(); };
        redoBtn.onClick = [this] { proc.redo(); refreshAfterState(); };
        for (int k = 0; k < 2; ++k)
        {
            abBtn[k].setClickingTogglesState(true); abBtn[k].setRadioGroupId(9191); abBtn[k].setToggleState(k == 0, dontSendNotification);
            abBtn[k].setTooltip("A/B compare: two versions of your sound. Click to switch; the first time B starts as a copy of A.");
            abBtn[k].onClick = [this, k] { proc.abSelect(k); refreshAfterState(); };
        }
        abCopyBtn.setTooltip("Copy the current side (A or B) onto the other one"); abCopyBtn.onClick = [this] { proc.abCopyToOther(); };
        kickBtn.onStateChange = [this]
        {
            if (kickBtn.isDown() && playing < 0) { playing = (int) rawParam(proc.apvts, "g_root"); proc.keyState.noteOn(1, playing, 1.f); }
            else if (!kickBtn.isDown() && playing >= 0) { proc.keyState.noteOff(1, playing, 0.f); playing = -1; }
        };

        const char* names[] = { "MAIN", "MIX", "ENV", "LFO", "MATRIX", "FX", "MASTER", "GLOBAL" };
        Component* pg[] = { &sound, &mixPg, &env, &lfoPg, &mod, &fxPage, &masterPg, &globalPg };
        for (int i = 0; i < 8; ++i)
        {
            tabs[i].setButtonText(names[i]); tabs[i].setClickingTogglesState(true); tabs[i].setRadioGroupId(4242);
            tabs[i].onClick = [this, i] { showTab(i); };
            addAndMakeVisible(tabs[i]); addChildComponent(*pg[i]); pages[i] = pg[i];
        }
        volKnob = std::make_unique<Knob>(p.apvts, "m_gain", "VOL", " dB"); addAndMakeVisible(*volKnob);
        globalPg.onPanic = [this] { proc.panic(); kickBtn.setToggleState(false, dontSendNotification); playing = -1; };
        globalPg.onTour = [this] { intro.start(); };
        globalPg.onWizard = [this] { runKickWizard(proc, [this] { refreshAfterState(); }); };
        globalPg.onSkin = [this](int i) { if (onSkin) onSkin(i); };
        globalPg.onSize = [this](int k) { if (auto* ed = dynamic_cast<HardKickEditor*>(findParentComponentOfClass<juce::AudioProcessorEditor>())) { static const int pc[] = { 50, 75, 100, 125, 150, 200 }; ed->setZoomPercent(pc[k]); } };
        addChildComponent(strip);
        addAndMakeVisible(helpBtn); addChildComponent(intro);
        waveOv = std::make_unique<WaveOverlay>(proc); addChildComponent(*waveOv);
        proc.openWaveEditor = [this](int o) { waveOv->setBounds(getLocalBounds()); waveOv->open(o, proc.oscLabel(o)); };
        helpBtn.onClick = [this] { intro.start(); };
        intro.onTab = [this](int t) { tabs[t].setToggleState(true, dontSendNotification); showTab(t); };
        {
            auto flag = File::getSpecialLocation(File::userApplicationDataDirectory).getChildFile("GetAKick").getChildFile("intro_seen");
            if (!flag.existsAsFile()) { flag.getParentDirectory().createDirectory(); flag.replaceWithText("1"); MessageManager::callAsync([sp = SafePointer<MainView>(this)] { if (sp != nullptr) sp->intro.start(); }); }
        }
        middleCOctave() = juce::PluginHostType().isFruityLoops() ? 5 : 3;   // FL Studio llama C5 a la nota MIDI 60 (Ableton / Logic: C3)
        keys.setOctaveForMiddleC(middleCOctave());
        keys.setAvailableRange(24, 96); keys.setKeyWidth(18.f); keys.setScrollButtonsVisible(false);
        keys.setColour(MidiKeyboardComponent::keyDownOverlayColourId, col::accent.withAlpha(0.8f));
        addAndMakeVisible(keys);
        tabs[0].setToggleState(true, dontSendNotification);
        showTab(0);
        if (std::getenv("HK_DEMO") != nullptr) MessageManager::callAsync([sp = SafePointer<MainView>(this)] { if (sp != nullptr) sp->proc.debugFillCapture(); });   // solo para capturas de pantalla
        if (const char* fxs = std::getenv("HK_DEMO_FX")) { int last = -1; for (auto& tk : StringArray::fromTokens(fxs, ",", "")) { auto u = proc.fx.add(jlimit(0, (int) hk::FX_Count - 1, tk.getIntValue())); u->srcMask.store(std::getenv("HK_DEMO_NOSRC") != nullptr ? 0 : 63); ++last; } fxPage.refreshState(); fxPage.demoSelect(last); }
        if (const char* tb = std::getenv("HK_DEMO_TAB")) { const int k = jlimit(0, 7, String(tb).getIntValue()); tabs[k].setToggleState(true, dontSendNotification); showTab(k); }
        startTimerHz(5);
    }

    ~MainView() override { proc.openWaveEditor = nullptr; setLookAndFeel(nullptr); }

    void showTab(int i) { for (int k = 0; k < 8; ++k) pages[k]->setVisible(k == i); strip.setVisible(i == 0); resized(); }

    void stepPreset(int d)
    {
        const int n = (int) presetOrder.size(); if (n == 0) return;
        int pos = 0; for (int k = 0; k < n; ++k) if (presetOrder[(size_t) k] == proc.getCurrentProgram()) pos = k;
        proc.applyFactoryPreset(presetOrder[(size_t) (((pos + d) % n + n) % n)]);
        presetBox.setSelectedId(proc.getCurrentProgram() + 1, dontSendNotification);
    }

    void openBrowser()
    {
        auto* b = new PresetBrowser(proc);
        Component::SafePointer<MainView> sp(this);
        b->onPresetLoaded = [sp] { if (sp != nullptr) { sp->presetBox.setSelectedId(sp->proc.getCurrentProgram() + 1, dontSendNotification); sp->repaint(); } };
        DialogWindow::LaunchOptions o;
        o.content.setOwned(b); o.dialogTitle = "GetAKick Presets"; o.dialogBackgroundColour = col::bg;
        o.escapeKeyTriggersCloseButton = true; o.useNativeTitleBar = true; o.resizable = false;
        o.launchAsync();
    }

    void savePreset()
    {
        chooser = std::make_unique<FileChooser>("Save preset", File::getSpecialLocation(File::userDocumentsDirectory).getChildFile(proc.presetName + ".hkp"), "*.hkp");
        Component::SafePointer<MainView> sp(this);
        chooser->launchAsync(FileBrowserComponent::saveMode | FileBrowserComponent::canSelectFiles | FileBrowserComponent::warnAboutOverwriting,
                             [sp](const FileChooser& fc)
                             {
                                 if (sp == nullptr || fc.getResult() == File()) return;
                                 auto f = fc.getResult().withFileExtension("hkp");
                                 sp->proc.presetName = f.getFileNameWithoutExtension();
                                 sp->proc.savePreset(f);
                             });
    }

    void loadPreset()
    {
        chooser = std::make_unique<FileChooser>("Load preset", File::getSpecialLocation(File::userDocumentsDirectory), "*.hkp");
        Component::SafePointer<MainView> sp(this);
        chooser->launchAsync(FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
                             [sp](const FileChooser& fc) { if (sp != nullptr && fc.getResult().existsAsFile()) sp->proc.loadPreset(fc.getResult()); });
    }

    void updateLoopText()
    {
        const int v = proc.loopBeats.load();
        loopBtn.setButtonText(v == 0 ? "LOOP" : "LOOP " + String(v) + "b");
        loopBtn.setToggleState(v != 0, dontSendNotification);
    }

    // Arrastra el kick renderizado directamente a la pista del DAW (o al Explorador)
    void dragKickToDaw()
    {
        auto dir = File::getSpecialLocation(File::tempDirectory).getChildFile("GetAKick_drag");
        dir.createDirectory();
        auto name = proc.presetName.retainCharacters("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 -_").trim();
        if (name.isEmpty()) name = "GetAKick";
        auto f = dir.getChildFile(name + ".wav");
        const auto res = proc.exportKick(f, expOpts);
        if (res.ok) performExternalDragDropOfFiles({ f.getFullPathName() }, false, this);
    }

    void exportWav()
    {
        auto* w = new AlertWindow("Export WAV", "Render the current kick to an audio file.", MessageBoxIconType::NoIcon);
        w->addTextEditor("len", expOpts.lengthSec > 0.f ? String(expOpts.lengthSec * 1000.f, 0) : "auto", "Length in ms  (auto = detects the end of the tail)");
        w->addTextEditor("hold", String(expOpts.holdMs, 0), "Note length in ms  (release and FX tail come after)");
        w->addComboBox("bits", { "16-bit", "24-bit", "32-bit float" }, "Bit depth");
        w->addComboBox("norm", { "Off", "-0.1 dB", "-0.3 dB", "-1 dB", "-3 dB" }, "Normalize peak to");
        w->addComboBox("ch", { "Stereo", "Mono" }, "Channels");
        w->addTextEditor("fade", String(expOpts.fadeMs, 0), "Final fade-out in ms");
        w->addComboBox("dc", { "Remove DC offset", "Keep as is" }, "DC");
        {
            const int ln = proc.lastNote.load();
            w->addComboBox("pn", { "Last note I played" + (ln >= 0 ? String(" (") + noteName(ln) + ", vel " + String((int) std::lround(proc.lastVel.load() * 127.f)) + ")" : String(" (none yet - uses Fixed Note)")), "Fixed Note (" + noteName((int) *proc.apvts.getRawParameterValue("g_root")) + ", max velocity)" },
                           "Pitch and velocity  (what you hear when you play it vs a fixed reference)");
            w->getComboBoxComponent("pn")->setSelectedItemIndex(expOpts.useLast ? 0 : 1);
        }
        w->addComboBox("hq", { "Standard", "High quality (2x oversampled render)" }, "Render quality  (high = less aliasing, takes a bit longer)");
        w->getComboBoxComponent("hq")->setSelectedItemIndex(expOpts.hq ? 1 : 0);
        w->getComboBoxComponent("bits")->setSelectedItemIndex(expOpts.bits == 16 ? 0 : (expOpts.bits == 24 ? 1 : 2));
        const float nd[] = { 0.f, -0.1f, -0.3f, -1.f, -3.f };
        int ni = 0; if (expOpts.normalize) for (int i = 1; i < 5; ++i) if (std::abs(nd[i] - expOpts.normDb) < 0.01f) ni = i;
        w->getComboBoxComponent("norm")->setSelectedItemIndex(ni);
        w->getComboBoxComponent("ch")->setSelectedItemIndex(expOpts.mono ? 1 : 0);
        w->getComboBoxComponent("dc")->setSelectedItemIndex(expOpts.removeDc ? 0 : 1);
        w->addButton("Export...", 1, KeyPress(KeyPress::returnKey)); w->addButton("Cancel", 0, KeyPress(KeyPress::escapeKey));
        Component::SafePointer<MainView> sp(this);
        w->enterModalState(true, ModalCallbackFunction::create([sp, w](int r)
        {
            if (sp == nullptr || r != 1) return;
            auto& o = sp->expOpts;
            const String ls = w->getTextEditorContents("len").trim();
            o.lengthSec = ls.equalsIgnoreCase("auto") || ls.isEmpty() ? 0.f : jlimit(0.05f, 30.f, ls.getFloatValue() * 0.001f);
            o.holdMs = jlimit(20.f, 20000.f, w->getTextEditorContents("hold").getFloatValue());
            o.fadeMs = jlimit(0.f, 2000.f, w->getTextEditorContents("fade").getFloatValue());
            const int bi = w->getComboBoxComponent("bits")->getSelectedItemIndex(); o.bits = bi == 0 ? 16 : (bi == 1 ? 24 : 32);
            const float nd2[] = { 0.f, -0.1f, -0.3f, -1.f, -3.f }; const int ni2 = w->getComboBoxComponent("norm")->getSelectedItemIndex();
            o.normalize = ni2 > 0; o.normDb = nd2[jlimit(0, 4, ni2)];
            o.mono = w->getComboBoxComponent("ch")->getSelectedItemIndex() == 1;
            o.removeDc = w->getComboBoxComponent("dc")->getSelectedItemIndex() == 0;
            o.hq = w->getComboBoxComponent("hq")->getSelectedItemIndex() == 1;
            o.useLast = w->getComboBoxComponent("pn")->getSelectedItemIndex() == 0;
            sp->pickExportFile();
        }), true);
    }

    void pickExportFile()
    {
        chooser = std::make_unique<FileChooser>("Export kick as WAV", File::getSpecialLocation(File::userDocumentsDirectory).getChildFile(proc.presetName + ".wav"), "*.wav");
        Component::SafePointer<MainView> sp(this);
        chooser->launchAsync(FileBrowserComponent::saveMode | FileBrowserComponent::canSelectFiles | FileBrowserComponent::warnAboutOverwriting,
                             [sp](const FileChooser& fc)
                             {
                                 if (sp == nullptr || fc.getResult() == File()) return;
                                 auto f = fc.getResult().withFileExtension("wav");
                                 const auto res = sp->proc.exportKick(f, sp->expOpts);
                                 AlertWindow::showMessageBoxAsync(res.ok ? MessageBoxIconType::InfoIcon : MessageBoxIconType::WarningIcon, "Export WAV",
                                                                  res.ok ? "Saved " + f.getFullPathName() + "\n" + String(res.seconds, 2) + " s, " + String(sp->expOpts.bits) + "-bit, "
                                                                           + (sp->expOpts.mono ? "mono" : "stereo") + ", peak " + String(res.peakDb, 1) + " dB"
                                                                         : "Could not export: " + res.error);
                             });
    }

    void timerCallback() override
    {
        if (presetBox.getText() != proc.presetName) presetBox.setText(proc.presetName, dontSendNotification);
        // historial: se anota el estado cuando no hay un raton arrastrando (cada ~300 ms)
        if (++histTick >= 3 && !ModifierKeys::getCurrentModifiersRealtime().isAnyMouseButtonDown()) { histTick = 0; proc.historyTick(); }
        undoBtn.setEnabled(proc.canUndo()); redoBtn.setEnabled(proc.canRedo());
        for (int k = 0; k < 2; ++k) if (abBtn[k].getToggleState() != (proc.abCurrent() == k)) abBtn[k].setToggleState(proc.abCurrent() == k, dontSendNotification);
    }
    void refreshAfterState() { fxPage.refreshState(); repaint(); }

    // ---- arrastrar y soltar archivos sobre la ventana: audio -> transient / oscilador, .hkp -> preset
    static bool isAudioFile(const File& f) { static const StringArray ext { ".wav", ".aif", ".aiff", ".flac", ".ogg", ".mp3" }; return ext.contains(f.getFileExtension().toLowerCase()); }
    bool isInterestedInFileDrag(const StringArray& files) override
    {
        for (auto& f : files) { const File ff(f); if (isAudioFile(ff) || ff.hasFileExtension("hkp")) return true; }
        return false;
    }
    void fileDragEnter(const StringArray&, int, int) override { dropHover = true; repaint(); }
    void fileDragExit(const StringArray&) override { dropHover = false; repaint(); }
    void filesDropped(const StringArray& files, int x, int y) override
    {
        dropHover = false; repaint();
        File f; for (auto& s : files) { const File ff(s); if (isAudioFile(ff) || ff.hasFileExtension("hkp")) { f = ff; break; } }
        if (!f.existsAsFile()) return;
        if (f.hasFileExtension("hkp"))
        {
            if (proc.loadPreset(f)) refreshAfterState();
            else AlertWindow::showMessageBoxAsync(MessageBoxIconType::WarningIcon, "Preset", "That preset could not be loaded.");
            return;
        }
        PopupMenu m; m.addSectionHeader(f.getFileName());
        m.addItem(1, "Use as TRANSIENT  (sample)");
        m.addSeparator(); m.addSectionHeader("As oscillator sample (Sampler)");
        for (int i = 0; i < 3; ++i) m.addItem(10 + i, proc.oscLabel(i) + "  -  Sampler");
        m.addSeparator(); m.addSectionHeader("As wavetable (one cycle or many)");
        for (int i = 0; i < 3; ++i) m.addItem(20 + i, proc.oscLabel(i) + "  -  Wavetable");
        SafePointer<MainView> sp(this);
        m.showMenuAsync(PopupMenu::Options().withTargetScreenArea(Rectangle<int>(localPointToGlobal(Point<int>(x, y)).x, localPointToGlobal(Point<int>(x, y)).y, 1, 1)), [sp, f](int r)
        {
            if (sp == nullptr || r == 0) return;
            auto& pr = sp->proc;
            if (r == 1) { if (pr.loadSample(3, f)) { pr.setParamReal("t_on", 1.f); pr.setParamReal("t_type", 4.f); } }
            else if (r >= 10 && r < 13) { const int o = r - 10; if (pr.loadSample(o, f)) { pr.setParamReal("o" + String(o + 1) + "_on", 1.f); pr.setParamReal("o" + String(o + 1) + "_mode", 1.f); pr.audibleOsc(o); } }
            else if (r >= 20 && r < 23) { const int o = r - 20; if (pr.loadWavetable(o, f)) { pr.setParamReal("o" + String(o + 1) + "_on", 1.f); pr.setParamReal("o" + String(o + 1) + "_mode", 0.f); pr.audibleOsc(o); } }
            sp->refreshAfterState();
        });
    }
    void paintOverChildren(Graphics& g) override
    {
        if (!dropHover) return;
        auto r = getLocalBounds().toFloat().reduced(6.f);
        g.setColour(col::accent.withAlpha(0.16f)); g.fillRoundedRectangle(r, 10.f);
        g.setColour(col::accent); g.drawRoundedRectangle(r, 10.f, 2.5f);
        g.setColour(Colours::white); g.setFont(Font(FontOptions(22.f, Font::bold)));
        g.drawText("Drop here: audio files become a Transient or an oscillator, .hkp files load as a preset", r.toNearestInt(), Justification::centred);
    }
    bool dropHover = false;
    bool keyPressed(const KeyPress& k) override
    {
        if (k.getModifiers().isCommandDown() && k.getKeyCode() == 'Z') { if (k.getModifiers().isShiftDown()) proc.redo(); else proc.undo(); refreshAfterState(); return true; }
        if (k.getModifiers().isCommandDown() && k.getKeyCode() == 'Y') { proc.redo(); refreshAfterState(); return true; }
        return false;
    }

    void paint(Graphics& g) override
    {
        g.fillAll(col::bg);
        g.setColour(col::panel); g.fillRect(0, 0, getWidth(), 48);
        g.setColour(col::line); g.drawHorizontalLine(48, 0.f, (float) getWidth());
    }

    void resized() override
    {
        auto r = getLocalBounds();
        const bool twoRows = getWidth() < 1560;   // ventana estrecha: las pestanas pasan a una segunda fila
        auto bar = r.removeFromTop(48).reduced(8, 7);
        auto tabRow = twoRows ? r.removeFromTop(28).reduced(8, 1) : juce::Rectangle<int>();
        titleLbl.setBounds(bar.removeFromLeft(112));
        prevBtn.setBounds(bar.removeFromLeft(26)); presetBox.setBounds(bar.removeFromLeft(176).reduced(2, 0)); nextBtn.setBounds(bar.removeFromLeft(26));
        bar.removeFromLeft(6);
        loadBtn.setBounds(bar.removeFromLeft(62).reduced(2, 0));
        regenBtn.setBounds(bar.removeFromLeft(62).reduced(2, 0)); undoBtn.setBounds(bar.removeFromLeft(46).reduced(2, 0)); redoBtn.setBounds(bar.removeFromLeft(46).reduced(2, 0));
        bar.removeFromLeft(4);
        abBtn[0].setBounds(bar.removeFromLeft(24).reduced(1, 0)); abBtn[1].setBounds(bar.removeFromLeft(24).reduced(1, 0)); abCopyBtn.setBounds(bar.removeFromLeft(22).reduced(1, 0));
        exportBtn.setBounds(bar.removeFromRight(100).reduced(2, 0));
        dragHandle.setBounds(bar.removeFromRight(46).reduced(2, 0));
        loopBtn.setBounds(bar.removeFromRight(70).reduced(2, 0));
        volKnob->setBounds(bar.removeFromRight(60));
        helpBtn.setBounds(bar.removeFromRight(32).reduced(2, 0));
        kickBtn.setBounds(bar.removeFromRight(66).reduced(2, 0));
        bar.removeFromRight(10);
        auto tabArea = twoRows ? tabRow : bar;
        const int tw = jmin(twoRows ? 110 : 84, tabArea.getWidth() / 8);
        const int total = tw * 8;
        auto tb = tabArea.withSizeKeepingCentre(total, tabArea.getHeight());
        for (int i = 0; i < 8; ++i) tabs[i].setBounds(tb.removeFromLeft(tw).reduced(2, 0));

        keys.setBounds(r.removeFromBottom(40));
        if (strip.isVisible()) strip.setBounds(r.removeFromBottom(200).reduced(4, 2));
        for (auto* p : pages) p->setBounds(r);
        intro.setBounds(getLocalBounds()); if (waveOv != nullptr) waveOv->setBounds(getLocalBounds());
    }

    std::function<void(int)> onSkin;
private:
    Look lnf;
    IntroOverlay intro; TextButton helpBtn { "?" };
    std::unique_ptr<WaveOverlay> waveOv;
    HardKickProcessor& proc;
    Label titleLbl;
    ComboBox presetBox; std::vector<int> presetOrder;
    TextButton prevBtn { "<" }, nextBtn { ">" }, saveBtn { "Save" }, loadBtn { "Presets" }, exportBtn { "Export WAV" }, kickBtn { "KICK" }, regenBtn { "REGEN" }, undoBtn { "UNDO" }, redoBtn { "REDO" }, abBtn[2] { TextButton("A"), TextButton("B") }, abCopyBtn { ">" };
    int histTick = 0;
    TextButton tabs[8];
    SoundPage sound; EnvPage env; LfoPage lfoPg; ModPage mod; FxPage fxPage; MasterPage masterPg; MixPage mixPg; GlobalPage globalPg; MiniStrip strip;
    std::unique_ptr<Knob> volKnob;
    HardKickProcessor::ExportOptions expOpts;
    Component* pages[8] {};
    MidiKeyboardComponent keys;
    std::unique_ptr<FileChooser> chooser;
    int playing = -1;
    TextButton loopBtn { "LOOP" };
    struct DragHandle : Component, SettableTooltipClient
    {
        std::function<void()> onDrag; bool fired = false;
        DragHandle() { setMouseCursor(MouseCursor::DraggingHandCursor); setTooltip("Drag this into your DAW or a folder: drops the rendered kick as a WAV file"); }
        void paint(Graphics& g) override
        {
            auto r = getLocalBounds().toFloat().reduced(1.f);
            g.setColour(col::panel.brighter(0.12f)); g.fillRoundedRectangle(r, 4.f);
            g.setColour(col::accent); g.drawRoundedRectangle(r, 4.f, 1.f);
            g.setFont(Font(FontOptions(11.f, Font::bold))); g.drawText("DRAG", getLocalBounds(), Justification::centred);
        }
        void mouseDown(const MouseEvent&) override { fired = false; }
        void mouseDrag(const MouseEvent& e) override { if (!fired && e.getDistanceFromDragStart() > 6) { fired = true; if (onDrag) onDrag(); } }
    } dragHandle;
};
} // namespace hkui

HardKickEditor::HardKickEditor(HardKickProcessor& p) : AudioProcessorEditor(&p), proc(p)
{
    hkui::applySkin(hkui::loadSkinIndex());
    makeView();
    setResizable(true, true);
    int w = 1400, h = 940; zoom = 1.f;
    {   // tamano y zoom guardados (cualquier tamano personalizado se recuerda entre sesiones)
        const auto t = juce::StringArray::fromTokens(sizeFile().existsAsFile() ? sizeFile().loadFileAsString() : juce::String(), " ", "");
        if (t.size() >= 3) { zoom = juce::jlimit(0.5f, 2.f, t[2].getFloatValue()); w = t[0].getIntValue(); h = t[1].getIntValue(); }
    }
    applyLimits();
    setSize(juce::jlimit((int) (1100 * zoom), (int) (4800 * zoom), w), juce::jlimit((int) (760 * zoom), (int) (3000 * zoom), h));
}

juce::File HardKickEditor::sizeFile() { return hk::dataDir().getChildFile("size.txt"); }
void HardKickEditor::applyLimits() { setResizeLimits((int) std::lround(1100 * zoom), (int) std::lround(760 * zoom), (int) std::lround(2400 * zoom), (int) std::lround(1500 * zoom)); }
void HardKickEditor::setZoomPercent(int pct)
{
    zoom = juce::jlimit(0.5f, 2.f, (float) pct / 100.f);
    applyLimits();
    setSize((int) std::lround(1400 * zoom), (int) std::lround(940 * zoom));
    resized();
}
void HardKickEditor::timerCallback()
{
    stopTimer();
    sizeFile().getParentDirectory().createDirectory();
    sizeFile().replaceWithText(juce::String(getWidth()) + " " + juce::String(getHeight()) + " " + juce::String(zoom, 3));
}

HardKickEditor::~HardKickEditor() { stopTimer(); }
void HardKickEditor::makeView()
{
    view = std::make_unique<hkui::MainView>(proc);
    addAndMakeVisible(*view);
    static_cast<hkui::MainView*>(view.get())->onSkin = [this](int i)
    {
        hkui::saveSkinIndex(i);
        juce::Component::SafePointer<HardKickEditor> sp(this);
        juce::MessageManager::callAsync([sp, i]
        {
            if (sp == nullptr) return;
            hkui::applySkin(i);
            sp->view.reset(); sp->makeView(); sp->resized(); sp->repaint();
        });
    };
}
void HardKickEditor::paint(juce::Graphics& g)
{
    g.setGradientFill(juce::ColourGradient(hkui::col::bg.interpolatedWith(hkui::col::ink, 0.03f), 0.f, 0.f, hkui::col::bg, 0.f, (float) getHeight(), false));
    g.fillAll();
}
void HardKickEditor::resized()
{
    if (view != nullptr)
    {
        // el contenido se disena en unidades "logicas" (minimo 1100x760) y se escala con el zoom: 50% / 75% / 100%...
        view->setTransform(juce::AffineTransform::scale(zoom));
        view->setBounds(0, 0, (int) std::lround(getWidth() / zoom), (int) std::lround(getHeight() / zoom));
    }
    startTimer(600);   // guarda el tamano 0.6 s despues de dejar de arrastrar
}
