#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <atomic>
#include <cmath>

namespace hk
{
constexpr int kNumOsc = 3, kNumLfo = 32, kNumEnv = 3, kNumMacro = 4, kNumMod = 16, kMaxVoices = 8, kMaxUni = 16;

// ---------------------------------------------------------------- enums / names
enum Warp { W_Off, W_FM, W_BendP, W_BendM, W_BendPM, W_Sync, W_Mirror, W_Quant, W_Skew, W_Twist, W_Fold, W_Bits, W_PWM, W_Count };
inline const juce::StringArray& warpNames()
{ static const juce::StringArray s { "Off", "FM", "Bend +", "Bend -", "Bend +/-", "Sync", "Mirror", "Quantize", "PD Skew", "Twist", "Wavefold", "Bitcrush", "PWM" }; return s; }

inline const juce::StringArray& waveNames()
{ static const juce::StringArray s { "Sine", "Triangle", "Saw", "Square", "Clip Sine", "Half Sine", "Pulse 25", "FM 1:1" }; return s; }

enum FilterType { FT_LP12, FT_LP24, FT_HP12, FT_HP24, FT_BP, FT_Notch, FT_Peak, FT_CombP, FT_CombN, FT_Formant, FT_Ladder, FT_LP6, FT_HP6, FT_Phaser, FT_Ring, FT_LP36, FT_LP48, FT_HP36, FT_HP48, FT_BP24, FT_Notch24, FT_LowShelf, FT_HighShelf, FT_AllPass, FT_Diode, FT_SallenKey, FT_Acid303, FT_MS20, FT_ScreechBP, FT_Count };
inline const juce::StringArray& filterNames()
{ static const juce::StringArray s { "LP 12", "LP 24", "HP 12", "HP 24", "Band", "Notch", "Peak", "Comb +", "Comb -", "Formant", "Ladder Drive", "LP 6", "HP 6", "Phaser", "Ring Mod", "LP 36", "LP 48", "HP 36", "HP 48", "Band 24", "Notch 24", "Low Shelf", "High Shelf", "All-pass", "Diode Ladder", "Sallen-Key", "Acid 303", "MS-20", "Screech BP" }; return s; }

inline const juce::StringArray& noiseNames() { static const juce::StringArray s { "White", "Pink", "Brown", "Blue", "Violet", "Crackle", "Digital", "Gritty", "Rumble", "Hiss" }; return s; }
inline const juce::StringArray& transNames() { static const juce::StringArray s { "Click", "Impulse", "Noise Burst", "Tri Burst", "Sample", "Saw Burst", "Square Burst", "FM Ping", "Clap", "Hat Tick", "Knock", "Metallic", "Pop", "Rim", "Snap", "Zap", "Punch Click" }; return s; }
inline const juce::StringArray& subNames()   { static const juce::StringArray s { "Sine", "Triangle", "Soft Square" }; return s; }
inline const juce::StringArray& lfoShapeNames() { static const juce::StringArray s { "Sine", "Triangle", "Saw Up", "Saw Down", "Square", "Sample&Hold", "Custom" }; return s; }
inline const juce::StringArray& lfoRateModeNames() { static const juce::StringArray s { "Hz", "Milliseconds", "Sync", "Triplet", "Dotted" }; return s; }
inline const juce::StringArray& lfoDivNames() { static const juce::StringArray s { "1/64", "1/32", "1/16", "1/8", "1/4", "1/2", "1 bar", "2 bars", "4 bars", "8 bars" }; return s; }
inline double lfoDivBeats(int i) { static const double b[] { 0.0625, 0.125, 0.25, 0.5, 1.0, 2.0, 4.0, 8.0, 16.0, 32.0 }; return b[juce::jlimit(0, 9, i)]; }
inline const juce::StringArray& envLenNames() { static const juce::StringArray s { "Free (ms)", "1 beat", "2 beats", "1 bar", "2 bars", "4 bars", "8 bars" }; return s; }
inline double envLenBeats(int i) { static const double b[] { 0.0, 1.0, 2.0, 4.0, 8.0, 16.0, 32.0 }; return b[juce::jlimit(0, 6, i)]; }
inline const juce::StringArray& lfoModeNames()  { static const juce::StringArray s { "Trigger", "Free", "One-shot" }; return s; }
inline const juce::StringArray& divNames()
{ static const juce::StringArray s { "1/32", "1/16T", "1/16", "1/8T", "1/8", "1/4T", "1/4", "1/2", "1 bar", "2 bars", "4 bars" }; return s; }
inline double divBeats(int i)
{ static const double b[] { 0.125, 1.0 / 6.0, 0.25, 1.0 / 3.0, 0.5, 2.0 / 3.0, 1.0, 2.0, 4.0, 8.0, 16.0 }; return b[juce::jlimit(0, 10, i)]; }
inline const juce::StringArray& fmSrcNames() { static const juce::StringArray s { "Self", "Osc 1", "Osc 2", "Osc 3" }; return s; }
inline const juce::StringArray& routeNames() { static const juce::StringArray s { "Serie", "Paralelo" }; return s; }

// modulation sources
enum Src { S_None = 0, S_Lfo1 = 1, S_Env1 = 9, S_Vel = 12, S_Key = 13, S_Macro1 = 14, S_Rand = 18, S_PitchEnv = 19, S_AmpEnv = 20, S_Lfo9 = 21, S_Count = 21 + (kNumLfo - 8) };
inline int lfoSrc(int l) { return l < 8 ? S_Lfo1 + l : S_Lfo9 + (l - 8); }
inline int lfoIndexOfSrc(int s) { if (s >= S_Lfo1 && s < S_Lfo1 + 8) return s - S_Lfo1; if (s >= S_Lfo9 && s < S_Count) return 8 + (s - S_Lfo9); return -1; }
inline const juce::StringArray& srcNames()
{
    static juce::StringArray s;
    if (s.isEmpty())
    {
        s.add("None");
        for (int i = 1; i <= 8; ++i) s.add("LFO " + juce::String(i));
        for (int i = 1; i <= kNumEnv; ++i) s.add("Env " + juce::String(i));
        s.add("Velocity"); s.add("Key");
        for (int i = 1; i <= kNumMacro; ++i) s.add("Macro " + juce::String(i));
        s.add("Random"); s.add("Pitch Env"); s.add("Amp Env");
        for (int i = 9; i <= kNumLfo; ++i) s.add("LFO " + juce::String(i));
    }
    return s;
}

// modulation destinations
enum OscDst { OD_Pitch, OD_Pos, OD_W1, OD_W2, OD_Level, OD_Detune, OD_Blend, OD_Pan, OD_N };
enum Dst { D_None = 0, D_OscBase = 1, D_Noise = 25, D_Trans, D_Sub, D_F1Cut, D_F1Res, D_F1Drive, D_F1Mix, D_F2Cut, D_F2Res, D_F2Drive, D_F2Mix,
           D_PEAmt, D_PETime, D_Tune, D_Level, D_Pan, D_FxA1, D_FxA2, D_FxA3, D_FxA4, D_FxA5, D_FxA6, D_FxA7, D_FxA8, D_Count };
inline const juce::StringArray& dstNames()
{
    static juce::StringArray s;
    if (s.isEmpty())
    {
        s.add("None");
        const char* on[] = { "Pitch", "WT Pos", "Warp 1", "Warp 2", "Level", "Detune", "Blend", "Pan" };
        for (int o = 1; o <= kNumOsc; ++o) for (auto n : on) s.add("Osc" + juce::String(o) + " " + n);
        s.add("Noise Level"); s.add("Transient Level"); s.add("Sub Level");
        s.add("F1 Cutoff"); s.add("F1 Res"); s.add("F1 Drive"); s.add("F1 Mix");
        s.add("F2 Cutoff"); s.add("F2 Res"); s.add("F2 Drive"); s.add("F2 Mix");
        s.add("PitchEnv Amount"); s.add("PitchEnv Time"); s.add("Master Pitch"); s.add("Voice Level"); s.add("Voice Pan");
        for (int i = 1; i <= 8; ++i) s.add("FX Auto " + juce::String(i));
    }
    return s;
}

// ---------------------------------------------------------------- param access helper
struct Ptr
{
    const std::atomic<float>* p = nullptr;
    float operator()() const noexcept { return p->load(std::memory_order_relaxed); }
    int i() const noexcept { return (int) std::lround((*this)()); }
    bool b() const noexcept { return (*this)() > 0.5f; }
};
inline Ptr getP(juce::AudioProcessorValueTreeState& a, const juce::String& id)
{
    auto* p = a.getRawParameterValue(id);
    jassert(p != nullptr);
    return Ptr { p };
}

// ---------------------------------------------------------------- layout
inline juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout L;
    auto F = [&](const String& id, const String& name, float mn, float mx, float def, float centre = -1.0e9f)
    {
        NormalisableRange<float> r(mn, mx);
        if (centre > mn && centre < mx) r.setSkewForCentre(centre);
        L.add(std::make_unique<AudioParameterFloat>(ParameterID { id, 1 }, name, r, def));
    };
    auto I = [&](const String& id, const String& name, int mn, int mx, int def)
    { L.add(std::make_unique<AudioParameterInt>(ParameterID { id, 1 }, name, mn, mx, def)); };
    auto B = [&](const String& id, const String& name, bool def)
    { L.add(std::make_unique<AudioParameterBool>(ParameterID { id, 1 }, name, def)); };
    auto C = [&](const String& id, const String& name, const StringArray& ch, int def)
    { L.add(std::make_unique<AudioParameterChoice>(ParameterID { id, 1 }, name, ch, def)); };

