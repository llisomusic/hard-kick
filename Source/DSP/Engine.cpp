#include "Engine.h"
#include "TransientGen.h"

namespace hk
{
// ------------------------------------------------------------------ param binding
void EngineParams::bind(juce::AudioProcessorValueTreeState& a)
{
    using juce::String;
    mono = getP(a, "g_mono"); oneshot = getP(a, "g_oneshot"); keytrack = getP(a, "g_keytrack");
    samehit = getP(a, "g_samehit"); glide = getP(a, "g_glide"); legato = getP(a, "g_legato"); root = getP(a, "g_root"); tune = getP(a, "g_tune"); velsens = getP(a, "g_velsens");
    peOn = getP(a, "pe_on"); peAmt = getP(a, "pe_amt"); peTime = getP(a, "pe_time");
    aAtt = getP(a, "a_att"); aHold = getP(a, "a_hold"); aDec = getP(a, "a_dec");
    aSus = getP(a, "a_sus"); aRel = getP(a, "a_rel"); aCurve = getP(a, "a_curve"); aLen = getP(a, "a_len");

    for (int o = 0; o < kNumOsc; ++o)
    {
        const String p = "o" + String(o + 1) + "_";
        auto& s = osc[o];
        s.on = getP(a, p + "on"); s.mode = getP(a, p + "mode"); s.pos = getP(a, p + "pos");
        s.oct = getP(a, p + "oct"); s.semi = getP(a, p + "semi"); s.fine = getP(a, p + "fine");
        s.level = getP(a, p + "level"); s.pan = getP(a, p + "pan"); s.phase = getP(a, p + "phase");
        s.rand = getP(a, p + "rand"); s.lock = getP(a, p + "lock"); s.uni = getP(a, p + "uni"); s.dtype = getP(a, p + "dtype"); s.det = getP(a, p + "det");
        s.blend = getP(a, p + "blend"); s.spread = getP(a, p + "spread");
        s.w1m = getP(a, p + "w1m"); s.w1a = getP(a, p + "w1a"); s.w2m = getP(a, p + "w2m"); s.w2a = getP(a, p + "w2a");
        s.pe = getP(a, p + "pe"); s.track = getP(a, p + "track"); s.pol = getP(a, p + "pol"); s.stretch = getP(a, p + "stretch"); s.fmsrc = getP(a, p + "fmsrc"); s.fmratio = getP(a, p + "fmratio");
        s.sstart = getP(a, p + "sstart"); s.sloop = getP(a, p + "sloop"); s.sroot = getP(a, p + "sroot"); s.strack = getP(a, p + "strack"); s.delay = getP(a, p + "delay");
    }
    nOn = getP(a, "n_on"); nType = getP(a, "n_type"); nLevel = getP(a, "n_level"); nAtt = getP(a, "n_att");
    nDec = getP(a, "n_dec"); nHp = getP(a, "n_hp"); nLp = getP(a, "n_lp"); nWidth = getP(a, "n_width"); nDelay = getP(a, "n_delay"); sDelay = getP(a, "s_delay");
    tOn = getP(a, "t_on"); tType = getP(a, "t_type"); tLevel = getP(a, "t_level"); tFreq = getP(a, "t_freq");
    tDec = getP(a, "t_dec"); tPan = getP(a, "t_pan"); tSstart = getP(a, "t_sstart");
    tDrop = getP(a, "t_drop"); tDrive = getP(a, "t_drive"); tLpf = getP(a, "t_lc"); tMono = getP(a, "t_mono"); tAtt = getP(a, "t_att"); tDelay = getP(a, "t_delay");
    sOn = getP(a, "s_on"); sWave = getP(a, "s_wave"); sOct = getP(a, "s_oct"); sLevel = getP(a, "s_level");
    sPhase = getP(a, "s_phase"); sLock = getP(a, "s_lock"); sDec = getP(a, "s_dec"); sPe = getP(a, "s_pe");

    const char* srcId[] = { "o1", "o2", "o3", "n", "t", "s" };
    for (int f = 0; f < 2; ++f)
    {
        const String p = "f" + String(f + 1) + "_";
        auto& s = filt[f];
        s.on = getP(a, p + "on"); s.type = getP(a, p + "type"); s.cut = getP(a, p + "cut"); s.res = getP(a, p + "res");
        s.drive = getP(a, p + "drive"); s.mix = getP(a, p + "mix"); s.ktrack = getP(a, p + "ktrack");
        for (int i = 0; i < 6; ++i) s.src[i] = getP(a, p + "src_" + srcId[i]);
    }
    fRoute = getP(a, "f_route");
    for (int e = 0; e < kNumEnv; ++e)
    {
        const String p = "e" + String(e + 1) + "_";
        env[e] = { getP(a, p + "a"), getP(a, p + "h"), getP(a, p + "d"), getP(a, p + "s"), getP(a, p + "r"), getP(a, p + "curve"), getP(a, p + "len") };
    }
    for (int l = 0; l < kNumLfo; ++l)
    {
        const String p = "l" + String(l + 1) + "_";
        lfo[l] = { getP(a, p + "shape"), getP(a, p + "rate"), getP(a, p + "sync"), getP(a, p + "div"),
                   getP(a, p + "mode"), getP(a, p + "phase"), getP(a, p + "fade"), getP(a, p + "smooth"), getP(a, p + "rmode"), getP(a, p + "ms"), getP(a, p + "uni"), getP(a, p + "lock") };
    }
    for (int m = 0; m < kNumMacro; ++m) mac[m] = getP(a, "mac" + String(m + 1));
    for (int i = 0; i < kNumMod; ++i)
    {
        const String p = "mm" + String(i + 1) + "_";
        mod[i] = { getP(a, p + "src"), getP(a, p + "dst"), getP(a, p + "amt"), getP(a, p + "curve") };
    }
}

// ------------------------------------------------------------------ helpers
namespace
{
constexpr int kChunk = 16;
constexpr float kTwoPi = 6.28318530718f;

inline float frac(float x) noexcept { return x - std::floor(x); }

struct Env
{
    enum St { Idle, Att, Hold, Dec, Sus, Rel };
    St st = Idle;
    float p = 0.f, level = 0.f, relFrom = 0.f;
    float a = 0.f, h = 0.f, d = 0.1f, s = 0.f, r = 0.1f, c = 0.f;

