#include "PluginProcessor.h"
#ifndef HK_NO_EDITOR
 #include "UI/PluginEditor.h"
#endif

// ====================================================================== limiter master
void HardKickProcessor::Limiter::prepare(double sampleRate)
{
    la = std::max(8, (int) (sampleRate * 0.0015));
    for (auto& d : dl) d.assign((size_t) la, 0.f);
    attA = 1.f - std::exp(-3.f / (float) la);
    relA = 1.f - std::exp(-1.f / (0.06f * (float) sampleRate));
    reset();
}
void HardKickProcessor::Limiter::reset() { for (auto& d : dl) std::fill(d.begin(), d.end(), 0.f); pos = 0; g = 1.f; }
void HardKickProcessor::Limiter::process(float* L, float* R, int n, float ceil)
{
    for (int i = 0; i < n; ++i)
    {
        const float inL = L[i], inR = R[i];
        const float pk = std::max(std::abs(inL), std::abs(inR));
        const float tgt = pk > ceil ? ceil / pk : 1.f;
        const float oL = dl[0][(size_t) pos], oR = dl[1][(size_t) pos];
        dl[0][(size_t) pos] = inL; dl[1][(size_t) pos] = inR;
        pos = (pos + 1) % la;
        if (tgt < g) g += (tgt - g) * attA; else g += (1.f - g) * relA;
        L[i] = std::max(-ceil, std::min(ceil, oL * g));
        R[i] = std::max(-ceil, std::min(ceil, oR * g));
    }
}

// ====================================================================== ciclo de vida
HardKickProcessor::HardKickProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "PARAMS", hk::createLayout()),
      engine(apvts, shared)
{
    mGain = hk::getP(apvts, "m_gain"); mPan = hk::getP(apvts, "m_pan"); mWidth = hk::getP(apvts, "m_width");
    mMid = hk::getP(apvts, "m_mid"); mSide = hk::getP(apvts, "m_side"); mMono = hk::getP(apvts, "m_mono");
    mLimit = hk::getP(apvts, "m_limit"); mCeil = hk::getP(apvts, "m_ceil");
    iOn = hk::getP(apvts, "m_infl_on"); iIn = hk::getP(apvts, "m_infl_in"); iEff = hk::getP(apvts, "m_infl_eff"); iCurve = hk::getP(apvts, "m_infl_curve");
    iClip = hk::getP(apvts, "m_infl_clip"); iOut = hk::getP(apvts, "m_infl_out");
    for (auto& s : scope) s.store(0.f);
    for (auto& s : scopeSide) s.store(0.f);
    formats.registerBasicFormats();
}

HardKickProcessor::~HardKickProcessor() = default;

void HardKickProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    sr = sampleRate; prepared = true;
    maxBlock = std::max(64, samplesPerBlock);
    engine.prepare(sampleRate, maxBlock);
    fx.prepare(sampleRate, maxBlock);
    stemCap = std::max(maxBlock, 16384);
    for (auto& a : stemBuf) for (auto& v : a) v.assign((size_t) stemCap, 0.f);
    for (int i = 0; i < 8; ++i) fx.autoSrc[i] = &fxEff[i];
    master.prepare(sampleRate);
    limiter.prepare(sampleRate);
    kmeter.prepare(sampleRate);
}

void HardKickProcessor::doReset()
{
    engine.reset(); fx.reset(); master.reset(); limiter.reset();
    dcX[0] = dcX[1] = dcY[0] = dcY[1] = 0.f;
}

void HardKickProcessor::renderBlock(float* L, float* R, int n, bool writeScope, float* const* stL, float* const* stR)
{
    fxCtx.noteTime = (double) noteSamples / sr;
    noteSamples += n;
    for (int i = 0; i < 8; ++i) fxEff[i].store(juce::jlimit(0.f, 1.f, (float) *apvts.getRawParameterValue("fxa" + juce::String(i + 1)) + shared.fxMod[i].load(std::memory_order_relaxed)), std::memory_order_relaxed);
    fx.process(L, R, n, fxCtx, stL, stR);
    if (fxCompare.load(std::memory_order_relaxed)) { const float g = compareGain.load(std::memory_order_relaxed); for (int i = 0; i < n; ++i) { L[i] *= g; R[i] *= g; } }

    master.gainDb = mGain(); master.pan = mPan(); master.width = mWidth();
    master.midDb = mMid(); master.sideDb = mSide(); master.monoBelow = mMono();
    master.process(L, R, n);

    // bloqueador de DC (~3.8 Hz): evita offsets de la distorsión asimétrica
    for (int i = 0; i < n; ++i)
    {
        const float xl = L[i], xr = R[i];
        dcY[0] = xl - dcX[0] + 0.9995f * dcY[0]; dcX[0] = xl; L[i] = dcY[0];
        dcY[1] = xr - dcX[1] + 0.9995f * dcY[1]; dcX[1] = xr; R[i] = dcY[1];
    }
    if (iOn.b())   // Inflator: soft clipper que "hincha" el nivel manteniendo los picos
    {
        const float inG = hk::dbToGain(iIn()), eff = iEff() * 0.01f, cv = iCurve() * 0.02f, outG = hk::dbToGain(iOut());
        const float g = 1.f + 0.9f * eff, norm = 1.f / std::max(0.05f, hk::fastTanh(g));
        const bool clip = iClip.b();
        float* ch[2] = { L, R };
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < n; ++i)
            {
                const float x = ch[c][i] * inG;
                const float k = x >= 0.f ? (1.f + 0.5f * cv) : (1.f - 0.5f * cv);
                const float wet = hk::fastTanh(x * g * k) * norm / std::max(0.4f, k);
                float y = (x + (wet - x) * std::min(1.f, eff * 1.6f)) * outG;
                if (clip) y = std::max(-1.f, std::min(1.f, y));
                ch[c][i] = y;
            }
    }
    if (mLimit.b()) limiter.process(L, R, n, hk::dbToGain(mCeil()));

    float pl = 0.f, pr = 0.f;
    int p = scopePos.load(std::memory_order_relaxed);
    for (int i = 0; i < n; ++i)
    {
        pl = std::max(pl, std::abs(L[i])); pr = std::max(pr, std::abs(R[i]));
        if (writeScope) { scope[(size_t) p].store(0.5f * (L[i] + R[i]), std::memory_order_relaxed); scopeSide[(size_t) p].store(0.5f * (L[i] - R[i]), std::memory_order_relaxed); p = (p + 1) % kScopeSize; }
    }
    if (writeScope) { scopePos.store(p, std::memory_order_release); kmeter.process(L, R, n, meters); }
    peakL.store(pl); peakR.store(pr);
}

void HardKickProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    buffer.clear();
    if (panicReq.exchange(false)) { doReset(); noteSamples = 0; return; }
    {   // audicion en bucle: re-dispara el kick cada N pulsos (tempo del host, o 140 BPM en Standalone)
        const int lb = loopBeats.load(std::memory_order_relaxed);
        if (lb > 0)
        {
            const long period = (long) std::max(2000.0, sr * 60.0 / std::max(40.0, fxCtx.bpm) * lb);
            if (loopCount <= 0)
            {
                if (loopHeld) keyState.noteOff(1, loopNote, 0.f);
                loopNote = (int) *apvts.getRawParameterValue("g_root");
                keyState.noteOn(1, loopNote, 1.f); loopHeld = true; loopCount = period;
            }
            else if (loopHeld && loopCount < period / 2) { keyState.noteOff(1, loopNote, 0.f); loopHeld = false; }
            loopCount -= n;
        }
        else if (loopHeld) { keyState.noteOff(1, loopNote, 0.f); loopHeld = false; loopCount = 0; }
        else loopCount = 0;
    }
    keyState.processNextMidiBuffer(midi, 0, n, true);

    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
            if (auto bpm = pos->getBpm()) { engine.setBpm(*bpm); fxCtx.bpm = *bpm > 1.0 ? *bpm : 140.0; }

    float* L = buffer.getWritePointer(0);
    float* R = buffer.getNumChannels() > 1 ? buffer.getWritePointer(1) : buffer.getWritePointer(0);

    const int sMask = fx.splitMask();
    const bool useStems = sMask != 0 && n <= stemCap;
    engine.setSplitMask(useStems ? sMask : 0);
    float* sL[7]; float* sR[7];
    int pos = 0;
    for (const auto meta : midi)
    {
        const int evPos = std::min(n, std::max(pos, meta.samplePosition));
        if (evPos > pos) { stemPtrs(pos, useStems, sL, sR); engine.render(L + pos, R + pos, evPos - pos, useStems ? sL : nullptr, useStems ? sR : nullptr); pos = evPos; }
        const auto msg = meta.getMessage();
        if (msg.isNoteOn()) { lastNote.store(msg.getNoteNumber()); lastVel.store(msg.getFloatVelocity()); engine.noteOn(msg.getNoteNumber(), msg.getFloatVelocity()); fxCtx.note = msg.getNoteNumber(); noteSamples = -(juce::int64) evPos; }
        else if (msg.isNoteOff()) engine.noteOff(msg.getNoteNumber());
        else if (msg.isAllNotesOff() || msg.isAllSoundOff()) engine.allNotesOff();
    }
    if (pos < n) { stemPtrs(pos, useStems, sL, sR); engine.render(L + pos, R + pos, n - pos, useStems ? sL : nullptr, useStems ? sR : nullptr); }
    stemPtrs(0, useStems, sL, sR);
    renderBlock(L, R, n, true, useStems ? sL : nullptr, useStems ? sR : nullptr);
    if (const int mm = monitorMode.load(std::memory_order_relaxed); mm != 0 && L != R)
        for (int i = 0; i < n; ++i)
        {
            const float v = mm == 1 ? 0.5f * (L[i] + R[i]) : 0.5f * (L[i] - R[i]);
            L[i] = R[i] = v;
        }
}

juce::AudioProcessorEditor* HardKickProcessor::createEditor()
{
#ifndef HK_NO_EDITOR
    return new HardKickEditor(*this);
#else
    return nullptr;
#endif
}

// ====================================================================== samples
bool HardKickProcessor::loadSample(int slot, const juce::File& f)
{
    if (slot < 0 || slot > 3 || !f.existsAsFile()) return false;
    std::unique_ptr<juce::AudioFormatReader> r(formats.createReaderFor(f));
    if (r == nullptr || r->lengthInSamples <= 0) return false;
    const int len = (int) std::min<juce::int64>(r->lengthInSamples, (juce::int64) (r->sampleRate * 30.0));
    auto sd = std::make_shared<hk::SampleData>();
    sd->buf.setSize((int) std::min<unsigned>(2, r->numChannels), len);
    r->read(&sd->buf, 0, len, 0, true, true);
    sd->sr = r->sampleRate; sd->name = f.getFileNameWithoutExtension();
    shared.setSample(slot, sd, f.getFullPathName());
    return true;
}