    // global
    B("g_mono", "Mono", true);
    B("g_oneshot", "One-shot", true);
    B("g_keytrack", "Key Track", true);
    B("g_samehit", "Same Hit", true);
    B("g_legato", "Legato", false);   // MONO: las notas ligadas no reinician las envolventes, solo cambia el tono
    I("g_root", "Fixed Note", 0, 127, 36);
    F("g_tune", "Master Tune", -24.f, 24.f, 0.f);
    F("g_velsens", "Velocity Sens", 0.f, 1.f, 0.f);
    F("g_glide", "Glide", 0.f, 1000.f, 0.f, 100.f);   // ms: portamento entre notas en modo MONO

    // pitch envelope (curve is stored separately)
    B("pe_on", "PitchEnv On", true);
    F("pe_amt", "PitchEnv Amount", -96.f, 96.f, 36.f);
    F("pe_time", "PitchEnv Time", 5.f, 2000.f, 160.f, 200.f);

    // amp envelope
    F("a_att", "Amp Attack", 0.f, 2000.f, 0.5f, 20.f);
    F("a_hold", "Amp Hold", 0.f, 2000.f, 0.f, 100.f);
    F("a_dec", "Amp Decay", 1.f, 30000.f, 420.f, 600.f);
    F("a_sus", "Amp Sustain", 0.f, 1.f, 0.f);
    F("a_rel", "Amp Release", 1.f, 30000.f, 60.f, 400.f);
    F("a_curve", "Amp Curve", -1.f, 1.f, -0.45f);
    C("a_len", "Amp Env Length", envLenNames(), 0);

