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
    HardKickProcessor& proc; TextButton btn { "ANALYZE" }; Label key, freq, len, peak, lufsI, lufsM; Label cap[6];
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
        auto r = body(); btn.setBounds(r.removeFromRight(110).reduced(4, 10));
        Label* v[] = { &key, &freq, &len, &peak, &lufsI, &lufsM };
        const int w = r.getWidth() / 6;
        for (int i = 0; i < 6; ++i) { auto c = Rectangle<int>(r.getX() + i * w, r.getY(), w, r.getHeight()); cap[i].setBounds(c.removeFromTop(16)); v[i]->setBounds(c); }
    }
};

struct MasterPage : Component
{
    UtilityPanel util; InflatorPanel infl; LimiterPanel lim; KickInfoPanel info;
    ScopeView scope; SpectrumView spec; TextButton mB { "MID" }, sB { "SIDE" }, bB { "MID + SIDE" };
    Panel scopeP { "OSCILLOSCOPE" }, specP { "SPECTRUM" };
    bool analysed = false;
    explicit MasterPage(HardKickProcessor& p) : util(p), infl(p), lim(p), info(p), scope(p), spec(p)
    {
        addAndMakeVisible(util); addAndMakeVisible(infl); addAndMakeVisible(lim); addAndMakeVisible(info); addAndMakeVisible(scopeP); addAndMakeVisible(specP);
        addAndMakeVisible(scope); addAndMakeVisible(spec);
        spec.mode = 2;
        int k = 0; for (auto* b : { &mB, &sB, &bB })
        { b->setClickingTogglesState(true); b->setRadioGroupId(777); addAndMakeVisible(*b); const int mode = k++; b->onClick = [this, mode] { spec.mode = mode; }; }
        bB.setToggleState(true, dontSendNotification);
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
        info.setBounds(r.removeFromTop(86).reduced(3));
        auto top = r.removeFromTop((int) (r.getHeight() * 0.5f)).reduced(3);
        scopeP.setBounds(top); scope.setBounds(top.reduced(6).withTrimmedTop(20));
        auto bot = r.reduced(3);
        specP.setBounds(bot);
        auto inner = bot.reduced(6).withTrimmedTop(20);
        auto bar = inner.removeFromTop(26);
        mB.setBounds(bar.removeFromLeft(70).reduced(2)); sB.setBounds(bar.removeFromLeft(70).reduced(2)); bB.setBounds(bar.removeFromLeft(110).reduced(2));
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
            { "Welcome to HardKick", "A synthesizer built for crafting hardstyle kicks.\nTabs: MAIN (sound design), ENV (pitch and volume curves), LFO and MATRIX (modulation, they go together), FX and MASTER (final level, analysis).\nThis tour takes less than a minute.", 0, {} },
            { "1. Top bar", "Pick a preset (listed alphabetically), save or load your own, and press KICK to hear the sound without MIDI.\nVOL is the master volume. Export WAV opens the export options.", 0, { 0.f, 0.f, 1.f, 0.06f } },
            { "2. Modulation bar", "Drag any source (LFO, ENV, MACRO, VEL...) onto any knob to modulate it, like in Serum. A coloured ring appears: drag the ring up/down to change the amount, double-click it to remove. Right-click a knob to type a value.", 0, { 0.f, 0.055f, 1.f, 0.04f } },
            { "3. Oscillators", "Position, Unison, Detune and Pan on top; Octave, Semi, Fine and Level below. Drag on the waveform to change Position. Warp slots only show an amount knob when they are active. Press + on any visual to enlarge it.", 0, { 0.f, 0.1f, 0.75f, 0.45f } },
            { "4. Sub, Transient and Filters", "Sub for low end. Transient for the click: drag the lines on its waveform. Two filters: switch on the sources you want to send to each one.", 0, { 0.f, 0.67f, 1.f, 0.33f } },
            { "5. Envelopes and Pitch", "The pitch curve defines the classic kick drop: double-click to add or remove points and drag the squares to bend it. AMP ENVELOPE shapes the volume; ENV 1-3 are modulation envelopes.", 1, { 0.f, 0.07f, 1.f, 0.5f } },
            { "6. LFOs", "Press + to add an LFO (up to eight, scroll down to see them all). Pick a shape, set the rate (or BPM sync) and drag its chip from the modulation bar onto any knob. Macros are on the right.", 2, { 0.f, 0.07f, 1.f, 0.9f } },
            { "7. Matrix", "Everything you drag onto a knob also shows up here, where you can fine-tune sources, destinations and amounts. Done! Replay this tour with the ? button.", 3, { 0.f, 0.07f, 1.f, 0.9f } },
            { "8. Effects", "Unlimited FX chain, listed alphabetically in the Add menu: drag to reorder, B = bypass. Distortion (with Zero Square), OTT, compressors, reverbs, convolver with kick tails, delays, Hyper / Dimension, 8-band EQ and more. Turn on ENV in any FX to draw when it is active after the note starts.", 4, { 0.f, 0.07f, 0.26f, 0.9f } },
            { "9. Master", "Utility, Inflator (soft clipper to get louder), limiter (off by default), oscilloscope, Mid/Side spectrum and kick analysis: note, LUFS, peak and length.", 5, { 0.f, 0.07f, 1.f, 0.9f } } };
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
        g.setColour(Colour(0xff1a1b1f)); g.fillRoundedRectangle(card, 10.f);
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

class MainView : public Component, public Timer, public DragAndDropContainer
{
public:
    explicit MainView(HardKickProcessor& p)
        : proc(p), sound(p), env(p), lfoPg(p), mod(p), fxPage(p), masterPg(p), modBar(p), keys(p.keyState, MidiKeyboardComponent::horizontalKeyboard)
    {
        setLookAndFeel(&lnf);
        titleLbl.setText("HARDKICK", dontSendNotification);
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
        for (auto* b : { &prevBtn, &nextBtn, &saveBtn, &loadBtn, &exportBtn, &kickBtn, &regenBtn, &undoBtn }) addAndMakeVisible(*b);
        regenBtn.setTooltip("Keeps a copy of your sound and creates a similar variation. UNDO goes back."); undoBtn.setEnabled(false);
        regenBtn.onClick = [this] { proc.regenerate(0.18f); undoBtn.setEnabled(true); };
        undoBtn.onClick = [this] { proc.undoRegenerate(); undoBtn.setEnabled(proc.regenDepth() > 0); };
        kickBtn.onStateChange = [this]
        {
            if (kickBtn.isDown() && playing < 0) { playing = (int) rawParam(proc.apvts, "g_root"); proc.keyState.noteOn(1, playing, 1.f); }
            else if (!kickBtn.isDown() && playing >= 0) { proc.keyState.noteOff(1, playing, 0.f); playing = -1; }
        };

        const char* names[] = { "MAIN", "ENV", "LFO", "MATRIX", "FX", "MASTER" };
        Component* pg[] = { &sound, &env, &lfoPg, &mod, &fxPage, &masterPg };
        for (int i = 0; i < 6; ++i)
        {
            tabs[i].setButtonText(names[i]); tabs[i].setClickingTogglesState(true); tabs[i].setRadioGroupId(4242);
            tabs[i].onClick = [this, i] { showTab(i); };
            addAndMakeVisible(tabs[i]); addChildComponent(*pg[i]); pages[i] = pg[i];
        }
        addAndMakeVisible(modBar);
        volKnob = std::make_unique<Knob>(p.apvts, "m_gain", "VOL", " dB"); addAndMakeVisible(*volKnob);
        settingsBtn.onClick = [this] { showSettings(); }; addAndMakeVisible(settingsBtn);
        settingsBtn.setTooltip("Settings: panic (stop all sound), window size, tour");
        addAndMakeVisible(helpBtn); addChildComponent(intro);
        helpBtn.onClick = [this] { intro.start(); };
        intro.onTab = [this](int t) { tabs[t].setToggleState(true, dontSendNotification); showTab(t); };
        {
            auto flag = File::getSpecialLocation(File::userApplicationDataDirectory).getChildFile("HardKick").getChildFile("intro_seen");
            if (!flag.existsAsFile()) { flag.getParentDirectory().createDirectory(); flag.replaceWithText("1"); MessageManager::callAsync([sp = SafePointer<MainView>(this)] { if (sp != nullptr) sp->intro.start(); }); }
        }
        keys.setAvailableRange(24, 96); keys.setKeyWidth(18.f); keys.setScrollButtonsVisible(false);
        keys.setColour(MidiKeyboardComponent::keyDownOverlayColourId, col::accent.withAlpha(0.8f));
        addAndMakeVisible(keys);
        tabs[0].setToggleState(true, dontSendNotification);
        showTab(0);
        startTimerHz(5);
    }