void HardKickProcessor::clearSample(int slot) { if (slot >= 0 && slot < 4) shared.setSample(slot, nullptr, {}); }

bool HardKickProcessor::loadWavetable(int slot, const juce::File& f)
{
    if (slot < 0 || slot > 2 || !f.existsAsFile()) return false;
    std::unique_ptr<juce::AudioFormatReader> r(formats.createReaderFor(f));
    if (r == nullptr || r->lengthInSamples < 64) return false;
    const int len = (int) std::min<juce::int64>(r->lengthInSamples, 2048 * 64 * 4);
    juce::AudioBuffer<float> b((int) std::min<unsigned>(2, r->numChannels), len);
    r->read(&b, 0, len, 0, true, true);
    std::vector<float> mono((size_t) len, 0.f);
    for (int c = 0; c < b.getNumChannels(); ++c)
        for (int i = 0; i < len; ++i) mono[(size_t) i] += b.getSample(c, i) / (float) b.getNumChannels();
    auto w = std::make_shared<hk::CustomWT>();
    w->data = hk::WaveTables::fromAudio(mono, w->frames);
    w->name = f.getFileNameWithoutExtension();
    shared.setWT(slot, w, f.getFullPathName());
    return true;
}

juce::File HardKickProcessor::wavetablesFolder()
{
    auto d = hk::dataDir().getChildFile("Wavetables");
    d.createDirectory(); return d;
}

bool HardKickProcessor::saveWavetable(int slot, const juce::File& fIn)
{
    if (slot < 0 || slot > 2) return false;
    std::shared_ptr<const hk::CustomWT> cw;
    { const juce::SpinLock::ScopedLockType l(shared.lock); cw = shared.wts[slot]; }
    const float* d = cw != nullptr ? cw->data.data() : hk::WaveTables::get().rawData();
    const int F = cw != nullptr ? cw->frames : hk::WaveTables::kFrames, N = hk::WaveTables::N;
    juce::AudioBuffer<float> b(1, F * N);
    for (int f = 0; f < F; ++f) b.copyFrom(0, f * N, d + (size_t) f * hk::WaveTables::kLevels * (size_t) N, N);   // nivel 0 = banda completa
    auto f = fIn.hasFileExtension("wav") ? fIn : fIn.withFileExtension("wav");
    f.getParentDirectory().createDirectory();
    f.deleteFile();
    std::unique_ptr<juce::FileOutputStream> os(f.createOutputStream());
    if (os == nullptr) return false;
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> w(wav.createWriterFor(os.get(), 44100.0, 1, 32, {}, 0));
    if (w == nullptr) return false;
    os.release();
    return w->writeFromAudioSampleBuffer(b, 0, b.getNumSamples());
}

bool HardKickProcessor::loadBuiltinWave(int slot, int k)
{
    if (slot < 0 || slot > 2 || k < 0 || k >= hk::WaveTables::extraNames().size()) return false;
    auto w = std::make_shared<hk::CustomWT>();
    w->data = hk::WaveTables::fromAudio(hk::WaveTables::extraCycle(k), w->frames);
    w->name = hk::WaveTables::extraNames()[k];
    shared.setWT(slot, w, "builtin:" + juce::String(k));
    return true;
}

void HardKickProcessor::clearWavetable(int slot) { if (slot >= 0 && slot < 3) shared.setWT(slot, nullptr, {}); }

// ====================================================================== presets
void HardKickProcessor::setParamReal(const juce::String& id, float v)
{
    if (auto* p = apvts.getParameter(id)) p->setValueNotifyingHost(p->convertTo0to1(v));
    else jassertfalse;
}

void HardKickProcessor::resetToDefaults()
{
    if (fxCompare.load()) { fxCompare.store(false); savedBypass.clear(); compareGain.store(1.f); }
    presetInfo = {}; for (auto& n : oscName) n = {}; namesChanged.sendChangeMessage();
    for (auto* p : getParameters())
        if (auto* r = dynamic_cast<juce::RangedAudioParameter*>(p)) r->setValueNotifyingHost(r->getDefaultValue());
    shared.pitchCurve.setDefault(true);
    for (auto& c : shared.lfoCurve) c.setDefault(false);
    for (int i = 0; i < 4; ++i) shared.setSample(i, nullptr, {});
    for (int i = 0; i < 3; ++i) { for (auto& v : shared.harm[i]) v = 1.f; for (auto& v : shared.harmPh[i]) v = 0.f; shared.setWT(i, nullptr, {}); }
    fx.clear();
}

namespace
{
    struct PresetVariant { const char* name; const char* desc; int base; float rootDelta, decScale, peTimeScale, peAmtScale; };
    constexpr int kNumBasePresets = 33;
    const PresetVariant kPresetVariants[] = {
        { "909 Kick Deep",                "909-style kick tuned three semitones lower, longer drop. Only Osc 1 is on.", 0, -3.f, 1.3f, 1.2f, 1.f },
        { "909 Kick Long",                "909-style kick with a longer decay, good for slower tempos. Only Osc 1 is on.", 0, 0.f, 1.8f, 1.f, 1.f },
        { "909 Kick Short",               "Short, tight 909-style kick. Only Osc 1 is on.", 0, 0.f, 0.55f, 0.8f, 1.f },
        { "Clean Tight Kick Heavy",       "Clean tight kick with a deeper, longer pitch drop for more weight.", 19, 0.f, 1.2f, 1.1f, 1.2f },
        { "Euphoric Kick Deep",           "Euphoric kick tuned three semitones lower with a longer tail.", 2, -3.f, 1.2f, 1.f, 1.f },
        { "Euphoric Kick Short",          "Euphoric kick with a shorter tail, easier to fit in busy mixes.", 2, 0.f, 0.65f, 1.f, 1.f },
        { "Frenchcore Distorted Low",     "Frenchcore kick tuned two semitones lower for a heavier thud.", 13, -2.f, 1.f, 1.f, 1.f },
        { "Gated Punch Tight",            "Even shorter gated punch for very fast tempos.", 3, 0.f, 0.7f, 0.7f, 1.f },
        { "Hardcore Gabber Short",        "Gabber kick with a shorter body for faster tracks.", 14, 0.f, 0.6f, 0.9f, 1.f },
        { "Old School 2010 Long",         "Old-school 2010 kick with a longer body.", 11, 0.f, 1.4f, 1.f, 1.f },
        { "Raw Hardstyle Kick High",      "Raw hardstyle kick tuned two semitones higher.", 1, 2.f, 1.f, 1.f, 1.f },
        { "Raw Hardstyle Kick Long",      "Raw hardstyle kick with a longer body and tail.", 1, 0.f, 1.4f, 1.f, 1.f },
        { "Raw Hardstyle Kick Low",       "Raw hardstyle kick tuned two semitones lower.", 1, -2.f, 1.f, 1.f, 1.f },
        { "Raw Hardstyle Kick Short",     "Raw hardstyle kick with a short, punchy body.", 1, 0.f, 0.6f, 0.8f, 1.f },
        { "Rawstyle Screech Kick High",   "Rawstyle screech kick tuned three semitones higher.", 4, 3.f, 1.f, 1.f, 1.f },
    };
}

juce::StringArray HardKickProcessor::factoryPresetNames()
{
    juce::StringArray a { "909 Kick (Init)", "Raw Hardstyle Kick", "Euphoric Kick", "Gated Punch Kick", "Rawstyle Screech Kick", "Long Tail Harmonic Kick", "Asym Crunch Kick", "Hybrid Reverb Kick", "Punch Shaper Kick", "Lo-Fi Crunch Kick", "Melodic Drop Kick", "Old School 2010 Kick", "Reverse Bass Kick",
             "Frenchcore Distorted", "Hardcore Gabber", "Uptempo Industrial", "Euphoric Wide Lead Tail", "Rawstyle Growl", "Sub Boom Intro", "Clean Tight Kick", "Hybrid Click Layer", "Bouncy Pumping Kick", "Wide Euphoric", "Distorted Chorus Kick", "Pitch Dive Screech", "Bright Tilt Raw", "Old School Gabber 90s", "Dark Rumble Kick", "Ring Metal Kick", "Short Gated Raw", "Modern Raw Mid Scoop", "Phased Atmosphere Kick", "Tape Warm Kick" };
    for (auto& v : kPresetVariants) a.add(v.name);
    return a;

}

