#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>
#include "Params.h"
#include "DSP/Engine.h"
#include "FX/FxChain.h"

class HardKickProcessor : public juce::AudioProcessor
{
public:
    HardKickProcessor();
    ~HardKickProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& l) const override { return l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo(); }
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "HardKick"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 3.0; }

    int getNumPrograms() override { return factoryPresetNames().size(); }
    int getCurrentProgram() override { return currentProgram; }
    void setCurrentProgram(int i) override { applyFactoryPreset(i); }
    const juce::String getProgramName(int i) override { return factoryPresetNames()[i]; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;

    // ---- API para UI / tests
    bool loadSample(int slot, const juce::File& f);
    void clearSample(int slot);
    bool loadWavetable(int slot, const juce::File& f);
    void clearWavetable(int slot);
    void resetToDefaults();
    void applyFactoryPreset(int idx);
    static juce::StringArray factoryPresetNames();
    bool savePreset(const juce::File& f);
    bool loadPreset(const juce::File& f);
    bool exportKick(const juce::File& f, float seconds, int note);
    void setParamReal(const juce::String& id, float realValue);
    double getSampleRate() const { return sr; }

    juce::AudioProcessorValueTreeState apvts;
    hk::Shared shared;
    hk::Engine engine;
    hk::FxChain fx;
    juce::MidiKeyboardState keyState;
    juce::String presetName { "Init Kick" };

    static constexpr int kScopeSize = 16384;
    std::array<std::atomic<float>, kScopeSize> scope;
    std::array<std::atomic<float>, kScopeSize> scopeSide;
    std::atomic<int> scopePos { 0 };
    std::atomic<float> peakL { 0.f }, peakR { 0.f };

    // Procesa un bloque (motor -> FX -> master). Usado por processBlock y por el export offline.
    void renderBlock(float* L, float* R, int n, bool writeScope);
    void doReset();

private:
    struct Limiter
    {
        void prepare(double sr);
        void process(float* L, float* R, int n, float ceilLin);
        void reset();
    private:
        std::vector<float> dl[2]; int la = 64, pos = 0; float g = 1.f, relA = 0.999f, attA = 0.1f;
    };

    double sr = 44100.0;
    int maxBlock = 512, currentProgram = 0;
    hk::UtilityCore master;
    Limiter limiter;
    float dcX[2] {}, dcY[2] {};
    hk::Ptr mGain, mPan, mWidth, mMid, mSide, mMono, mLimit, mCeil;
    hk::FxContext fxCtx;
    juce::AudioFormatManager formats;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(HardKickProcessor)
};