    void set(const EnvP& e, bool ampLike, double bpm)
    {
        const double lb = envLenBeats(e.len.i());
        const float k = lb > 0.0 ? (float) (lb * 60.0 / std::max(20.0, bpm)) : 1.f;   // en sync: 1000 = longitud completa
        a = e.a() * 0.001f * k; h = e.h() * 0.001f * k; d = e.d() * 0.001f * k; s = e.s(); r = e.r() * 0.001f * k; c = e.curve();
        (void) ampLike;
    }
    void trigger()
    {
        p = 0.f; level = 0.f;
        if (a <= 0.f) { level = 1.f; st = h > 0.f ? Hold : Dec; }
        else st = Att;
    }
    void release()
    {
        if (st == Idle || st == Rel) return;
        st = Rel; p = 0.f; relFrom = level;
    }
    inline float tick(float dt) noexcept
    {
        switch (st)
        {
            case Att: p += dt / std::max(a, 1.0e-5f); if (p >= 1.f) { p = 0.f; level = 1.f; st = h > 0.f ? Hold : Dec; } else level = p; break;
            case Hold: p += dt / std::max(h, 1.0e-5f); level = 1.f; if (p >= 1.f) { p = 0.f; st = Dec; } break;
            case Dec:
                p += dt / std::max(d, 1.0e-4f);
                if (p >= 1.f) { p = 1.f; level = s; st = s <= 0.0001f ? Idle : Sus; if (s <= 0.0001f) level = 0.f; }
                else level = 1.f - (1.f - s) * shapeCurve(p, c);
                break;
            case Sus: level = s; break;
            case Rel:
                p += dt / std::max(r, 1.0e-4f);
                if (p >= 1.f) { level = 0.f; st = Idle; }
                else level = relFrom * (1.f - shapeCurve(p, c));
                break;
            default: level = 0.f; break;
        }
        return level;
    }
};

// warps de fase (phase distortion) -----------------------------------
inline float warpPhase(int mode, float a, float ph) noexcept
{
    if (a < 1.0e-4f && mode != W_Quant) return ph;
    switch (mode)
    {
        case W_BendP:  return std::pow(ph, 1.f + 3.f * a);
        case W_BendM:  return std::pow(ph, 1.f / (1.f + 3.f * a));
        case W_BendPM: return ph < 0.5f ? 0.5f * std::pow(2.f * ph, 1.f + 3.f * a) : 1.f - 0.5f * std::pow(2.f * (1.f - ph), 1.f + 3.f * a);
        case W_Sync:   return frac(ph * (1.f + 7.f * a));
        case W_Mirror: return ph < 0.5f ? ph : ph + (1.f - 2.f * ph) * a;
        case W_Quant:  { const float steps = std::max(2.f, 256.f * std::pow(0.0078125f, a)); return std::floor(ph * steps) / steps; }
        case W_Skew:   { const float w = 0.5f + 0.49f * a; return ph < w ? 0.5f * ph / w : 0.5f + 0.5f * (ph - w) / (1.f - w); }
        case W_Twist:  return frac(ph - a * 0.15f * std::sin(kTwoPi * ph));
        default: return ph;
    }
}

inline float warpOut(int mode, float a, float y) noexcept
{
    if (a < 1.0e-4f) return y;
    switch (mode)
    {
        case W_Fold: { const float f = std::sin(y * (1.f + 5.f * a) * 1.5708f); const float m = std::min(1.f, a * 8.f); return y + (f - y) * m; }
        case W_Bits: { const float lv = std::exp2(1.f + (1.f - a) * 7.f); return std::round(y * lv) / lv; }
        default: return y;
    }
}

struct OscRT
{
    float factor[kMaxUni], gL[kMaxUni], gR[kMaxUni];
    float lvl = 0.f, maxFactor = 1.f, semis = 0.f, pos = 0.f, w1a = 0.f, w2a = 0.f, fmAmt = 0.f;
    int w1m = 0, w2m = 0, uni = 1, mode = 0, fmsrc = 0, wave = 0;
    float peFollow = 1.f, noteSemis = 0.f, fmRatio = 1.f, pol = 1.f, stretch = 1.f;
    const float* cdata = nullptr;
    int cframes = 0;
    bool on = false;
};
} // namespace

// ------------------------------------------------------------------ Voice
class Voice
{
public:
    float glideSemis = 0.f, glideCoef = 1.f;   // portamento: desfase en semitonos respecto a la nota, decae exponencialmente a 0
    bool active = false;
    int note = -1;
    uint64_t age = 0;

    void init(const EngineParams* p, Shared* s, double sampleRate)
    {
        P = p; shared = s; sr = (float) sampleRate; invSr = 1.f / sr; smC = 1.f - std::exp(-1.f / (0.003f * sr));
        for (auto& st : fl) for (auto& f : st) f.prepare(sampleRate);
        rng.setSeed(juce::Random::getSystemRandom().nextInt64());
        killNow();
    }

    void killNow() { active = false; note = -1; ampEnv.st = Env::Idle; }

