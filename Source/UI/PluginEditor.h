#pragma once
#include "../PluginProcessor.h"

class HardKickEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit HardKickEditor(HardKickProcessor&);
    ~HardKickEditor() override;
    void resized() override;
    void paint(juce::Graphics&) override;
    void setZoomPercent(int pct);   // 50 / 75 / 100 / 125 / 150 / 200

private:
    HardKickProcessor& proc;
    std::unique_ptr<juce::Component> view;
    void makeView();
    float zoom = 1.f;
    static juce::File sizeFile();
    void applyLimits();
    void timerCallback() override;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(HardKickEditor)
};
