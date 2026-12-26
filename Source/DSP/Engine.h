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

    // ---- control de armonicos por oscilador: ganancia de cada armonico (1 = sin cambio, 0 = quitado, 2 = +6 dB). Solo hilo de interfaz.
    static constexpr int kHarm = 24;
    float harm[3][kHarm] {};
    float harmPh[3][kHarm] {};   // fase de cada armonico en vueltas (-0.5..0.5), 0 = original
    std::shared_ptr<const CustomWT> wtOrig[3];   // tabla cargada sin armonicos aplicados (nullptr = tabla interna)

    void setWT(int i, std::shared_ptr<const CustomWT> w, const juce::String& path)
    {
        {
            const juce::SpinLock::ScopedLockType l(lock);
            wtGrave.push_back(wts[i]);
            wtOrig[i] = w;
            wts[i] = std::move(w);
            wtPath[i] = path;
        }
        applyHarm(i);
    }
    // forma de onda dibujada a mano: n puntos de un ciclo (-1..1); se guarda en el estado como texto "draw:..."
    void setDrawn(int i, const std::vector<float>& pts)
    {
        if (pts.size() < 8) return;
        auto w = std::make_shared<CustomWT>();
        w->data = WaveTables::fromAudio(pts, w->frames);
        w->name = "Drawn";
        juce::String s("draw:"); for (float v : pts) s << juce::String(v, 3) << ",";
        setWT(i, w, s);
    }
    static std::vector<float> parseDrawn(const juce::String& path)
    {
        std::vector<float> v; auto t = juce::StringArray::fromTokens(path.fromFirstOccurrenceOf(":", false, false), ",", "");
        for (auto& x : t) if (x.isNotEmpty()) v.push_back(juce::jlimit(-1.f, 1.f, x.getFloatValue()));
        return v;
    }
    bool harmNeutral(int i) const { for (int k = 0; k < kHarm; ++k) if (std::abs(harm[i][k] - 1.f) > 1.0e-3f || std::abs(harmPh[i][k]) > 1.0e-3f) return false; return true; }
    void resetHarm(int i) { for (int k = 0; k < kHarm; ++k) { harm[i][k] = 1.f; harmPh[i][k] = 0.f; } applyHarm(i); }
    juce::String harmToString(int i) const { juce::String s; for (int k = 0; k < kHarm; ++k) s << juce::String(harm[i][k], 3) << " "; for (int k = 0; k < kHarm; ++k) s << juce::String(harmPh[i][k], 3) << " "; return s; }
    void harmFromString(int i, const juce::String& s)
    {
        for (int k = 0; k < kHarm; ++k) harm[i][k] = 1.f;
        auto t = juce::StringArray::fromTokens(s, " ", "");
        for (int k = 0; k < kHarm; ++k) harmPh[i][k] = 0.f;
        for (int k = 0; k < std::min(kHarm, t.size()); ++k) harm[i][k] = juce::jlimit(0.f, 2.f, t[k].getFloatValue());
        for (int k = 0; k < kHarm && kHarm + k < t.size(); ++k) harmPh[i][k] = juce::jlimit(-0.5f, 0.5f, t[kHarm + k].getFloatValue());
    }
    // reconstruye la tabla del oscilador i aplicando las ganancias de armonicos (tabla original -> FFT -> ganancias -> mipmaps)
    void applyHarm(int i)
    {
        std::shared_ptr<const CustomWT> out;
        if (harmNeutral(i)) out = wtOrig[i];
        else
        {
            const float* d = wtOrig[i] != nullptr ? wtOrig[i]->data.data() : WaveTables::get().rawData();
            const int F = wtOrig[i] != nullptr ? wtOrig[i]->frames : WaveTables::kFrames, N = WaveTables::N;
            std::vector<float> audio((size_t) std::max(2, F) * (size_t) N, 0.f);
            juce::dsp::FFT fft(11);
            std::vector<std::complex<float>> in((size_t) N), spec((size_t) N), res((size_t) N);
            for (int f = 0; f < F; ++f)
            {
                const float* cyc = d + ((size_t) f * WaveTables::kLevels) * (size_t) N;   // nivel 0 = banda completa
                for (int n = 0; n < N; ++n) in[(size_t) n] = { cyc[n], 0.f };
                fft.perform(in.data(), spec.data(), false);
                for (int k = 1; k < N / 2; ++k)
                {
                    const float g = k <= kHarm ? harm[i][k - 1] : 1.f, ph = k <= kHarm ? harmPh[i][k - 1] * 6.2831853f : 0.f;
                    const std::complex<float> rot(std::cos(ph), std::sin(ph));
                    spec[(size_t) k] *= g * rot; spec[(size_t) (N - k)] *= g * std::conj(rot);
                }
                fft.perform(spec.data(), res.data(), true);
                for (int n = 0; n < N; ++n) audio[(size_t) f * (size_t) N + (size_t) n] = res[(size_t) n].real();
            }
            if (F == 1) std::copy(audio.begin(), audio.begin() + N, audio.begin() + N);
            auto w = std::make_shared<CustomWT>();
            w->data = WaveTables::fromAudio(audio, w->frames);
            w->name = wtOrig[i] != nullptr ? wtOrig[i]->name : juce::String("Morph");
            out = w;
        }
        const juce::SpinLock::ScopedLockType l(lock);
        wtGrave.push_back(wts[i]);
        wts[i] = out;
    }

    Shared() { for (auto& c : lfoCurve) c.setDefault(false); for (auto& h : harm) for (auto& v : h) v = 1.f; }

    void setSample(int i, std::shared_ptr<const SampleData> s, const juce::String& path)
    {
        const juce::SpinLock::ScopedLockType l(lock);
        graveyard.push_back(samples[i]);
        samples[i] = std::move(s);
        samplePath[i] = path;
    }
};

struct OscP { Ptr dtype, on, mode, pos, oct, semi, fine, level, pan, phase, rand, lock, uni, det, blend, spread, w1m, w1a, w2m, w2a, pe, track, fmsrc, fmratio, sstart, sloop, sroot, strack, pol, stretch, delay; };
struct FilterP { Ptr on, type, cut, res, drive, mix, ktrack; Ptr src[6]; };
struct EnvP { Ptr a, h, d, s, r, curve, len; };
struct LfoP { Ptr shape, rate, sync, div, mode, phase, fade, smooth, rmode, ms, uni, lock; };
struct ModP { Ptr src, dst, amt, curve; };

struct EngineParams
{
    Ptr mono, oneshot, keytrack, samehit, root, tune, velsens, glide, legato;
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