    bool canLegato() const { return ampEnv.st != Env::Idle && ampEnv.st != Env::Rel; }
    void legatoTo(int n, float vel) { note = n; velocity = vel; glideSemis = 0.f; noteHz = 440.f * std::exp2(((float) n - 69.f) / 12.f); }
    void trigger(int n, float vel, const VoiceCtx& cx)
    {
        note = n; velocity = vel; active = true; t = 0.f; glideSemis = 0.f;
        noteHz = 440.f * std::exp2(((float) n - 69.f) / 12.f);
        rootHz = 440.f * std::exp2(((float) P->root() - 69.f) / 12.f);
        if (P->samehit() > 0.5f) rng.setSeed(0x1234ABCDLL);   // mismo golpe siempre (ruido, claps, fases aleatorias)
        randVal = rng.nextFloat() * 2.f - 1.f;
        ampEnv.set({ P->aAtt, P->aHold, P->aDec, P->aSus, P->aRel, P->aCurve, P->aLen }, true, cx.bpm);
        ampEnv.trigger();
        for (int e = 0; e < kNumEnv; ++e) { menv[e].set(P->env[e], false, cx.bpm); menv[e].trigger(); }
        for (int l = 0; l < kNumLfo; ++l)
        {
            auto& s = lfo[l];
            if (P->lfo[l].mode.i() != 1 || !s.started) { s.phase = 0.f; s.started = true; }
            s.rnd = rng.nextFloat() * (1.f - P->lfo[l].lock() * 0.01f); s.done = false; s.fade = 0.f; s.out = 0.f; s.sh = rng.nextFloat() * 2.f - 1.f;
        }
        for (auto& st : fl) for (auto& f : st) f.reset();
        for (int o = 0; o < kNumOsc; ++o)
        {
            auto& s = P->osc[o];
            const float base = s.phase() / 360.f, rnd = std::max(s.rand() * 0.01f, 1.f - s.lock() * 0.01f);
            for (int v = 0; v < kMaxUni; ++v) ph[o][v] = frac(base + (v == 0 && rnd == 0.f ? 0.f : rng.nextFloat() * rnd));
            smpPos[o] = 0.0; smpOn[o] = true; fmPh[o] = 0.f; prevOut[o] = 0.f;
            const auto& sd = cx.samples[o];
            if (sd != nullptr) smpPos[o] = (double) s.sstart() * (double) sd->buf.getNumSamples();
        }
        noisePink[0] = noisePink[1] = 0.f; for (auto& b : pinkB) for (auto& v : b) v = 0.f;
        brown[0] = brown[1] = 0.f; nEnv = 1.f; nT = 0.f; nHpS[0] = nHpS[1] = nLpS[0] = nLpS[1] = 0.f; nHpS2[0] = nHpS2[1] = nLpS2[0] = nLpS2[1] = 0.f;
        tT = 0.f; tPh = 0.f; tLp = 0.f; tImp = true; tHpS = 0.f; tHpS2 = 0.f; tAdX = 0.f; tAdF = 0.f; tg.reset(); for (auto& v : lvSm) v = -1.f; subLvSm = -1.f;
        for (int c = 0; c < 2; ++c) { nPrev[c] = nPrev2[c] = nHold[c] = nRum[c] = 0.f; nCnt[c] = 0; }
        const auto& td = cx.samples[3];
        tPos = td != nullptr ? (double) P->tSstart() * (double) td->buf.getNumSamples() : 0.0;
        subPh = frac(P->sPhase() / 360.f + rng.nextFloat() * (1.f - P->sLock() * 0.01f));
        recalc = true;
    }

    void release(bool oneShot)
    {
        if (oneShot) return;   // one-shot: el kick suena entero aunque la nota (en FL suele ser corta) termine antes; tambien las envolventes de modulacion siguen su curso (antes entraban en Release y cortaban cabeza/ruido/modulaciones)
        ampEnv.release();
        for (auto& e : menv) e.release();
    }

    void process(float* outL, float* outR, int n, const VoiceCtx& cx)
    {
        int done = 0;
        while (done < n && active)
        {
            const int c = std::min(kChunk, n - done);
            updateChunk(c, cx);
            for (int i = 0; i < c; ++i)
            {
                float l = 0.f, r = 0.f;
                renderSample(l, r, cx);
                outL[done + i] += l; outR[done + i] += r;
                if (cx.stemL[0] != nullptr) for (int k = 0; k < 7; ++k) { cx.stemL[k][done + i] += stem[k][0]; cx.stemR[k][done + i] += stem[k][1]; }
                if (!active) break;
            }
            done += c;
        }
    }

    float pitchEnvValue = 0.f;

private:
    const EngineParams* P = nullptr;
    Shared* shared = nullptr;
    float sr = 44100.f, invSr = 1.f / 44100.f, smC = 0.002f;
    float velocity = 1.f, noteHz = 65.f, rootHz = 65.f, randVal = 0.f, t = 0.f;
    Env ampEnv, menv[kNumEnv];
    float envOut[kNumEnv] {};
    bool recalc = true;

    struct LfoS { float rnd = 0.f, phase = 0.f, out = 0.f, fade = 0.f, sh = 0.f, smooth = 0.f; bool done = false, started = false; };
    LfoS lfo[kNumLfo];
    float lfoOut[kNumLfo] {};

    float ms[S_Count] {};
    float dm[D_Count] {};
    OscRT rt[kNumOsc];

    float ph[kNumOsc][kMaxUni] {};
    double smpPos[kNumOsc] {};
    bool smpOn[kNumOsc] {};
    float fmPh[kNumOsc] {}, prevOut[kNumOsc] {};

    juce::Random rng;
    float nPrev[2] {}, nPrev2[2] {}, nHold[2] {}, nRum[2] {}; int nCnt[2] {};
    TransientGen tg;
    float noisePink[2] {}, pinkB[2][7] {}, brown[2] {}, nEnv = 1.f, nT = 0.f, nHpS[2] {}, nLpS[2] {}, nHpS2[2] {}, nLpS2[2] {};
    static inline float polyBlep(float t, float dt) { if (t < dt) { t /= dt; return t + t - t * t - 1.f; } if (t > 1.f - dt) { t = (t - 1.f) / dt; return t * t + t + t + 1.f; } return 0.f; }
    float nHpA = 0.f, nLpA = 1.f, nLevel = 0.f, nAttS = 0.f, nDecS = 0.1f;
    float tT = 0.f, tPh = 0.f, tLp = 0.f, tLevel = 0.f, tPan = 0.f, tFreq = 3000.f, tDecS = 0.006f;
    bool tImp = true; float tHpS = 0.f, tHpS2 = 0.f, tAdX = 0.f, tAdF = 0.f;   // tHpS2: 2o polo del low cut; tAdX/tAdF: estado del drive con ADAA
    double tPos = 0.0;
    float lvSm[kNumOsc] = { -1.f, -1.f, -1.f }, subLvSm = -1.f;   // niveles suavizados (sin zipper al mover knobs)
    float subPh = 0.f, subLevel = 0.f, subHz = 0.f, subDecS = 5.f, subPe = 0.f;
    int subOct = -1, subWave = 0;
    float peAmt = 0.f, peTimeS = 0.16f, voiceLevel = 1.f, voicePan = 0.f, velGain = 1.f;
    int peOn = 1;
    float dtCtl = 0.f;

    StereoFilter fl[7][2];   // [flujo][filtro]; flujo 0 = resto, 1..6 = fuente separada (para el ruteo por efecto)
    float stem[7][2] {};
    int splitMask = 0;
    bool fOn[2] {};
    float fMix[2] { 1.f, 1.f };
    bool fSerial = true;
    bool fSrc[2][6] {};

