#pragma once
#include "../PluginProcessor.h"

class HardKickEditor : public juce::AudioProcessorEditor
{
public:
    explicit HardKickEditor(HardKickProcessor&);
    ~HardKickEditor() override;
    void resized() override;
    void paint(juce::Graphics&) override;

private:
    HardKickProcessor& proc;
    std::unique_ptr<juce::Component> view;
    void makeView();
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(HardKickEditor)
};