    // oscillators
    const float defLevel[] = { 0.7f, 0.f, 0.f };
    for (int o = 1; o <= kNumOsc; ++o)
    {
        String p = "o" + String(o) + "_", n = "Osc" + String(o) + " ";
        B(p + "on", n + "On", o == 1);
        C(p + "mode", n + "Mode", { "Wavetable", "Sampler" }, 0);
        F(p + "pos", n + "WT Pos", 0.f, 1.f, 0.f);
        I(p + "oct", n + "Octave", -4, 4, 0);
        I(p + "semi", n + "Semi", -24, 24, 0);
        F(p + "fine", n + "Fine", -100.f, 100.f, 0.f);
        F(p + "level", n + "Level", 0.f, 1.f, defLevel[o - 1]);
        F(p + "pan", n + "Pan", -1.f, 1.f, 0.f);
        F(p + "phase", n + "Phase", 0.f, 360.f, 0.f);
        F(p + "rand", n + "Rand Phase", 0.f, 100.f, 0.f);
        F(p + "lock", n + "Phase Lock", 0.f, 100.f, 100.f);
        I(p + "uni", n + "Unison", 1, kMaxUni, 1);
        C(p + "dtype", n + "Detune Type", { "Classic", "Exponential", "Fifths", "Inverse", "Octaves", "Random", "Supersaw" }, 0);
        F(p + "det", n + "Detune", 0.f, 1.f, 0.25f);
        F(p + "blend", n + "Blend", 0.f, 1.f, 0.75f);
        F(p + "spread", n + "Stereo", 0.f, 1.f, 0.5f);
        C(p + "w1m", n + "Warp1 Mode", warpNames(), 0);
        F(p + "w1a", n + "Warp1 Amt", 0.f, 1.f, 0.f);
        C(p + "w2m", n + "Warp2 Mode", warpNames(), 0);
        F(p + "w2a", n + "Warp2 Amt", 0.f, 1.f, 0.f);
        F(p + "pe", n + "PitchEnv Follow", 0.f, 1.f, 1.f);
        B(p + "track", n + "Key Track", true);
        B(p + "pol", n + "Invert Polarity", false);
        F(p + "stretch", n + "PitchEnv Stretch", 0.25f, 4.f, 1.f, 1.f);
        C(p + "fmsrc", n + "FM Source", fmSrcNames(), 0);
        F(p + "fmratio", n + "FM Ratio", 0.25f, 8.f, 1.f, 1.f);
        F(p + "sstart", n + "Sample Start", 0.f, 1.f, 0.f);
        B(p + "sloop", n + "Sample Loop", false);
        I(p + "sroot", n + "Sample Root", 0, 127, 60);
        B(p + "strack", n + "Sample Pitch Track", false);
        F(p + "delay", n + "Start Delay", 0.f, 100.f, 0.f);
    }