void HardKickProcessor::applyFactoryPreset(int idx)
{
    if (idx >= kNumBasePresets && idx < kNumBasePresets + (int) std::size(kPresetVariants))
    {
        const auto& v = kPresetVariants[idx - kNumBasePresets];
        applyFactoryPreset(v.base);
        const float r0 = *apvts.getRawParameterValue("g_root"), r1 = r0 + v.rootDelta;
        const float f0 = 440.f * std::exp2((r0 - 69.f) / 12.f), f1 = 440.f * std::exp2((r1 - 69.f) / 12.f);
        setParamReal("g_root", r1);
        setParamReal("a_dec", *apvts.getRawParameterValue("a_dec") * v.decScale);
        setParamReal("pe_time", *apvts.getRawParameterValue("pe_time") * v.peTimeScale);
        setParamReal("pe_amt", *apvts.getRawParameterValue("pe_amt") * v.peAmtScale);
        if (v.rootDelta != 0.f)   // reafinar los picos de EQ de la etapa de tono a la nueva nota
            for (auto& u : fx.snapshot())
                if (u->type == hk::FX_EQ && std::abs(u->get(8) - f0) < 0.5f && std::abs(u->get(14) - 3.f * f0) < 1.5f)
                { u->set(8, f1); u->set(14, f1 * 3.f); u->set(20, f1 * 5.f); }
        currentProgram = idx;
        presetName = factoryPresetNames()[idx];
        presetInfo = { juce::String(v.desc), "Any (set Root)", "150-160", "Factory" };
        levelMatchPreset();
        return;
    }
    resetToDefaults();
    if (idx >= 1) setParamReal("t_on", 1.f);   // los presets de fabrica llevan transient (el Init arranca solo con Osc 1)
    currentProgram = idx;
    presetName = factoryPresetNames()[juce::jlimit(0, factoryPresetNames().size() - 1, idx)];
    presetInfo = { factoryPresetDesc(idx), idx == 0 ? juce::String() : "Any (set Root)", idx == 0 ? juce::String() : "150-160", "Factory" };
    auto S = [this](const char* id, float v) { setParamReal(id, v); };
    auto add = [this](int type, std::initializer_list<std::pair<int, float>> ps)
    { auto u = fx.add(type); for (auto& pr : ps) u->set(type == hk::FX_Punch ? hk::fxPunchToReverbIndex(pr.first) : type == hk::FX_OTT ? hk::fxOttToCompIndex(pr.first) : pr.first, pr.second); return u; };

    auto P = [this](int type, int presetIdx) { auto u = fx.add(type); hk::fxApplyPreset(*u, presetIdx); return u; };

    switch (idx)
    {
        case 0: // 909 Kick (Init): onda seno + caida de tono rapida + decaimiento ~380 ms, solo Osc 1 activo (punto de partida limpio)
            S("g_root", 31); S("pe_amt", 26); S("pe_time", 70); S("a_dec", 380); S("a_curve", -0.45f); S("o1_level", 0.85f);
            shared.pitchCurve.fromString("0 1 -0.45;1 0 0");   // caida de tono mas suave que la curva por defecto (la del 909 se oye como un "bup")
            break;
        case 1: // Raw Hardstyle Kick
            S("g_root", 30); S("pe_amt", 50); S("pe_time", 150); S("a_dec", 650); S("a_curve", -0.35f);
            S("o1_level", 0.9f); S("o2_on", 1); S("o2_level", 0.3f); S("o2_pos", 0.5f); S("o2_w1m", hk::W_FM); S("o2_w1a", 0.25f);
            S("t_level", 0.3f); S("t_freq", 4200); S("t_dec", 5);
            add(hk::FX_Dist, { { 0, 0 }, { 1, 10.4 }, { 5, 1 }, { 6, 1 } });
            add(hk::FX_EQ, { { 3, 2.f }, { 15, -3.f }, { 33, 1.5f } });
            add(hk::FX_Punch, { { 7, 0.18f } });
            add(hk::FX_Clip, { { 0, 4 }, { 1, -1.0f }, { 2, 0.25f } });
            S("m_ceil", -0.3f);
            break;
        case 2: // Euphoric Kick
            S("g_root", 31); S("pe_amt", 40); S("pe_time", 90); S("a_dec", 540); S("a_curve", -0.3f);
            S("o1_level", 0.85f); S("o1_uni", 3); S("o1_det", 0.12f); S("o1_blend", 0.4f);
            S("s_on", 1); S("s_level", 0.35f); S("s_oct", -1);
            S("t_level", 0.25f); S("t_freq", 3000); S("t_type", 3);
            add(hk::FX_Dist, { { 0, 0 }, { 1, 6.5 } });
            add(hk::FX_OTT, { { 0, 0.5f }, { 9, 0.4f } });
            add(hk::FX_Punch, { { 7, 0.3f }, { 0, 0.5f }, { 2, 260 } });
            add(hk::FX_Clip, { { 0, 3 }, { 1, -1.0f } });
            break;
        case 3: // Gated Punch Kick
            S("g_root", 29); S("pe_amt", 54); S("pe_time", 120); S("a_dec", 450); S("a_curve", -0.6f);
            S("o1_level", 0.9f); S("n_on", 1); S("n_level", 0.12f); S("n_dec", 40); S("n_hp", 1500);
            S("t_level", 0.4f); S("t_freq", 5500); S("t_dec", 4);
            S("f1_on", 1); S("f1_type", hk::FT_LP24); S("f1_cut", 6000); S("f1_src_o1", 1);
            add(hk::FX_Dist, { { 0, 1 }, { 1, 7.8 }, { 5, 0.8f } });
            add(hk::FX_Punch, { { 7, 0.45f }, { 2, 140 }, { 3, 25 }, { 8, 0.5f } });
            add(hk::FX_Clip, { { 0, 4 }, { 1, -1.0f } });
            break;
        case 4: // Rawstyle Screech Kick
            S("g_root", 30); S("pe_amt", 52); S("pe_time", 170); S("a_dec", 750); S("a_curve", -0.25f);
            S("o1_level", 0.8f);
            S("o2_on", 1); S("o2_level", 0.35f); S("o2_pos", 0.43f); S("o2_oct", 1); S("o2_w1m", hk::W_Sync); S("o2_w1a", 0.4f); S("o2_pe", 0.5f);
            S("l1_rate", 6); S("mm1_src", hk::S_Env1); S("mm1_dst", hk::D_OscBase + hk::OD_Pos); S("mm1_amt", 0.3f);
            S("e1_d", 400);
            add(hk::FX_Dist, { { 0, 2 }, { 1, 9.1 }, { 6, 2 } });
            add(hk::FX_Dist, { { 0, 0 }, { 1, 9.1 } });
            add(hk::FX_OTT, { { 0, 0.7f }, { 9, 0.5f } });
            add(hk::FX_EQ, { { 3, 2.5f }, { 27, 3.f } });
            add(hk::FX_Clip, { { 0, 4 }, { 1, -1.0f }, { 2, 0.2f } });
            break;
        case 5: // Long Tail Harmonic Kick: cola larga y rica (convolver + reverb)
            S("g_root", 30); S("pe_amt", 48); S("pe_time", 140); S("a_dec", 1120); S("a_curve", -0.2f);
            S("o1_level", 0.8f); S("o2_on", 1); S("o2_level", 0.25f); S("o2_pos", 0.6f); S("o2_oct", 1); S("o2_w1m", hk::W_FM); S("o2_w1a", 0.2f);
            S("t_level", 0.3f); S("t_freq", 4000); S("t_dec", 5);
            add(hk::FX_Dist, { { 0, 6 }, { 1, 9.1 }, { 7, 0.35f }, { 5, 1 }, { 6, 1 } });
            add(hk::FX_Conv, { { 0, 0.28f }, { 2, 3 }, { 3, 3.2f }, { 4, 0.45f }, { 5, 150 } });
            add(hk::FX_Reverb, { { 0, 0.8f }, { 3, 0.15f }, { 5, 200 } });
            add(hk::FX_EQ, { { 3, 2.f }, { 15, -2.f } });
            add(hk::FX_Clip, { { 0, 4 }, { 1, -1.0f }, { 2, 0.25f } });
            S("m_ceil", -0.3f);
            break;
        case 6: // Asym Crunch Kick: distorsiones asimetricas en serie
            S("g_root", 30); S("pe_amt", 52); S("pe_time", 130); S("a_dec", 600); S("a_curve", -0.4f);
            S("o1_level", 0.85f); S("o2_on", 1); S("o2_level", 0.2f); S("o2_pos", 0.3f);
            S("t_level", 0.3f); S("t_freq", 3800);
            add(hk::FX_Dist, { { 0, 7 }, { 1, 11.7 }, { 7, 0.5f }, { 5, 1 }, { 6, 1 } });
            add(hk::FX_Dist, { { 0, 14 }, { 1, 5.2 }, { 7, -0.3f }, { 5, 0.6f }, { 6, 1 } });
            add(hk::FX_EQ, { { 3, 3.f }, { 15, -3.f } });
            add(hk::FX_Clip, { { 0, 4 }, { 1, -1.0f }, { 2, 0.3f } });
            break;
        case 7: // Hybrid Reverb Kick: reverb punch + convolver corto
            S("g_root", 31); S("pe_amt", 44); S("pe_time", 110); S("a_dec", 880); S("a_curve", -0.3f);
            S("o1_level", 0.85f); S("s_on", 1); S("s_level", 0.3f);
            S("t_level", 0.28f); S("t_freq", 3500);
            add(hk::FX_Dist, { { 0, 0 }, { 1, 7.8 } });
            add(hk::FX_Punch, { { 7, 0.4f }, { 2, 300 }, { 8, 0.4f } });
            add(hk::FX_Conv, { { 0, 0.2f }, { 2, 1 }, { 3, 1.6f }, { 4, 0.6f } });
            add(hk::FX_Clip, { { 0, 3 }, { 1, -1.0f } });
            break;
        case 8: // Punch Shaper Kick: transient shaper antes de la saturacion
            S("g_root", 30); S("pe_amt", 50); S("pe_time", 135); S("a_dec", 650); S("a_curve", -0.35f);
            S("o1_level", 0.82f); S("t_level", 0.22f); S("t_freq", 4500);
            add(hk::FX_Shaper, { { 0, 6.f }, { 1, -2.f }, { 2, 0.6f } });
            add(hk::FX_Dist, { { 0, 17 }, { 1, 9.1 }, { 5, 1 }, { 6, 1 } });
            add(hk::FX_Comp, { { 0, -14.f }, { 1, 4.f }, { 2, 18.f } });
            add(hk::FX_Clip, { { 0, 4 }, { 1, -1.0f }, { 2, 0.25f } });
            break;
        case 9: // Lo-Fi Crunch Kick: decimator + distorsion algebraica
            S("g_root", 31); S("pe_amt", 46); S("pe_time", 120); S("a_dec", 550); S("a_curve", -0.3f);
            S("o1_level", 0.8f); S("o2_on", 1); S("o2_level", 0.2f); S("o2_pos", 0.5f);
            add(hk::FX_Dist, { { 0, 18 }, { 1, 10.4 }, { 5, 1 }, { 6, 1 } });
            add(hk::FX_Decim, { { 0, 14000.f }, { 1, 10.f }, { 3, 0.5f } });
            add(hk::FX_EQ, { { 3, 2.f }, { 15, -2.f } });
            add(hk::FX_Clip, { { 0, 4 }, { 1, -1.0f }, { 2, 0.3f } });
            break;
        case 10: // Melodic Drop Kick: tonal, sub pesado y cola larga de armonicos (estilo kick de drop euforico)
            S("g_root", 31); S("pe_amt", 36); S("pe_time", 80); S("a_dec", 1380); S("a_curve", -0.2f); S("a_rel", 300);
            S("o1_level", 0.85f); S("o2_on", 1); S("o2_level", 0.22f); S("o2_oct", 1); S("o2_pos", 0.3f); S("o2_w1m", hk::W_FM); S("o2_w1a", 0.12f);
            S("s_on", 1); S("s_level", 0.4f); S("s_oct", -1); S("t_level", 0.2f); S("t_freq", 3200); S("t_type", 3);
            add(hk::FX_Dist, { { 0, 0 }, { 1, 6.5 } });
            { auto u = add(hk::FX_Conv, { { 0, 0.28f }, { 1, 6 }, { 2, 5 }, { 3, 3.2f }, { 4, 0.45f }, { 5, 140 } }); u->envOn.store(true); u->envTime.store(1400.f); }
            add(hk::FX_Hyper, { { 3, 0.25f }, { 4, 0.3f }, { 6, 0.4f } });
            add(hk::FX_Clip, { { 0, 2 }, { 1, -1.0f } });
            break;
        case 11: // Old School 2010 Kick: raw, saturado, caida de pitch rapida y anillo corto
            S("g_root", 33); S("pe_amt", 60); S("pe_time", 170); S("a_dec", 420); S("a_curve", -0.4f);
            S("o1_level", 0.9f); S("o2_on", 1); S("o2_level", 0.28f); S("o2_pos", 0.5f); S("o2_w1m", hk::W_Fold); S("o2_w1a", 0.3f);
            S("t_level", 0.3f); S("t_freq", 4200); S("n_on", 1); S("n_level", 0.08f); S("n_dec", 60); S("n_hp", 2500);
            add(hk::FX_Dist, { { 0, 1 }, { 1, 14.3 } });
            add(hk::FX_Conv, { { 0, 0.16f }, { 2, 8 }, { 3, 0.9f }, { 4, 0.4f } });
            add(hk::FX_Clip, { { 0, 4 }, { 1, -1.0f } });
            break;
        case 12: // Reverse Bass Kick: kick corto con cola inversa que crece
            S("g_root", 33); S("pe_amt", 20); S("pe_time", 70); S("a_dec", 810); S("a_curve", -0.25f);
            S("o1_level", 0.85f); S("s_on", 1); S("s_level", 0.35f); S("s_oct", -1);
            add(hk::FX_Dist, { { 0, 0 }, { 1, 5.2 } });
            add(hk::FX_Conv, { { 0, 0.55f }, { 2, 9 }, { 3, 1.1f }, { 4, 0.3f }, { 5, 80 } });
            add(hk::FX_Clip, { { 0, 2 }, { 1, -1.0f } });
            break;

        case 13: // Frenchcore Distorted
            S("g_root", 31); S("pe_amt", 56); S("pe_time", 80); S("a_dec", 320); S("a_curve", -0.5f); S("o1_level", 0.9f); S("t_level", 0.25f); S("t_freq", 4800);
            P(hk::FX_Dist, 1); add(hk::FX_Dist, { { 0, 14 }, { 1, 9.1 } }); P(hk::FX_Clip, 2); break;
        case 14: // Hardcore Gabber
            S("g_root", 30); S("pe_amt", 54); S("pe_time", 110); S("a_dec", 880); S("a_curve", -0.3f); S("o1_level", 0.85f); S("o2_on", 1); S("o2_level", 0.25f); S("o2_w1m", hk::W_Fold); S("o2_w1a", 0.35f);
            P(hk::FX_Dist, 5); P(hk::FX_MbDist, 2); add(hk::FX_Clip, { { 0, 4 }, { 1, -1.0f }, { 2, 0.25f } }); break;
        case 15: // Uptempo Industrial
            S("g_root", 31); S("pe_amt", 50); S("pe_time", 100); S("a_dec", 480); S("a_curve", -0.4f); S("o1_level", 0.85f); S("n_on", 1); S("n_level", 0.1f); S("n_dec", 90); S("n_hp", 1800);
            P(hk::FX_Dist, 4); P(hk::FX_Crush, 1); P(hk::FX_EQ, 1); add(hk::FX_Clip, { { 0, 4 }, { 1, -1.0f }, { 2, 0.25f } }); break;
        case 16: // Euphoric Wide Lead Tail
            S("g_root", 32); S("pe_amt", 38); S("pe_time", 95); S("a_dec", 1120); S("a_curve", -0.2f); S("o1_level", 0.85f); S("o1_uni", 4); S("o1_det", 0.1f); S("o1_blend", 0.5f); S("s_on", 1); S("s_level", 0.3f); S("s_oct", -1);
            P(hk::FX_Sat, 2); P(hk::FX_Chroma, 0); P(hk::FX_Conv, 1); P(hk::FX_Hyper, 1); P(hk::FX_Clip, 0); break;
        case 17: // Rawstyle Growl
            S("g_root", 30); S("pe_amt", 52); S("pe_time", 150); S("a_dec", 700); S("a_curve", -0.3f); S("o1_level", 0.85f); S("o2_on", 1); S("o2_level", 0.3f); S("o2_w1m", hk::W_Sync); S("o2_w1a", 0.3f);
            P(hk::FX_Dist, 2); P(hk::FX_Formant, 0); P(hk::FX_MbDist, 3); add(hk::FX_Clip, { { 0, 4 }, { 1, -1.0f }, { 2, 0.25f } }); break;
        case 18: // Sub Boom Intro
            S("g_root", 29); S("pe_amt", 24); S("pe_time", 120); S("a_dec", 1750); S("a_curve", -0.15f); S("o1_level", 0.7f); S("s_on", 1); S("s_level", 0.6f); S("s_oct", -1); S("t_level", 0.15f);
            P(hk::FX_Sat, 1); P(hk::FX_Clip, 3); break;
        case 19: // Clean Tight Kick
            S("g_root", 31); S("pe_amt", 44); S("pe_time", 70); S("a_dec", 400); S("a_curve", -0.45f); S("o1_level", 0.9f); S("t_level", 0.2f); S("t_freq", 5000);
            P(hk::FX_Dist, 0); P(hk::FX_Comp, 0); P(hk::FX_Clip, 0); break;
        case 20: // Hybrid Click Layer
            S("g_root", 30); S("pe_amt", 48); S("pe_time", 120); S("a_dec", 560); S("a_curve", -0.35f); S("o1_level", 0.85f); S("t_level", 0.5f); S("t_freq", 6000); S("t_dec", 3);
            P(hk::FX_Shaper, 0); P(hk::FX_Dist, 1); add(hk::FX_Clip, { { 0, 4 }, { 1, -1.0f }, { 2, 0.25f } }); break;
        case 21: // Bouncy Pumping Kick
            S("g_root", 31); S("pe_amt", 46); S("pe_time", 100); S("a_dec", 750); S("a_curve", -0.25f); S("o1_level", 0.85f); S("s_on", 1); S("s_level", 0.3f); S("s_oct", -1);
            P(hk::FX_Dist, 3); P(hk::FX_Duck, 4); P(hk::FX_Comp, 1); P(hk::FX_Clip, 0); break;
        case 22: // Wide Euphoric
            S("g_root", 31); S("pe_amt", 40); S("pe_time", 90); S("a_dec", 650); S("a_curve", -0.3f); S("o1_level", 0.85f); S("o1_uni", 3); S("o1_det", 0.08f);
            P(hk::FX_Dist, 8); P(hk::FX_Chroma, 3); P(hk::FX_Punch, 4); P(hk::FX_Widen, 0); P(hk::FX_Clip, 0); break;
        case 23: // Distorted Chorus Kick
            S("g_root", 30); S("pe_amt", 50); S("pe_time", 130); S("a_dec", 620); S("a_curve", -0.35f); S("o1_level", 0.85f); S("t_level", 0.25f);
            P(hk::FX_Dist, 7); P(hk::FX_Chorus, 0); add(hk::FX_Clip, { { 0, 4 }, { 1, -1.0f }, { 2, 0.25f } }); break;
        case 24: // Pitch Dive Screech
            S("g_root", 31); S("pe_amt", 52); S("pe_time", 140); S("a_dec", 700); S("a_curve", -0.3f); S("o1_level", 0.85f);
            P(hk::FX_Pitch, 1); P(hk::FX_Dist, 2); P(hk::FX_Comp, 5); add(hk::FX_Clip, { { 0, 4 }, { 1, -1.0f }, { 2, 0.25f } }); break;
        case 25: // Tilt Bright Raw
            S("g_root", 31); S("pe_amt", 50); S("pe_time", 120); S("a_dec", 520); S("a_curve", -0.35f); S("o1_level", 0.85f);
            P(hk::FX_Dist, 1); P(hk::FX_EQ, 5); add(hk::FX_Clip, { { 0, 4 }, { 1, -1.0f }, { 2, 0.25f } }); break;
        case 26: // Old School Gabber 90s
            S("g_root", 33); S("pe_amt", 58); S("pe_time", 150); S("a_dec", 650); S("a_curve", -0.4f); S("o1_level", 0.9f);
            P(hk::FX_Dist, 1); P(hk::FX_Decim, 3); P(hk::FX_Clip, 2); break;
        case 27: // Dark Rumble Kick
            S("g_root", 28); S("pe_amt", 36); S("pe_time", 130); S("a_dec", 1250); S("a_curve", -0.2f); S("o1_level", 0.85f); S("s_on", 1); S("s_level", 0.4f);
            P(hk::FX_Sat, 4); P(hk::FX_Conv, 2); P(hk::FX_Filter, 0); P(hk::FX_Clip, 3); break;
        case 28: // Ring Metal Kick
            S("g_root", 31); S("pe_amt", 48); S("pe_time", 100); S("a_dec", 500); S("a_curve", -0.4f); S("o1_level", 0.85f);
            P(hk::FX_Dist, 1); P(hk::FX_Ring, 1); P(hk::FX_EQ, 1); add(hk::FX_Clip, { { 0, 4 }, { 1, -1.0f }, { 2, 0.25f } }); break;
        case 29: // Short Gated Raw
            S("g_root", 30); S("pe_amt", 52); S("pe_time", 100); S("a_dec", 380); S("a_curve", -0.55f); S("o1_level", 0.9f); S("t_level", 0.35f); S("t_freq", 4500);
            P(hk::FX_Dist, 5); P(hk::FX_Gate, 2); add(hk::FX_Clip, { { 0, 4 }, { 1, -1.0f }, { 2, 0.25f } }); break;
        case 30: // Modern Raw Mid Scoop
            S("g_root", 30); S("pe_amt", 51); S("pe_time", 140); S("a_dec", 680); S("a_curve", -0.3f); S("o1_level", 0.85f); S("o2_on", 1); S("o2_level", 0.25f); S("o2_pos", 0.5f);
            P(hk::FX_MbDist, 0); P(hk::FX_EQ, 1); add(hk::FX_Clip, { { 0, 4 }, { 1, -1.0f }, { 2, 0.25f } }); break;
        case 31: // Phased Atmosphere Kick
            S("g_root", 31); S("pe_amt", 42); S("pe_time", 110); S("a_dec", 1000); S("a_curve", -0.25f); S("o1_level", 0.85f);
            P(hk::FX_Dist, 3); P(hk::FX_Phaser, 0); P(hk::FX_Reverb, 1); P(hk::FX_Clip, 0); break;
        case 32: // Tape Warm Kick
            S("g_root", 31); S("pe_amt", 42); S("pe_time", 100); S("a_dec", 600); S("a_curve", -0.3f); S("o1_level", 0.85f); S("t_level", 0.15f);
            P(hk::FX_Sat, 2); P(hk::FX_Comp, 4); P(hk::FX_Clip, 3); break;
        default: break;
    }

    // ---- Tono marcado: EQ con picos ANTES de la distorsion (para que genere armonicos de la nota) y EQ de limpieza DESPUES
    if (idx >= 1)
    {
        static const int strong[] = { 1, 3, 4, 6, 9, 12, 13, 14, 15, 17, 24, 25, 26, 28, 29, 30 };
        bool isStrong = false; for (int k : strong) isStrong |= (k == idx);
        const float root = *apvts.getRawParameterValue("g_root");
        const float f0 = 440.f * std::exp2((root - 69.f) / 12.f);
        const float g1 = isStrong ? 6.f : 4.5f, g2 = isStrong ? 5.f : 3.f, g3 = isStrong ? 3.5f : 1.5f;
        auto isDist = [](int t) { return t == hk::FX_Dist || t == hk::FX_MbDist || t == hk::FX_Sat || t == hk::FX_Clip || t == hk::FX_Layer || t == hk::FX_Decim || t == hk::FX_Crush; };
        auto snap = fx.snapshot();
        int firstD = -1, lastD = -1;
        for (int i = 0; i < (int) snap.size(); ++i) if (isDist(snap[(size_t) i]->type)) { if (firstD < 0) firstD = i; lastD = i; }
        if (firstD >= 0)
        {
            auto pre = fx.add(hk::FX_EQ, firstD);
            pre->set(8, f0);       pre->set(9, g1);  pre->set(10, 1.2f);     // pico en la fundamental
            pre->set(14, f0 * 3.f); pre->set(15, g2); pre->set(16, 1.5f);    // 3er armonico: carne que la distorsion va a "morder"
            pre->set(20, f0 * 5.f); pre->set(21, g3); pre->set(22, 1.8f);    // 5o armonico: borde
            pre->set(48, -3.f);                                              // compensa la subida de nivel
            const bool endsInClip = snap[(size_t) lastD]->type == hk::FX_Clip;   // si termina en Clipper, el EQ va justo ANTES para no pasarse del techo
            auto post = fx.add(hk::FX_EQ, endsInClip ? lastD + 1 : lastD + 2);
            post->set(1, 3.f); post->set(2, 28.f); post->set(4, 0.71f);       // paso alto 28 Hz (quita DC / subgrave inutil)
            post->set(20, 380.f); post->set(21, -3.f); post->set(22, 1.0f);   // limpia el barro tras la distorsion
        }
    }

    if (idx >= 1) levelMatchPreset();
}