    // ---------------------------------------------------------- per-chunk control update
    void updateChunk(int c, const VoiceCtx& cx)
    {
        splitMask = cx.splitMask & 63;
        dtCtl = (float) c * invSr;
        ampEnv.set({ P->aAtt, P->aHold, P->aDec, P->aSus, P->aRel, P->aCurve, P->aLen }, true, cx.bpm);
        for (int e = 0; e < kNumEnv; ++e) { menv[e].set(P->env[e], false, cx.bpm); envOut[e] = menv[e].tick(dtCtl); }

        // LFOs
        for (int l = 0; l < kNumLfo; ++l)
        {
            const auto& lp = P->lfo[l];
            auto& s = lfo[l];
            const int mode = lp.mode.i();
            float hz = lp.rate();
            int rm = lp.rmode.i(); if (rm == 0 && lp.sync.b()) rm = 2;
            if (rm == 1) hz = 1000.f / std::max(1.f, lp.ms());
            else if (rm >= 2)
            {
                hz = (float) (cx.bpm / 60.0 / lfoDivBeats(lp.div.i()));
                if (rm == 3) hz *= 1.5f; else if (rm == 4) hz *= 2.f / 3.f;
            }
            if (!(mode == 2 && s.done))
            {
                const float old = s.phase;
                s.phase += hz * dtCtl;
                if (s.phase >= 1.f)
                {
                    if (mode == 2) { s.phase = 1.f; s.done = true; }
                    else { s.phase -= std::floor(s.phase); if (lp.shape.i() == 5) s.sh = rng.nextFloat() * 2.f - 1.f; }
                }
                (void) old;
            }
            const float pp = (mode == 2 && s.done) ? 0.9999f : frac(s.phase + lp.phase() + s.rnd);
            float v = 0.f;
            switch (lp.shape.i())
            {
                case 0: v = std::sin(kTwoPi * pp); break;
                case 1: v = pp < 0.5f ? -1.f + 4.f * pp : 3.f - 4.f * pp; break;
                case 2: v = 2.f * pp - 1.f; break;
                case 3: v = 1.f - 2.f * pp; break;
                case 4: v = pp < 0.5f ? 1.f : -1.f; break;
                case 5: v = s.sh; break;
                default: v = shared->lfoCurve[l].lookup(pp) * 2.f - 1.f; break;
            }
            if (lp.uni.b()) v = v * 0.5f + 0.5f;
            const float fadeMs = lp.fade();
            if (fadeMs > 0.f) { s.fade = std::min(1.f, s.fade + dtCtl * 1000.f / fadeMs); v *= s.fade; }
            const float sm = lp.smooth();
            if (sm > 0.f) { const float k = 1.f - std::exp(-dtCtl * 1000.f / sm); s.smooth += (v - s.smooth) * k; v = s.smooth; }
            s.out = v; lfoOut[l] = v;
        }

        // pitch env (valor actual para fuentes de modulación)
        peOn = P->peOn.i();
        peTimeS = std::max(0.002f, P->peTime() * 0.001f);

        ms[S_None] = 0.f;
        for (int l = 0; l < kNumLfo; ++l) ms[lfoSrc(l)] = lfoOut[l];
        for (int e = 0; e < kNumEnv; ++e) ms[S_Env1 + e] = envOut[e];
        ms[S_Vel] = velocity;
        ms[S_Key] = (float) note / 127.f;
        for (int m = 0; m < kNumMacro; ++m) ms[S_Macro1 + m] = P->mac[m]();
        ms[S_Rand] = randVal;
        ms[S_PitchEnv] = pitchEnvValue;
        ms[S_AmpEnv] = ampEnv.level;

        for (int k = 1; k < S_Count; ++k) shared->liveSrc[k].store(ms[k], std::memory_order_relaxed);
        std::fill(std::begin(dm), std::end(dm), 0.f);
        for (int i = 0; i < kNumMod; ++i)
        {
            const int s = P->mod[i].src.i(), d = P->mod[i].dst.i();
            if (s > 0 && d > 0 && s < S_Count && d < D_Count) {
                float v = ms[s]; const float cv = P->mod[i].curve();
                if (cv != 0.f) { const float a = std::abs(v); v = (v < 0.f ? -1.f : 1.f) * std::pow(std::min(a, 1.f), std::pow(4.f, cv)) * (a > 1.f ? a : 1.f); }   // curva tipo Vital: >0 arranque lento, <0 arranque rapido
                dm[d] += v * P->mod[i].amt();
            }
        }

        for (int k = 0; k < 8; ++k) shared->fxMod[k].store(dm[D_FxA1 + k], std::memory_order_relaxed);
        peAmt = P->peAmt() + dm[D_PEAmt] * 48.f;
        peTimeS *= std::exp2(dm[D_PETime] * 2.f);
        voiceLevel = juce::jlimit(0.f, 2.f, 1.f + dm[D_Level]);
        voicePan = juce::jlimit(-1.f, 1.f, dm[D_Pan]);
        const float vs = P->velsens();
        velGain = 1.f - vs + vs * velocity;
        const float masterSemis = P->tune() + dm[D_Tune] * 24.f;

        // osciladores
        for (int o = 0; o < kNumOsc; ++o)
        {
            const auto& s = P->osc[o];
            auto& r = rt[o];
            const int base = D_OscBase + o * OD_N;
            r.on = s.on.b();
            if (!r.on) continue;
            r.mode = s.mode.i();
            r.cdata = cx.wts[o] != nullptr ? cx.wts[o]->data.data() : nullptr;
            r.cframes = cx.wts[o] != nullptr ? cx.wts[o]->frames : 0;
            r.uni = juce::jlimit(1, kMaxUni, s.uni.i());
            r.pos = juce::jlimit(0.f, 1.f, s.pos() + dm[base + OD_Pos]);
            r.w1m = s.w1m.i(); r.w2m = s.w2m.i();
            r.w1a = juce::jlimit(0.f, 1.f, s.w1a() + dm[base + OD_W1]);
            r.w2a = juce::jlimit(0.f, 1.f, s.w2a() + dm[base + OD_W2]);
            r.fmAmt = r.w1m == W_FM ? r.w1a : (r.w2m == W_FM ? r.w2a : 0.f);
            r.fmsrc = s.fmsrc.i(); r.fmRatio = s.fmratio();
            r.peFollow = s.pe(); r.pol = s.pol.b() ? -1.f : 1.f; r.stretch = s.stretch();
            r.noteSemis = (s.track.b() && P->keytrack.b()) ? ((float) note - (float) P->root()) : 0.f;
            r.semis = (float) (s.oct.i() * 12 + s.semi.i()) + s.fine() * 0.01f + dm[base + OD_Pitch] * 24.f + masterSemis;
            const float levelT = juce::jlimit(0.f, 1.f, s.level() + dm[base + OD_Level]);
            if (lvSm[o] < 0.f) lvSm[o] = levelT; else lvSm[o] += (levelT - lvSm[o]) * smC;
            const float level = lvSm[o];
            const float det = juce::jlimit(0.f, 1.f, s.det() + dm[base + OD_Detune]);
            const float blend = juce::jlimit(0.f, 1.f, s.blend() + dm[base + OD_Blend]);
            const float spread = s.spread();
            const float opan = juce::jlimit(-1.f, 1.f, s.pan() + dm[base + OD_Pan]);
            const float detSemi = det * det * 1.5f; const int dtypeI = s.dtype.i();
            float sumSq = 0.f, w[kMaxUni];
            r.maxFactor = 1.f;
            for (int v = 0; v < r.uni; ++v)
            {
                const float x = r.uni == 1 ? 0.f : ((float) v / (float) (r.uni - 1)) * 2.f - 1.f;
                float semi = x * detSemi;   // 0 Classic: reparto lineal
                switch (dtypeI)
                {
                    case 1: semi = (x < 0.f ? -1.f : 1.f) * x * x * detSemi; break;                                   // Exponential: centro apretado, extremos abiertos
                    case 2: { static const float st[8] = { 0.f, 7.f, -7.f, 12.f, 5.f, -5.f, 19.f, -12.f }; semi = st[v & 7] + x * detSemi * 0.12f; break; }   // Fifths
                    case 3: semi = (x < 0.f ? -1.f : 1.f) * std::sqrt(std::abs(x)) * detSemi; break;                  // Inverse: centro abierto, extremos juntos
                    case 4: { static const float st[8] = { 0.f, 12.f, -12.f, 24.f, -24.f, 12.f, -12.f, 0.f }; semi = st[v & 7] + x * detSemi * 0.12f; break; }   // Octaves
                    case 5: { const uint32_t h = (uint32_t) (v + 1) * 2654435761u; semi = ((float) ((h >> 8) & 0xffff) / 32767.5f - 1.f) * detSemi; break; }   // Random (fijo por voz)
                    case 6: { const float ax = std::abs(x); semi = (x < 0.f ? -1.f : 1.f) * (0.35f * ax + 0.65f * ax * ax * ax) * detSemi; break; }       // Supersaw: curva tipo JP-8000
                    default: break;
                }
                r.factor[v] = std::exp2(semi / 12.f);
                r.maxFactor = std::max(r.maxFactor, r.factor[v]);
                w[v] = r.uni == 1 ? 1.f : (1.f - std::abs(x)) + blend * std::abs(x);
                sumSq += w[v] * w[v];
                const float pan = juce::jlimit(-1.f, 1.f, opan + x * spread);
                const float a = (pan + 1.f) * 0.7853982f;
                r.gL[v] = std::cos(a); r.gR[v] = std::sin(a);
            }
            const float norm = level / std::sqrt(std::max(sumSq, 1.0e-6f));
            for (int v = 0; v < r.uni; ++v) { r.gL[v] *= w[v] * norm * 1.41421356f; r.gR[v] *= w[v] * norm * 1.41421356f; }
        }

        // noise / transient / sub
        nLevel = P->nOn.b() ? juce::jlimit(0.f, 1.f, P->nLevel() + dm[D_Noise]) : 0.f;
        nAttS = P->nAtt() * 0.001f; nDecS = std::max(0.001f, P->nDec() * 0.001f);
        nHpA = 1.f - std::exp(-kTwoPi * P->nHp() * invSr);
        nLpA = P->nLp() >= 19900.f ? 1.f : 1.f - std::exp(-kTwoPi * P->nLp() * invSr);
        tLevel = P->tOn.b() ? juce::jlimit(0.f, 1.f, P->tLevel() + dm[D_Trans]) : 0.f;
        tFreq = P->tFreq(); tDecS = std::max(0.0003f, P->tDec() * 0.001f); tPan = P->tPan();
        { const float sT = P->sOn.b() ? juce::jlimit(0.f, 1.f, P->sLevel() + dm[D_Sub]) : 0.f;
          if (subLvSm < 0.f) subLvSm = sT; else subLvSm += (sT - subLvSm) * smC;
          subLevel = subLvSm < 1.0e-5f && sT == 0.f ? 0.f : subLvSm; }
        subOct = P->sOct.i(); subWave = P->sWave.i(); subDecS = P->sDec() * 0.001f; subPe = P->sPe();
        subHz = noteHz;

        // filtros
        fSerial = P->fRoute.i() == 0;
        for (int f = 0; f < 2; ++f)
        {
            const auto& fp = P->filt[f];
            fOn[f] = fp.on.b();
            if (!fOn[f]) continue;
            const int dstBase = f == 0 ? D_F1Cut : D_F2Cut;
            const float cut = fp.cut() * std::exp2(dm[dstBase] * 5.f + fp.ktrack() * ((float) note - 60.f) / 12.f);
            const float res = juce::jlimit(0.f, 1.f, fp.res() + dm[dstBase + 1]);
            const float drive = juce::jlimit(0.f, 1.f, fp.drive() + dm[dstBase + 2]);
            fMix[f] = juce::jlimit(0.f, 1.f, fp.mix() + dm[dstBase + 3]);
            for (int k = 0; k < 7; ++k) if (k == 0 || ((splitMask >> (k - 1)) & 1)) fl[k][f].setParams(fp.type.i(), cut, res, drive);
            for (int s = 0; s < 6; ++s) fSrc[f][s] = fp.src[s].b();
        }
        recalc = false;
    }