    // noise
    B("n_on", "Noise On", false);
    C("n_type", "Noise Type", noiseNames(), 1);
    F("n_level", "Noise Level", 0.f, 1.f, 0.2f);
    F("n_att", "Noise Attack", 0.f, 500.f, 0.f, 20.f);
    F("n_dec", "Noise Decay", 5.f, 30000.f, 150.f, 500.f);
    F("n_hp", "Noise HP", 20.f, 20000.f, 20.f, 1000.f);
    F("n_lp", "Noise LP", 20.f, 20000.f, 20000.f, 2000.f);
    F("n_width", "Noise Stereo", 0.f, 1.f, 0.5f);
    F("n_delay", "Noise Start Delay", 0.f, 100.f, 0.f);

    // transient
    B("t_on", "Transient On", false);   // el plugin arranca solo con Osc 1 activo; los presets de fabrica activan el transient
    C("t_type", "Transient Type", transNames(), 0);
    F("t_level", "Transient Level", 0.f, 1.f, 0.25f);
    F("t_freq", "Transient Freq", 100.f, 16000.f, 3500.f, 2000.f);
    F("t_dec", "Transient Decay", 0.3f, 200.f, 6.f, 20.f);
    F("t_pan", "Transient Pan", -1.f, 1.f, 0.f);
    F("t_sstart", "Transient Sample Start", 0.f, 1.f, 0.f);
    F("t_drop", "Transient Pitch Drop", 0.f, 48.f, 0.f);
    F("t_drive", "Transient Drive", 0.f, 1.f, 0.f);
    F("t_lc", "Transient Low Cut", 20.f, 8000.f, 20.f, 500.f);
    B("t_mono", "Transient Mono", true);   // el click va al centro por defecto (mejor mono-compatibilidad y pegada)
    F("t_att", "Transient Attack", 0.f, 5.f, 0.f);
    F("t_delay", "Transient Delay", 0.f, 100.f, 0.f);
    F("s_delay", "Sub Start Delay", 0.f, 100.f, 0.f);

    // sub
    B("s_on", "Sub On", false);
    C("s_wave", "Sub Wave", subNames(), 0);
    I("s_oct", "Sub Octave", -3, 0, -1);
    F("s_level", "Sub Level", 0.f, 1.f, 0.5f);
    F("s_phase", "Sub Phase", 0.f, 360.f, 0.f);
    F("s_lock", "Sub Phase Lock", 0.f, 100.f, 100.f);
    F("s_dec", "Sub Decay", 10.f, 30000.f, 30000.f, 1000.f);
    F("s_pe", "Sub PitchEnv Follow", 0.f, 1.f, 0.f);

    // filters
    const char* srcId[] = { "o1", "o2", "o3", "n", "t", "s" };
    const char* srcNm[] = { "Osc1", "Osc2", "Osc3", "Noise", "Trans", "Sub" };
    for (int f = 1; f <= 2; ++f)
    {
        String p = "f" + String(f) + "_", n = "F" + String(f) + " ";
        B(p + "on", n + "On", false);
        C(p + "type", n + "Type", filterNames(), f == 1 ? FT_LP24 : FT_HP12);
        F(p + "cut", n + "Cutoff", 20.f, 20000.f, f == 1 ? 3000.f : 30.f, 1000.f);
        F(p + "res", n + "Res", 0.f, 1.f, 0.15f);
        F(p + "drive", n + "Drive", 0.f, 1.f, 0.f);
        F(p + "mix", n + "Mix", 0.f, 1.f, 1.f);
        F(p + "ktrack", n + "Key Track", 0.f, 1.f, 0.f);
        for (int s = 0; s < 6; ++s) B(p + "src_" + srcId[s], n + srcNm[s], s == 0);
    }
    C("f_route", "Filter Routing", routeNames(), 0);

