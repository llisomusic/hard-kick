#pragma once
#include "../Params.h"
#include "Wavetable.h"
#include "Curve.h"
#include "Filters.h"
#include <memory>

namespace hk
{
struct SampleData
{
    juce::AudioBuffer<float> buf;
    double sr = 44100.0;
    juce::String name;
};

struct CustomWT
{
    std::vector<float> data;
    int frames = 0;
    juce::String name;
};

// Datos compartidos entre UI y audio (curvas editables, samples cargados)
struct Shared
{
    CurveData pitchCurve;
    CurveData lfoCurve[kNumLfo];
    std::shared_ptr<const SampleData> samples[4]; // osc1..3, transient
    juce::SpinLock lock;
    std::atomic<float> fxMod[8] {};      // modulacion de las ranuras FX Auto 1..8 (se suma al valor del parametro)
    std::atomic<float> liveSrc[64] {};   // valores en vivo de fuentes de modulacion (para la UI)
    std::vector<std::shared_ptr<const SampleData>> graveyard;
    juce::String samplePath[4];
    std::shared_ptr<const CustomWT> wts[3];
    juce::String wtPath[3];
    std::vector<std::shared_ptr<const CustomWT>> wtGrave;

    void setWT(int i, std::shared_ptr<const CustomWT> w, const juce::String& path)
    {
        const juce::SpinLock::ScopedLockType l(lock);
        wtGrave.push_back(wts[i]);
        wts[i] = std::move(w);
        wtPath[i] = path;
    }

    Shared() { for (auto& c : lfoCurve) c.setDefault(false); }

    void setSample(int i, std::shared_ptr<const SampleData> s, const juce::String& path)
    {
        const juce::SpinLock::ScopedLockType l(lock);
        graveyard.push_back(samples[i]);
        samples[i] = std::move(s);
        samplePath[i] = path;
    }
};

struct OscP { Ptr on, mode, pos, oct, semi, fine, level, pan, phase, rand, lock, uni, det, blend, spread, w1m, w1a, w2m, w2a, pe, track, fmsrc, fmratio, sstart, sloop, sroot, strack, pol, stretch, delay; };
struct FilterP { Ptr on, type, cut, res, drive, mix, ktrack; Ptr src[6]; };
struct EnvP { Ptr a, h, d, s, r, curve, len; };
struct LfoP { Ptr shape, rate, sync, div, mode, phase, fade, smooth, rmode, ms, uni, lock; };
struct ModP { Ptr src, dst, amt, curve; };

struct EngineParams
{
    Ptr mono, oneshot, keytrack, samehit, root, tune, velsens;
    Ptr peOn, peAmt, peTime;
    Ptr aAtt, aHold, aDec, aSus, aRel, aCurve, aLen;
    OscP osc[kNumOsc];
    Ptr nOn, nType, nLevel, nAtt, nDec, nHp, nLp, nWidth, nDelay, sDelay;
    Ptr tOn, tType, tLevel, tFreq, tDec, tPan, tSstart, tDrop, tDrive, tLpf, tAtt, tDelay, tMono;
    Ptr sOn, sWave, sOct, sLevel, sPhase, sLock, sDec, sPe;
    FilterP filt[2];
    Ptr fRoute;
    EnvP env[kNumEnv];
    LfoP lfo[kNumLfo];
    Ptr mac[kNumMacro];
    ModP mod[kNumMod];

    void bind(juce::AudioProcessorValueTreeState& a);
};

struct VoiceCtx
{
    double sr = 44100.0, bpm = 140.0;
    std::shared_ptr<const SampleData> samples[4];
    std::shared_ptr<const CustomWT> wts[3];
    int splitMask = 0;                      // fuentes (bits 0..5) que viajan en flujo propio
    float* stemL[7] {}; float* stemR[7] {}; // salidas por flujo (0 = resto, 1..6 = fuente s-1)
};

class Voice;

class Engine
{
public:
    Engine(juce::AudioProcessorValueTreeState& apvts, Shared& shared);
    ~Engine();
    void prepare(double sampleRate, int maxBlock);
    void reset();
    void noteOn(int note, float vel);
    void noteOff(int note);
    void allNotesOff();
    void render(float* L, float* R, int n, float* const* stemL = nullptr, float* const* stemR = nullptr);
    void setSplitMask(int m) { ctx.splitMask = m & 63; }
    void setBpm(double b) { ctx.bpm = b > 1.0 ? b : 140.0; }
    bool isActive() const;
    float getPitchEnvValue() const;

private:
    EngineParams P;
    Shared& shared;
    VoiceCtx ctx;
    std::vector<std::unique_ptr<Voice>> voices;
    int nextVoice = 0;
    uint64_t counter = 0;
};
} // namespace hk