    // ---------------------------------------------------------- noise helper
    inline float noiseSample(int c, int type)
    {
        const float w = rng.nextFloat() * 2.f - 1.f;
        if (type == 0) return w;
        if (type >= 3)
        {
            switch (type)
            {
                case 3: { const float y = (w - nPrev[c]) * 0.7f; nPrev[c] = w; return y; }
                case 4: { const float d1 = w - nPrev[c]; const float y = (d1 - nPrev2[c]) * 0.5f; nPrev[c] = w; nPrev2[c] = d1; return y; }
                case 5: return rng.nextFloat() < 0.012f ? w * 2.5f : 0.f;
                case 6: { if (nCnt[c]++ % 6 == 0) nHold[c] = w; return nHold[c]; }
                case 7: return std::tanh(w * 5.f) * 0.8f;
                case 8: { brown[c] = (brown[c] + 0.02f * w) / 1.02f; nRum[c] += 0.08f * (brown[c] - nRum[c]); return nRum[c] * 12.f; }
                default: { nRum[c] += 0.4f * (w - nRum[c]); return (w - nRum[c]) * 1.1f; }
            }
        }
        if (type == 1)
        {
            float* b = pinkB[c];
            b[0] = 0.99886f * b[0] + w * 0.0555179f; b[1] = 0.99332f * b[1] + w * 0.0750759f;
            b[2] = 0.96900f * b[2] + w * 0.1538520f; b[3] = 0.86650f * b[3] + w * 0.3104856f;
            b[4] = 0.55000f * b[4] + w * 0.5329522f; b[5] = -0.7616f * b[5] - w * 0.0168980f;
            const float p = b[0] + b[1] + b[2] + b[3] + b[4] + b[5] + b[6] + w * 0.5362f; b[6] = w * 0.115926f;
            return p * 0.11f;
        }
        brown[c] = (brown[c] + 0.02f * w) / 1.02f;
        return brown[c] * 3.5f;
    }