    // mod envelopes
    for (int e = 1; e <= kNumEnv; ++e)
    {
        String p = "e" + String(e) + "_", n = "Env" + String(e) + " ";
        F(p + "a", n + "Attack", 0.f, 2000.f, 0.f, 50.f);
        F(p + "h", n + "Hold", 0.f, 2000.f, 0.f, 100.f);
        F(p + "d", n + "Decay", 1.f, 30000.f, 250.f, 600.f);
        F(p + "s", n + "Sustain", 0.f, 1.f, 0.f);
        F(p + "r", n + "Release", 1.f, 30000.f, 100.f, 500.f);
        F(p + "curve", n + "Curve", -1.f, 1.f, -0.4f);
        C(p + "len", n + "Length", envLenNames(), 0);
    }

    // LFOs
    for (int l = 1; l <= kNumLfo; ++l)
    {
        String p = "l" + String(l) + "_", n = "LFO" + String(l) + " ";
        C(p + "shape", n + "Shape", lfoShapeNames(), 0);
        F(p + "rate", n + "Rate", 0.01f, 100.f, 2.f, 3.f);
        B(p + "sync", n + "Sync", false);
        C(p + "div", n + "Division", lfoDivNames(), 4);
        C(p + "rmode", n + "Rate Mode", lfoRateModeNames(), 0);
        F(p + "ms", n + "Time", 1.f, 5000.f, 250.f, 300.f);
        C(p + "mode", n + "Mode", lfoModeNames(), 0);
        B(p + "uni", n + "Unipolar", false);
        F(p + "phase", n + "Phase", 0.f, 1.f, 0.f);
        F(p + "lock", n + "Phase Lock", 0.f, 100.f, 100.f);
        F(p + "fade", n + "Fade In", 0.f, 5000.f, 0.f, 300.f);
        F(p + "smooth", n + "Smooth", 0.f, 500.f, 0.f, 50.f);
    }

    I("lfo_vis", "LFO Visible 1-16", 0, 65535, 0);
    I("lfo_vis2", "LFO Visible 17-32", 0, 65535, 0);
    for (int m = 1; m <= kNumMacro; ++m) F("mac" + String(m), "Macro " + String(m), 0.f, 1.f, 0.f);
    for (int m = 1; m <= 8; ++m) F("fxa" + String(m), "FX Auto " + String(m), 0.f, 1.f, 0.f);

    for (int i = 1; i <= kNumMod; ++i)
    {
        String p = "mm" + String(i) + "_";
        C(p + "src", "Mod" + String(i) + " Source", srcNames(), 0);
        C(p + "dst", "Mod" + String(i) + " Dest", dstNames(), 0);
        F(p + "amt", "Mod" + String(i) + " Amount", -1.f, 1.f, 0.f);
        F(p + "curve", "Mod" + String(i) + " Curve", -1.f, 1.f, 0.f);
    }

    // master / utility
    F("m_gain", "Master Gain", -60.f, 12.f, 0.f, -12.f);
    F("m_pan", "Master Pan", -1.f, 1.f, 0.f);
    F("m_width", "Master Width", 0.f, 2.f, 1.f);
    F("m_mid", "Master Mid dB", -24.f, 24.f, 0.f);
    F("m_side", "Master Side dB", -24.f, 24.f, 0.f);
    F("m_mono", "Master Mono Below", 0.f, 500.f, 0.f, 120.f);
    B("m_infl_on", "Inflator On", false);
    F("m_infl_in", "Inflator Input", 0.f, 12.f, 0.f);
    F("m_infl_eff", "Inflator Effect", 0.f, 100.f, 0.f);
    F("m_infl_curve", "Inflator Curve", -50.f, 50.f, 0.f);
    B("m_infl_clip", "Inflator Clip 0dB", true);
    F("m_infl_out", "Inflator Output", -12.f, 0.f, 0.f);
    // Tail Shaper (la cola del kick evoluciona con el tiempo; apagado por defecto)
    B("ts_on", "Tail Shaper On", false);
    F("ts_start", "Tail Start", 0.05f, 1.5f, 0.30f);
    F("ts_len", "Tail Length", 0.05f, 1.5f, 0.40f);
    F("ts_round", "Tail Round", 0.f, 100.f, 0.f);
    F("ts_dip", "Tail Fundamental Dip", 0.f, 30.f, 0.f);
    F("ts_swell", "Tail Mid Tone", 0.f, 18.f, 0.f);
    F("ts_swhz", "Tail Mid Tone Freq", 150.f, 1500.f, 450.f, 450.f);
    F("ts_bright", "Tail Brightness", 0.f, 12.f, 0.f);
    F("ts_grain", "Tail Grain", 0.f, 100.f, 0.f);
    B("m_limit", "Master Limiter", false);
    F("m_ceil", "Master Ceiling", -12.f, 0.f, -0.3f);
    return L;
}
} // namespace hk