    ~MainView() override { setLookAndFeel(nullptr); }

    void showTab(int i) { for (int k = 0; k < 6; ++k) pages[k]->setVisible(k == i); resized(); }

    void stepPreset(int d)
    {
        const int n = (int) presetOrder.size(); if (n == 0) return;
        int pos = 0; for (int k = 0; k < n; ++k) if (presetOrder[(size_t) k] == proc.getCurrentProgram()) pos = k;
        proc.applyFactoryPreset(presetOrder[(size_t) (((pos + d) % n + n) % n)]);
        presetBox.setSelectedId(proc.getCurrentProgram() + 1, dontSendNotification);
    }

    void showSettings()
    {
        PopupMenu m;
        m.addItem(1, "PANIC  -  stop all sound");
        m.addSeparator();
        PopupMenu sz; sz.addItem(11, "Small (1100 x 760)"); sz.addItem(12, "Medium (1400 x 940)"); sz.addItem(13, "Large (1700 x 1100)"); sz.addItem(14, "Extra large (2000 x 1250)");
        m.addSubMenu("Window size", sz);
        m.addItem(2, "Replay introduction tour");
        m.addSeparator();
        m.addItem(3, "Buffer size / audio device: set in your DAW (plugin) or in the Options menu (Standalone)", false);
        Component::SafePointer<MainView> sp(this);
        m.showMenuAsync(PopupMenu::Options().withTargetComponent(&settingsBtn), [sp](int r)
        {
            if (sp == nullptr || r == 0) return;
            if (r == 1) { sp->proc.panic(); sp->kickBtn.setToggleState(false, dontSendNotification); sp->playing = -1; }
            else if (r == 2) sp->intro.start();
            else if (r >= 11 && r <= 14)
            {
                static const int ws[] = { 1100, 1400, 1700, 2000 }, hs[] = { 760, 940, 1100, 1250 };
                if (auto* ed = sp->findParentComponentOfClass<AudioProcessorEditor>()) ed->setSize(ws[r - 11], hs[r - 11]);
                else if (auto* top = sp->getTopLevelComponent()) top->setSize(ws[r - 11], hs[r - 11]);
            }
        });
    }