juce::File HardKickProcessor::presetsRoot()
{
    auto d = hk::dataDir().getChildFile("Presets");
    d.createDirectory();
    return d;
}
HardKickProcessor::PresetInfo HardKickProcessor::readPresetInfo(const juce::File& f)
{
    PresetInfo pi;
    juce::MemoryBlock mb;
    if (!f.loadFileAsData(mb)) return pi;
    if (auto xml = getXmlFromBinary(mb.getData(), (int) mb.getSize()))
        if (auto* e = xml->getChildByName("EXTRA"))
        {
            pi.desc = e->getStringAttribute("desc"); pi.note = e->getStringAttribute("pnote"); pi.bpm = e->getStringAttribute("bpm");
        }
    return pi;
}
void HardKickProcessor::levelMatchPreset()
{
    setParamReal("m_gain", 0.f);   // medir siempre desde 0 dB (las variantes parten de un preset ya nivelado)
    // Igualar volumen entre presets: cambiar de preset no debe dar saltos de nivel (hasta 15 dB antes).
    {
        ExportOptions o; o.useLast = false; o.lengthSec = 0.8f; o.holdMs = 400.f; o.removeDc = true; juce::AudioBuffer<float> b; int total = 0;
        if (renderKickBuffer(o, b, total))
        {
            const int n = std::min(total, (int) (0.35 * sr)); double e = 0.0; float pk = 0.f;
            for (int c = 0; c < 2; ++c)
            {
                const float* d = b.getReadPointer(c);
                for (int i = 0; i < n; ++i) e += (double) d[i] * d[i];
                for (int i = 0; i < total; ++i) pk = std::max(pk, std::abs(d[i]));
            }
            const float rmsDb = juce::Decibels::gainToDecibels((float) std::sqrt(e / (2.0 * std::max(1, n))));
            const float pkDb = juce::Decibels::gainToDecibels(pk);
            if (rmsDb > -80.f && pkDb > -80.f)
            {
                const float want = -14.f - rmsDb;              // objetivo: RMS de los primeros 350 ms = -14 dBFS
                const float cap = -1.0f - pkDb;                // nunca pasar de -1 dBFS de pico
                setParamReal("m_gain", juce::jlimit(-24.f, 12.f, std::min(want, cap)));
            }
        }
    }
}

