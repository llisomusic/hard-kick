#include "PluginEditor.h"
#include "Pages.h"
#include "FxPage.h"

namespace hkui
{
struct MasterPanel : Panel
{
    std::vector<Component*> knobs; Toggle* limit; MeterView* meter; ScopeView* scope; Knob* ceil;
    explicit MasterPanel(HardKickProcessor& p) : Panel("MASTER  /  UTILITY")
    {
        auto& a = p.apvts;
        knobs = { &add<Knob>(a, "m_gain", "Volume", " dB"), &add<Knob>(a, "m_pan", "Pan"), &add<Knob>(a, "m_width", "Width"),
                  &add<Knob>(a, "m_mid", "Mid", " dB"), &add<Knob>(a, "m_side", "Side", " dB"), &add<Knob>(a, "m_mono", "Mono below", " Hz") };
        limit = &add<Toggle>(a, "m_limit", "LIMITER");
        ceil = &add<Knob>(a, "m_ceil", "Ceiling", " dB");
        meter = &add<MeterView>(p);
        scope = &add<ScopeView>(p);
    }
    void resized() override
    {
        auto r = body();
        meter->setBounds(r.removeFromRight(26).reduced(2));
        scope->setBounds(r.removeFromRight((int) (r.getWidth() * 0.34f)).reduced(3));
        auto lim = r.removeFromRight(120);
        limit->setBounds(lim.removeFromTop(26).reduced(4, 2)); ceil->setBounds(lim);
        grid(r, 6, knobs, 2);
    }
};

struct ScopePage : Component
{
    ScopeView scope; SpectrumView spec; TextButton mB { "MID" }, sB { "SIDE" }, bB { "MID + SIDE" };
    explicit ScopePage(HardKickProcessor& p) : scope(p), spec(p)
    {
        addAndMakeVisible(scope); addAndMakeVisible(spec);
        spec.mode = 2;
        int k = 0; for (auto* b : { &mB, &sB, &bB })
        { b->setClickingTogglesState(true); b->setRadioGroupId(777); addAndMakeVisible(*b); const int mode = k++; b->onClick = [this, mode] { spec.mode = mode; }; }
        bB.setToggleState(true, dontSendNotification);
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced(8);
        scope.setBounds(r.removeFromTop((int) (r.getHeight() * 0.58f)).reduced(0, 4));
        auto bar = r.removeFromTop(26);
        mB.setBounds(bar.removeFromLeft(70).reduced(2)); sB.setBounds(bar.removeFromLeft(70).reduced(2)); bB.setBounds(bar.removeFromLeft(110).reduced(2));
        spec.setBounds(r.reduced(0, 4));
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
            { "Welcome to HardKick", "A synthesizer built for crafting hardstyle kicks.\nWorkflow: design the sound (SOUND), shape pitch and amplitude (ENV), filter (FILTER), modulate (MOD), process with FX, then export.\nThis tour takes less than a minute.", 0, {} },
            { "1. Top bar", "Pick a factory preset, save or load your own, and press KICK to hear the sound without MIDI.\nExport WAV renders the kick to a 24-bit file ready for your DAW.", 0, { 0.f, 0.f, 1.f, 0.07f } },
            { "2. Oscillators", "Three wavetable or sampler oscillators. Each has two Warp slots (FM, Sync, Bend, Fold...), unison with detune and blend, INV (polarity), PE Stretch and your own wavetables (Import WT...). The preview shows warp and unison changes live.", 0, { 0.f, 0.07f, 1.f, 0.51f } },
            { "3. Noise, Transient and Sub", "Extra kick layers: Noise for air and grit, Transient for the attack click (or your own sample) and Sub for the low-end body. On the right, the amplitude envelope (AMP ENV).", 0, { 0.f, 0.575f, 1.f, 0.245f } },
            { "4. Envelopes and Pitch", "The pitch curve defines the classic kick drop: double-click to add or remove points and drag the squares to bend it. ENV 1-3 below are modulation envelopes.", 1, { 0.f, 0.07f, 0.62f, 0.42f } },
            { "5. Filters", "Two filters, in series or parallel. Every source (OSC 1-3, Noise, Transient, Sub) can be routed to either one with the buttons at the bottom.", 2, { 0.f, 0.07f, 1.f, 0.7f } },
            { "6. Modulation", "8 LFOs, 4 macros and a 16-slot matrix: choose a source, a destination and an amount to make any parameter move on its own.", 3, { 0.f, 0.07f, 1.f, 0.7f } },
            { "7. Effects", "Unlimited FX chain: add, drag to reorder, B = bypass. Includes 22 distortion modes, clipper, OTT, compressors, reverbs, convolver, delays, an 8-band visual EQ and more. Right-click any FX knob to assign it to an FX Auto slot for DAW automation.", 4, { 0.f, 0.07f, 0.26f, 0.7f } },
            { "8. Scope", "Oscilloscope and spectrum of the kick you just played. Use it to check the waveform, the attack and the harmonics.", 5, { 0.f, 0.07f, 1.f, 0.7f } },
            { "9. Master", "Volume, pan, width, mid/side, mono-below and a limiter with ceiling. The keyboard at the bottom lets you test notes. Done! You can replay this tour with the ? button.", 0, { 0.f, 0.78f, 1.f, 0.22f } } };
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

class MainView : public Component, public Timer
{
public:
    explicit MainView(HardKickProcessor& p)
        : proc(p), sound(p), env(p), filter(p), mod(p), fxPage(p), scopePg(p), master(p), keys(p.keyState, MidiKeyboardComponent::horizontalKeyboard)
    {
        setLookAndFeel(&lnf);
        titleLbl.setText("HARDKICK", dontSendNotification);
        titleLbl.setFont(Font(FontOptions(22.f, Font::bold))); titleLbl.setColour(Label::textColourId, col::accent);
        addAndMakeVisible(titleLbl);

        for (int i = 0; i < HardKickProcessor::factoryPresetNames().size(); ++i) presetBox.addItem(HardKickProcessor::factoryPresetNames()[i], i + 1);
        presetBox.onChange = [this] { const int i = presetBox.getSelectedItemIndex(); if (i >= 0) proc.applyFactoryPreset(i); };
        addAndMakeVisible(presetBox);
        prevBtn.onClick = [this] { stepPreset(-1); }; nextBtn.onClick = [this] { stepPreset(1); };
        saveBtn.onClick = [this] { savePreset(); }; loadBtn.onClick = [this] { loadPreset(); };
        exportBtn.onClick = [this] { exportWav(); };
        for (auto* b : { &prevBtn, &nextBtn, &saveBtn, &loadBtn, &exportBtn, &kickBtn }) addAndMakeVisible(*b);
        kickBtn.onStateChange = [this]
        {
            if (kickBtn.isDown() && playing < 0) { playing = (int) rawParam(proc.apvts, "g_root"); proc.keyState.noteOn(1, playing, 1.f); }
            else if (!kickBtn.isDown() && playing >= 0) { proc.keyState.noteOff(1, playing, 0.f); playing = -1; }
        };

        const char* names[] = { "SOUND", "ENV", "FILTER", "MOD", "FX", "SCOPE" };
        Component* pg[] = { &sound, &env, &filter, &mod, &fxPage, &scopePg };
        for (int i = 0; i < 6; ++i)
        {
            tabs[i].setButtonText(names[i]); tabs[i].setClickingTogglesState(true); tabs[i].setRadioGroupId(4242);
            tabs[i].onClick = [this, i] { showTab(i); };
            addAndMakeVisible(tabs[i]); addChildComponent(*pg[i]); pages[i] = pg[i];
        }
        addAndMakeVisible(master);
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
        const int n = presetBox.getNumItems();
        if (n > 0) proc.applyFactoryPreset((((presetBox.getSelectedItemIndex() < 0 ? 0 : presetBox.getSelectedItemIndex()) + d) % n + n) % n);
        presetBox.setSelectedItemIndex(proc.getCurrentProgram(), dontSendNotification);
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
        chooser = std::make_unique<FileChooser>("Export kick as WAV", File::getSpecialLocation(File::userDocumentsDirectory).getChildFile(proc.presetName + ".wav"), "*.wav");
        Component::SafePointer<MainView> sp(this);
        chooser->launchAsync(FileBrowserComponent::saveMode | FileBrowserComponent::canSelectFiles | FileBrowserComponent::warnAboutOverwriting,
                             [sp](const FileChooser& fc)
                             {
                                 if (sp == nullptr || fc.getResult() == File()) return;
                                 auto& a = sp->proc.apvts;
                                 float secs = (rawParam(a, "a_att") + rawParam(a, "a_hold") + rawParam(a, "a_dec") + rawParam(a, "a_rel")) / 1000.f * 1.15f + 0.15f;
                                 if (!sp->proc.fx.snapshot().empty()) secs += 0.5f;
                                 secs = jlimit(0.4f, 8.f, secs);
                                 auto f = fc.getResult().withFileExtension("wav");
                                 const bool ok = sp->proc.exportKick(f, secs, (int) rawParam(a, "g_root"));
                                 AlertWindow::showMessageBoxAsync(ok ? MessageBoxIconType::InfoIcon : MessageBoxIconType::WarningIcon, "Export WAV",
                                                                  ok ? "Saved " + f.getFullPathName() + String("  (") + String(secs, 2) + " s, 24-bit)" : "Could not write " + f.getFullPathName());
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
        titleLbl.setBounds(bar.removeFromLeft(130));
        prevBtn.setBounds(bar.removeFromLeft(28)); presetBox.setBounds(bar.removeFromLeft(230).reduced(2, 0)); nextBtn.setBounds(bar.removeFromLeft(28));
        bar.removeFromLeft(6);
        saveBtn.setBounds(bar.removeFromLeft(58).reduced(2, 0)); loadBtn.setBounds(bar.removeFromLeft(58).reduced(2, 0));
        exportBtn.setBounds(bar.removeFromRight(110).reduced(2, 0));
        helpBtn.setBounds(bar.removeFromRight(32).reduced(2, 0));
        kickBtn.setBounds(bar.removeFromRight(80).reduced(2, 0));
        bar.removeFromRight(10);
        const int tw = jmin(96, bar.getWidth() / 6);
        const int total = tw * 6;
        auto tb = bar.withSizeKeepingCentre(total, bar.getHeight());
        for (int i = 0; i < 6; ++i) tabs[i].setBounds(tb.removeFromLeft(tw).reduced(2, 0));

        keys.setBounds(r.removeFromBottom(46));
        master.setBounds(r.removeFromBottom(132).reduced(6, 3));
        for (auto* p : pages) p->setBounds(r);
        intro.setBounds(getLocalBounds());
    }

private:
    Look lnf;
    IntroOverlay intro; TextButton helpBtn { "?" };
    HardKickProcessor& proc;
    Label titleLbl;
    ComboBox presetBox;
    TextButton prevBtn { "<" }, nextBtn { ">" }, saveBtn { "Save" }, loadBtn { "Load" }, exportBtn { "Export WAV" }, kickBtn { "KICK" };
    TextButton tabs[6];
    SoundPage sound; EnvPage env; FilterPage filter; ModPage mod; FxPage fxPage; ScopePage scopePg;
    Component* pages[6] {};
    MasterPanel master;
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
    setResizeLimits(1100, 740, 2400, 1400);
    setSize(1360, 880);
}

HardKickEditor::~HardKickEditor() = default;
void HardKickEditor::paint(juce::Graphics& g)
{
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xff1a1b20), 0.f, 0.f, juce::Colour(0xff0e0f11), 0.f, (float) getHeight(), false));
    g.fillAll();
}
void HardKickEditor::resized() { if (view != nullptr) view->setBounds(getLocalBounds()); }