    // ---------------------------------------------------------- per sample
    void renderSample(float& outL, float& outR, const VoiceCtx& cx)
    {
        const auto& wt = WaveTables::get();

        // pitch envelope
        float peVal = 0.f;
        if (peOn)
        {
            const float x = t / peTimeS;
            peVal = shared->pitchCurve.lookup(std::min(1.f, x));
        }
        pitchEnvValue = peVal;
        const float peSemis = peAmt * peVal;
        float glideFac = 1.f;
        if (glideSemis != 0.f) { glideSemis *= glideCoef; if (std::abs(glideSemis) < 1.0e-3f) glideSemis = 0.f; else glideFac = std::exp2(glideSemis / 12.f); }

        float src[6][2] {};
        float oscMono[kNumOsc] {};

        for (int o = 0; o < kNumOsc; ++o)
        {
            auto& r = rt[o];
            if (!r.on) { prevOut[o] = 0.f; continue; }
            const auto& sp = P->osc[o];
            float fl = 0.f, fr = 0.f;
            const float dly = sp.delay() * 0.001f;
            if (t < dly) { prevOut[o] = 0.f; continue; }   // el oscilador aun no ha empezado
            float pv = peVal;
            if (peOn && (r.stretch != 1.f || dly > 0.f)) pv = shared->pitchCurve.lookup(std::min(1.f, (t - dly) / (peTimeS * r.stretch)));
            const float semis = r.semis + peAmt * pv * r.peFollow;
            if (r.mode == 0)
            {
                const float baseHz = (sp.track.b() && P->keytrack.b()) ? noteHz * glideFac : rootHz;
                const float f = baseHz * std::exp2(semis / 12.f);
                const int lvl = wt.levelFor(f * r.maxFactor, sr);
                float fmv = 0.f;
                if (r.fmAmt > 0.f)
                {
                    if (r.fmsrc == 0) { fmPh[o] = frac(fmPh[o] + f * r.fmRatio * invSr); fmv = std::sin(kTwoPi * fmPh[o]); }
                    else fmv = prevOut[r.fmsrc - 1];
                }
                for (int v = 0; v < r.uni; ++v)
                {
                    float p = ph[o][v];
                    p = warpPhase(r.w1m, r.w1a, p);
                    p = warpPhase(r.w2m, r.w2a, p);
                    if (r.fmAmt > 0.f) p = frac(p + r.fmAmt * 3.f * fmv);
                    auto look = [&](float pos_, float ph_) { return r.cdata != nullptr ? hk::WaveTables::lookupData(r.cdata, r.cframes, pos_, ph_, lvl) : wt.lookup(pos_, ph_, lvl); };
                    float y = look(r.pos, p);
                    y = warpOut(r.w1m, r.w1a, y);
                    y = warpOut(r.w2m, r.w2a, y);
                    if (r.w1m == W_PWM || r.w2m == W_PWM)
                    {
                        const float a = r.w1m == W_PWM ? r.w1a : r.w2a;
                        y = (y - look(r.pos, frac(p + 0.5f * a))) * 0.7f;
                    }
                    fl += y * r.gL[v]; fr += y * r.gR[v];
                    float np = ph[o][v] + f * r.factor[v] * invSr;
                    if (np >= 1.f) np -= 1.f;
                    ph[o][v] = np;
                }
            }
            else
            {
                const auto& sd = cx.samples[o];
                if (sd != nullptr && smpOn[o])
                {
                    const int len = sd->buf.getNumSamples();
                    float ratio = (float) (sd->sr / (double) sr) * std::exp2((semis + (sp.strack.b() ? (float) (note - sp.sroot.i()) : 0.f)) / 12.f);
                    const int i0 = (int) smpPos[o];
                    if (i0 >= len - 1)
                    {
                        if (sp.sloop.b()) smpPos[o] = 0.0; else smpOn[o] = false;
                    }
                    if (smpOn[o])
                    {
                        const int j0 = (int) smpPos[o], j1 = std::min(j0 + 1, len - 1);
                        const float fr_ = (float) (smpPos[o] - (double) j0);
                        const float* d0 = sd->buf.getReadPointer(0);
                        const float* d1 = sd->buf.getNumChannels() > 1 ? sd->buf.getReadPointer(1) : d0;
                        const float a = d0[j0] + (d0[j1] - d0[j0]) * fr_;
                        const float b = d1[j0] + (d1[j1] - d1[j0]) * fr_;
                        const float pan = juce::jlimit(-1.f, 1.f, sp.pan());
                        const float lv = sp.level() * 1.41421356f;
                        const float ang = (pan + 1.f) * 0.7853982f;
                        fl = a * lv * std::cos(ang); fr = b * lv * std::sin(ang);
                        smpPos[o] += (double) ratio;
                    }
                }
            }
            fl *= r.pol; fr *= r.pol;
            src[o][0] = fl; src[o][1] = fr;
            oscMono[o] = 0.5f * (fl + fr);
        }
        for (int o = 0; o < kNumOsc; ++o) prevOut[o] = oscMono[o];

        // noise
        if (nLevel > 0.f && t >= P->nDelay() * 0.001f)
        {
            nT += invSr;
            const float att = nAttS > 0.f ? std::min(1.f, nT / nAttS) : 1.f;
            const float env = att * std::exp(-nT / nDecS);
            const int type = P->nType.i();
            const float a = noiseSample(0, type), b = noiseSample(1, type);
            float l = a, r = a + (b - a) * P->nWidth();
            // filtros de 12 dB/oct (dos polos en cascada): el recorte de graves/agudos del ruido es mas limpio que con 6 dB/oct
            nHpS[0] += nHpA * (l - nHpS[0]); l -= nHpS[0]; nHpS2[0] += nHpA * (l - nHpS2[0]); l -= nHpS2[0];
            nHpS[1] += nHpA * (r - nHpS[1]); r -= nHpS[1]; nHpS2[1] += nHpA * (r - nHpS2[1]); r -= nHpS2[1];
            nLpS[0] += nLpA * (l - nLpS[0]); nLpS[1] += nLpA * (r - nLpS[1]);
            nLpS2[0] += nLpA * (nLpS[0] - nLpS2[0]); nLpS2[1] += nLpA * (nLpS[1] - nLpS2[1]);
            src[3][0] = nLpS2[0] * env * nLevel; src[3][1] = nLpS2[1] * env * nLevel;
        }

        // transient
        if (tLevel > 0.f)
        {
            const int type = P->tType.i();
            const float te = tT - P->tDelay() * 0.001f;
            const float attS = P->tAtt() * 0.001f;
            const float env0 = te < 0.f ? 0.f : std::exp(-te / tDecS) * (attS > 0.f ? std::min(1.f, te / attS) : 1.f);
            const float env = env0;
            const float tF0 = tFreq;
            const float tFreq = tF0 * std::exp2(-P->tDrop() * (1.f - env0) / 12.f);
            float y = 0.f;
            switch (type)
            {
                case 5: { const float dt = std::min(0.45f, tFreq * invSr); tPh = frac(tPh + dt); y = (2.f * tPh - 1.f - polyBlep(tPh, dt)) * env; break; }   // saw sin aliasing (PolyBLEP)
                case 6: { const float dt = std::min(0.45f, tFreq * invSr); tPh = frac(tPh + dt); y = ((tPh < 0.5f ? 1.f : -1.f) + polyBlep(tPh, dt) - polyBlep(frac(tPh + 0.5f), dt)) * env * 0.7f; break; }
                case 7: { tPh = frac(tPh + tFreq * invSr); y = std::sin(kTwoPi * tPh + 2.5f * env * std::sin(kTwoPi * tPh * 2.f)) * env; break; }
                case 0: tPh = frac(tPh + tFreq * invSr); y = std::sin(kTwoPi * tPh) * env; break;
                case 8: case 9: case 10: case 11: case 12: case 13: case 14: case 15: case 16: y = tg.process(type, tFreq, env, te, invSr, rng.nextFloat() * 2.f - 1.f); break;
                case 1:
                {
                    const float a = 1.f - std::exp(-kTwoPi * tFreq * invSr);
                    tLp += a * ((tImp ? 1.f : 0.f) - tLp); tImp = false;
                    y = tLp / std::max(a, 0.1f) * env;
                    break;
                }
                case 2: { const float a = 1.f - std::exp(-kTwoPi * tFreq * invSr); tLp += a * ((rng.nextFloat() * 2.f - 1.f) - tLp); y = tLp * 1.5f * env; break; }
                case 3: { tPh = frac(tPh + tFreq * invSr); y = (tPh < 0.5f ? -1.f + 4.f * tPh : 3.f - 4.f * tPh) * env; break; }
                default:
                {
                    const auto& sd = cx.samples[3];
                    if (sd != nullptr && tPos < (double) sd->buf.getNumSamples() - 1)
                    {
                        const int j0 = (int) tPos; const float fr_ = (float) (tPos - (double) j0);
                        const float* d0 = sd->buf.getReadPointer(0);
                        y = d0[j0] + (d0[j0 + 1] - d0[j0]) * fr_;
                        tPos += sd->sr / (double) sr;
                    }
                    break;
                }
            }
            {   // drive con anti-aliasing por antiderivada (ADAA de 1er orden): la saturacion no genera aliasing audible
                const float dr = P->tDrive();
                if (dr > 0.001f)
                {
                    const float k = 1.f + dr * 8.f, norm = 1.f / std::tanh(k * 0.7f), x = y * k;
                    const float ax = std::abs(x), F = ax + std::log1p(std::exp(-2.f * ax)) - 0.69314718f;   // F = ln(cosh(x))
                    const float dx = x - tAdX;
                    const float out = std::abs(dx) > 1.0e-4f ? (F - tAdF) / dx : std::tanh(0.5f * (x + tAdX));
                    tAdX = x; tAdF = F; y = out * norm;
                }
                else { tAdX = 0.f; tAdF = 0.f; }
            }
            {   // low cut de 12 dB/oct (dos polos): limpia el sub del click sin tocar sus agudos
                const float hpA = 1.f - std::exp(-kTwoPi * P->tLpf() * invSr);
                tHpS += hpA * (y - tHpS); const float y1 = y - tHpS; tHpS2 += hpA * (y1 - tHpS2); y = y1 - tHpS2;
            }
            const float ang = ((P->tMono.b() ? 0.f : tPan) + 1.f) * 0.7853982f;
            src[4][0] = y * tLevel * std::cos(ang) * 1.41421356f; src[4][1] = y * tLevel * std::sin(ang) * 1.41421356f;
            tT += invSr;
        }

        // sub
        if (subLevel > 0.f && t >= P->sDelay() * 0.001f)
        {
            const float f = subHz * glideFac * std::exp2(((float) subOct * 12.f + peSemis * subPe) / 12.f);
            subPh = frac(subPh + f * invSr);
            float y;
            switch (subWave)
            {
                case 1: y = subPh < 0.5f ? -1.f + 4.f * subPh : 3.f - 4.f * subPh; if (subPh < 0.25f) y = 4.f * subPh; else if (subPh < 0.75f) y = 2.f - 4.f * subPh; else y = 4.f * subPh - 4.f; break;
                case 2: y = fastTanh(3.f * std::sin(kTwoPi * subPh)); break;
                default: y = std::sin(kTwoPi * subPh); break;
            }
            const float env = subDecS < 29.9f ? std::exp(-(t - P->sDelay() * 0.001f) / std::max(0.005f, subDecS)) : 1.f;
            src[5][0] = src[5][1] = y * subLevel * env;
        }

        // ruteo a filtros (un flujo por fuente separada + un flujo "resto")
        const float env = ampEnv.tick(invSr);
        if (P->oneshot.b() && ampEnv.st == Env::Sus) ampEnv.release();
        const float g = env * voiceLevel * velGain;
        const float pang = (voicePan + 1.f) * 0.7853982f;
        const float gl = g * std::cos(pang) * 1.41421356f, gr = g * std::sin(pang) * 1.41421356f;
        outL = outR = 0.f;
        for (int k = 0; k < 7; ++k)
        {
            if (k > 0 && !((splitMask >> (k - 1)) & 1)) { stem[k][0] = stem[k][1] = 0.f; continue; }
            const int sel = k == 0 ? (~splitMask & 63) : (1 << (k - 1));
            auto* ff = fl[k];
            float b1[2] {}, b2[2] {}, dry[2] {};
            for (int s = 0; s < 6; ++s)
            {
                if (!((sel >> s) & 1)) continue;
                const bool to1 = fOn[0] && fSrc[0][s], to2 = fOn[1] && fSrc[1][s];
                for (int c = 0; c < 2; ++c)
                {
                    if (to1) b1[c] += src[s][c];
                    if (to2) b2[c] += src[s][c];
                    if (!to1 && !to2) dry[c] += src[s][c];
                }
            }
            float oL = dry[0], oR = dry[1];
            if (fSerial)
            {
                float yl = b1[0], yr = b1[1];
                if (fOn[0]) { float fl_ = yl, fr = yr; ff[0].process(fl_, fr); yl += (fl_ - yl) * fMix[0]; yr += (fr - yr) * fMix[0]; }
                if (fOn[1])
                {
                    float il = yl + b2[0], ir = yr + b2[1];
                    float fl_ = il, fr = ir; ff[1].process(fl_, fr);
                    yl = il + (fl_ - il) * fMix[1]; yr = ir + (fr - ir) * fMix[1];
                }
                oL += yl; oR += yr;
            }
            else
            {
                if (fOn[0]) { float fl_ = b1[0], fr = b1[1]; ff[0].process(fl_, fr); oL += b1[0] + (fl_ - b1[0]) * fMix[0]; oR += b1[1] + (fr - b1[1]) * fMix[0]; }
                if (fOn[1]) { float fl_ = b2[0], fr = b2[1]; ff[1].process(fl_, fr); oL += b2[0] + (fl_ - b2[0]) * fMix[1]; oR += b2[1] + (fr - b2[1]) * fMix[1]; }
            }
            stem[k][0] = oL * gl; stem[k][1] = oR * gr;
            outL += stem[k][0]; outR += stem[k][1];
        }
        if (!std::isfinite(outL) || !std::isfinite(outR)) { outL = outR = 0.f; for (auto& s2 : stem) s2[0] = s2[1] = 0.f; killNow(); return; }

        t += invSr;
        if (ampEnv.st == Env::Idle) active = false;
    }
};

// ------------------------------------------------------------------ Engine
Engine::Engine(juce::AudioProcessorValueTreeState& a, Shared& s) : shared(s) { P.bind(a); }
Engine::~Engine() = default;

void Engine::prepare(double sampleRate, int)
{
    ctx.sr = sampleRate;
    WaveTables::get(); // fuerza la generación de tablas fuera del hilo de audio
    voices.clear();
    for (int i = 0; i < kMaxVoices; ++i)
    {
        voices.push_back(std::make_unique<Voice>());
        voices.back()->init(&P, &shared, sampleRate);
    }
}

void Engine::reset() { for (auto& v : voices) v->killNow(); }

void Engine::noteOn(int note, float vel)
{
    ++counter;
    // copia local de samples (try-lock: si falla se usa la copia anterior)
    {
        const juce::SpinLock::ScopedTryLockType l(shared.lock);
        if (l.isLocked()) { for (int i = 0; i < 4; ++i) ctx.samples[i] = shared.samples[i]; for (int i = 0; i < 3; ++i) ctx.wts[i] = shared.wts[i]; }
    }
    Voice* v = nullptr;
    float prevPitch = 0.f; bool hadPrev = false;
    if (P.mono.b() && voices[0]->active && voices[0]->note >= 0) { prevPitch = (float) voices[0]->note + voices[0]->glideSemis; hadPrev = true; }
    if (P.mono.b()) { v = voices[0].get(); for (size_t i = 1; i < voices.size(); ++i) voices[i]->killNow(); }
    else
    {
        for (auto& c : voices) if (!c->active) { v = c.get(); break; }
        if (v == nullptr) { v = voices[0].get(); for (auto& c : voices) if (c->age < v->age) v = c.get(); }
    }
    v->age = counter;
    const bool legatoHit = hadPrev && P.legato.b() && v->canLegato();
    if (legatoHit) v->legatoTo(note, vel);   // nota ligada: solo cambia el tono; envolventes, fases y ruido siguen
    else v->trigger(note, vel, ctx);
    const float gMs = P.glide();
    if (hadPrev && gMs > 0.5f && P.mono.b() && P.keytrack.b())
    {
        v->glideSemis = prevPitch - (float) note;
        v->glideCoef = std::exp(-1.f / (gMs * 0.001f * (float) ctx.sr));   // constante de tiempo = Glide (ms)
        if (v->glideSemis == 0.f) v->glideSemis = 0.f;
    }
}

void Engine::noteOff(int note)
{
    for (auto& v : voices) if (v->active && v->note == note) v->release(P.oneshot.b());
}

void Engine::allNotesOff() { for (auto& v : voices) v->release(false); }

void Engine::render(float* L, float* R, int n, float* const* stL, float* const* stR)
{
    std::fill(L, L + n, 0.f);
    std::fill(R, R + n, 0.f);
    for (int k = 0; k < 7; ++k)
    {
        ctx.stemL[k] = stL != nullptr ? stL[k] : nullptr; ctx.stemR[k] = stR != nullptr ? stR[k] : nullptr;
        if (stL != nullptr) { std::fill(stL[k], stL[k] + n, 0.f); std::fill(stR[k], stR[k] + n, 0.f); }
    }
    for (auto& v : voices) if (v->active) v->process(L, R, n, ctx);
}

bool Engine::isActive() const { for (auto& v : voices) if (v->active) return true; return false; }

float Engine::getPitchEnvValue() const { for (auto& v : voices) if (v->active) return v->pitchEnvValue; return 0.f; }
} // namespace hk