juce::String HardKickProcessor::factoryPresetDesc(int idx)
{
    if (idx >= kNumBasePresets && idx < kNumBasePresets + (int) std::size(kPresetVariants)) return kPresetVariants[idx - kNumBasePresets].desc;
    switch (idx)
    {
        case 0: return "Roland TR-909 style kick: sine body with a fast pitch drop. Only Osc 1 is on, a clean starting point: add layers, distortion and FX.";
        case 1: return "Classic raw hardstyle kick. Tight punch, mid-long body.";
        case 2: return "Euphoric kick with a long melodic tail. Tune the root to your track key.";
        case 3: return "Short gated punch for fast, aggressive sections.";
        case 4: return "Rawstyle kick with screech layer and heavy distortion.";
        case 5: return "Long harmonic tail, great for reverse-bass rhythm. Needs space in the mix.";
        case 6: return "Asymmetric distortion crunch, lots of upper harmonics.";
        case 7: return "Kick with a curve-controlled reverb punch (only the start gets the reverb).";
        case 8: return "Snappy punch shaped by the shaper FX.";
        case 9: return "Lo-fi crunchy kick, bit-reduced character.";
        case 10: return "Melodic drop kick with a tonal tail. Works best on the root note of the drop.";
        case 11: return "Old-school 2010 hardstyle kick, short and hard.";
        case 12: return "Kick for reverse-bass style tracks, with a reversed swell tail.";
        case 13: return "French-style short and very distorted kick for fast, hard sections.";
        case 14: return "Hardcore gabber kick with a long distorted body.";
        case 15: return "Industrial kick with bit-crushed grit for uptempo.";
        case 16: return "Euphoric kick with a wide, chroma-coloured tail.";
        case 17: return "Rawstyle kick with a vocal growl formant.";
        case 18: return "Very long sub boom for intros and breakdowns.";
        case 19: return "Clean, tight and punchy kick without much distortion.";
        case 20: return "Kick body with a strong click layer on top.";
        case 21: return "Kick with built-in sidechain pumping.";
        case 22: return "Wide euphoric kick with colour and reverb punch.";
        case 23: return "Distorted kick thickened by a chorus.";
        case 24: return "Screech kick with a pitch dive layer.";
        case 25: return "Raw kick tilted towards the highs for more bite.";
        case 26: return "90s gabber style kick with decimator crunch.";
        case 27: return "Dark, rumbling kick with a harmonic tail.";
        case 28: return "Kick with a metallic ring-modulated layer.";
        case 29: return "Short gated raw kick, very tight.";
        case 30: return "Modern raw kick with scooped mids and multiband distortion.";
        case 31: return "Atmospheric kick with phaser and a big reverb.";
        case 32: return "Warm tape-saturated kick, glued and smooth.";
    }
    return {};
}
bool HardKickProcessor::savePreset(const juce::File& f)
{
    juce::MemoryBlock mb; getStateInformation(mb);
    return f.replaceWithData(mb.getData(), mb.getSize());
}
bool HardKickProcessor::loadPreset(const juce::File& f)
{
    juce::MemoryBlock mb;
    if (!f.loadFileAsData(mb)) return false;
    setStateInformation(mb.getData(), (int) mb.getSize());
    presetName = f.getFileNameWithoutExtension();
    auto par = f.getParentDirectory();
    presetInfo.folder = (par == presetsRoot()) ? juce::String() : par.getFileName();
    return true;
}


// ====================================================================== historial deshacer / rehacer
void HardKickProcessor::historyTick()
{
    juce::MemoryBlock now; getStateInformation(now);
    if (!hInit) { hCur = now; hInit = true; return; }
    if (now.getSize() == hCur.getSize() && std::memcmp(now.getData(), hCur.getData(), now.getSize()) == 0) return;
    hPast.push_back(hCur); if (hPast.size() > 80) hPast.erase(hPast.begin());
    hFuture.clear(); hCur = now;
}
bool HardKickProcessor::undo()
{
    historyTick();
    if (hPast.empty()) return false;
    hFuture.push_back(hCur); hCur = hPast.back(); hPast.pop_back();
    setStateInformation(hCur.getData(), (int) hCur.getSize());
    juce::MemoryBlock norm; getStateInformation(norm); hCur = norm;
    return true;
}
bool HardKickProcessor::redo()
{
    historyTick();
    if (hFuture.empty()) return false;
    hPast.push_back(hCur); hCur = hFuture.back(); hFuture.pop_back();
    setStateInformation(hCur.getData(), (int) hCur.getSize());
    juce::MemoryBlock norm; getStateInformation(norm); hCur = norm;
    return true;
}

// ====================================================================== asistente de kick
juce::StringArray HardKickProcessor::wizardStyles()
{ return { "Raw Hardstyle", "Euphoric", "Rawstyle Screech", "Hardcore / Gabber", "Frenchcore", "Uptempo Industrial", "Reverse Bass", "Clean Modern" }; }

