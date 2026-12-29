#pragma once
#include "../Params.h"
#include "../DSP/Filters.h"
#include "../DSP/Curve.h"
#include <memory>
#include <atomic>

namespace hk
{
constexpr int kFxParams = 64;
constexpr int kEqBands = 8;
constexpr int kEqOutIdx = 48;
constexpr int kEqMixIdx = 50;      // Mix del EQ (dry/wet generico en la cadena)
constexpr int kUtilMixIdx = 10;    // Mix del Utility

enum FxType { FX_Dist, FX_Clip, FX_Comp, FX_OTT, FX_Reverb, FX_Punch, FX_Delay, FX_Chorus, FX_Flanger, FX_Phaser, FX_Filter, FX_EQ, FX_Util, FX_Conv, FX_Shaper, FX_Decim, FX_Gate, FX_Limiter, FX_Trem, FX_Ring, FX_MS, FX_Hyper, FX_MbDist, FX_Pitch, FX_Formant, FX_Sat, FX_Crush, FX_Duck, FX_Widen, FX_Chroma, FX_Layer, FX_Disperser, FX_Tail, FX_Count };
// categoria del menu "+ ADD FX" (FX_Punch ya no se ofrece: es el modo Punch del Reverb)
const char* fxCategory(int type);
int fxPunchToReverbIndex(int i);
int fxOttToCompIndex(int i);          // presets antiguos: parametro i del OTT -> indice en el Compresor (modo OTT)
juce::StringArray fxPresetNames(int type);          // presets de un tipo de efecto (orden de definicion)
void fxApplyPreset(class FxUnit& u, int index);   // indice de parametro del antiguo Reverb Punch -> Reverb (modo Punch)

struct FxParamInfo
{
    juce::String name;
    float mn = 0.f, mx = 1.f, def = 0.f, centre = -1.0e9f;
    int kind = 0; // 0 float, 1 choice, 2 toggle
    juce::StringArray choices;
    juce::String unit;
};

const juce::String& fxName(int type);
const std::vector<FxParamInfo>& fxParams(int type);
inline float dbToGain(float db) noexcept { return std::pow(10.f, db * 0.05f); }

struct FxContext { double bpm = 140.0; double noteTime = 0.0; int note = 36; };   // noteTime: segundos desde el ultimo note-on (inicio del bloque)

class FxUnit
{
public:
    explicit FxUnit(int t) : type(t) { for (auto& v : p) v.store(0.f); for (auto& a : assign) a.store(0); }
    virtual ~FxUnit() = default;
    const int type;
    std::atomic<bool> bypass { false };
    std::atomic<float> p[kFxParams];
    std::atomic<int> assign[kFxParams];       // 0 = libre, 1..8 = controlado por "FX Auto n" (automatizable desde el DAW)

    float get(int i) const noexcept { return p[i].load(std::memory_order_relaxed); }
    void set(int i, float v) noexcept;   // recorta al rango declarado del parametro (estado corrupto / valores absurdos no pueden romper el DSP)
    // Mix Envelope: curva (tiempo desde la nota) que mezcla seco/efecto, p.ej. para un Reverb Punch que solo suena al inicio
    int quietRun = 0;                        // muestras seguidas con entrada y salida en silencio (solo hilo de audio)
    std::atomic<int> srcMask { 63 };        // fuentes que entran en este efecto: bit0..5 = Osc1, Osc2, Osc3, Noise, Transient, Sub
    std::atomic<bool> envOn { false };
    std::atomic<float> envTime { 400.f };   // ms que abarca la curva
    hk::CurveData envCurve;
    juce::String extra;                       // estado de texto extra (p.ej. ruta de IR); solo hilo UI
    virtual void restoreExtra() {}
    virtual bool loadFile(const juce::File&) { return false; }
    void setDefaults();

    virtual void prepare(double /*sr*/, int /*maxBlock*/) {}
    virtual void reset() {}
    virtual void process(float* L, float* R, int n, const FxContext& cx) = 0;

