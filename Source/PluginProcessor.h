#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>
#include "Params.h"
#include "DSP/Engine.h"
#include "FX/FxChain.h"
#include "DSP/Meters.h"

namespace hk
{
    // Nombre del producto y carpeta de datos del usuario (Documents/GetAKick). Si existe la carpeta antigua "HardKick" se migra una sola vez.
    inline const char* productName() { return "GetAKick"; }
    inline juce::File dataDir()
    {
        static const juce::File d = []
        {
            auto docs = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory);
            auto nu = docs.getChildFile("GetAKick"), old = docs.getChildFile("HardKick");
            if (!nu.exists() && old.isDirectory()) { if (!old.moveFileTo(nu)) { nu.createDirectory(); old.copyDirectoryTo(nu); } }
            return nu;
        }();
        return d;
    }
}

// vigila cambios de fuentes / bypass hechos desde la interfaz y prepara las copias de los efectos para el ruteo por fuentes
struct ShadowTimer : juce::Timer
{
    hk::FxChain* chain = nullptr;
    void start(hk::FxChain* c) { chain = c; startTimer(120); }
    ~ShadowTimer() override { stopTimer(); }
    void timerCallback() override { if (chain != nullptr) chain->ensureShadows(); }
};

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
    const juce::String getName() const override { return hk::productName(); }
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
    void audibleOsc(int o);   // sube el nivel del oscilador o (0..2) a 0,7 si estaba casi en 0 (Osc 2 y 3 arrancan en 0: un audio soltado encima no se oiria)
    bool loadSample(int slot, const juce::File& f);
    void clearSample(int slot);
    bool loadWavetable(int slot, const juce::File& f);
    bool saveWavetable(int slot, const juce::File& f);   // guarda la tabla actual del oscilador (con los armonicos aplicados) como WAV de fotogramas de 2048 muestras
    static juce::File wavetablesFolder();
    void clearWavetable(int slot);
    bool loadBuiltinWave(int slot, int k);
    void resetToDefaults();
    void applyFactoryPreset(int idx);          // idx = posicion en factoryPresetNames()
    void applyInternalPreset(int id);          // id interno de la tabla completa (pruebas y asistente)
    static juce::StringArray factoryPresetNames();
    void levelMatchPreset();
    struct PresetInfo { juce::String desc, note, bpm, folder; };
    PresetInfo presetInfo;
    static juce::File presetsRoot();
    static PresetInfo readPresetInfo(const juce::File& f);
    static juce::String factoryPresetDesc(int idx);
    static juce::String internalPresetDesc(int id);
    bool savePreset(const juce::File& f);
    bool loadPreset(const juce::File& f);
    struct ExportOptions
    {
        float lengthSec = 0.f;      // 0 = automatico (detecta el final de la cola por silencio)
        float maxSec = 15.f;        // limite en modo automatico
        float holdMs = 1500.f;      // cuando se suelta la nota (el resto es release + cola de FX)
        int bits = 24;              // 16, 24 o 32 (float)
        bool normalize = true; float normDb = -0.3f;
        bool mono = false;
        float fadeMs = 8.f;         // fundido final
        bool removeDc = true;
        int note = -1;              // -1 = nota fija (Fixed Note)
        bool useLast = true;        // true: tono y velocidad de la ULTIMA nota tocada (lo que oyes); false: Fixed Note y velocidad maxima
        bool hq = false;            // alta calidad: renderiza al doble de frecuencia de muestreo y baja con un FIR de fase lineal
    };
    struct KickAnalysis
    {
        bool valid = false; float seconds = 0.f, peakDb = -100.f, lufsI = -100.f, lufsM = -100.f, f0 = 0.f, cents = 0.f; juce::String note;
    };
    // nombres personalizados de los osciladores (vacio = "OSC n"); se guardan con el preset
    // nota que se oye de verdad (para los efectos que siguen la nota: Tail Shaper, Chroma): con KEY TRACK apagado el kick suena siempre en la nota fija
    int effNote(int n) const { return apvts.getRawParameterValue("g_keytrack")->load() > 0.5f ? n : (int) apvts.getRawParameterValue("g_root")->load(); }
    void debugFillCapture();   // solo para capturas de pantalla: rellena el osciloscopio / espectro con un kick renderizado
    std::function<void(int)> openWaveEditor;   // lo pone el editor: abre el editor de onda (armonicos / dibujar / importar) del oscilador i
    juce::String oscName[3];
    juce::ChangeBroadcaster namesChanged;
    juce::String oscLabel(int i) const { return oscName[i].isEmpty() ? "OSC " + juce::String(i + 1) : oscName[i]; }
    void setOscName(int i, juce::String n) { n = n.trim().substring(0, 14).toUpperCase(); oscName[i] = (n == "OSC " + juce::String(i + 1)) ? juce::String() : n; namesChanged.sendChangeMessage(); }
    std::atomic<int> lastNote { -1 }; std::atomic<float> lastVel { 1.f };   // ultima nota tocada (hilo de audio) para exportar lo que se oyo
    KickAnalysis analyseKick();
    // Regenerar: guarda una copia del estado actual y crea una variacion parecida; undoRegenerate() vuelve atras
    void regenerate(float amount = 0.18f);
    bool undoRegenerate();
    int regenDepth() const { return (int) regenStack.size(); }
    // ---- medidores en vivo del master (hilo de audio -> UI) y escucha Mid/Side
    hk::LiveMeters meters;
    void resetTruePeak() { meters.tp.store(0.f); }
    // Comparar con/sin efectos a igual volumen (gain match): apaga todos los FX y compensa la diferencia de nivel RMS
    std::atomic<bool> fxCompare { false }; std::atomic<float> compareGain { 1.f };
    std::vector<std::pair<std::shared_ptr<hk::FxUnit>, bool>> savedBypass;
    float setFxCompare(bool on);   // devuelve la compensacion en dB
    std::atomic<int> loopBeats { 0 };        // audicion en bucle: 0 = off, si no, cada N pulsos (1, 2, 4, 8)
    long loopCount = 0; bool loopHeld = false; int loopNote = 30;
    std::atomic<int> monitorMode { 0 };      // 0 = estereo, 1 = solo Mid, 2 = solo Side (solo para escuchar; no afecta al export)
    // ---- historial de deshacer / rehacer (instantaneas del estado; llamar a historyTick() desde la UI cada ~300 ms)
    void historyTick();
    bool undo(); bool redo();
    bool canUndo() const { return !hPast.empty(); }
    bool canRedo() const { return !hFuture.empty(); }
    // ---- afinar el kick a una nota (pitchClass 0..11, o -1 = la mas cercana). Devuelve el error final en cents (o 9999 si falla).
    float tuneToNote(int pitchClass = -1);
    // ---- asistente de kick: elige un punto de partida segun estilo/punch/suciedad/cola y lo afina a la nota elegida
    static juce::StringArray wizardStyles();
    void applyWizard(int style, int punch, int dirt, int tail, int pitchClass);
    // ---- comparador A/B (no se guarda en el estado del plugin)
    int abCurrent() const { return abCur; }
    void abSelect(int slot);
    void abCopyToOther();
    // ---- dado: aleatoriza una zona con una cantidad 0..1 alrededor del valor actual
    static juce::StringArray zoneIds();
    void randomizeZone(const juce::String& zone, float amount);
    struct ExportResult { bool ok = false; float seconds = 0.f; float peakDb = -100.f; juce::String error; };
    ExportResult exportKick(const juce::File& f, const ExportOptions& o);
    bool exportKick(const juce::File& f, float seconds, int note);
    // Modulacion estilo Serum: arrastra una fuente sobre un knob. Devuelve el slot usado (0..kNumMod-1) o -1.
    int assignMod(int src, int dst, float amt = 0.5f);
    void removeMod(int slot);
    // LFOs "creados": bit en lfo_vis o usados en la matriz
    bool lfoVisible(int l) const;      // l = 0..kNumLfo-1
    void setLfoVisible(int l, bool on);
    void setParamReal(const juce::String& id, float realValue);
    double getSampleRate() const { return sr; }

    juce::AudioProcessorValueTreeState apvts;
    hk::Shared shared;
    hk::Engine engine;
    hk::FxChain fx;
    ShadowTimer shadowTimer;   // declarado despues de fx: se destruye antes
    std::atomic<float> fxEff[8] {};     // valor efectivo de FX Auto 1..8 = parametro del DAW + modulacion
    std::vector<float> stemBuf[2][7];   // flujos por fuente (ruteo por efecto)
    int stemCap = 0;
    void stemPtrs(int pos, bool use, float** L, float** R) { for (int k = 0; k < 7; ++k) { L[k] = use ? stemBuf[0][k].data() + pos : nullptr; R[k] = use ? stemBuf[1][k].data() + pos : nullptr; } }
    juce::MidiKeyboardState keyState;
    std::atomic<bool> panicReq { false };   // detener todo el sonido (voces, colas de FX)
    void panic() { keyState.allNotesOff(0); panicReq = true; }
    juce::String macroNames[4] { "Macro 1", "Macro 2", "Macro 3", "Macro 4" };
    juce::String presetName { "909 Kick (Init)" };

    static constexpr int kScopeSize = 16384;
    std::array<std::atomic<float>, kScopeSize> scope;
    std::array<std::atomic<float>, kScopeSize> scopeSide;
    std::atomic<int> scopePos { 0 };
    // grabacion ESTATICA del ultimo kick (scope y analizador de espectro la muestran congelada, sin correr)
    static constexpr int kCap = 1 << 17;
    std::vector<float> capMid = std::vector<float>((size_t) kCap, 0.f), capSide = std::vector<float>((size_t) kCap, 0.f);
    std::atomic<int> capLen { 0 }, capGen { 0 }; std::atomic<bool> capDone { true }, capRestart { false };
    int capPos = 0, capSilent = 0; bool capRec = false, capHeard = false;   // solo hilo de audio
    std::atomic<float> peakL { 0.f }, peakR { 0.f };

    // Procesa un bloque (motor -> FX -> master). Usado por processBlock y por el export offline.
    void renderBlock(float* L, float* R, int n, bool writeScope, float* const* stL = nullptr, float* const* stR = nullptr);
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

    std::vector<juce::MemoryBlock> regenStack; bool prepared = false;
    std::vector<juce::MemoryBlock> hPast, hFuture; juce::MemoryBlock hCur; bool hInit = false;
    hk::KMeter kmeter;
    juce::MemoryBlock abSlot[2]; int abCur = 0;
    bool renderKickBuffer(const ExportOptions& o, juce::AudioBuffer<float>& out, int& total);
    bool renderKickCore(const ExportOptions& o, juce::AudioBuffer<float>& out, int& total, bool keepSuspended);
    juce::int64 noteSamples = (juce::int64) 1 << 40;   // muestras desde el ultimo note-on (hilo de audio)
    double sr = 44100.0;
    int maxBlock = 512, currentProgram = 0;
    hk::UtilityCore master;
    Limiter limiter;
    float dcX[2] {}, dcY[2] {};
    hk::Ptr mGain, mPan, mWidth, mMid, mSide, mMono, mLimit, mCeil, iOn, iIn, iEff, iCurve, iClip, iOut;
    hk::FxContext fxCtx;
    juce::AudioFormatManager formats;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(HardKickProcessor)
};