void HardKickProcessor::applyWizard(int style, int punch, int dirt, int tail, int pitchClass)
{
    static const char* base[] = { "Raw Hardstyle Kick", "Euphoric Kick", "Rawstyle Screech Kick", "Hardcore Gabber", "Frenchcore Distorted", "Uptempo Industrial", "Reverse Bass Kick", "Clean Tight Kick" };
    const auto names = factoryPresetNames();
    const int idx = std::max(0, names.indexOf(base[juce::jlimit(0, 7, style)]));
    applyFactoryPreset(idx);
    presetName = "Wizard - " + wizardStyles()[juce::jlimit(0, 7, style)];
    presetInfo.folder = {};
    static const float tl[] = { 0.12f, 0.3f, 0.5f }, dr[] = { 4.f, 10.f, 17.f, 27.f }, dc[] = { 280.f, 480.f, 800.f, 1400.f };
    setParamReal("t_level", tl[juce::jlimit(0, 2, punch)]);
    setParamReal("a_dec", dc[juce::jlimit(0, 3, tail)]);
    bool done = false;
    for (auto& u : fx.snapshot()) if (u->type == hk::FX_Dist && !done) { u->set(1, dr[juce::jlimit(0, 3, dirt)]); done = true; }
    if (!done && dirt > 0) { auto u = fx.add(hk::FX_Dist, 0); u->set(1, dr[juce::jlimit(0, 3, dirt)]); }
    pitchClass = juce::jlimit(0, 11, pitchClass);
    setParamReal("g_root", (float) (28 + ((pitchClass - 4 + 12) % 12)));
    setParamReal("g_tune", 0.f);
    tuneToNote(pitchClass);
}

// ====================================================================== comparador A/B
void HardKickProcessor::abSelect(int slot)
{
    slot = juce::jlimit(0, 1, slot);
    if (slot == abCur) return;
    historyTick();
    juce::MemoryBlock now; getStateInformation(now);
    abSlot[abCur] = now; abCur = slot;
    if (abSlot[slot].getSize() == 0) abSlot[slot] = now;
    else setStateInformation(abSlot[slot].getData(), (int) abSlot[slot].getSize());
    historyTick();
}
void HardKickProcessor::abCopyToOther() { juce::MemoryBlock now; getStateInformation(now); abSlot[1 - abCur] = now; }

// ====================================================================== afinador
float HardKickProcessor::tuneToNote(int pitchClass)
{
    float lastErr = 9999.f;
    for (int pass = 0; pass < 3; ++pass)
    {
        const auto a = analyseKick();
        if (!a.valid || a.f0 < 10.f) return 9999.f;
        const double midi = 69.0 + 12.0 * std::log2((double) a.f0 / 440.0);
        double target = std::round(midi);
        if (pitchClass >= 0) target = std::round((midi - pitchClass) / 12.0) * 12.0 + pitchClass;
        const double diff = target - midi;
        lastErr = (float) (-diff * 100.0);
        if (std::abs(diff) < 0.02) break;
        const float cur = *apvts.getRawParameterValue("g_tune");
        setParamReal("g_tune", juce::jlimit(-24.f, 24.f, cur + (float) diff));
    }
    return lastErr;
}

// ====================================================================== dado por zona
juce::StringArray HardKickProcessor::zoneIds() { return { "o1_", "o2_", "o3_", "n_", "t_", "s_", "f1_", "f2_", "pe_", "a_", "fx" }; }

void HardKickProcessor::randomizeZone(const juce::String& zone, float amount)
{
    static juce::Random rnd;
    amount = juce::jlimit(0.f, 1.f, amount);
    auto skip = [](const juce::String& id)
    { return id.endsWith("_on") || id.endsWith("_inv") || id.contains("_src") || id.contains("_dst") || id.endsWith("_rmode") || id.endsWith("_level") || id.endsWith("_mode") || id.endsWith("_delay"); };
    if (zone == "fx")
    {
        for (auto& u : fx.snapshot())
        {
            const auto& ps = hk::fxParams(u->type);
            for (int i = 0; i < (int) ps.size(); ++i)
            {
                const auto& pi = ps[(size_t) i];
                if (pi.kind != 0 || u->assign[i].load() != 0) continue;
                const juce::String nm = pi.name.toLowerCase();
                if (nm.contains("output") || nm.contains("gain") || nm.contains("mix") || nm.contains("volume") || nm.contains("level")) continue;
                const float span = pi.mx - pi.mn; if (span <= 0.f) continue;
                const float v = (u->get(i) - pi.mn) / span;
                u->set(i, pi.mn + juce::jlimit(0.f, 1.f, v + (rnd.nextFloat() * 2.f - 1.f) * amount * 0.5f) * span);
            }
        }
        return;
    }
    for (auto* par : getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*>(par))
        {
            const juce::String id = rp->getParameterID();
            if (!id.startsWith(zone) || skip(id)) continue;
            if (dynamic_cast<juce::AudioParameterBool*>(rp) != nullptr) continue;
            if (dynamic_cast<juce::AudioParameterChoice*>(rp) != nullptr || dynamic_cast<juce::AudioParameterInt*>(rp) != nullptr)
            { if (rnd.nextFloat() < amount * 0.35f) rp->setValueNotifyingHost(rnd.nextFloat()); continue; }
            rp->setValueNotifyingHost(juce::jlimit(0.f, 1.f, rp->getValue() + (rnd.nextFloat() * 2.f - 1.f) * amount * 0.5f));
        }
}

// ====================================================================== estado
void HardKickProcessor::getStateInformation(juce::MemoryBlock& dest)
{
    // con "FX OFF" activo, el estado se guarda con los bypass originales
    struct CmpGuard
    {
        HardKickProcessor& p; bool act = false; std::vector<std::pair<std::shared_ptr<hk::FxUnit>, bool>> s;
        explicit CmpGuard(HardKickProcessor& pp) : p(pp) { if (p.fxCompare.load()) { act = true; s = p.savedBypass; for (auto& e : s) e.first->bypass.store(e.second); } }
        ~CmpGuard() { if (act) for (auto& e : s) e.first->bypass.store(true); }
    } cmpGuard(*this);
    auto root = apvts.copyState();
    juce::ValueTree extra("EXTRA");
    extra.setProperty("pitch", shared.pitchCurve.toString(), nullptr);
    for (int l = 0; l < hk::kNumLfo; ++l) extra.setProperty("lfo" + juce::String(l), shared.lfoCurve[l].toString(), nullptr);
    for (int i = 0; i < 4; ++i) extra.setProperty("sample" + juce::String(i), shared.samplePath[i], nullptr);
    for (int i = 0; i < 3; ++i) { extra.setProperty("wt" + juce::String(i), shared.wtPath[i], nullptr); extra.setProperty("harm" + juce::String(i), shared.harmToString(i), nullptr); }
    extra.setProperty("preset", presetName, nullptr);
    for (int i = 0; i < 4; ++i) extra.setProperty("mn" + juce::String(i), macroNames[i], nullptr);
    for (int i = 0; i < 3; ++i) extra.setProperty("osn" + juce::String(i), oscName[i], nullptr);
    extra.setProperty("desc", presetInfo.desc, nullptr); extra.setProperty("pnote", presetInfo.note, nullptr);
    extra.setProperty("bpm", presetInfo.bpm, nullptr); extra.setProperty("folder", presetInfo.folder, nullptr);
    root.appendChild(extra, nullptr);
    root.appendChild(fx.toValueTree(), nullptr);
    if (auto xml = root.createXml()) copyXmlToBinary(*xml, dest);
}

void HardKickProcessor::setStateInformation(const void* data, int size)
{
    if (fxCompare.load()) { fxCompare.store(false); savedBypass.clear(); compareGain.store(1.f); }
    std::unique_ptr<juce::XmlElement> xml(getXmlFromBinary(data, size));
    if (xml == nullptr || !xml->hasTagName(apvts.state.getType())) return;
    auto vt = juce::ValueTree::fromXml(*xml);
    auto extra = vt.getChildWithName("EXTRA");
    auto fxt = vt.getChildWithName("FXCHAIN");
    vt.removeChild(extra, nullptr);
    vt.removeChild(fxt, nullptr);
    apvts.replaceState(vt);

    if (extra.isValid())
    {
        shared.pitchCurve.fromString(extra.getProperty("pitch").toString());
        for (int l = 0; l < hk::kNumLfo; ++l) shared.lfoCurve[l].fromString(extra.getProperty("lfo" + juce::String(l)).toString());
        for (int i = 0; i < 4; ++i)
        {
            const juce::String path = extra.getProperty("sample" + juce::String(i)).toString();
            if (path.isNotEmpty()) loadSample(i, juce::File(path)); else clearSample(i);
        }
        for (int i = 0; i < 3; ++i)
        {
            shared.harmFromString(i, extra.getProperty("harm" + juce::String(i)).toString());
            const juce::String path = extra.getProperty("wt" + juce::String(i)).toString();
            if (path.startsWith("draw:")) shared.setDrawn(i, hk::Shared::parseDrawn(path)); else if (path.startsWith("builtin:")) loadBuiltinWave(i, path.fromFirstOccurrenceOf(":", false, false).getIntValue()); else if (path.isNotEmpty()) loadWavetable(i, juce::File(path)); else clearWavetable(i);
        }
        presetName = extra.getProperty("preset", "909 Kick (Init)").toString();
        for (int i = 0; i < 3; ++i) oscName[i] = extra.getProperty("osn" + juce::String(i)).toString().substring(0, 14);
        namesChanged.sendChangeMessage();
        for (int i = 0; i < 4; ++i) { auto n = extra.getProperty("mn" + juce::String(i)).toString(); macroNames[i] = n.isEmpty() ? "Macro " + juce::String(i + 1) : n; }
        presetInfo = { extra.getProperty("desc").toString(), extra.getProperty("pnote").toString(), extra.getProperty("bpm").toString(), extra.getProperty("folder").toString() };
    }
    if (fxt.isValid()) fx.fromValueTree(fxt); else fx.clear();
}