    static std::shared_ptr<FxUnit> create(int type);
};

// Utility reutilizable (también como master)
struct UtilityCore
{
    float gainDb = 0.f, pan = 0.f, width = 1.f, midDb = 0.f, sideDb = 0.f, monoBelow = 0.f;
    bool invL = false, invR = false, swap = false, mono = false;
    void prepare(double sampleRate);
    void reset();
    void process(float* L, float* R, int n);
private:
    float sr = 44100.f, gSm = 1.f, lastMb = -1.f, plS = 1.f, prS = 1.f, mgS = 1.f, sgS = 1.f, wS = 1.f; bool smInit = false; Biquad mb1, mb2;   // mb: pasa-bajos paso-alto Butterworth doble (24 dB/oct) del lado
};

// Ruteo por fuentes en cadena: cuando varios efectos tienen fuentes distintas, las fuentes que van a separarse mas adelante no pueden
// procesarse juntas con una sola copia del efecto (se fusionarian y el siguiente efecto afectaria tambien a lo que no marcaste).
// En ese caso el efecto usa una copia ("sombra") por grupo de fuentes, con los mismos parametros.
struct ShadowEntry { const FxUnit* owner = nullptr; uint64_t extraHash = 0; std::vector<uint8_t> cls; std::vector<std::shared_ptr<FxUnit>> inst; };   // cls[c] = flujos (bits 0..6) que procesa la copia c; la copia 0 es el propio efecto, inst[c-1] las sombras
struct ShadowTable { uint64_t quick = 0, full = 0; std::vector<ShadowEntry> e; };                 // una entrada por efecto de la cadena, en orden

class FxChain
{
public:
    using Vec = std::vector<std::shared_ptr<FxUnit>>;
    FxChain();
    void prepare(double sampleRate, int maxBlock);
    void reset();
    void process(float* L, float* R, int n, const FxContext& cx, float* const* stemL = nullptr, float* const* stemR = nullptr); // audio thread
    int splitMask();   // fuentes excluidas de algun efecto activo (audio thread)
    void ensureShadows();   // hilo de UI (o sin audio): recalcula el plan de ruteo y crea las copias necesarias si cambiaron fuentes, bypass o cadena

    // hilo de UI
    std::shared_ptr<FxUnit> add(int type, int index = -1);
    void remove(int index);
    void move(int from, int to);
    Vec snapshot() const;
    juce::ValueTree toValueTree() const;
    void fromValueTree(const juce::ValueTree& t);
    void clear();
    std::atomic<int> revision { 0 };
    std::atomic<bool> legacyRouting { false };   // solo pruebas: ruteo antiguo (fusiona flujos para siempre)
    const std::atomic<float>* autoSrc[8] {};
    std::vector<float> envDry[2], mixDry[2];

private:
    void applyAutomation(FxUnit* u);
    void runUnit(FxUnit* inst, FxUnit* u, float* L, float* R, int c, int offset, const FxContext& cx);   // inst = copia que procesa; u = efecto dueno de los parametros
    void runUnitInner(FxUnit* inst, FxUnit* u, float* L, float* R, int c, int offset, const FxContext& cx);
    static uint64_t quickSig(const Vec& v);
    uint64_t fullSig(const Vec& v) const;
    void publish(std::shared_ptr<Vec> v);
    double sr = 44100.0; int maxBlock = 512;
    std::shared_ptr<const Vec> current;
    std::shared_ptr<const Vec> cached; // solo audio thread
    std::shared_ptr<const ShadowTable> shCur, shCached;   // shCached: solo audio thread
    std::vector<std::shared_ptr<const ShadowTable>> shGrave;
    juce::CriticalSection shBuild;
    mutable juce::SpinLock lock;
    std::vector<std::shared_ptr<const Vec>> graveyard;
};

// Respuesta del EQ (dB) para dibujar en la UI
double eqResponseDb(const FxUnit& eq, double freq, double sr);
double eqBandResponseDb(const FxUnit& eq, int band, double freq, double sr);
} // namespace hk
