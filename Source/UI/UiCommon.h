#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>
#include "../PluginProcessor.h"

namespace hkui
{
using namespace juce;
using APVTS = AudioProcessorValueTreeState;

namespace col
{
const Colour bg { 0xff131416 }, panel { 0xff1e2024 }, panel2 { 0xff2a2d33 }, line { 0xff0b0c0e }, text { 0xffdfe3ea }, dim { 0xff8d94a0 },
             accent { 0xff9b6bff }, accent2 { 0xffd2b8ff }, knobTrack { 0xff35383f }, warn { 0xffff4d5e };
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
        {   // cuerpo del knob con degradado
            const float br = rad - 5.f;
            if (br > 3.f)
            {
                g.setGradientFill(ColourGradient(Colour(0xff3a3e46), c.x - br * 0.5f, c.y - br * 0.7f, Colour(0xff1b1d21), c.x + br * 0.6f, c.y + br * 0.8f, false));
                g.fillEllipse(c.x - br, c.y - br, br * 2.f, br * 2.f);
                g.setColour(Colour(0xff0b0c0e)); g.drawEllipse(c.x - br, c.y - br, br * 2.f, br * 2.f, 1.f);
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
        Colour c = b.getToggleState() ? col::accent : col::panel2;
        if (hi) c = c.brighter(0.12f);
        if (down) c = c.brighter(0.2f);
        if (b.getToggleState()) { g.setColour(col::accent.withAlpha(0.25f)); g.fillRoundedRectangle(r.expanded(2.f), 6.f); }
        g.setGradientFill(ColourGradient(c.brighter(0.08f), 0.f, r.getY(), c.darker(0.15f), 0.f, r.getBottom(), false)); g.fillRoundedRectangle(r, 4.f);
        g.setColour(col::line); g.drawRoundedRectangle(r, 4.f, 1.f);
    }

    Font getTextButtonFont(TextButton&, int h) override { return Font(FontOptions(jmin(13.f, (float) h * 0.6f))); }
    Font getLabelFont(Label& l) override { return l.getFont(); }
    Font getComboBoxFont(ComboBox&) override { return Font(FontOptions(12.f)); }
    Font getPopupMenuFont() override { return Font(FontOptions(13.f)); }
};

// ------------------------------------------------------------------------ widgets de parámetro
struct Knob : Component
{
    Slider s { Slider::RotaryHorizontalVerticalDrag, Slider::TextBoxBelow };
    Label cap;
    std::unique_ptr<APVTS::SliderAttachment> att;

    Knob(APVTS& a, const String& id, const String& caption, const String& suffix = {})
    {
        addAndMakeVisible(s); addAndMakeVisible(cap);
        cap.setText(caption, dontSendNotification);
        cap.setJustificationType(Justification::centred);
        cap.setFont(Font(FontOptions(11.f)));
        cap.setColour(Label::textColourId, col::dim);
        cap.setInterceptsMouseClicks(false, false);
        s.setTextBoxStyle(Slider::TextBoxBelow, false, 62, 14);
        s.setRotaryParameters(MathConstants<float>::pi * 1.25f, MathConstants<float>::pi * 2.75f, true);
        att = std::make_unique<APVTS::SliderAttachment>(a, id, s);
        const double span = s.getMaximum() - s.getMinimum();
        int dec = span >= 200.0 ? 0 : (span >= 20.0 ? 1 : 2);
        if (dynamic_cast<AudioParameterInt*>(a.getParameter(id)) != nullptr) dec = 0;
        s.textFromValueFunction = [dec, suffix](double v) { return String(v, dec) + suffix; };
        s.valueFromTextFunction = [](const String& t) { return t.getDoubleValue(); };
        s.updateText();
        s.setPopupDisplayEnabled(true, true, nullptr);
    }
    void resized() override { auto r = getLocalBounds(); cap.setBounds(r.removeFromTop(13)); s.setBounds(r); }
};

struct Combo : ComboBox
{
    std::unique_ptr<APVTS::ComboBoxAttachment> att;
    Combo(APVTS& a, const String& id)
    {
        if (auto* p = dynamic_cast<AudioParameterChoice*>(a.getParameter(id))) addItemList(p->choices, 1);
        att = std::make_unique<APVTS::ComboBoxAttachment>(a, id, *this);
    }
};

struct Toggle : TextButton
{
    std::unique_ptr<APVTS::ButtonAttachment> att;
    Toggle(APVTS& a, const String& id, const String& text)
    {
        setButtonText(text); setClickingTogglesState(true);
        att = std::make_unique<APVTS::ButtonAttachment>(a, id, *this);
    }
};

struct Panel : Component
{
    String title;
    Colour accent = col::accent;
    std::vector<std::unique_ptr<Component>> owned;
    explicit Panel(const String& t = {}) : title(t) {}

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
        g.setColour(col::panel); g.fillRoundedRectangle(r, 3.f);
        if (title.isNotEmpty())
        {
            auto h = r.withHeight(20.f);
            g.setGradientFill(ColourGradient(Colour(0xff2c2f36), 0.f, h.getY(), Colour(0xff23262b), 0.f, h.getBottom(), false));
            g.fillRoundedRectangle(h, 3.f); g.fillRect(h.withTrimmedTop(10.f));
            g.setColour(accent); g.fillRect(h.getX() + 6.f, h.getY() + 6.f, 2.f, 9.f);
            g.setColour(col::text.withAlpha(0.85f)); g.setFont(Font(FontOptions(11.f, Font::bold)));
            g.drawText(title.toUpperCase(), 14, 2, getWidth() - 24, 16, Justification::left);
        }
        g.setColour(col::line); g.drawRoundedRectangle(r.reduced(0.5f), 3.f, 1.f);
        g.setColour(Colour(0x0fffffff)); g.drawLine(r.getX() + 2.f, r.getY() + 1.5f, r.getRight() - 2.f, r.getY() + 1.5f, 1.f);
    }
    Rectangle<int> body() const { return getLocalBounds().reduced(6).withTrimmedTop(title.isNotEmpty() ? 20 : 0); }
};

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