    void openBrowser()
    {
        auto* b = new PresetBrowser(proc);
        Component::SafePointer<MainView> sp(this);
        b->onPresetLoaded = [sp] { if (sp != nullptr) { sp->presetBox.setSelectedId(sp->proc.getCurrentProgram() + 1, dontSendNotification); sp->repaint(); } };
        DialogWindow::LaunchOptions o;
        o.content.setOwned(b); o.dialogTitle = "HardKick Presets"; o.dialogBackgroundColour = col::bg;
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
        auto bar = r.removeFromTop(48).reduced(8, 7);
        titleLbl.setBounds(bar.removeFromLeft(118));
        prevBtn.setBounds(bar.removeFromLeft(26)); presetBox.setBounds(bar.removeFromLeft(190).reduced(2, 0)); nextBtn.setBounds(bar.removeFromLeft(26));
        bar.removeFromLeft(6);
        saveBtn.setBounds(bar.removeFromLeft(50).reduced(2, 0)); loadBtn.setBounds(bar.removeFromLeft(50).reduced(2, 0));
        regenBtn.setBounds(bar.removeFromLeft(100).reduced(2, 0)); undoBtn.setBounds(bar.removeFromLeft(56).reduced(2, 0));
        exportBtn.setBounds(bar.removeFromRight(110).reduced(2, 0));
        settingsBtn.setBounds(bar.removeFromRight(40).reduced(2, 0));
        volKnob->setBounds(bar.removeFromRight(60));
        helpBtn.setBounds(bar.removeFromRight(32).reduced(2, 0));
        kickBtn.setBounds(bar.removeFromRight(80).reduced(2, 0));
        bar.removeFromRight(10);
        const int tw = jmin(88, bar.getWidth() / 6);
        const int total = tw * 6;
        auto tb = bar.withSizeKeepingCentre(total, bar.getHeight());
        for (int i = 0; i < 6; ++i) tabs[i].setBounds(tb.removeFromLeft(tw).reduced(2, 0));

        keys.setBounds(r.removeFromBottom(40));
        modBar.setBounds(r.removeFromTop(30));
        for (auto* p : pages) p->setBounds(r);
        intro.setBounds(getLocalBounds());
    }

private:
    Look lnf;
    IntroOverlay intro; TextButton helpBtn { "?" };
    HardKickProcessor& proc;
    Label titleLbl;
    ComboBox presetBox; std::vector<int> presetOrder;
    TextButton prevBtn { "<" }, nextBtn { ">" }, saveBtn { "Save" }, loadBtn { "Presets" }, exportBtn { "Export WAV" }, kickBtn { "KICK" }, regenBtn { "REGENERATE" }, undoBtn { "UNDO" };
    TextButton tabs[6];
    SoundPage sound; EnvPage env; LfoPage lfoPg; ModPage mod; FxPage fxPage; MasterPage masterPg; ModBar modBar;
    std::unique_ptr<Knob> volKnob; TextButton settingsBtn { "SET" };
    HardKickProcessor::ExportOptions expOpts;
    Component* pages[6] {};
    MidiKeyboardComponent keys;
    std::unique_ptr<FileChooser> chooser;
    int playing = -1;
};
} // namespace hkui

HardKickEditor::HardKickEditor(HardKickProcessor& p) : AudioProcessorEditor(&p), proc(p)
{
    view = std::make_unique<hkui::MainView>(p);
    addAndMakeVisible(*view);
    setResizable(true, true);
    setResizeLimits(1100, 760, 2400, 1500);
    setSize(1400, 940);
}

HardKickEditor::~HardKickEditor() = default;
void HardKickEditor::paint(juce::Graphics& g)
{
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xff1a1b20), 0.f, 0.f, juce::Colour(0xff0e0f11), 0.f, (float) getHeight(), false));
    g.fillAll();
}
void HardKickEditor::resized() { if (view != nullptr) view->setBounds(getLocalBounds()); }