// ====================================================================== export offline
int HardKickProcessor::assignMod(int src, int dst, float amt)
{
    if (src <= 0 || dst <= 0) return -1;
    auto rawv = [this](const juce::String& id) { return (float) *apvts.getRawParameterValue(id); };
    int slot = -1;
    for (int i = 0; i < hk::kNumMod && slot < 0; ++i)
        if ((int) rawv("mm" + juce::String(i + 1) + "_src") == src && (int) rawv("mm" + juce::String(i + 1) + "_dst") == dst) slot = i;
    if (slot < 0)
        for (int i = 0; i < hk::kNumMod && slot < 0; ++i)
            if ((int) rawv("mm" + juce::String(i + 1) + "_src") == 0 || (int) rawv("mm" + juce::String(i + 1) + "_dst") == 0) slot = i;
    if (slot < 0) return -1;
    if (hk::lfoIndexOfSrc(src) >= 0) setLfoVisible(hk::lfoIndexOfSrc(src), true);
    const juce::String b = "mm" + juce::String(slot + 1) + "_";
    setParamReal(b + "src", (float) src); setParamReal(b + "dst", (float) dst);
    if (std::abs(rawv(b + "amt")) < 0.001f || (int) rawv(b + "src") != src) setParamReal(b + "amt", amt);
    return slot;
}

bool HardKickProcessor::lfoVisible(int l) const
{
    if (l < 0 || l >= hk::kNumLfo) return false;
    const char* id = l < 16 ? "lfo_vis" : "lfo_vis2";
    if (((int) *apvts.getRawParameterValue(id) >> (l % 16)) & 1) return true;
    for (int i = 0; i < hk::kNumMod; ++i)
        if ((int) *apvts.getRawParameterValue("mm" + juce::String(i + 1) + "_src") == hk::lfoSrc(l) && (int) *apvts.getRawParameterValue("mm" + juce::String(i + 1) + "_dst") > 0) return true;
    return false;
}
void HardKickProcessor::setLfoVisible(int l, bool on)
{
    if (l < 0 || l >= hk::kNumLfo) return;
    const char* id = l < 16 ? "lfo_vis" : "lfo_vis2";
    int m = (int) *apvts.getRawParameterValue(id);
    m = on ? (m | (1 << (l % 16))) : (m & ~(1 << (l % 16)));
    setParamReal(id, (float) m);
    if (!on)
        for (int i = 0; i < hk::kNumMod; ++i)
            if ((int) *apvts.getRawParameterValue("mm" + juce::String(i + 1) + "_src") == hk::lfoSrc(l)) removeMod(i);
}

void HardKickProcessor::removeMod(int slot)
{
    if (slot < 0 || slot >= hk::kNumMod) return;
    const juce::String b = "mm" + juce::String(slot + 1) + "_";
    setParamReal(b + "src", 0.f); setParamReal(b + "dst", 0.f); setParamReal(b + "amt", 0.f);
}

bool HardKickProcessor::renderKickBuffer(const ExportOptions& o, juce::AudioBuffer<float>& out, int& total)
{
    if (!o.hq) return renderKickCore(o, out, total, false);
    if (!prepared) prepareToPlay(sr, 512);
    const double sr0 = sr; const int mb = maxBlock;
    suspendProcessing(true);
    prepareToPlay(sr0 * 2.0, mb);   // todo el motor y los FX se reconfiguran a 2x
    juce::AudioBuffer<float> big; int tot2 = 0;
    const bool ok = renderKickCore(o, big, tot2, true);
    prepareToPlay(sr0, mb); doReset(); noteSamples = (juce::int64) 1 << 40;
    suspendProcessing(false);
    if (!ok) return false;
    // diezmado 2:1 con FIR de fase lineal (sinc con ventana Blackman, 255 puntos, corte 0.45 * sr0)
    constexpr int taps = 255, half = taps / 2; static std::vector<float> h;
    if (h.empty())
    {
        h.resize(taps); double sum = 0; const double fc = 0.45 / 2.0;   // ciclos/muestra a 2x
        for (int i = 0; i < taps; ++i)
        {
            const double n = i - half, w = 0.42 - 0.5 * std::cos(2.0 * juce::MathConstants<double>::pi * i / (taps - 1)) + 0.08 * std::cos(4.0 * juce::MathConstants<double>::pi * i / (taps - 1));
            const double s = n == 0 ? 2.0 * fc : std::sin(2.0 * juce::MathConstants<double>::pi * fc * n) / (juce::MathConstants<double>::pi * n);
            h[(size_t) i] = (float) (s * w); sum += h[(size_t) i];
        }
        for (auto& v : h) v = (float) (v / sum);
    }
    total = std::max(1, tot2 / 2);
    out.setSize(2, total); out.clear();
    for (int c = 0; c < 2; ++c)
    {
        const float* in = big.getReadPointer(c); float* d = out.getWritePointer(c);
        for (int i = 0; i < total; ++i)
        {
            const int centre = i * 2; float acc = 0.f;
            for (int k = 0; k < taps; ++k) { const int idx = centre + k - half; if (idx >= 0 && idx < tot2) acc += h[(size_t) k] * in[idx]; }
            d[i] = acc;
        }
    }
    return true;
}

bool HardKickProcessor::renderKickCore(const ExportOptions& o, juce::AudioBuffer<float>& out, int& total, bool keepSuspended)
{
    const bool useLast = o.useLast && o.note < 0 && lastNote.load() >= 0;
    const int note = o.note >= 0 ? o.note : useLast ? lastNote.load() : (int) *apvts.getRawParameterValue("g_root");
    const float noteVel = useLast ? juce::jlimit(0.05f, 1.f, lastVel.load()) : 1.f;
    const bool autoLen = o.lengthSec <= 0.f;
    const int maxTotal = (int) ((autoLen ? o.maxSec : o.lengthSec) * (float) sr);
    if (maxTotal <= 0) return false;
    if (!prepared) prepareToPlay(sr, 512);   // p.ej. Standalone sin dispositivo de audio
    suspendProcessing(true);
    doReset();
    out.setSize(2, maxTotal); out.clear();
    int pos = 0, silentRun = 0, lastLoud = 0;
    const int holdAt = (int) (o.holdMs * 0.001f * (float) sr);
    bool noteOn = false, noteOffDone = false;
    while (pos < maxTotal)
    {
        const int c = std::min(256, maxTotal - pos);
        if (!noteOn) { engine.noteOn(note, noteVel); fxCtx.note = note; noteSamples = 0; noteOn = true; }
        if (!noteOffDone && pos >= holdAt) { engine.noteOff(note); noteOffDone = true; }
        float* L = out.getWritePointer(0) + pos;
        float* R = out.getWritePointer(1) + pos;
        const int sMask = fx.splitMask();
        const bool useStems = sMask != 0 && c <= stemCap;
        engine.setSplitMask(useStems ? sMask : 0);
        float* sL[7]; float* sR[7]; stemPtrs(0, useStems, sL, sR);
        engine.render(L, R, c, useStems ? sL : nullptr, useStems ? sR : nullptr);
        renderBlock(L, R, c, false, useStems ? sL : nullptr, useStems ? sR : nullptr);
        float pk = 0.f; for (int i = 0; i < c; ++i) pk = std::max(pk, std::max(std::abs(L[i]), std::abs(R[i])));
        if (pk > 3.0e-4f) { silentRun = 0; lastLoud = pos + c; } else silentRun += c;
        pos += c;
        if (autoLen && noteOffDone && silentRun > (int) (0.3 * sr)) break;
    }
    doReset();
    noteSamples = (juce::int64) 1 << 40;
    if (!keepSuspended) suspendProcessing(false);

    total = autoLen ? std::min(pos, lastLoud + (int) (0.03 * sr)) : maxTotal;
    total = std::max(total, (int) (0.05 * sr));
    if (o.removeDc)
        for (int c = 0; c < 2; ++c)
        {
            float* d = out.getWritePointer(c); float x1 = 0.f, y1 = 0.f; const float rr = 1.f - 6.2831853f * 8.f / (float) sr;
            for (int i = 0; i < total; ++i) { const float x = d[i]; const float y = x - x1 + rr * y1; x1 = x; y1 = y; d[i] = y; }
        }
    if (o.fadeMs > 0.f)
    {
        const int fade = std::min(total, std::max(8, (int) (o.fadeMs * 0.001f * (float) sr)));
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < fade; ++i) out.getWritePointer(c)[total - 1 - i] *= (float) i / (float) fade;
    }
    return true;
}

float HardKickProcessor::setFxCompare(bool on)
{
    if (on == fxCompare.load()) return juce::Decibels::gainToDecibels(compareGain.load());
    auto rms = [this]
    {
        ExportOptions o; o.useLast = false; o.lengthSec = 0.8f; o.holdMs = 400.f; o.removeDc = false; juce::AudioBuffer<float> b; int total = 0;
        if (!renderKickBuffer(o, b, total)) return 0.0;
        double e = 0; for (int c = 0; c < 2; ++c) { const float* d = b.getReadPointer(c); for (int i = 0; i < total; ++i) e += (double) d[i] * d[i]; }
        return std::sqrt(e / (2.0 * std::max(1, total)));
    };
    if (on)
    {
        compareGain.store(1.f); const double withFx = rms();
        savedBypass.clear();
        for (auto& u : fx.snapshot()) { savedBypass.push_back({ u, u->bypass.load() }); u->bypass.store(true); }
        const double dry = rms();
        compareGain.store(dry > 1.0e-6 && withFx > 1.0e-6 ? (float) juce::jlimit(0.06, 16.0, withFx / dry) : 1.f);
        fxCompare.store(true);
    }
    else
    {
        fxCompare.store(false);
        for (auto& pr : savedBypass) pr.first->bypass.store(pr.second);
        savedBypass.clear(); compareGain.store(1.f);
    }
    return juce::Decibels::gainToDecibels(compareGain.load());
}

HardKickProcessor::ExportResult HardKickProcessor::exportKick(const juce::File& file, const ExportOptions& o)
{
    if (fxCompare.load()) setFxCompare(false);   // el export siempre lleva los efectos
    ExportResult res;
    juce::AudioBuffer<float> out; int total = 0;
    if (!renderKickBuffer(o, out, total)) { res.error = "Invalid length"; return res; }
    float pk = out.getMagnitude(0, total);
    if (o.normalize && pk > 1.0e-6f) { out.applyGain(juce::Decibels::decibelsToGain(o.normDb) / pk); pk = out.getMagnitude(0, total); }
    else if (pk > 0.9999f) { out.applyGain(0.9999f / pk); pk = out.getMagnitude(0, total); }
    res.peakDb = juce::Decibels::gainToDecibels(pk, -100.f);
    res.seconds = (float) total / (float) sr;

    juce::AudioBuffer<float> mono(1, total);
    if (o.mono) { for (int i = 0; i < total; ++i) mono.setSample(0, i, 0.5f * (out.getSample(0, i) + out.getSample(1, i))); }
    juce::AudioBuffer<float>& src = o.mono ? mono : out;
    if (o.bits == 16)   // dither TPDF
    {
        juce::Random rnd(7);
        for (int c = 0; c < src.getNumChannels(); ++c)
            for (int i = 0; i < total; ++i) src.getWritePointer(c)[i] += (rnd.nextFloat() - rnd.nextFloat()) / 32768.f;
    }

    file.deleteFile();
    std::unique_ptr<juce::FileOutputStream> fos(file.createOutputStream());
    if (fos == nullptr) { res.error = "Could not create " + file.getFullPathName(); return res; }
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> w(wav.createWriterFor(fos.get(), sr, (unsigned) src.getNumChannels(), o.bits == 32 ? 32 : (o.bits == 16 ? 16 : 24), {}, 0));
    if (w == nullptr) { res.error = "Could not create the WAV writer"; return res; }
    fos.release();
    res.ok = w->writeFromAudioSampleBuffer(src, 0, total);
    if (!res.ok) res.error = "Write failed";
    return res;
}

void HardKickProcessor::regenerate(float amount)
{
    juce::MemoryBlock mb; getStateInformation(mb);
    regenStack.push_back(mb); if (regenStack.size() > 40) regenStack.erase(regenStack.begin());
    static juce::Random rnd;
    auto gauss = [&] { float s = 0.f; for (int i = 0; i < 4; ++i) s += rnd.nextFloat(); return (s - 2.f) * 1.7f; };
    auto mutate = [&](juce::RangedAudioParameter* p, float amt)
    { if (p != nullptr) p->setValueNotifyingHost(juce::jlimit(0.f, 1.f, p->getValue() + gauss() * amt)); };
    for (int o = 1; o <= hk::kNumOsc; ++o)
    {
        const juce::String s = "o" + juce::String(o) + "_";
        if (*apvts.getRawParameterValue(s + "on") < 0.5f || (int) *apvts.getRawParameterValue(s + "mode") != 0) continue;
        mutate(apvts.getParameter(s + "pos"), amount * 2.2f);
        for (const char* id : { "det", "blend", "w1a", "w2a", "spread" }) mutate(apvts.getParameter(s + id), amount * 1.2f);
        if (rnd.nextFloat() < amount * 1.5f)
        {
            static const int modes[] = { hk::W_Off, hk::W_FM, hk::W_BendP, hk::W_Sync, hk::W_Mirror, hk::W_Fold, hk::W_Twist, hk::W_Skew };
            const int slot = rnd.nextBool() ? 1 : 2;
            setParamReal(s + "w" + juce::String(slot) + "m", (float) modes[rnd.nextInt(8)]);
            if (*apvts.getRawParameterValue(s + "w" + juce::String(slot) + "m") > 0.5f && *apvts.getRawParameterValue(s + "w" + juce::String(slot) + "a") < 0.1f)
                setParamReal(s + "w" + juce::String(slot) + "a", 0.15f + rnd.nextFloat() * 0.35f);
        }
    }
    for (const char* id : { "pe_amt", "pe_time", "a_dec", "t_freq", "t_dec", "t_drive", "n_hp", "n_lp", "n_dec", "f1_cut", "f1_res", "f2_cut", "f2_res" })
        mutate(apvts.getParameter(id), amount * 0.8f);
    for (auto& u : fx.snapshot())
    {
        const auto& info = hk::fxParams(u->type);
        for (size_t i = 0; i < info.size() && i < (size_t) hk::kFxParams; ++i)
        {
            const auto& pi = info[i];
            if (pi.kind != 0 || u->type == hk::FX_EQ) continue;
            if (pi.name.containsIgnoreCase("gain") || pi.name.containsIgnoreCase("out") || pi.name.containsIgnoreCase("ceil") || pi.name.containsIgnoreCase("thresh")) continue;
            const float range = pi.mx - pi.mn; if (range <= 0.f) continue;
            u->set((int) i, juce::jlimit(pi.mn, pi.mx, u->get((int) i) + gauss() * amount * 0.7f * range));
        }
    }
    fx.revision.fetch_add(1);
}

bool HardKickProcessor::undoRegenerate()
{
    if (regenStack.empty()) return false;
    auto mb = regenStack.back(); regenStack.pop_back();
    setStateInformation(mb.getData(), (int) mb.getSize());
    return true;
}

// Analisis del kick: duracion, pico, LUFS (ITU-R BS.1770 con filtro K) y nota fundamental de la cola
HardKickProcessor::KickAnalysis HardKickProcessor::analyseKick()
{
    KickAnalysis a;
    ExportOptions o; o.useLast = false; o.lengthSec = 0.f; o.maxSec = 40.f; o.normalize = false; o.removeDc = false; o.fadeMs = 0.f;
    juce::AudioBuffer<float> buf; int total = 0;
    if (!renderKickBuffer(o, buf, total)) return a;
    const float pk = buf.getMagnitude(0, total);
    a.peakDb = juce::Decibels::gainToDecibels(pk, -100.f);
    if (pk < 1.0e-5f) return a;
    // duracion: ultimo instante por encima de -60 dB respecto al pico
    int last = 0; const float thr = pk * 0.001f;
    for (int i = total - 1; i >= 0; --i) if (std::max(std::abs(buf.getSample(0, i)), std::abs(buf.getSample(1, i))) > thr) { last = i; break; }
    a.seconds = (float) last / (float) sr;

    // LUFS
    {
        const double fs = sr;
        auto shelf = [&](double& b0, double& b1, double& b2, double& a1, double& a2)
        {
            const double f0 = 1681.974450955533, G = 3.999843853973347, Q = 0.7071752369554196;
            const double K = std::tan(juce::MathConstants<double>::pi * f0 / fs), Vh = std::pow(10.0, G / 20.0), Vb = std::pow(Vh, 0.4996667741545416);
            const double a0 = 1.0 + K / Q + K * K;
            b0 = (Vh + Vb * K / Q + K * K) / a0; b1 = 2.0 * (K * K - Vh) / a0; b2 = (Vh - Vb * K / Q + K * K) / a0; a1 = 2.0 * (K * K - 1.0) / a0; a2 = (1.0 - K / Q + K * K) / a0;
        };
        auto hp = [&](double& a1, double& a2)
        {
            const double f0 = 38.13547087602444, Q = 0.5003270373238773; const double K = std::tan(juce::MathConstants<double>::pi * f0 / fs);
            a1 = 2.0 * (K * K - 1.0) / (1.0 + K / Q + K * K); a2 = (1.0 - K / Q + K * K) / (1.0 + K / Q + K * K);
        };
        double sb0, sb1, sb2, sa1, sa2, ha1, ha2; shelf(sb0, sb1, sb2, sa1, sa2); hp(ha1, ha2);
        std::vector<double> e((size_t) total, 0.0);
        for (int c = 0; c < 2; ++c)
        {
            double z1 = 0, z2 = 0, h1 = 0, h2 = 0; const float* d = buf.getReadPointer(c);
            for (int i = 0; i < total; ++i)
            {
                const double x = d[i]; const double y = sb0 * x + z1; z1 = sb1 * x - sa1 * y + z2; z2 = sb2 * x - sa2 * y;
                const double w = y - ha1 * h1 - ha2 * h2; const double o2 = w - 2.0 * h1 + h2; h2 = h1; h1 = w;
                e[(size_t) i] += o2 * o2;
            }
        }
        const int blk = (int) (0.4 * fs), hop = (int) (0.1 * fs);
        std::vector<double> ms;
        for (int st = 0; st < std::max(1, total - 0); st += hop)
        {
            double sum = 0; for (int i = st; i < st + blk && i < total; ++i) sum += e[(size_t) i];
            ms.push_back(sum / (double) blk);
            if (st + blk >= total) break;
        }
        double mx = 0; for (double m : ms) mx = std::max(mx, m);
        a.lufsM = (float) (-0.691 + 10.0 * std::log10(std::max(1.0e-12, mx)));
        double acc = 0; int cnt = 0;
        for (double m : ms) if (-0.691 + 10.0 * std::log10(std::max(1.0e-12, m)) > -70.0) { acc += m; ++cnt; }
        a.lufsI = cnt > 0 ? (float) (-0.691 + 10.0 * std::log10(std::max(1.0e-12, acc / cnt))) : -100.f;
    }

    // nota fundamental: ventana del cuerpo (despues de la caida de pitch)
    {
        const float peMs = *apvts.getRawParameterValue("pe_time");
        int start = (int) ((std::max(60.f, peMs * 1.4f) * 0.001f) * (float) sr);
        const int win = (int) (0.18 * sr);
        if (start + win > last) start = std::max(0, last - win);
        const int N = 1 << 16; std::vector<float> fftBuf((size_t) N * 2, 0.f);
        const int len = std::min(win, total - start);
        for (int i = 0; i < len; ++i)
        {
            const float w = 0.5f - 0.5f * std::cos(6.2831853f * (float) i / (float) std::max(1, len - 1));
            fftBuf[(size_t) i] = 0.5f * (buf.getSample(0, start + i) + buf.getSample(1, start + i)) * w;
        }
        juce::dsp::FFT fft(16); fft.performFrequencyOnlyForwardTransform(fftBuf.data());
        const float binHz = (float) sr / (float) N;
        const int lo = (int) (25.f / binHz), hi = (int) (400.f / binHz);
        int pkBin = lo; float pv = 0.f;
        for (int i = lo; i < hi; ++i) if (fftBuf[(size_t) i] > pv) { pv = fftBuf[(size_t) i]; pkBin = i; }
        if (pv > 0.f)
        {
            const float y0 = fftBuf[(size_t) pkBin - 1], y1 = fftBuf[(size_t) pkBin], y2 = fftBuf[(size_t) pkBin + 1];
            const float den = y0 - 2.f * y1 + y2; const float off = std::abs(den) > 1.0e-9f ? 0.5f * (y0 - y2) / den : 0.f;
            a.f0 = ((float) pkBin + off) * binHz;
            const float midi = 69.f + 12.f * std::log2(a.f0 / 440.f); const int n = (int) std::lround(midi);
            a.cents = (midi - (float) n) * 100.f;
            static const char* nn[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
            a.note = juce::String(nn[((n % 12) + 12) % 12]) + juce::String(n / 12 - 1);
        }
    }
    a.valid = true;
    return a;
}

bool HardKickProcessor::exportKick(const juce::File& file, float seconds, int note)
{
    ExportOptions o; o.lengthSec = seconds; o.note = note; o.holdMs = seconds * 1000.f; o.normalize = false;
    return exportKick(file, o).ok;
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new HardKickProcessor(); }
