#include "PluginProcessor.h"
#include <cstdlib>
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
    if (juce::MessageManager::getInstanceWithoutCreating() != nullptr) shadowTimer.start(&fx);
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
    engine.reset(); fx.reset(); limiter.reset();
    master.gainDb = mGain(); master.pan = mPan(); master.width = mWidth(); master.midDb = mMid(); master.sideDb = mSide(); master.monoBelow = mMono();   // los suavizados arrancan YA en el valor nuevo (sin rampa de ganancia al cambiar de preset)
    master.reset();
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

    // bloqueador de DC (~0,5 Hz: no inclina las ondas cuadradas graves del kick; la distorsión asimétrica ya quita su DC dentro del propio efecto)
    const float dcR = 1.f - 6.2831853f * 0.5f / (float) sr;
    for (int i = 0; i < n; ++i)
    {
        const float xl = L[i], xr = R[i];
        dcY[0] = xl - dcX[0] + dcR * dcY[0]; dcX[0] = xl; L[i] = dcY[0];
        dcY[1] = xr - dcX[1] + dcR * dcY[1]; dcX[1] = xr; R[i] = dcY[1];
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
        if (writeScope && capRestart.exchange(false)) { capPos = 0; capSilent = 0; capRec = true; capHeard = false; capLen.store(0); capDone.store(false); capGen.fetch_add(1); }
        if (writeScope && capRec)
        {
            const float m = 0.5f * (L[i] + R[i]); capMid[(size_t) capPos] = m; capSide[(size_t) capPos] = 0.5f * (L[i] - R[i]); ++capPos;
            if (std::abs(m) > 3.0e-4f) { capSilent = 0; capHeard = true; } else ++capSilent;
            if (capPos >= kCap || (capHeard && capSilent > (int) (0.3 * sr)) || (!capHeard && capPos > (int) (1.0 * sr)))
            {   // fin del kick: silencio de 0,3 s (se recorta) o limite de memoria
                capRec = false; capLen.store(std::max(256, capPos - (capHeard ? capSilent : 0)), std::memory_order_release); capDone.store(true, std::memory_order_release);
            }
        }
        if (writeScope) { scope[(size_t) p].store(0.5f * (L[i] + R[i]), std::memory_order_relaxed); scopeSide[(size_t) p].store(0.5f * (L[i] - R[i]), std::memory_order_relaxed); p = (p + 1) % kScopeSize; }
    }
    if (writeScope && capRec) capLen.store(capPos, std::memory_order_release);   // progreso (la vista lo muestra mientras graba)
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
        if (msg.isNoteOn()) { capRestart.store(true); lastNote.store(msg.getNoteNumber()); lastVel.store(msg.getFloatVelocity()); engine.noteOn(msg.getNoteNumber(), msg.getFloatVelocity()); fxCtx.note = effNote(msg.getNoteNumber()); noteSamples = -(juce::int64) evPos; }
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
void HardKickProcessor::audibleOsc(int o)
{
    if (o < 0 || o > 2) return;
    const juce::String id = "o" + juce::String(o + 1) + "_level";
    if (apvts.getRawParameterValue(id)->load() < 0.05f) setParamReal(id.toRawUTF8(), 0.7f);
}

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
    constexpr int kNumBasePresets = 34;
    // Presets que se ofrecen al usuario (ids internos). El resto de la tabla queda sin ofrecer: eran duplicados (variantes de afinacion/duracion casi identicas),
    // sonidos demasiado cuadrados/planos o efectos que no son un kick. La seleccion se hizo midiendo cada preset (diagnostico HK_PRESETQ).
    constexpr int kPublicPresets[] = { 0, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60, 61, 62 };   // 0 = Init; 34-49 = presets con estructura "cabeza + cuerpo" (ver applyHeadBody)
}

static juce::StringArray allPresetNames()
{
    juce::StringArray a { "909 Kick (Init)", "Raw Hardstyle Kick", "Euphoric Kick", "Gated Punch Kick", "Rawstyle Screech Kick", "Long Tail Harmonic Kick", "Asym Crunch Kick", "Hybrid Reverb Kick", "Punch Shaper Kick", "Lo-Fi Crunch Kick", "Melodic Drop Kick", "Old School 2010 Kick", "Reverse Bass Kick",
             "Frenchcore Distorted", "Hardcore Gabber", "Uptempo Industrial", "Euphoric Wide Lead Tail", "Rawstyle Growl", "Sub Boom Intro", "Clean Tight Kick", "Hybrid Click Layer", "Bouncy Pumping Kick", "Wide Euphoric", "Distorted Chorus Kick", "Pitch Dive Screech", "Bright Tilt Raw", "Old School Gabber 90s", "Dark Rumble Kick", "Ring Metal Kick", "Short Gated Raw", "Modern Raw Mid Scoop", "Phased Atmosphere Kick", "Tape Warm Kick", "Clipped Raw Kick",
             "Rawstyle Reference Tail", "Rawstyle Screech Sweep", "Rawstyle Growl Head", "Euphoric Punch Drop", "Euphoric Lead Tail", "Hardcore Gabber Slam", "Frenchcore Crusher", "Uptempo Industrial Clang",
             "Gated Rawstyle Chop", "Hybrid Reverb Raw", "Old School Hardstyle", "Modern Raw Mid Scoop", "Asym Crunch Raw", "Clean Tight Punch", "Long Tail Harmonic", "Punch Shaper Raw",
             "Raw Reverb Tail", "Raw Classic", "Generic Hard Gated", "Short Punch", "Epic Long Tail", "Kortex Chop", "Rumble Sub", "Wide Even Punch", "Noise Head", "Euphoric Long", "Color Kick (Chroma)", "Zaag", "Chord Tail (F Major)" };
    return a;
}

juce::StringArray HardKickProcessor::factoryPresetNames()
{
    static const auto all = allPresetNames();
    juce::StringArray a; for (int id : kPublicPresets) a.add(all[id]);
    return a;
}


namespace
{
    // Ajuste hacia el caracter del kick de referencia del usuario (distorsion, movimiento de la envolvente y del pitch). Valores obtenidos con el ajustador
    // automatico de las pruebas (HK_REFINE): cada preset "duro" se acerco lo posible al kick de referencia SIN cambiar su identidad (rangos acotados;
    // el chasquido/transient no se toca). FXP(unidad, parametro, valor) = parametro del efecto en esa posicion de la cadena final.
    const bool kReferenceRefine = std::getenv("HK_NOREFINE") == nullptr;   // (las pruebas lo desactivan para re-ajustar desde los valores originales)
    void applyReferenceRefine(HardKickProcessor& pr, int idx)
    {
        if (!kReferenceRefine) return;
        auto S = [&pr](const char* id, float v) { pr.setParamReal(id, v); };
        auto snap = pr.fx.snapshot();
        auto FXP = [&snap](int u, int p, float v) { if (u >= 0 && u < (int) snap.size()) snap[(size_t) u]->set(p, v); };
        switch (idx)
        {
        case 1: S("a_curve", -0.2f); S("pe_time", 90.0f); S("pe_amt", 47.01f); S("t_level", 0.3404f); S("o2_level", 0.48f); FXP(0, 9, 6.443f); FXP(0, 15, 6.066f); FXP(1, 1, 24.4f); FXP(4, 21, -4.0f); FXP(5, 0, 24.0f); FXP(5, 2, 0.0f); break;
        case 3: S("a_curve", -0.45f); S("a_dec", 349.3f); S("pe_time", 72.08f); S("pe_amt", 63.78f); S("t_level", 0.5179f); S("n_level", 0.1891f); FXP(0, 9, 6.178f); FXP(0, 15, 10.84f); FXP(1, 1, 19.4f); FXP(3, 21, -0.2466f); FXP(4, 0, 24.0f); FXP(4, 2, 0.0f); break;
        case 4: S("a_curve", -0.1f); S("pe_time", 102.2f); S("pe_amt", 48.35f); S("t_level", 0.2f); S("o2_level", 0.3595f); FXP(0, 9, 3.769f); FXP(0, 15, 5.072f); FXP(1, 1, 10.89f); FXP(2, 1, 23.1f); FXP(5, 21, -2.287f); FXP(6, 0, 2.0f); FXP(6, 2, 0.0f); break;
        case 5: S("a_curve", -0.2f); S("pe_time", 88.61f); S("pe_amt", 46.6f); S("t_level", 0.3797f); S("o2_level", 0.4f); FXP(0, 9, 6.899f); FXP(0, 15, 9.0f); FXP(5, 21, 4.228f); break;   // (sin tocar las distorsiones: cola larga que decae)
        case 6: S("a_curve", -0.25f); S("pe_time", 80.08f); S("pe_amt", 44.2f); S("t_level", 0.3825f); S("o2_level", 0.08f); FXP(0, 9, 11.0f); FXP(0, 15, 5.338f); FXP(1, 1, 20.23f); FXP(2, 1, 19.2f); FXP(4, 21, -3.914f); FXP(5, 0, 2.0f); break;
        case 8: S("a_curve", -0.2f); S("pe_time", 81.0f); S("pe_amt", 42.54f); S("t_level", 0.2613f); FXP(1, 9, 9.5f); FXP(1, 15, 9.0f); FXP(2, 1, 23.1f); FXP(4, 21, 5.0f); FXP(5, 0, 5.993f); FXP(5, 2, 0.0f); break;
        case 9: S("a_curve", -0.1901f); S("pe_time", 72.0f); S("pe_amt", 39.1f); S("t_level", 0.2415f); S("o2_level", 0.1462f); FXP(0, 9, 6.412f); FXP(0, 15, 11.0f); FXP(1, 1, 24.4f); FXP(4, 21, -4.0f); FXP(5, 0, 24.0f); FXP(5, 2, 0.0f); break;
        case 11: S("a_curve", -0.25f); S("a_dec", 373.7f); S("pe_time", 102.0f); S("pe_amt", 51.0f); S("t_level", 0.3177f); S("n_level", 0.02656f); S("o2_level", 0.448f); FXP(0, 9, 1.5f); FXP(0, 15, 7.624f); FXP(1, 1, 26.65f); FXP(3, 21, 5.0f); FXP(4, 0, 2.0f); FXP(4, 2, 0.1438f); break;
        case 13: S("a_curve", -0.35f); S("a_dec", 309.9f); S("pe_time", 50.09f); S("pe_amt", 48.9f); S("t_level", 0.2905f); FXP(0, 9, 3.0f); FXP(0, 15, 11.0f); FXP(1, 1, 28.0f); FXP(2, 1, 23.1f); FXP(3, 21, -4.0f); FXP(4, 0, 6.0f); FXP(4, 2, 0.0f); break;
        case 14: S("a_curve", -0.1656f); S("a_dec", 830.5f); S("pe_time", 74.95f); S("pe_amt", 47.05f); S("t_level", 0.2043f); S("o2_level", 0.4f); FXP(0, 9, 10.52f); FXP(0, 15, 10.35f); FXP(1, 1, 26.77f); FXP(3, 21, 1.72f); FXP(4, 0, 12.59f); FXP(4, 2, 0.182f); break;
        case 15: S("a_curve", -0.419f); S("a_dec", 391.8f); S("pe_time", 60.0f); S("pe_amt", 44.12f); S("t_level", 0.2889f); S("n_level", 0.1395f); FXP(0, 9, 3.582f); FXP(0, 15, 4.624f); FXP(1, 1, 10.56f); FXP(4, 21, 5.0f); FXP(5, 0, 17.71f); break;
        case 17: S("a_curve", -0.1937f); S("pe_time", 90.0f); S("pe_amt", 57.98f); S("t_level", 0.2f); S("o2_level", 0.3204f); FXP(0, 9, 3.0f); FXP(0, 15, 2.0f); FXP(1, 1, 10.0f); FXP(4, 21, -4.0f); FXP(5, 0, 24.0f); FXP(5, 2, 0.0106f); break;
        case 20: S("a_curve", -0.2025f); S("pe_time", 72.0f); S("pe_amt", 40.94f); S("t_level", 0.6496f); FXP(1, 9, 1.5f); FXP(1, 15, 0.03675f); FXP(2, 1, 11.0f); FXP(3, 21, -4.0f); FXP(4, 0, 24.0f); FXP(4, 2, 0.0f); break;
        case 23: S("a_curve", -0.2046f); S("pe_time", 78.0f); S("pe_amt", 42.5f); S("t_level", 0.3248f); FXP(0, 9, 9.11f); FXP(0, 15, 8.538f); FXP(1, 1, 30.0f); FXP(3, 21, 5.0f); FXP(4, 0, 2.0f); FXP(4, 2, 0.0f); break;
        case 24: S("a_curve", -0.2929f); S("pe_time", 84.0f); S("pe_amt", 54.86f); S("t_level", 0.2f); FXP(1, 9, 6.708f); FXP(1, 15, 2.297f); FXP(4, 21, -3.995f); FXP(5, 0, 24.0f); FXP(5, 2, 0.06807f); break;
        case 25: S("a_curve", -0.2359f); S("pe_time", 72.0f); S("pe_amt", 44.06f); S("t_level", 0.3044f); FXP(0, 9, 3.352f); FXP(0, 15, 11.0f); FXP(1, 1, 11.19f); FXP(3, 21, -4.0f); FXP(4, 0, 24.0f); FXP(4, 2, 0.0f); break;
        case 26: S("a_curve", -0.25f); S("pe_time", 91.13f); S("pe_amt", 49.3f); S("t_level", 0.2031f); FXP(0, 9, 9.855f); FXP(0, 15, 2.0f); FXP(1, 1, 11.0f); FXP(3, 21, -4.0f); FXP(4, 0, 24.0f); FXP(4, 2, 0.0f); break;
        case 28: S("a_curve", -0.2909f); S("pe_time", 68.52f); S("pe_amt", 45.39f); S("t_level", 0.325f); FXP(0, 9, 3.0f); FXP(0, 15, 5.76f); FXP(1, 1, 11.0f); FXP(4, 21, -4.0f); FXP(5, 0, 24.0f); FXP(5, 2, 0.0f); break;
        case 29: S("a_curve", -0.4f); S("a_dec", 347.8f); S("pe_time", 60.0f); S("pe_amt", 49.2f); S("t_level", 0.28f); FXP(0, 9, 3.117f); FXP(0, 15, 11.0f); FXP(1, 1, 18.16f); FXP(3, 21, -4.0f); FXP(4, 0, 24.0f); FXP(4, 2, 0.0f); break;
        case 30: S("a_curve", -0.3199f); S("a_dec", 413.5f); S("pe_time", 84.0f); S("pe_amt", 43.35f); S("t_level", 0.2523f); S("o2_level", 0.4f); FXP(0, 9, 3.0f); FXP(0, 15, 5.185f); FXP(3, 21, 5.0f); FXP(4, 0, 11.92f); FXP(4, 2, 0.0f); break;
            default: break;
        }
        // transient en dos partes (chasquido + golpe tonal) como el del kick de referencia, en los dos presets donde el click es protagonista
        if (idx == 1)  { S("t_type", 16); S("t_freq", 480.f); S("t_dec", 55.f); }
        if (idx == 20) { S("t_type", 16); S("t_freq", 520.f); S("t_dec", 60.f); S("t_level", 0.4f); }
    }
}


namespace
{
    // Estructura de los kicks nuevos (medida sobre el kick de referencia del usuario): NO hay barrido de pitch por 125-300 Hz. El cuerpo es un seno fijo en la nota raiz (casi sin caida),
    // aplastado hasta ser casi cuadrado; encima va una "cabeza" de ~100 ms (un tono medio con su propia envolvente, modulado en FM por el cuerpo) mas un click y un ruido con puerta,
    // y el cuerpo entra a pleno nivel justo cuando termina la cabeza. La distorsion multibanda satura los graves y deja la cabeza relativamente limpia.
    float gLvlDb = -14.f;   // nivel objetivo (RMS de los primeros 350 ms, dBFS) del preset que se esta construyendo: los v5.9 salen al nivel de su referencia (-2..-5 dBFS), los antiguos a -14
    float gAsymDef = 0.f;   // asimetria del clip del cuerpo (presets v5.9 con armonicos pares)
    struct HB
    {
        float root = 29, bLevel = 0.95f, bPe = 6, bPeTime = 70, aDec = 1100, aCurve = 0.1f, aHold = 0;
        float bDelay = 100, subLv = 0.01f;                                              // el cuerpo entra de golpe a los bDelay ms (max 100); durante la cabeza solo suena un seno suave (subLv)
        float dip = 0, dipMs = 95;                                                      // alternativa: el cuerpo baja "dip" durante la cabeza (para cuerpos poco saturados)
        float hSemi = 45.5f, hAmt = 0.07f, hHold = 70, hDec = 14, hCurve = -0.4f, hFm = 0.f, hPf = 0, hPos = 0;   // cabeza: tono (semitonos sobre la raiz), nivel, mantenido, caida
        float click = 0.3f, clickF = 3400, clickDec = 4; int clickType = 0;
        float noise = 0.35f, nHold = 95, nDec = 18, nHp = 2500;
        float eoLevel = 0.f, eoSemi = 3, eoRate = 4.5f, eoShape = 0, eoFade = 350;   // "enriquecedor" del tail (tecnica del kick de referencia): Osc 3 a +3 semitonos DENTRO del cuerpo saturado (la distorsion lo intermodula = armonicos nuevos) y un LFO que decide cuando suena
        float subGap = 0.f;   // retardo del inicio del Sub (ms): el click va primero y el seno/barrido grave entra despues (en las referencias los primeros ms son un click limpio de agudos, casi sin energia de 60-300 Hz)
        float hSag = 0.f, hSagMs = 120.f;   // el tono de la cabeza (Osc 2) baja despacio y en linea recta hSag semitonos a lo largo de hSagMs (en las referencias el tono de 600-800 Hz baja ~7 semitonos durante el punch); hSemi es el tono FINAL
        float sweep = 0.f, sweepMs = 100.f, swEnd = 0.f, pCurve = -0.45f;   // barrido de tono del punch (como en las referencias: ~300 Hz -> ~95 Hz en ~100 ms): semitonos sobre la raiz al inicio, duracion, semitonos que quedan al final y curvatura; 0 = sin barrido (cuerpo con su propia caida de tono, como antes)
        float pwmBase = 0.f, pwmDepth = 0.f, pwmRate = 5.f;   // distorsion asimetrica del cuerpo: el Osc 1 con PD Skew (la onda se tuerce: semiciclo + largo que el otro) y un LFO que la mueve = ancho de pulso distinto en cada ciclo, que el clipper convierte en pulsos "cojos" como los del kick de referencia
        float tnLevel = 0.f, tnHarm = 10, tnRate = 1.4f;      // "tono" de la cola (Osc 3, seno en el armonico tnHarm del cuerpo, entra poco a poco): el kick de referencia tiene un tono fuerte a ~440 Hz (armonico 10) que crece de 0,15 a 0,4 s
    };
    // (solo para ajustar presets con las pruebas: HK_HB="clave=valor,..." sobrescribe campos de HB; sin la variable de entorno no hace nada)
    float hbEnv(const char* key, float def)
    {
        static const char* e = std::getenv("HK_HB"); if (e == nullptr) return def;
        for (auto& t : juce::StringArray::fromTokens(e, ",", "")) if (t.upToFirstOccurrenceOf("=", false, false).trim() == key) return t.fromFirstOccurrenceOf("=", false, false).getFloatValue();
        return def;
    }
    void hbMod(HardKickProcessor& pr, int slot, int src, int dst, float amt)
    {
        const juce::String p = "mm" + juce::String(slot) + "_";
        pr.setParamReal((p + "src").toRawUTF8(), (float) src); pr.setParamReal((p + "dst").toRawUTF8(), (float) dst); pr.setParamReal((p + "amt").toRawUTF8(), amt);
    }
    int gFxA = 0, gMm = 11;   // ranuras FX Auto y de la matriz ya usadas por las ayudas de movimiento (la matriz 1-11 la usa applyHeadBody)
    bool gNoiseIn = false;
    bool gToneUsed = false, gToneIn = false, gEoUsed = false; float gEoLv = 0.f;   // gToneUsed: el preset lleva "tono" de cola (Osc 2); gToneIn: ese tono entra en el clipper del cuerpo
    bool gUcSingle = false;   // true: el unico clipper del cuerpo tambien se desactiva (el cuerpo ya viene saturado de otros efectos)
    float gRoundDrv = 0.f, gRoundSoft = 0.f, gUcEnd = 1.f, gUcEnd2 = 1.f, gUcT0 = 0.3f, gUcT1 = 0.5f;   // gUc*: el primer clipper del cuerpo se desactiva despacio (de gUcT0 a gUcT1 s, hasta ese nivel de mezcla) = la cola se redondea sola como la de la referencia   // cuerpo "redondeado": ganancia por pasada del clipper (dB) y suavidad; 0 = clip duro de siempre   // el ruido de la cola entra en el clipper del cuerpo (flancos sucios)
    float gBdSec = 0.1f, gFinDrv = -1.f, gFinCeil = 0.f, gTcDrv = 0.f;   // gTcDrv: clip del TAIL (dB, solo cuerpo y tono; la cabeza no se toca)
       // clip final propio del preset (gFinDrv > 0)
       // instante (s) en que entra el cuerpo
    bool gToneOn = false, gSubClean = false, gEnrich = false;   // gSubClean (modo "cuerpo aislado"): las distorsiones del cuerpo solo procesan el Osc 1; cabeza, click, ruido, el seno suave (Sub) y el tono de la cola (Osc 3) quedan limpios   // el "tono" de la cola (Osc 3) va limpio: las distorsiones del cuerpo no lo incluyen
    void hbCurveLfo(HardKickProcessor& pr, int lfo, const std::vector<std::pair<float, float>>& pts, float len);   // (definida mas abajo)
    void applyHeadBody(HardKickProcessor& pr, HB h)
    {
        gToneOn = false; gSubClean = false; gEnrich = false; gFxA = 0; gMm = 11; gFinDrv = -1.f; gFinCeil = 0.f; gTcDrv = 0.f; gNoiseIn = false; gRoundDrv = 0.f; gRoundSoft = 0.f; gUcEnd = 1.f; gUcEnd2 = 1.f; gUcSingle = false; gToneUsed = false; gToneIn = false; gEoUsed = false;
        h.root = hbEnv("root", h.root); h.bLevel = hbEnv("bLevel", h.bLevel); h.bPe = hbEnv("bPe", h.bPe); h.bPeTime = hbEnv("bPeTime", h.bPeTime); h.aDec = hbEnv("aDec", h.aDec); h.aCurve = hbEnv("aCurve", h.aCurve); h.aHold = hbEnv("aHold", h.aHold);
        h.bDelay = hbEnv("bDelay", h.bDelay); h.subLv = hbEnv("subLv", h.subLv); gBdSec = h.bDelay * 0.001f;
        h.subGap = hbEnv("subGap", h.subGap);
        h.hSag = hbEnv("hSag", h.hSag); h.hSagMs = hbEnv("hSagMs", h.hSagMs);
        h.sweep = hbEnv("sweep", h.sweep); h.sweepMs = hbEnv("sweepMs", h.sweepMs); h.swEnd = hbEnv("swEnd", h.swEnd); h.pCurve = hbEnv("pCurve", h.pCurve);
        h.dip = hbEnv("dip", h.dip); h.dipMs = hbEnv("dipMs", h.dipMs); h.hSemi = hbEnv("hSemi", h.hSemi); h.hAmt = hbEnv("hAmt", h.hAmt); h.hHold = hbEnv("hHold", h.hHold); h.hDec = hbEnv("hDec", h.hDec);
        h.hCurve = hbEnv("hCurve", h.hCurve); h.hFm = hbEnv("hFm", h.hFm); h.hPf = hbEnv("hPf", h.hPf); h.hPos = hbEnv("hPos", h.hPos); h.click = hbEnv("click", h.click); h.clickF = hbEnv("clickF", h.clickF);
        h.clickDec = hbEnv("clickDec", h.clickDec); h.noise = hbEnv("noise", h.noise); h.nHold = hbEnv("nHold", h.nHold); h.nDec = hbEnv("nDec", h.nDec); h.nHp = hbEnv("nHp", h.nHp);
        h.eoLevel = hbEnv("eoLevel", h.eoLevel); h.eoSemi = hbEnv("eoSemi", h.eoSemi); h.eoRate = hbEnv("eoRate", h.eoRate); h.eoShape = hbEnv("eoShape", h.eoShape); h.eoFade = hbEnv("eoFade", h.eoFade);
        h.pwmBase = hbEnv("pwmBase", h.pwmBase); h.pwmDepth = hbEnv("pwmDepth", h.pwmDepth); h.pwmRate = hbEnv("pwmRate", h.pwmRate);
        h.tnLevel = hbEnv("tnLevel", h.tnLevel); h.tnHarm = hbEnv("tnHarm", h.tnHarm); h.tnRate = hbEnv("tnRate", h.tnRate);
        auto S = [&pr](const char* id, float v) { pr.setParamReal(id, v); };
        S("g_root", h.root); S("pe_amt", h.bPe); S("pe_time", h.bPeTime); S("a_dec", h.aDec); S("a_curve", h.aCurve); S("a_att", 0.3f); S("a_hold", h.aHold);
        S("o1_level", h.bLevel);
        const bool swp = h.sweep > 0.5f;
        if (swp)
        {   // barrido de tono del punch: el seno suave de la cabeza (Sub) baja de ~300 Hz a ~95 Hz con la envolvente de tono global; el cuerpo (Osc 1) NO la sigue: entra de golpe a la nota fija
            S("pe_amt", h.sweep); S("pe_time", h.sweepMs); S("o1_pe", 0.f);
            pr.shared.pitchCurve.fromString("0 1 " + juce::String(h.pCurve, 3) + ";1 " + juce::String(juce::jlimit(0.f, 1.f, h.swEnd / h.sweep), 4) + " 0");
        }
        if (h.bDelay > 0.5f && !swp)
        {   // el cuerpo entra de golpe a los bDelay ms (fase alineada con el seno suave de la cabeza)
            const float f0 = 440.f * std::exp2((h.root - 69.f) / 12.f), cyc = f0 * h.bDelay * 0.001f;
            S("o1_delay", h.bDelay); S("o1_phase", 360.f * (cyc - std::floor(cyc)));
        }
        gSubClean = true;   // cuerpo aislado: ver gSubClean
        if (h.subLv > 0.f)
        {
            S("s_on", 1); S("s_oct", 0); S("s_wave", 0); S("s_pe", swp ? 1.f : 0.f);
            if (h.subGap > 0.05f) S("s_delay", h.subGap);
            if (gSubClean && h.bDelay > 0.5f)
            {   // el seno suave solo suena bajo la cabeza: Env 3 lo mantiene hasta que entra el cuerpo y lo apaga (si siguiera, curvaria las crestas planas de la cuadrada)
                S("s_level", 0); S("e3_a", 0); S("e3_h", std::max(0.f, h.bDelay - hbEnv("subEnd", 6.f))); S("e3_d", hbEnv("subFade", 5.f)); S("e3_curve", -0.3f); S("e3_s", 0);
                hbMod(pr, 3, hk::S_Env1 + 2, hk::D_Sub, h.subLv);
            }
            else S("s_level", h.subLv);
        }
        if (swp && h.bDelay > 0.5f)
        {   // con barrido, el cuerpo entra por compuerta (Env 3 lo apaga durante el punch y lo deja pasar al terminar, mientras el seno del barrido se apaga) y no por retardo: asi puede entrar pasados los 100 ms, como en las referencias (110-150 ms)
            S("e3_a", 0); S("e3_h", std::max(0.f, h.bDelay - hbEnv("subEnd", 6.f))); S("e3_d", hbEnv("subFade", 5.f)); S("e3_curve", -0.3f); S("e3_s", 0);
            hbMod(pr, 5, hk::S_Env1 + 2, hk::D_OscBase + hk::OD_Level, -1.f);
        }
        if (h.hAmt > 0.01f)
        {
            const bool tone = h.tnLevel > 0.005f;   // el mismo Osc 2 hace de cabeza (baja deslizando por la envolvente de pitch) y del "tono" de la cola (armonico tnHarm del cuerpo, ~440 Hz) que sube y baja con un LFO de un solo ciclo
            const float hs = tone ? 12.f * std::log2(std::max(1.f, h.tnHarm)) : h.hSemi;
            const int oct = juce::jlimit(0, 4, (int) (hs / 12.f)); const float rem = hs - (float) oct * 12.f; const int semi = (int) std::floor(rem);
            S("o2_on", 1); S("o2_level", 0); S("o2_oct", (float) oct); S("o2_semi", (float) semi); S("o2_fine", (rem - (float) semi) * 100.f); S("o2_pe", tone ? 1.f : h.hPf); S("o2_pos", h.hPos);
            if (tone)
            {
                {   // el tono de la cola nace en silencio justo cuando entra el cuerpo (el valle del seno unipolar cae en bDelay) y sube hasta su maximo medio ciclo despues, como en el kick de referencia (-35 dB a los 100-200 ms, maximo a los ~400 ms); LFO en bucle (Trigger)
                    const float ph = 0.75f - h.tnRate * std::max(0.f, h.bDelay) * 0.001f + hbEnv("tnPh", 0.f);
                    S("l4_shape", 0); S("l4_rate", h.tnRate); S("l4_mode", 0); S("l4_uni", 1); S("l4_fade", 0); S("l4_smooth", 0); S("l4_phase", ph - std::floor(ph));
                }
                hbMod(pr, 7, hk::S_Lfo1 + 3, hk::D_OscBase + hk::OD_N * 1 + hk::OD_Level, h.tnLevel); gToneUsed = true;
            }
            if (h.hFm > 0.01f) { S("o2_w1m", hk::W_FM); S("o2_w1a", h.hFm); S("o2_fmsrc", 0); S("o2_fmratio", 1.f); }
            S("e1_a", 0); S("e1_h", h.hHold); S("e1_d", h.hDec); S("e1_curve", h.hCurve); S("e1_s", 0);
            hbMod(pr, 1, hk::S_Env1, hk::D_OscBase + hk::OD_N * 1 + hk::OD_Level, h.hAmt);
            if (h.hSag > 0.3f)
            {   // bajada lenta y lineal del tono de la cabeza: LFO 2 de una sola pasada (rampa 1 -> 0) sobre el pitch del Osc 2 (rango +-24 semitonos)
                hbCurveLfo(pr, 1, { { 0.f, 1.f }, { std::max(0.02f, h.hSagMs * 0.001f), 0.f } }, 0.6f);
                hbMod(pr, 6, hk::S_Lfo1 + 1, hk::D_OscBase + hk::OD_N * 1 + hk::OD_Pitch, juce::jlimit(0.f, 1.f, h.hSag / 24.f));
            }
        }
        if (h.pwmBase > 0.005f || h.pwmDepth > 0.005f)
        {
            const int m1 = (int) hbEnv("pwmM1", (float) hk::W_BendP), m2 = (int) hbEnv("pwmM2", (float) hk::W_BendM);   // dos torceduras opuestas, cada una activa en un semiciclo del LFO = ancho de pulso que oscila a los dos lados del 50 %
            S("o1_w1m", (float) m1); S("o1_w1a", h.pwmBase); S("o1_w2m", (float) m2); S("o1_w2a", h.pwmBase);
            S("l5_shape", 0); S("l5_rate", h.pwmRate); S("l5_mode", 0); S("l5_uni", 0); S("l5_fade", 0); S("l5_smooth", 0); S("l5_phase", 0.f);
            hbMod(pr, 8, hk::S_Lfo1 + 4, hk::D_OscBase + hk::OD_W1, h.pwmDepth);
            hbMod(pr, 9, hk::S_Lfo1 + 4, hk::D_OscBase + hk::OD_W2, -h.pwmDepth);
        }
        if (h.eoLevel > 0.005f)
        {
            gEnrich = true;
            const int semi = (int) std::floor(h.eoSemi);
            S("o3_on", 1); S("o3_level", 0); S("o3_oct", 0); S("o3_semi", (float) semi); S("o3_fine", (h.eoSemi - (float) semi) * 100.f); S("o3_pe", 1); S("o3_pos", 0);
            if (h.bDelay > 0.5f) S("o3_delay", h.bDelay);
            S("l3_shape", h.eoShape); S("l3_rate", h.eoRate); S("l3_mode", 0); S("l3_uni", 1); S("l3_fade", h.eoFade); S("l3_smooth", 0); S("l3_phase", 0.75f);
            hbMod(pr, 4, hk::S_Lfo1 + 2, hk::D_OscBase + hk::OD_N * 2 + hk::OD_Level, h.eoLevel); gEoUsed = true; gEoLv = h.eoLevel;
        }
        if (h.dip > 0.01f)
        { S("e3_a", 0); S("e3_h", h.dipMs); S("e3_d", 8); S("e3_curve", -0.4f); S("e3_s", 0); hbMod(pr, 3, hk::S_Env1 + 2, hk::D_OscBase + hk::OD_Level, -h.dip); }
        S("t_on", 1); S("t_type", (float) h.clickType); S("t_level", h.click); S("t_freq", h.clickF); S("t_dec", h.clickDec);
        if (h.noise > 0.01f)
        {
            S("n_on", 1); S("n_level", 0); S("n_dec", 3000); S("n_hp", h.nHp); S("n_width", 0.8f);
            S("e2_a", 0); S("e2_h", h.nHold); S("e2_d", h.nDec); S("e2_curve", -0.5f); S("e2_s", 0);
            hbMod(pr, 2, hk::S_Env1 + 1, hk::D_Noise, h.noise);
        }
    }
    std::shared_ptr<hk::FxUnit> hbMb(HardKickProcessor& pr, float xo, float lo, float mid, float hi, int type = 0, float lvLo = 0.f)
    {
        auto u = pr.fx.add(hk::FX_MbDist); u->set(0, hbEnv("mbXo", xo)); u->set(1, hbEnv("mbXo2", 2500.f)); u->set(2, hbEnv("mbLo", lo)); u->set(3, hbEnv("mbMid", mid)); u->set(4, hbEnv("mbHi", hi)); u->set(8, hbEnv("mbType", (float) type)); u->set(5, hbEnv("mbLv", lvLo)); if (gToneOn || gSubClean) u->srcMask.store(gSubClean ? (gEnrich ? 1 | 4 : 1) : (63 & ~16 & ~4)); return u;
    }
    // pone un efecto "solo activo desde que entra el cuerpo" (curva de actividad: 0 antes, 1 despues) y le suma fuentes a su mascara: asi el ruido/tono de la cola entra en el efecto y la cabeza pasa sin tocar
    template <class U> void hbGateIn(U c, int bits)
    {
        c->srcMask.store(c->srcMask.load() | bits); c->envOn.store(true); c->envTime.store(1000.f);
        c->envCurve.fromString("0 0 0;" + juce::String(std::max(0.f, gBdSec - 0.003f), 5) + " 0 0;" + juce::String(gBdSec, 5) + " 1 0;1 1 0");
    }
    // curva de actividad de un efecto (distorsion, clipper...) que lo va desactivando de t0 a t1 s hasta el nivel "end" (1 = activo, 0 = pasa sin tocar); gated: ademas empieza apagado hasta que entra el cuerpo
    template <class U> void hbUcCurve(U c, float end, float t0, float t1, bool gated)
    {
        c->envOn.store(true); c->envTime.store(1000.f);
        juce::String cs = gated ? "0 0 0;" + juce::String(std::max(0.f, gBdSec - 0.003f), 5) + " 0 0;" + juce::String(gBdSec, 5) + " 1 0;" : juce::String("0 1 0;");
        const float b = std::max(t1, t0 + 0.01f);
        for (int q = 1; q <= 8; ++q) { const float f = (float) q / 8.f; cs << juce::String(t0 + (b - t0) * f, 5) << " " << 1.f - (1.f - end) * (0.5f - 0.5f * std::cos(3.14159265f * f)) << " 0;"; }
        c->envCurve.fromString(cs + "1 " + juce::String(end) + " 0");
    }
    void hbClip(HardKickProcessor& pr, float drive, float soft = 0.f, float ceil = -1.f, int os = 0, float mix = 1.f, int ucPass = 0)
    { auto c = pr.fx.add(hk::FX_Clip); c->set(0, hbEnv("clipDrv", drive)); c->set(1, ceil); c->set(2, hbEnv("clipSoft", soft)); c->set(3, hbEnv("clipOs", (float) os)); c->set(4, mix); if (gToneOn || gSubClean) c->srcMask.store(gSubClean ? (gEnrich ? 1 | 4 : 1) : (63 & ~16 & ~4));
      if (gSubClean && (hbEnv("toneIn", gToneIn ? 1.f : 0.f) > 0.5f || gNoiseIn))
      {   // el tono de la cola (Osc 2) entra TAMBIEN en el clipper del cuerpo, pero solo desde que entra el cuerpo (curva de actividad del efecto): sus ciclos desplazan los flancos de la cuadrada (flancos "sucios" con techos planos, como el kick de referencia) en vez de rizar los techos; la cabeza (Osc 2 antes) pasa sin tocar
          c->srcMask.store(c->srcMask.load() | (hbEnv("toneIn", gToneIn ? 1.f : 0.f) > 0.5f ? 2 : 0) | (gNoiseIn ? 8 : 0)); c->envOn.store(true); c->envTime.store(1000.f);
          juce::String cs = "0 0 0;" + juce::String(std::max(0.f, gBdSec - 0.003f), 5) + " 0 0;" + juce::String(gBdSec, 5) + " 1 0;";
          const float gW = hbEnv("gWet", 1.f);   // <1: en el "hueco" el clipper se desactiva poco a poco (la cuadrada vuelve a ser seno + tono: niveles intermedios, como en la referencia)
          if (gW < 0.999f)
          {
              const float a = hbEnv("gapT0", 0.34f), m = hbEnv("gapTm", 0.46f), b = hbEnv("gapT1", 0.62f);
              for (int q = 1; q <= 6; ++q) { const float f = (float) q / 6.f; cs << juce::String(a + (m - a) * f, 5) << " " << 1.f - (1.f - gW) * (0.5f - 0.5f * std::cos(3.14159265f * f)) << " 0;"; }
              for (int q = 1; q <= 6; ++q) { const float f = (float) q / 6.f; cs << juce::String(m + (b - m) * f, 5) << " " << 1.f - (1.f - gW) * (0.5f + 0.5f * std::cos(3.14159265f * f)) << " 0;"; }
          }
          const float uc = ucPass == 1 ? gUcEnd : ucPass == 2 ? gUcEnd2 : 1.f;   // desactivacion lenta del primer clipper: la cola pasa de cuadrada (2 pasadas) a redonda (1 pasada) sin perder nivel
          if (uc < 0.999f && gW >= 0.999f)
          {
              const float a = gUcT0, b = std::max(gUcT1, gUcT0 + 0.01f);
              for (int q = 1; q <= 8; ++q) { const float f = (float) q / 8.f; cs << juce::String(a + (b - a) * f, 5) << " " << 1.f - (1.f - uc) * (0.5f - 0.5f * std::cos(3.14159265f * f)) << " 0;"; }
              c->envCurve.fromString(cs + "1 " + juce::String(uc) + " 0");
          }
          else c->envCurve.fromString(cs + "1 1 0");
      } }
    // clipper final sobre TODO (cabeza, tono, ruido) con el techo en 0 dB (el cuerpo ya esta recortado a -1 dB): recorta solo las "agujas" que dejan los EQ que suben agudos justo despues de cada flanco (en el kick de referencia no hay ninguna, maximo = plataforma) y el tono que cabalga por encima; los techos planos siguen siendo el 16-28 % de la cola (32 % en el kick de referencia)
    void hbFinal(HardKickProcessor& pr, float drive = 6.f, float soft = 0.f)
    { if (gTcDrv > 0.05f) { auto t = pr.fx.add(hk::FX_Clip); t->set(0, gTcDrv); t->set(1, 0.f); t->set(2, 0.f); t->set(3, 0.f); t->set(4, 1.f); t->srcMask.store(1 | 4); }   // solo el cuerpo (Osc 1) y el tono (Osc 3): aplana los techos de la cola sin subir la cabeza (que queda mas baja que la cola, como en las referencias)
      float ce = 0.f; if (gFinDrv > 0.f) { drive = gFinDrv; ce = gFinCeil; } drive = hbEnv("finDrv", drive); if (drive <= 0.f) return; auto c = pr.fx.add(hk::FX_Clip); c->set(0, drive); c->set(1, hbEnv("finCeil", ce)); c->set(2, hbEnv("finSoft", soft)); c->set(3, 0.f); c->set(4, hbEnv("finMix", 1.f)); c->srcMask.store(63); }
    // Tail Shaper (efecto de la cadena FX) justo antes del clip final: sube el tono de 440 Hz que en el kick de referencia llena la cola, baja el fundamental en el hueco y abre agudos; el clip final recorta
    // el resultado al mismo techo que la cabeza, asi la cola gana cuerpo sin pasar del pico. Valores por preset (start, len, round, dip, swell, swHz, bright, grain); todo a 0 = sin efecto
    void hbTail(HardKickProcessor& pr, float start, float len, float round, float dip, float swell, float swHz, float bright, float grain)
    {
        start = hbEnv("tsStart", start); len = hbEnv("tsLen", len); round = hbEnv("tsRound", round); dip = hbEnv("tsDip", dip); swell = hbEnv("tsSwell", swell); swHz = hbEnv("tsHz", swHz); bright = hbEnv("tsBright", bright); grain = hbEnv("tsGrain", grain);
        if (round <= 0.001f && dip <= 0.05f && swell <= 0.05f && bright <= 0.05f && grain <= 0.001f) return;
        auto u = pr.fx.add(hk::FX_Tail);
        u->set(0, start); u->set(1, len); u->set(2, round); u->set(3, dip); u->set(4, swell); u->set(5, swHz); u->set(6, bright); u->set(7, grain); u->set(8, 1.f);
        u->srcMask.store(63);
    }
    void hbTailPreset(HardKickProcessor& pr, int idx)
    {
        switch (idx)
        {
            // (start, len, round, dip dB, swell dB, swell Hz, bright dB, grain): valores ajustados con las mediciones contra el kick de referencia (banda a banda y nivel de la cola); el cambio empieza despues de la cabeza (>0,15 s)
            case 35: case 36: case 45: hbTail(pr, 0.3f, 0.3f, 0.f, 0.f, 18.f, 540.f, 8.f, 0.f); break;   // Screech, Growl, Modern Raw
            case 37: hbTail(pr, 0.3f, 0.3f, 0.f, 6.f, 18.f, 400.f, 12.f, 0.f); break;                    // Euphoric Punch Drop
            case 38: hbTail(pr, 0.3f, 0.3f, 0.3f, 6.f, 18.f, 650.f, 12.f, 0.f); break;                   // Euphoric Lead Tail
            case 40: hbTail(pr, 0.3f, 0.3f, 0.f, 6.f, 12.f, 650.f, 6.f, 0.f); break;                     // Frenchcore (tail corta: medio efecto)
            case 41: hbTail(pr, 0.3f, 0.3f, 0.f, 0.f, 18.f, 460.f, 8.f, 0.f); break;                     // Uptempo Industrial
            case 43: hbTail(pr, 0.3f, 0.3f, 0.f, 0.f, 18.f, 650.f, 12.f, 0.f); break;                    // Hybrid Reverb
            case 44: hbTail(pr, 0.3f, 0.3f, 0.f, 6.f, 12.f, 650.f, 0.f, 0.f); break;                     // Old School (tail corta: medio efecto)
            case 46: hbTail(pr, 0.5f, 0.6f, 0.f, 6.f, 12.f, 650.f, 12.f, 0.f); break;                    // Asym Crunch
            case 48: hbTail(pr, 0.3f, 0.3f, 0.f, 6.f, 12.f, 540.f, 12.f, 0.f); break;                    // Long Tail Harmonic
            case 49: hbTail(pr, 0.3f, 0.3f, 0.f, 0.f, 12.f, 540.f, 8.f, 0.f); break;                     // Punch Shaper
            default: hbTail(pr, 0.3f, 0.4f, 0.f, 0.f, 0.f, 460.f, 0.f, 0.f); break;                      // Reference Tail (34), Gabber, Gated, Clean: sin Tail Shaper
        }
    }
    // clip paralelo sobre todo (despues del convolver): devuelve el "crunch" agudo que el convolver se come, sin aplastar la cola (mezcla baja)
    void hbCrunch(HardKickProcessor& pr, float mix, float drive = 30.f)
    { mix = hbEnv("crMix", mix); if (mix <= 0.f) return; auto c = pr.fx.add(hk::FX_Clip); c->set(0, hbEnv("crDrv", drive)); c->set(1, -3.f); c->set(2, 0.f); c->set(3, 0.f); c->set(4, mix); c->srcMask.store(63); }
    // ---- movimiento en el tiempo: parametros de FX moduladas por LFO de una sola pasada con curva dibujada (se asigna el parametro a una ranura FX Auto y un LFO la mueve)
    static float eqFreqNorm(float f) { const float x = (juce::jlimit(20.f, 20000.f, f) - 20.f) / 19980.f, sk = std::log(0.5f) / std::log((1000.f - 20.f) / 19980.f); return std::pow(x, sk); }   // inversa del mapeo del knob Freq del EQ (20-20000 Hz, centro 1000)
    // curva de un LFO personalizado, de un ciclo (len s). pts = (tiempo s, valor 0..1) en orden; antes y despues se mantiene el primer/ultimo valor
    void hbCurveLfo(HardKickProcessor& pr, int lfo, const std::vector<std::pair<float, float>>& pts, float len = 1.6f)
    {
        juce::String c; auto pt = [&](float t, float y) { c << juce::String(juce::jlimit(0.f, 1.f, t / len), 5) << " " << y << " 0;"; };
        pt(0.f, pts.front().second); for (auto& q : pts) pt(q.first, q.second); pt(len, pts.back().second);
        pr.shared.lfoCurve[lfo].fromString(c);
        const juce::String l = "l" + juce::String(lfo + 1) + "_";
        pr.setParamReal((l + "shape").toRawUTF8(), 6.f); pr.setParamReal((l + "rate").toRawUTF8(), 1.f / len); pr.setParamReal((l + "mode").toRawUTF8(), 2.f); pr.setParamReal((l + "uni").toRawUTF8(), 1.f);
        pr.setParamReal((l + "fade").toRawUTF8(), 0.f); pr.setParamReal((l + "smooth").toRawUTF8(), 0.f); pr.setParamReal((l + "phase").toRawUTF8(), 0.f);
    }
    // asigna el parametro idx del FX a una ranura FX Auto libre (valor base base01 normalizado) y lo modula con la fuente src (cantidad amt, en unidades normalizadas)
    bool hbAuto(HardKickProcessor& pr, const std::shared_ptr<hk::FxUnit>& u, int idx, float base01, int src, float amt)
    {
        if (gFxA >= 8 || gMm >= 16) return false;
        const int k = ++gFxA, m = ++gMm;
        u->assign[idx].store(k); pr.setParamReal(("fxa" + juce::String(k)).toRawUTF8(), base01);
        hbMod(pr, m, src, hk::D_FxA1 + k - 1, amt); return true;
    }
    // "hueco" suave del cuerpo en mitad de la cola (kick de referencia: el fundamental baja ~29 dB entre 0,35 y 0,58 s mientras sube el tono de 440 Hz).
    // El techo de los clippers del cuerpo se asigna a FX Auto y un LFO de una sola pasada (coseno elevado) lo baja y lo devuelve.
    void hbGap(HardKickProcessor& pr, float depth, float t0 = 0.34f, float tm = 0.46f, float t1 = 0.62f)
    {
        depth = hbEnv("gapD", depth); if (depth <= 0.f) return;
        t0 = hbEnv("gapT0", t0); tm = hbEnv("gapTm", tm); t1 = hbEnv("gapT1", t1);
        std::vector<std::shared_ptr<hk::FxUnit>> cl;
        for (auto& u : pr.fx.snapshot()) if (u->type == hk::FX_Clip && (u->srcMask.load() & 1)) cl.push_back(u);
        if (cl.empty() || gFxA >= 7 || gMm >= 15) return;
        const int k = ++gFxA, m = ++gMm;
        for (auto& u : cl) u->assign[1].store(k);                    // techo de cada clipper del cuerpo (-1 dB, rango -24..0 dB)
        pr.setParamReal(("fxa" + juce::String(k)).toRawUTF8(), 23.f / 24.f);
        std::vector<std::pair<float, float>> pts { { 0.f, 0.f }, { t0, 0.f } };
        for (int q = 1; q <= 6; ++q) { const float f = (float) q / 6.f; pts.push_back({ t0 + (tm - t0) * f, 0.5f - 0.5f * std::cos(3.14159265f * f) }); }
        for (int q = 1; q <= 6; ++q) { const float f = (float) q / 6.f; pts.push_back({ tm + (t1 - tm) * f, 0.5f + 0.5f * std::cos(3.14159265f * f) }); }
        hbCurveLfo(pr, 0, pts);
        hbMod(pr, m, hk::S_Lfo1, hk::D_FxA1 + k - 1, -depth);
    }
    // el "hueco" del kick de referencia es solo del fundamental (los armonicos siguen: 2-6 kHz no baja): campana estrecha sobre el fundamental del cuerpo (root = nota MIDI) con ganancia dibujada que baja y vuelve; va tras los clippers
    void hbFundCut(HardKickProcessor& pr, float rootMidi, float depthDb, float t0 = 0.34f, float tm = 0.46f, float t1 = 0.62f)
    {
        depthDb = hbEnv("cutDb", depthDb); if (depthDb <= 0.05f || gFxA >= 7 || gMm >= 15) return;
        t0 = hbEnv("cutT0", t0); tm = hbEnv("cutTm", tm); t1 = hbEnv("cutT1", t1);
        auto u = pr.fx.add(hk::FX_EQ);
        const float hz = 440.f * std::exp2((rootMidi - 69.f) / 12.f);
        u->set(24, 1.f); u->set(25, 0.f); u->set(26, hbEnv("cutHz", hz)); u->set(27, 0.f); u->set(28, hbEnv("cutQ", 0.9f)); u->set(29, 0.f);
        auto gn = [](float db) { return (juce::jlimit(-24.f, 24.f, db) + 24.f) / 48.f; };
        std::vector<std::pair<float, float>> pts { { 0.f, gn(0.f) }, { t0, gn(0.f) } };
        for (int q = 1; q <= 6; ++q) { const float f = (float) q / 6.f; pts.push_back({ t0 + (tm - t0) * f, gn(-depthDb * (0.5f - 0.5f * std::cos(3.14159265f * f))) }); }
        for (int q = 1; q <= 6; ++q) { const float f = (float) q / 6.f; pts.push_back({ tm + (t1 - tm) * f, gn(-depthDb * (0.5f + 0.5f * std::cos(3.14159265f * f))) }); }
        hbCurveLfo(pr, 7, pts);
        hbAuto(pr, u, 27, 0.f, hk::S_Lfo1 + 7, 1.f);
    }
    // EQ en movimiento: (1) paso-bajo de 24 dB que arranca cerrado al entrar el cuerpo y se abre con una curva dibujada (en el kick de referencia la cola empieza limpia y los agudos suben ~19 dB hasta los 0,4-0,6 s);
    // (2) campana a la altura del tono de cola cuya ganancia sube con el mismo LFO del tono (el swell de la banda media: +18 dB en la referencia)
    void hbMove(HardKickProcessor& pr, float t0, float f0 = 1300.f, float tEnd = 0.27f, float bellDb = 5.f, float bellHz = 470.f)
    {
        const float sw = hbEnv("swp", 1.f); if (sw <= 0.f || gFxA > 6 || gMm > 13) return;
        t0 = hbEnv("swT0", t0); f0 = hbEnv("swF0", f0); tEnd = hbEnv("swT1", tEnd); bellDb = hbEnv("bellDb", bellDb);
        auto u = pr.fx.add(hk::FX_EQ);
        if (bellDb > 0.05f)
        {   // banda 7: campana cuya ganancia sigue una curva dibujada: hueco al entrar el cuerpo (la banda media arranca baja en el kick de referencia) y subida hasta el swell
            u->set(36, 1.f); u->set(37, 0.f); u->set(38, bellHz); u->set(39, 0.f); u->set(40, 2.f); u->set(41, 0.f);
            auto gn = [](float db) { return (juce::jlimit(-24.f, 24.f, db) + 24.f) / 48.f; };   // ganancia -24..24 dB -> 0..1
            const float dip = hbEnv("bellDip", -8.f);
            std::vector<std::pair<float, float>> pts { { 0.f, gn(0.f) }, { std::max(0.f, t0 - 0.002f), gn(0.f) }, { t0, gn(dip) }, { t0 + 0.10f, gn(dip * 0.6f) }, { t0 + 0.20f, gn(dip * 0.1f) },
                                                         { t0 + 0.32f, gn(bellDb) }, { t0 + 0.45f, gn(bellDb * 0.8f) }, { t0 + 0.62f, gn(bellDb * hbEnv("bellTail", 0.8f)) }, { t0 + 0.85f, gn(0.f) } };
            hbCurveLfo(pr, 5, pts);
            hbAuto(pr, u, 39, 0.f, hk::S_Lfo1 + 5, 1.f);
        }
        const float brDb = hbEnv("brDb", 5.f);
        if (brDb > 0.05f && gFxA <= 7 && gMm <= 14)
        {   // banda 6: campana ancha en 3,5 kHz cuya ganancia sube despacio con una curva dibujada: la cola de la referencia sigue brillando mas (+5 dB en 2-6 kHz entre 0,25 y 0,65 s)
            u->set(30, 1.f); u->set(31, 0.f); u->set(32, hbEnv("brHz", 3500.f)); u->set(33, 0.f); u->set(34, 0.6f); u->set(35, 0.f);
            auto gn = [](float db) { return (juce::jlimit(-24.f, 24.f, db) + 24.f) / 48.f; };
            std::vector<std::pair<float, float>> pts { { 0.f, gn(0.f) }, { t0 + 0.10f, gn(0.f) }, { t0 + 0.45f, gn(brDb) }, { t0 + 0.85f, gn(brDb) } };
            hbCurveLfo(pr, 6, pts);
            hbAuto(pr, u, 33, 0.f, hk::S_Lfo1 + 6, 1.f);
        }
        {   // banda 8: paso-bajo 24 dB con la frecuencia dibujada
            u->set(42, 1.f); u->set(43, 8.f); u->set(44, 20000.f); u->set(45, 0.f); u->set(46, 0.71f); u->set(47, 0.f);
            std::vector<std::pair<float, float>> pts { { 0.f, 1.f }, { std::max(0.f, t0 - 0.002f), 1.f } };
            const float fEnd = 20000.f; const int N = 14;
            for (int q = 0; q <= N; ++q) { const float f = (float) q / (float) N; pts.push_back({ t0 + (tEnd - t0) * f, eqFreqNorm(f0 * std::pow(fEnd / f0, f)) }); }
            hbCurveLfo(pr, 1, pts);
            hbAuto(pr, u, 44, 0.f, hk::S_Lfo1 + 1, 1.f);                      // el valor normalizado de la curva ES la posicion del knob de frecuencia
        }
    }
    // flancos redondeados como los del kick de referencia (tardan ~2,8 ms en subir; con el clip duro de 28 dB x2 tardaban 1,4 ms y la onda salia "cuadrada"): menos ganancia por pasada + suavidad; el ruido de la cola ensucia entonces mas los flancos
    // toneLv > 0: el tono de la cola (Osc 2) entra tambien en el clipper, con ese nivel bajo: los techos quedan planos y el tono solo mueve los flancos (sumado despues rizaba los techos); a nivel alto el clipper lo convertia en ruido
    void hbRound(HardKickProcessor& pr, float drive = 7.5f, float soft = 0.3f, float toneLv = 0.f, float eoCap = 0.3f, float uc1 = 1.f, float uc2 = 1.f, float ucT0 = 0.3f, float ucT1 = 0.5f)
    {
        gRoundDrv = hbEnv("rdDrv", drive); gRoundSoft = hbEnv("rdSoft", soft);
        gUcEnd = hbEnv("ucEnd", uc1); gUcEnd2 = hbEnv("ucEnd2", uc2); gUcT0 = hbEnv("ucT0", ucT0); gUcT1 = hbEnv("ucT1", ucT1);   // uc1/uc2 < 1: el clipper 1/2 del cuerpo se va desactivando de ucT0 a ucT1 s (la cola se redondea sola, como la de la referencia, y el nivel casi no baja porque el otro clipper sigue recortando)
        // con menos ganancia en el clipper el batido del Osc 3 (+3 st) a todo nivel hacia que unos ciclos saturaran y otros no (ciclos de formas distintas): nivel maximo eoCap para que todos los ciclos sean parecidos, como en la referencia
        if (gEoUsed && eoCap > 0.f && gEoLv > hbEnv("rdEo", eoCap)) hbMod(pr, 4, hk::S_Lfo1 + 2, hk::D_OscBase + hk::OD_N * 2 + hk::OD_Level, hbEnv("rdEo", eoCap));
        if (toneLv > 0.f && gToneUsed) { gToneIn = true; gFinDrv = 0.01f; gFinCeil = -1.f; /* el techo a -1 dB recorta los picos finos que deja el tono en el clipper */ hbMod(pr, 7, hk::S_Lfo1 + 3, hk::D_OscBase + hk::OD_N * 1 + hk::OD_Level, hbEnv("tnIn", toneLv)); }
    }
    // ruido agudo (el del impacto, filtrado >3 kHz) de bajo nivel DENTRO de los clippers del cuerpo desde que entra el cuerpo: solo se nota en los cruces por cero, donde ensucia los flancos de la cuadrada (techos limpios, flancos "con grano" como el kick de referencia) y sube los agudos de la cola
    void hbTailNoise(HardKickProcessor& pr, float level = 0.f)
    {
        level = hbEnv("tnz", level); if (level <= 0.f || gMm >= 16) return;
        gNoiseIn = true;
        const float t0 = gBdSec;
        std::vector<std::pair<float, float>> pts { { 0.f, 0.f }, { std::max(0.f, t0 - 0.004f), 0.f }, { t0, 1.f }, { 0.60f, 1.f }, { 0.85f, 0.5f }, { 1.1f, 0.f }, { 1.3f, 0.f } };
        hbCurveLfo(pr, 8, pts);
        hbMod(pr, ++gMm, hk::S_Lfo9, hk::D_Noise, level);
    }
    // tono de la cola con la curva medida en el kick de referencia (400-480 Hz: sube de 0,15 a 0,42 s, se mantiene hasta ~0,7 s y se apaga despacio); sustituye al LFO de un ciclo (LFO 4) del tono
    void hbToneCurve(HardKickProcessor& pr, float scale = 1.f)
    {
        scale = hbEnv("tcS", scale * 1.1f); if (scale <= 0.f) return;
        const float v[][2] = { { 0.f, 0.f }, { 0.10f, 0.02f }, { 0.18f, 0.08f }, { 0.24f, 0.18f }, { 0.30f, 0.27f }, { 0.36f, 0.42f }, { 0.42f, 0.78f }, { 0.50f, 0.75f }, { 0.60f, 0.62f }, { 0.67f, 0.68f }, { 0.73f, 0.42f }, { 0.84f, 0.26f }, { 1.0f, 0.1f }, { 1.3f, 0.f } };
        std::vector<std::pair<float, float>> pts; for (auto& q : v) pts.push_back({ q[0], juce::jlimit(0.f, 1.f, q[1] * scale) });
        hbCurveLfo(pr, 3, pts);
    }
    // EQ de dos bandas (campana) para esculpir los armonicos graves del cuerpo ya saturado (ver el analisis del kick de referencia: los armonicos 3, 5 y 7 estan 6-12 dB por debajo de los de una onda cuadrada)
    void hbEq(HardKickProcessor& pr, float f1, float g1, float q1, float f2 = 0.f, float g2 = 0.f, float q2 = 1.f)
    {
        auto e = pr.fx.add(hk::FX_EQ); e->set(14, hbEnv("eqF", f1)); e->set(15, hbEnv("eqG", g1)); e->set(16, hbEnv("eqQ", q1));
        if (hbEnv("eq2G", g2) != 0.f) { e->set(20, hbEnv("eq2F", f2)); e->set(21, hbEnv("eq2G", g2)); e->set(22, hbEnv("eq2Q", q2)); }
    }
    // valores base de los presets "crudos" (receta medida sobre el kick de referencia): seno suave bajo la cabeza, cabeza tonal + click + ruido limpios y tono de cola
    HB rawHB() { HB h; h.subLv = 0.35f; h.hAmt = 0.6f; h.hFm = 0.2f; h.click = 0.6f; h.noise = 0.6f; h.eoLevel = 0.9f; h.tnLevel = 0.9f; h.pwmBase = 0.f; h.pwmDepth = 0.25f; h.pwmRate = 6.f; return h; }
    // cuerpo: clipper(s) SOLO sobre el Osc 1 (sin sobremuestreo = el "hash" de aliasing del kick de referencia); drive 36 dB x2 = cuadrada, drive bajo + soft 1 = tanh redondo
    void hbBody(HardKickProcessor& pr, float drive = 36.f, float soft = 0.f, int os = 0, int passes = 2, float mix = 1.f)
    {
        if (drive >= 30.f && gRoundDrv > 0.f) { drive = gRoundDrv; soft = std::max(soft, gRoundSoft); }
        else if (drive >= 30.f) drive *= 0.78f;   // un poco menos de clip en el cuerpo (36 -> 28 dB por pasada): bordes algo menos afilados, el crunch alto baja 1-2 dB
        mix = hbEnv("clipMix", mix); if (mix < 0.999f) passes = 1;   // con mezcla seco/clip solo un clipper (otro lo volveria a aplastar a cuadrada)
        const float bias = hbEnv("asym", gAsymDef);   // (opcional) asimetria antes del clip: los armonicos pares ya salen de la intermodulacion del oscilador +3 st; el DC del Dist dejaria una cola tras las puertas
        if (bias > 0.f && passes > 0) { auto d = pr.fx.add(hk::FX_Dist); d->set(0, 0.f); d->set(1, 0.f); d->set(2, bias); d->set(4, 0.f); d->set(5, 1.f); d->set(6, 0.f); d->srcMask.store(gEnrich ? 1 | 4 : 1); }
        for (int i = 0; i < passes; ++i) hbClip(pr, drive, soft, -1.f, os, mix, passes >= 2 ? (i == 0 ? 1 : i == 1 ? 2 : 0) : (gUcSingle ? 1 : 0));
    }

    // ======================================================================================================================
    // Presets v5.9: recetas medidas sobre 14 kicks de referencia (cabeza + cuerpo simetrico, graves en mono, medios/agudos anchos,
    // colas secas con puerta o largas con reverb, tonos de acorde con Chroma). Todos los campos se pueden ajustar con HK_HB.
    struct NK
    {
        HB h;
        int uni1 = 2; float det1 = 0.04f, spread1 = 1.f;     // unison del cuerpo: las copias desafinadas decorrelan los medios (anchos) y dejan el grave en mono
        int uni2 = 2; float det2 = 0.1f;                       // y de la cabeza
        float drv = 28.f, soft = 0.f; int passes = 1;         // clip del cuerpo (28 dB x 1 = casi cuadrada; soft alto = redondeada)
        float gateS = 0.f, gateDec = 20.f;                     // cola cortada: segundos hasta la puerta (0 = sin puerta) y duracion del corte (ms)
        float rvMix = 0.f, rvSize = 0.6f, rvDamp = 0.5f, rvType = 0.f, rvPre = 0.f, rvLow = 150.f, rvHigh = 9000.f;   // reverb
        int chord = 0; float key = 0.f, oct = 1.f, ring = 0.8f, res = 0.2f;                                           // Chroma como resonador (chord 0 = sin Chroma; 1 = Root, 4 = Major, 7 = Sus4...)
        float hyMix = 0.f, hyDim = 0.5f;                       // Hyper/Dimension extra (0 = nada)
        float monoBelow = 120.f;                               // graves en mono por debajo de esta frecuencia
        float eqF = 300.f, eqG = -3.f, eqQ = 0.7f; float eq2F = 0.f, eq2G = 0.f, eq2Q = 1.f;
        float nWidth = 0.9f; float asym = 0.f;
        float crMix = 0.f, crDrv = 30.f, crM0 = 0.2f, crT0 = 0.1f, crT1 = 0.5f;   // crunch en paralelo (clip duro sobre todo, techo -3 dB) que "florece" despues del punch: entra al nivel crM0 y sube a 1 entre crT0 y crT1 s (como en las referencias: los agudos de 1-8 kHz bajan al entrar el cuerpo y vuelven a subir ~10 dB hacia los 0,5 s)
        float wobDb = 0.f, wobF = 2200.f, wobRate = 3.f, wobQ = 0.7f;   // movimiento de la cola: campana de EQ cuya ganancia ondula +-wobDb dB (dos senos irregulares, wobRate Hz) a lo largo de 3 s, como las ondulaciones de 2-3 dB de la banda 1-6 kHz de las referencias (0 = sin movimiento)
        float rvM0 = 1.f, rvT0 = 0.1f, rvT1 = 0.6f;             // la reverb NO suena toda igual: entra al nivel rvM0 (0..1) y sube hasta 1 entre rvT0 y rvT1 segundos (1 = siempre igual, como antes)
        float lvl = -3.f, infl = 45.f;                          // nivel objetivo (RMS 350 ms, dBFS; = el de la referencia) y efecto del Inflator maestro (%; 0 = apagado)
        juce::String volAuto;                                   // automatizacion de volumen del final (como se hace a mano): "segundos:dB segundos:dB ..."; vacio = nada
        float hBurst = 0.f, hBurstMs = 6.f;   // ráfaga del transient: ganancia (dB) solo en los primeros ms sobre cabeza + ruido + click (actividad del efecto: sube al instante y baja en hBurstMs), el clip final la satura como en las referencias (el pico llega a 0 dBFS en el primer ms y el sub aun esta bajo)
        float tcDrv = 0.f;   // clip de la cola (dB de ganancia, solo cuerpo y tono): techos planos como en las referencias sin subir la cabeza
        float hdD = 0.f, hdT0 = 6.f, hdRise = 40.f;   // hueco de la cabeza tras el click: la cabeza (Osc 2 + ruido + Sub) baja hdD dB en 4 ms a partir de hdT0 ms y vuelve a su nivel en hdRise ms (en las referencias la cabeza cae 10-19 dB justo tras el click y sube hacia la entrada del cuerpo)
        float clkGain = 0.f;   // ganancia (dB) solo del click (fuente Transient) antes del clip final: en las referencias el click llega a 0 dBFS en el primer ms y satura
        float trAtt = 0.f, trSus = 0.f, trSpd = 0.5f;   // Transient Shaper al final de la cadena (dB de ataque y de sustain, velocidad): sube el click respecto al resto, como en las referencias (el pico llega a 0 dBFS en el primer ms)
        float mq0 = 0.f, mq1 = 0.f, mq2 = 0.f, mq3 = 0.f, mq4 = 0.f, mq5 = 0.f, mq6 = 0.f, mq7 = 0.f;   // match EQ: ganancia (dB) de las 8 bandas de un EQ final (40 Hz estante bajo, 100, 250, 600, 1500, 4000, 9000 y 16 kHz estante alto) ajustadas contra el kick de referencia
        float hGap = 0.f, hCut = 0.f, hCutF = 3000.f;           // hueco al inicio de la cabeza para que respire el transient (ms) y recorte de agudos de la cabeza hacia su final (dB desde hCutF) para dejar sitio a la cola
    };
    void buildNewKick(HardKickProcessor& pr, NK k)
    {
        auto S = [&pr](const char* id, float v) { pr.setParamReal(id, v); };
        k.h.pwmDepth = hbEnv("pwmDepth", k.h.pwmDepth);
        gAsymDef = k.asym; gLvlDb = hbEnv("lvl", k.lvl);
        if (k.infl > 0.5f) { S("m_infl_on", 1.f); S("m_infl_eff", hbEnv("infl", k.infl)); S("m_infl_in", 0.f); S("m_infl_curve", 0.f); S("m_infl_clip", 1.f); S("m_infl_out", 0.f); }   // como se hace a mano al terminar el kick: Inflator para subir el cuerpo y el volumen
        applyHeadBody(pr, k.h);
        gTcDrv = hbEnv("tcDrv", k.tcDrv);   // tras applyHeadBody (que lo reinicia)
        const HB& h = k.h;
        // cuerpo: unison desafinado (decorrela los medios) y, si hay, cola cortada con puerta de amplitud
        S("o1_uni", hbEnv("uni1", (float) k.uni1)); S("o1_det", hbEnv("det1", k.det1)); S("o1_blend", 1.f); S("o1_spread", hbEnv("spread1", k.spread1));
        if (h.hAmt > 0.01f) { S("o2_uni", hbEnv("uni2", (float) k.uni2)); S("o2_det", hbEnv("det2", k.det2)); S("o2_blend", 1.f); S("o2_spread", 1.f); }
        S("n_width", hbEnv("nWidth", k.nWidth));
        if (h.hAmt > 0.01f)
        {
            const float gap = hbEnv("hGap", k.hGap); if (gap > 0.05f) S("o2_delay", gap);
            const float cut = hbEnv("hCut", k.hCut);
            if (cut > 0.1f)
            {   // EQ solo sobre la cabeza (Osc 2): un High Shelf que se va activando a medida que la cabeza termina (curva de actividad del efecto)
                auto e = pr.fx.add(hk::FX_EQ); e->set(43, 2.f); e->set(44, hbEnv("hCutF", k.hCutF)); e->set(45, -cut); e->set(46, 0.71f);
                e->srcMask.store(2); e->envOn.store(true); e->envTime.store(1000.f);
                const float t1 = (h.hHold + h.hDec * 3.f) * 0.001f + gap * 0.001f, t0 = std::max(0.002f, t1 * 0.3f);
                e->envCurve.fromString("0 0 0;" + juce::String(t0, 5) + " 0 0;" + juce::String(t1, 5) + " 1 0;1 1 0");
            }
        }
        const float gate = hbEnv("gateS", k.gateS);
        if (gate > 0.f) { S("a_hold", gate * 1000.f); S("a_dec", hbEnv("gateDec", k.gateDec)); S("a_curve", 0.f); }
        hbBody(pr, hbEnv("drv", k.drv), hbEnv("soft", k.soft), (int) hbEnv("passes", (float) k.passes));
        // resonador Chroma (notas de acorde en la cola)
        const int chord = (int) hbEnv("chord", (float) k.chord);
        if (chord > 0)
        {
            auto c = pr.fx.add(hk::FX_Chroma); c->set(0, 8.f); c->set(2, 0.f); c->set(4, 0.8f); c->set(5, 0.f); c->set(8, 1.f);
            c->set(9, (float) chord); c->set(10, hbEnv("key", k.key)); c->set(11, hbEnv("oct", k.oct)); c->set(12, 0.f); c->set(13, hbEnv("ring", k.ring)); c->set(6, hbEnv("res", k.res));
            c->srcMask.store(63 & ~16);
        }
        const float hy = hbEnv("hyMix", k.hyMix);
        if (hy > 0.005f) { auto u = pr.fx.add(hk::FX_Hyper); u->set(3, hy); u->set(4, hbEnv("hyDim", k.hyDim)); u->set(5, 0.8f); u->srcMask.store(63 & ~1); }   // todo menos el cuerpo (Osc 1): el grave no se toca
        const float rv = hbEnv("rvMix", k.rvMix);
        if (rv > 0.005f)
        {
            auto u = pr.fx.add(hk::FX_Reverb); u->set(0, hbEnv("rvSize", k.rvSize)); u->set(1, hbEnv("rvDamp", k.rvDamp)); u->set(2, 1.f); u->set(3, rv); u->set(4, hbEnv("rvPre", k.rvPre)); u->set(5, hbEnv("rvLow", k.rvLow)); u->set(6, hbEnv("rvHigh", k.rvHigh)); u->set(7, hbEnv("rvType", k.rvType));
            u->srcMask.store(63 & ~(2 | 16));   // la cabeza (Osc 2) y el click pasan secos
            const float rm0 = hbEnv("rvM0", k.rvM0), rt0 = hbEnv("rvT0", k.rvT0), rt1 = std::max(hbEnv("rvT1", k.rvT1), rt0 + 0.02f);
            if (rm0 < 0.995f)
            {   // como al mezclar a mano: la reverb entra baja mientras suena el punch y sube hacia el final (curva de actividad del efecto; actua al cuadrado, de ahi la raiz)
                const float tEnd = std::max(1.f, rt1 + 0.5f), a0 = std::sqrt(juce::jlimit(0.f, 1.f, rm0));
                u->envOn.store(true); u->envTime.store(tEnd * 1000.f);
                u->envCurve.fromString("0 " + juce::String(a0, 4) + " 0;" + juce::String(rt0 / tEnd, 5) + " " + juce::String(a0, 4) + " 0;" + juce::String(rt1 / tEnd, 5) + " 1 0;1 1 0");
            }
        }
        const float crm = hbEnv("crMix", k.crMix);
        if (crm > 0.005f)
        {
            auto c = pr.fx.add(hk::FX_Clip); c->set(0, hbEnv("crDrv", k.crDrv)); c->set(1, -3.f); c->set(2, 0.f); c->set(3, 0.f); c->set(4, crm); c->srcMask.store(63);
            const float m0 = std::sqrt(juce::jlimit(0.f, 1.f, hbEnv("crM0", k.crM0))), t0 = hbEnv("crT0", k.crT0), t1 = std::max(hbEnv("crT1", k.crT1), t0 + 0.02f), tEnd = std::max(1.f, t1 + 0.5f);
            c->envOn.store(true); c->envTime.store(tEnd * 1000.f);
            c->envCurve.fromString("0 " + juce::String(m0, 4) + " 0;" + juce::String(t0 / tEnd, 5) + " " + juce::String(m0, 4) + " 0;" + juce::String(t1 / tEnd, 5) + " 1 0;1 1 0");
        }
        const float wob = hbEnv("wobDb", k.wobDb);
        if (wob > 0.05f && gFxA < 8 && gMm < 16)
        {
            auto u = pr.fx.add(hk::FX_EQ);
            u->set(36, 1.f); u->set(37, 0.f); u->set(38, hbEnv("wobF", k.wobF)); u->set(39, 0.f); u->set(40, hbEnv("wobQ", k.wobQ)); u->set(41, 0.f);
            const float r1 = hbEnv("wobRate", k.wobRate), len = 3.f; std::vector<std::pair<float, float>> pts;
            for (float t = 0.f; t <= len + 1.0e-4f; t += 0.025f)
            {
                const float fade = juce::jlimit(0.f, 1.f, (t - 0.12f) / 0.25f) * juce::jlimit(0.f, 1.f, (len - t) / 0.6f);   // entra tras el punch y se apaga al final
                const float db = wob * fade * (0.6f * std::sin(6.2831853f * r1 * t + 0.7f) + 0.4f * std::sin(6.2831853f * r1 * 1.73f * t + 2.1f));
                pts.push_back({ t, (juce::jlimit(-24.f, 24.f, db) + 24.f) / 48.f });
            }
            hbCurveLfo(pr, 6, pts, len); hbAuto(pr, u, 39, 0.f, hk::S_Lfo1 + 6, 1.f);   // LFO 7 (los LFO 9+ tienen otra numeracion de fuente)
        }
        hbEq(pr, hbEnv("eqF", k.eqF), hbEnv("eqG", k.eqG), hbEnv("eqQ", k.eqQ), hbEnv("eq2F", k.eq2F), hbEnv("eq2G", k.eq2G), hbEnv("eq2Q", k.eq2Q));
        {   // rafaga del transient: Utility con ganancia +hBurst dB sobre Osc 2 + Noise + Transient (mascara 2|8|16) cuya actividad baja de 1 a 0 en hBurstMs
            const float hb = hbEnv("hBurst", k.hBurst), ms = std::max(1.f, hbEnv("hBurstMs", k.hBurstMs));
            if (hb > 0.05f)
            {
                auto u = pr.fx.add(hk::FX_Util); u->set(0, juce::jlimit(-24.f, 24.f, hb)); u->srcMask.store(2 | 8 | 16);
                const float tEnd = 4.f * ms; u->envOn.store(true); u->envTime.store(tEnd);
                u->envCurve.fromString("0 1 0;" + juce::String(0.25f, 4) + " 1 0;" + juce::String(0.5f, 4) + " 0 0;1 0 0");
            }
        }
        {   // hueco de la cabeza: Utility a -60 dB sobre Osc 2 + Noise + Sub (mascara 2|8|32; el click, bit 4, pasa entero) cuya actividad sube en 4 ms y vuelve a 0 en hdRise ms
            const float dd = hbEnv("hdD", k.hdD);
            if (dd > 0.3f)
            {
                const float t0 = std::max(1.f, hbEnv("hdT0", k.hdT0)), ri = std::max(5.f, hbEnv("hdRise", k.hdRise)), fall = 4.f, total = t0 + fall + ri + 20.f;
                const float g = std::pow(10.f, -juce::jlimit(0.f, 40.f, dd) / 20.f), act = std::sqrt(juce::jlimit(0.f, 1.f, (1.f - g) / 0.999f));
                auto u = pr.fx.add(hk::FX_Util); u->set(0, -60.f); u->srcMask.store(2 | 8 | 32);
                u->envOn.store(true); u->envTime.store(total);
                u->envCurve.fromString("0 0 0;" + juce::String(t0 / total, 5) + " 0 0;" + juce::String((t0 + fall) / total, 5) + " " + juce::String(act, 4) + " 0;" + juce::String((t0 + fall + ri) / total, 5) + " 0 0;1 0 0");
            }
        }
        {   // click: ganancia solo sobre la fuente Transient (bit 4); luego el clip final lo satura como en las referencias
            const float cg = hbEnv("clkGain", k.clkGain);
            if (cg > 0.05f) { auto u = pr.fx.add(hk::FX_Util); u->set(0, juce::jlimit(-24.f, 24.f, cg)); u->srcMask.store(16); }
        }
        {   // transient: el Transient Shaper realza el ataque (click) respecto al cuerpo
            const float ta = hbEnv("trAtt", k.trAtt), ts = hbEnv("trSus", k.trSus);
            if (std::abs(ta) > 0.05f || std::abs(ts) > 0.05f) { auto u = pr.fx.add(hk::FX_Shaper); u->set(0, juce::jlimit(-12.f, 12.f, ta)); u->set(1, juce::jlimit(-12.f, 12.f, ts)); u->set(2, hbEnv("trSpd", k.trSpd)); }
        }
        {   // match EQ: EQ de 8 bandas fijas con la diferencia media (dB) entre el preset y su referencia
            const float mq[8] = { hbEnv("mq0", k.mq0), hbEnv("mq1", k.mq1), hbEnv("mq2", k.mq2), hbEnv("mq3", k.mq3), hbEnv("mq4", k.mq4), hbEnv("mq5", k.mq5), hbEnv("mq6", k.mq6), hbEnv("mq7", k.mq7) };
            bool any = false; for (float g : mq) any |= std::abs(g) > 0.05f;
            if (any) { auto u = pr.fx.add(hk::FX_EQ); for (int q = 0; q < 8; ++q) u->set(q * 6 + 3, juce::jlimit(-24.f, 24.f, mq[q])); }
        }
        const float mb = hbEnv("monoBelow", k.monoBelow);
        if (mb > 1.f) { auto u = pr.fx.add(hk::FX_Util); u->set(5, mb); u->srcMask.store(63); }
        // automatizacion de volumen: una ganancia que va bajando segun los puntos (segundos:dB); se implementa como un Utility a -60 dB cuyo "activo" (curva de actividad del efecto) sube de 0 a 1
        {
            juce::String va = k.volAuto; if (const char* e = std::getenv("HK_VOL")) va = juce::String(e) == "off" ? juce::String() : juce::String(e);
            auto toks = juce::StringArray::fromTokens(va, " ", "");
            if (toks.size() >= 2)
            {
                auto u = pr.fx.add(hk::FX_Util); u->set(0, -60.f); u->srcMask.store(63);
                float tEnd = 0.f; for (auto& t : toks) tEnd = std::max(tEnd, t.upToFirstOccurrenceOf(":", false, false).getFloatValue());
                tEnd = std::max(tEnd, 0.5f) + 0.5f;
                u->envOn.store(true); u->envTime.store(tEnd * 1000.f);
                juce::String cs = "0 0 0;"; float lastAct = 0.f;
                for (auto& t : toks)
                {
                    const float ts = t.upToFirstOccurrenceOf(":", false, false).getFloatValue(), db = juce::jmax(-60.f, t.fromFirstOccurrenceOf(":", false, false).getFloatValue());
                    const float g = std::pow(10.f, db / 20.f), act = std::sqrt(juce::jlimit(0.f, 1.f, (1.f - g) / 0.999f));   // el "activo" del efecto actua al cuadrado en la mezcla (medido: ganancia real = 1 - activo^2): se compensa con la raiz para que los dB de la lista sean los reales
                    cs << juce::String(ts / tEnd, 5) << " " << juce::String(act, 4) << " 0;"; lastAct = act;
                }
                u->envCurve.fromString(cs + "1 " + juce::String(lastAct, 4) + " 0");
            }
        }
    }
}

void HardKickProcessor::applyFactoryPreset(int idx)
{
    idx = juce::jlimit(0, (int) std::size(kPublicPresets) - 1, idx);
    applyInternalPreset(kPublicPresets[idx]);
    currentProgram = idx;
    presetName = factoryPresetNames()[idx];
}

void HardKickProcessor::applyInternalPreset(int idx)
{
    resetToDefaults(); gLvlDb = -14.f;
    if (idx >= 1) setParamReal("t_on", 1.f);   // los presets de fabrica llevan transient (el Init arranca solo con Osc 1)
    currentProgram = idx;
    presetName = allPresetNames()[juce::jlimit(0, allPresetNames().size() - 1, idx)];
    presetInfo = { internalPresetDesc(idx), idx == 0 ? juce::String() : "Any (set Root)", idx == 0 ? juce::String() : "150-160", "Factory" };
    auto S = [this](const char* id, float v) { setParamReal(id, v); };
    auto add = [this](int type, std::initializer_list<std::pair<int, float>> ps)
    { auto u = fx.add(type); for (auto& pr : ps) u->set(type == hk::FX_Punch ? hk::fxPunchToReverbIndex(pr.first) : type == hk::FX_OTT ? hk::fxOttToCompIndex(pr.first) : pr.first, pr.second); return u; };

    auto P = [this](int type, int presetIdx) { auto u = fx.add(type); hk::fxApplyPreset(*u, presetIdx); return u; };
    auto PT = [&P](int type, int presetIdx) { auto u = P(type, presetIdx); u->srcMask.store(63 & ~(2 | 16)); return u; };   // reverb / convolver: la cabeza (Osc 2) y el Transient (el click) pasan secos, sin cola que los emborrone: ahi vive el punch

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
        case 33: // Clipped Raw Kick: modelado sobre un kick de referencia de hardstyle: cuerpo casi cuadrado (clipping simetrico muy fuerte, armonicos impares), pitch rapido,
                 // caida de amplitud plana y corte, segunda onda con muchos armonicos y un transient en dos partes (chasquido de banda ancha + golpe tonal de 300-1000 Hz)
            S("g_root", 29); S("pe_amt", 48); S("pe_time", 75); S("a_dec", 560); S("a_curve", 0.1f); S("a_att", 0.3f);
            S("o1_level", 0.62f); S("o2_on", 1); S("o2_level", 0.33f); S("o2_pos", 0.63f);
            S("t_type", 16); S("t_freq", 480); S("t_dec", 70); S("t_level", 0.32f);
            S("n_on", 1); S("n_level", 0.06f); S("n_dec", 60); S("n_hp", 2500);
            add(hk::FX_Dist, { { 0, 1 }, { 1, 30 }, { 3, 12500 }, { 5, 1 }, { 6, 1 }, { 7, -0.12f } });
            add(hk::FX_Dist, { { 0, 0 }, { 1, 14 }, { 3, 14000 }, { 5, 1 }, { 6, 1 } });
            add(hk::FX_Clip, { { 0, 20 }, { 1, -1.0f }, { 2, 0.f } });
            break;

        // ====================================================================================================== presets nuevos (cabeza + cuerpo, ver applyHeadBody)
        case 34: // Rawstyle Reference Tail: la estructura del kick de referencia: cabeza de ~600 Hz, cuerpo en F1 con clipping duro que entra de golpe, tono a 440 Hz que crece en la cola
        {
            HB h = rawHB(); h.tnLevel = 1.1f; applyHeadBody(*this, h); gFinDrv = 3.f; gFinCeil = -1.5f; hbToneCurve(*this); hbRound(*this, 8.f, 0.3f, 0.f, 0.3f, 0.f, 0.25f, 0.3f, 0.55f); hbTailNoise(*this, 0.8f); hbBody(*this); hbFundCut(*this, h.root, 22.f); hbEq(*this, 300.f, -3.f, 0.7f); hbMove(*this, h.bDelay * 0.001f);
            break;
        }
        case 35: // Rawstyle Screech Sweep: cabeza aguda con sync que se abre y un filtro screech que barre la cabeza (movimiento)
        {
            HB h = rawHB(); h.eoRate = 6; h.root = 30; h.hSemi = 52; h.hAmt = 0.5f; h.hHold = 70; h.hDec = 25; h.hFm = 0.03f; h.noise = 0.7f; h.nHp = 3000;
            applyHeadBody(*this, h);
            S("o2_w2m", hk::W_Sync); S("o2_w2a", 0.15f); hbMod(*this, 5, hk::S_Env1, hk::D_OscBase + hk::OD_N * 1 + hk::OD_W2, 0.45f);
            if (hbEnv("noF1", 0.f) < 0.5f) { S("f1_on", 1); S("f1_type", hk::FT_ScreechBP); S("f1_cut", hbEnv("f1cut", 1400)); S("f1_res", hbEnv("f1res", 0.3f)); S("f1_mix", hbEnv("f1mix", 0.6f)); S("f1_src_o1", 0); S("f1_src_o2", 1); hbMod(*this, 6, hk::S_Env1, hk::D_F1Cut, hbEnv("f1mod", -0.1f)); }
            hbToneCurve(*this, 0.95f); hbRound(*this, 7.5f, 0.3f, 0.15f, 0.25f, 0.f, 1.f); hbTailNoise(*this, 0.9f); hbBody(*this); hbFundCut(*this, h.root, 20.f); hbEq(*this, 300.f, -3.f, 0.7f); hbMove(*this, h.bDelay * 0.001f); P(hk::FX_EQ, 6);
            break;
        }
        case 36: // Rawstyle Growl Head: cabeza larga con formante y FM que "gruñen" (LFO libre), cuerpo del kick de referencia
        {
            HB h = rawHB(); h.pwmDepth = 0.4f; h.pwmRate = 11; h.eoRate = 7.5f; h.root = 30; h.hSemi = 41; h.hAmt = 0.9f; h.hHold = 85; h.hDec = 25; h.hFm = 0.12f; h.noise = 0.4f; h.nHp = 2000;
            applyHeadBody(*this, h);
            S("l1_shape", 0); S("l1_rate", 11); S("l2_shape", 0); S("l2_rate", 6.5f);
            hbMod(*this, 5, hk::S_Lfo1 + 1, hk::D_OscBase + hk::OD_N * 1 + hk::OD_W1, 0.05f);
            S("f1_on", 1); S("f1_type", hk::FT_Formant); S("f1_cut", 700); S("f1_res", 0.6f); S("f1_mix", 0.7f); S("f1_src_o1", 0); S("f1_src_o2", 1); hbMod(*this, 6, hk::S_Lfo1, hk::D_F1Cut, 0.22f);
            hbToneCurve(*this, 0.95f); hbRound(*this, 7.5f, 0.3f, 0.15f, 0.25f, 0.f, 1.f); hbTailNoise(*this, 0.9f); hbBody(*this); hbFundCut(*this, h.root, 20.f); hbEq(*this, 300.f, -3.f, 0.7f); hbMove(*this, h.bDelay * 0.001f);
            break;
        }
        case 37: // Euphoric Punch Drop: gran caida de pitch (punch 150-300 Hz), saturacion tanh redondeada, cabeza corta, reverb al inicio y compresion
        {
            HB h = rawHB(); h.pwmDepth = 0.12f; h.eoSemi = 7; h.eoLevel = 0.6f; h.eoRate = 3; h.eoFade = 150; h.root = 31; h.bLevel = 0.9f; h.bPe = 30; h.bPeTime = 55; h.aDec = 800; h.aCurve = -0.2f; h.bDelay = 0; h.subLv = 0;
            h.hSemi = 36; h.hAmt = 0.3f; h.hHold = 15; h.hDec = 40; h.hFm = 0.05f; h.click = 0.3f; h.clickF = 2600; h.noise = 0.1f; h.nHold = 25; h.nDec = 25; h.nHp = 1000; h.tnLevel = 0.4f; h.tnHarm = 8;
            applyHeadBody(*this, h); hbRound(*this, 7.5f, 0.3f, 0.f, 0.f); hbTailNoise(*this, 0.5f); hbBody(*this); hbEq(*this, 300.f, -3.f, 0.7f); PT(hk::FX_Reverb, 4);   // sin compresor "Punch Glue": su ataque de 20 ms deja pasar los primeros ms y baja la cola ~9 dB = un "golpe" entre el punch y el tail
            break;
        }
        case 38: // Euphoric Lead Tail: cola larga y ancha con octava arriba (unison), convolver de cola de kick y dimension
        {
            HB h = rawHB(); h.pwmDepth = 0.1f; h.eoLevel = 0; h.root = 32; h.bLevel = 0.85f; h.bPe = 26; h.bPeTime = 70; h.aDec = 1200; h.aCurve = -0.15f; h.bDelay = 0; h.subLv = 0; h.tnLevel = 0;
            h.hSemi = 36; h.hAmt = 0.8f; h.hHold = 40; h.hDec = 50; h.click = 0.8f; h.clickF = 2800; h.noise = 0.08f; h.nHold = 30; h.nDec = 30; h.nHp = 1000; h.bDelay = 45; h.subLv = 0.2f;   // cabeza de 45 ms (click + tono medio) y el cuerpo entra de golpe detras = el punch (como el kick de referencia: la cabeza media va antes que el cuerpo grave)
            applyHeadBody(*this, h); gFinDrv = 0.01f; gFinCeil = -1.5f;   // el techo del clip final (-1,5 dB) recorta las agujas que dejan el convolver y el crunch en paralelo
            S("o1_uni", 4); S("o1_det", 0.1f); S("o1_blend", 0.5f); S("o3_on", 1); S("o3_level", 0.16f); S("o3_oct", 1); S("o3_pe", 0.3f);
            hbBody(*this, 30.f, 0.2f, 0, 1); hbEq(*this, 300.f, -3.f, 0.7f); PT(hk::FX_Conv, 1); P(hk::FX_Hyper, 1); hbCrunch(*this, 0.4f, 36.f);
            break;
        }
        case 39: // Hardcore Gabber Slam: caida de pitch muy rapida y profunda, hard clip + wavefold en el cuerpo, cuerpo corto
        {
            HB h = rawHB(); h.pwmDepth = 0.15f; h.pwmRate = 8; h.eoLevel = 0.5f; h.eoRate = 8; h.eoFade = 100; h.root = 34; h.bLevel = 0.95f; h.bPe = 40; h.bPeTime = 45; h.aDec = 420; h.aCurve = -0.35f; h.bDelay = 0; h.subLv = 0; h.hAmt = 0; h.click = 0.7f; h.clickF = 4500; h.clickDec = 3; h.noise = 0.15f; h.nHold = 20; h.nDec = 20; h.nHp = 1500; h.tnLevel = 0.12f;
            applyHeadBody(*this, h);
            { auto w = add(hk::FX_Dist, { { 0, 2 }, { 1, 14 }, { 5, 0.5f }, { 6, 1 } }); w->srcMask.store(1); }
            hbRound(*this, 20.f, 0.2f, 0.f, 0.f); hbTailNoise(*this, 0.4f); hbBody(*this); hbEq(*this, 300.f, -3.f, 0.7f);
            break;
        }
        case 40: // Frenchcore Crusher: caida larga, bitcrush y saturacion extrema en el cuerpo
        {
            HB h = rawHB(); h.pwmDepth = 0.35f; h.pwmRate = 9; h.eoSemi = 1; h.eoRate = 6; h.eoFade = 150; h.root = 31; h.bPe = 34; h.bPeTime = 90; h.aDec = 520; h.aCurve = -0.25f; h.bDelay = 0; h.subLv = 0; h.hSemi = 40; h.hAmt = 0.5f; h.hHold = 30; h.hDec = 30; h.click = 0.6f; h.noise = 0.2f; h.nHold = 40; h.nDec = 25; h.nHp = 1500; h.tnLevel = 0.5f;
            applyHeadBody(*this, h);
            { auto c = P(hk::FX_Crush, 2); c->srcMask.store(1); }
            hbRound(*this, 20.f, 0.2f, 0.f, 0.f); hbTailNoise(*this, 0.4f); hbBody(*this); hbEq(*this, 300.f, -3.f, 0.7f);
            break;
        }
        case 41: // Uptempo Industrial Clang: cabeza metalica (FM inarmonica), mucho ruido, cuerpo duro
        {
            HB h = rawHB(); h.pwmDepth = 0.3f; h.pwmRate = 12; h.eoSemi = 6; h.eoRate = 9; h.eoFade = 200; h.root = 31; h.bPe = 8; h.bPeTime = 50; h.aDec = 800; h.aCurve = 0.05f; h.hSemi = 50; h.hAmt = 0.6f; h.hFm = 0.14f; h.noise = 0.9f; h.nHp = 3000; h.nHold = 100;
            applyHeadBody(*this, h); S("o2_fmratio", 1.41f);
            hbToneCurve(*this, 1.45f); hbRound(*this, 7.5f, 0.3f, 0.15f, 0.25f, 0.4f, 1.f, 0.28f); hbTailNoise(*this, 0.9f); hbBody(*this); hbFundCut(*this, h.root, 20.f); hbEq(*this, 300.f, -3.f, 0.7f); hbMove(*this, h.bDelay * 0.001f, 1300.f, 0.27f, 10.f); P(hk::FX_EQ, 6);
            break;
        }
        case 42: // Gated Rawstyle Chop: cuerpo que se corta en seco (hold + caida rapida)
        {
            HB h = rawHB(); h.root = 30; h.aDec = 40; h.aHold = 190; h.aCurve = -0.5f; h.hSemi = 46; h.hAmt = 0.5f; h.noise = 0.5f; h.tnLevel = 0.6f;
            applyHeadBody(*this, h); hbBody(*this); hbEq(*this, 300.f, -3.f, 0.7f);
            break;
        }
        case 43: // Hybrid Reverb Raw: reverb punch con cola cruda solo al inicio
        {
            HB h = rawHB(); h.root = 31; h.bPe = 12; h.bPeTime = 60; h.aDec = 900; h.aCurve = -0.05f; h.bDelay = 60; h.hHold = 35; h.nHold = 55; h.hSemi = 44; h.hAmt = 0.4f; h.noise = 0.4f;
            applyHeadBody(*this, h); hbToneCurve(*this, 1.45f); hbRound(*this, 7.5f, 0.3f, 0.15f, 0.25f, 0.4f, 1.f, 0.28f); hbTailNoise(*this, 0.9f); hbBody(*this); hbFundCut(*this, h.root, 20.f); hbEq(*this, 300.f, -3.f, 0.7f); hbMove(*this, h.bDelay * 0.001f, 1300.f, 0.27f, 10.f); PT(hk::FX_Reverb, 6);
            break;
        }
        case 44: // Old School Hardstyle: caida de pitch lenta y audible, Zero Square, click brillante
        {
            HB h = rawHB(); h.pwmDepth = 0.15f; h.eoLevel = 0.5f; h.eoFade = 150; h.root = 33; h.bLevel = 0.95f; h.bPe = 42; h.bPeTime = 120; h.aDec = 560; h.aCurve = -0.35f; h.bDelay = 0; h.subLv = 0; h.hAmt = 0; h.click = 0.7f; h.clickF = 4200; h.noise = 0.12f; h.nHold = 20; h.nDec = 20; h.nHp = 1500; h.tnLevel = 0.12f;
            applyHeadBody(*this, h);
            S("o2_on", 1); S("o2_level", 0.22f); S("o2_w1m", hk::W_Fold); S("o2_w1a", 0.3f); S("o2_pos", 0.5f);
            { auto z = add(hk::FX_Dist, { { 0, 22 }, { 1, 18 }, { 5, 1 }, { 6, 1 } }); z->srcMask.store(1 | 2); }
            {   // el clipper del cuerpo tambien recorta el Osc 2 (onda plegada) ya distorsionado: el Zero Square suma agujas y el clip las funde con el cuerpo en una sola onda
                const size_t n0 = fx.snapshot().size(); hbBody(*this, 14.f, 0.6f, 0, 1);
                auto v = fx.snapshot(); for (size_t i = n0; i < v.size(); ++i) if (v[i]->type == hk::FX_Clip) v[i]->srcMask.store(v[i]->srcMask.load() | 2);
            }
            hbEq(*this, 300.f, -3.f, 0.7f); P(hk::FX_EQ, 5);
            break;
        }
        case 45: // Modern Raw Mid Scoop: cabeza fuerte, hueco en 400 Hz y aire
        {
            HB h = rawHB(); h.root = 30; h.bDelay = 85; h.hSemi = 50; h.hAmt = 0.55f; h.hHold = 60; h.noise = 0.6f; h.nHp = 3000; h.nHold = 80;
            applyHeadBody(*this, h); hbToneCurve(*this, 1.45f); hbRound(*this, 7.5f, 0.3f, 0.15f, 0.25f, 0.f, 1.f); hbTailNoise(*this, 0.9f); hbBody(*this); hbFundCut(*this, h.root, 20.f); hbEq(*this, 300.f, -3.f, 0.7f, 420.f, -6.f, 1.2f); hbMove(*this, h.bDelay * 0.001f, 1300.f, 0.27f, 10.f); P(hk::FX_EQ, 6);
            break;
        }
        case 46: // Asym Crunch Raw: distorsiones asimetricas en serie (armonicos pares e impares) antes del clip
        {
            HB h = rawHB(); h.pwmDepth = 0.5f; h.pwmRate = 4; h.eoSemi = 4; h.eoRate = 5; h.root = 30; h.bPe = 14; h.bPeTime = 60; h.aDec = 900; h.aCurve = 0.f; h.bDelay = 70; h.hHold = 45; h.nHold = 65; h.hSemi = 43; h.hAmt = 0.5f; h.hFm = 0.2f; h.noise = 0.5f;
            applyHeadBody(*this, h); hbTailNoise(*this, 0.3f);
            { auto a = add(hk::FX_Dist, { { 0, 15 }, { 1, 26 }, { 5, 1 }, { 6, 1 }, { 7, 0.4f } }); a->srcMask.store(1); if (gNoiseIn) hbGateIn(a, 8);
              const float uc = hbEnv("ucEnd", 0.45f), ucA = hbEnv("ucT0", 0.3f), ucB = hbEnv("ucT1", 0.5f); gUcEnd = uc; gUcT0 = ucA; gUcT1 = ucB; gUcSingle = uc < 0.999f; if (uc < 0.999f) hbUcCurve(a, uc, ucA, ucB, gNoiseIn);   // la cola se redondea: las distorsiones y el clip final se van desactivando   // el ruido de la cola entra aqui (antes de que la cuadrada ya este formada)   // las distorsiones asimetricas solo muerden el cuerpo (osc 1)
              auto b = add(hk::FX_Dist, { { 0, 6 }, { 1, 14 }, { 5, 0.7f }, { 6, 1 }, { 7, -0.3f } }); b->srcMask.store(1); if (gUcSingle) hbUcCurve(b, gUcEnd, gUcT0, gUcT1, false); }
            { auto g = add(hk::FX_Gate, { { 0, -7 }, { 1, 0.05f }, { 2, 0 }, { 3, 8 }, { 4, -80 } }); g->srcMask.store(1 | 4); }   // puerta antes del clip: cuando el oscilador termina, el bloqueador de DC de las distorsiones asimetricas deja una cola de DC (-20 dB) que el clip x16 convertia en un "thump" de 0,2 s; con el umbral en -7 dB (la cuadrada saturada va a ~-2 dB) se cierra en cuanto la nota acaba
            hbBody(*this, 24.f, 0.f, 0, 1); hbEq(*this, 300.f, -3.f, 0.7f); hbMove(*this, h.bDelay * 0.001f);
            break;
        }
        case 47: // Clean Tight Punch: poca distorsion (tanh redondo), pegada y cuerpo limpio con un toque de cinta
        {
            HB h = rawHB(); h.pwmDepth = 0.08f; h.eoSemi = 7; h.eoLevel = 0.3f; h.eoRate = 2; h.eoFade = 200; h.root = 31; h.bLevel = 0.9f; h.bPe = 28; h.bPeTime = 60; h.aDec = 420; h.aCurve = -0.4f; h.bDelay = 0; h.subLv = 0; h.hSemi = 38; h.hAmt = 0.4f; h.hHold = 15; h.hDec = 25; h.hFm = 0.f; h.click = 0.5f; h.clickF = 3600; h.noise = 0.06f; h.nHold = 15; h.nDec = 15; h.nHp = 1000; h.tnLevel = 0.1f;
            applyHeadBody(*this, h); hbBody(*this, 12.f, 0.8f, 0, 1); hbEq(*this, 300.f, -3.f, 0.7f); P(hk::FX_Sat, 3);   // clip moderado de verdad (12 dB, blando): cuadrada redondeada, no una cuadrada dura
            break;
        }
        case 48: // Long Tail Harmonic: cola larga con un tono armonico muy presente que sigue sonando y convolver armonico
        {
            HB h = rawHB(); h.pwmDepth = 0.3f; h.pwmRate = 3; h.eoLevel = 1.f; h.eoRate = 3; h.eoFade = 150; h.root = 29; h.aDec = 1300; h.aCurve = -0.15f; h.hAmt = 0.3f; h.noise = 0.35f; 
            applyHeadBody(*this, h); hbRound(*this, 7.5f, 0.3f, 0.f, 0.f, 0.f, 1.f); hbTailNoise(*this, 0.5f); hbBody(*this); hbEq(*this, 300.f, -3.f, 0.7f); P(hk::FX_Sat, 4); PT(hk::FX_Conv, 2);
            break;
        }
        case 49: // Punch Shaper Raw: shaper que resalta el golpe y compresion fuerte
        {
            HB h = rawHB(); h.root = 30; h.bDelay = 45; h.hHold = 20; h.nHold = 40; h.bPe = 20; h.bPeTime = 50; h.hAmt = 0.3f; h.noise = 0.4f; h.click = 0.4f;
            applyHeadBody(*this, h); hbToneCurve(*this, 1.45f); hbRound(*this, 7.5f, 0.3f, 0.15f, 0.25f, 0.f, 1.f); hbTailNoise(*this, 0.9f); hbBody(*this); hbFundCut(*this, h.root, 20.f); hbEq(*this, 300.f, -3.f, 0.7f); hbMove(*this, h.bDelay * 0.001f, 1300.f, 0.27f, 10.f); { auto sh = P(hk::FX_Shaper, 2); sh->set(0, 3.f); sh->set(1, 0.f); }
            break;
        }

        // ---------------- presets v5.9 (50-61): recetas ajustadas automaticamente contra 14 kicks de referencia (espectrograma por bandas + ~18 medidas: click, cabeza, armonicos, M/S, cola) ----------------
        case 50: // Raw Reverb Tail: raw clasico con cola larga de reverb (kick de tutorial, E)
        {
            NK k; k.h = rawHB(); k.h.root = 28.f;
            k.h.aCurve = 0.f; k.h.aDec = 4500.f; k.h.bDelay = 112.f; k.h.bPe = 18.f; k.h.bPeTime = 92.5f; k.h.click = 0.3375f; k.h.clickDec = 0.6f; k.h.clickF = 6675.f; k.h.eoLevel = 0.f; k.h.hAmt = 0.7875f; k.h.hCurve = -1.f; k.h.hDec = 1.f; k.h.hFm = 0.2f; k.h.hHold = 88.f; k.h.hPf = 0.f; k.h.hPos = 0.125f; k.h.hSag = 3.f; k.h.hSagMs = 110.f; k.h.hSemi = 37.25f; k.h.nDec = 22.375f; k.h.nHold = 69.25f; k.h.nHp = 800.f; k.h.noise = 0.5125f; k.h.pCurve = -0.1f; k.h.pwmDepth = 0.1f; k.h.root = 29.f; k.h.subGap = 0.f; k.h.subLv = 0.5f; k.h.swEnd = 3.f; k.h.sweep = 14.f; k.h.sweepMs = 55.f; k.h.tnLevel = 0.f;
            k.asym = 0.175f; k.clkGain = 0.f; k.crDrv = 38.f; k.crM0 = 0.15f; k.crMix = 0.85f; k.crT0 = 0.2375f; k.crT1 = 0.275f; k.det1 = 0.f; k.det2 = 0.015f; k.drv = 31.5f; k.eqG = 1.125f; k.hCut = 5.75f; k.hCutF = 5550.f; k.hGap = 0.75f; k.hdD = 5.f; k.hdRise = 45.f; k.hdT0 = 8.5f; k.hyDim = 0.1f; k.hyMix = 0.1625f; k.mq0 = 1.f; k.mq1 = 1.5f; k.mq2 = 1.f; k.mq3 = -3.5f; k.mq4 = -6.f; k.mq5 = 2.f; k.mq6 = 0.f; k.mq7 = -2.5f; k.nWidth = 0.4f; k.rvDamp = 0.5625f; k.rvHigh = 18500.f; k.rvLow = 195.f; k.rvM0 = 0.8375f; k.rvMix = 0.9f; k.rvSize = 0.9625f; k.rvT0 = 0.25f; k.rvT1 = 0.3f; k.soft = 1.f; k.tcDrv = 0.f; k.trAtt = 2.f; k.trSpd = 0.5f; k.trSus = 0.f; k.uni1 = 1; k.wobDb = 9.f; k.wobF = 1900.f; k.wobQ = 0.4f; k.wobRate = 3.9f; k.rvType = 3.f; k.lvl = -2.1f;
            k.volAuto = "0.20:0.0 1.05:-4.3 1.15:-5.7 1.45:-4.7 1.88:-9.8 2.88:-26.2 3.12:-33.0 3.62:-52.4 3.88:-60.0";
            buildNewKick(*this, k); break;
        }
        case 51: // Raw Classic: raw F# con cola de reverb media (RJCT)
        {
            NK k; k.h = rawHB(); k.h.root = 30.f;
            k.h.aCurve = 0.1f; k.h.aDec = 1512.5f; k.h.bDelay = 157.f; k.h.bPe = 10.75f; k.h.bPeTime = 94.375f; k.h.click = 1.f; k.h.clickDec = 3.7f; k.h.clickF = 8000.f; k.h.eoLevel = 0.f; k.h.hAmt = 0.775f; k.h.hCurve = -0.3125f; k.h.hDec = 1.f; k.h.hFm = 0.f; k.h.hHold = 120.f; k.h.hPf = 0.f; k.h.hPos = 0.f; k.h.hSag = 5.f; k.h.hSagMs = 90.f; k.h.hSemi = 39.5f; k.h.nDec = 29.625f; k.h.nHold = 97.75f; k.h.nHp = 500.f; k.h.noise = 0.75f; k.h.pCurve = -0.6f; k.h.pwmDepth = 0.f; k.h.subGap = 6.f; k.h.subLv = 0.625f; k.h.swEnd = 4.5f; k.h.sweep = 18.f; k.h.sweepMs = 145.f; k.h.tnLevel = 0.f;
            k.asym = 0.2875f; k.clkGain = 0.f; k.crDrv = 32.f; k.crM0 = 1.f; k.crMix = 0.35f; k.crT0 = 0.25f; k.crT1 = 0.35f; k.det1 = 0.115f; k.det2 = 0.0775f; k.drv = 15.f; k.eqG = -0.75f; k.hCut = 11.f; k.hCutF = 1037.5f; k.hGap = 2.25f; k.hdD = 6.5f; k.hdRise = 45.f; k.hdT0 = 5.5f; k.hyDim = 0.65f; k.hyMix = 0.125f; k.mq0 = 2.f; k.mq1 = -1.f; k.mq2 = 1.5f; k.mq3 = -1.5f; k.mq4 = 2.5f; k.mq5 = -5.f; k.mq6 = -0.5f; k.mq7 = 8.5f; k.nWidth = 0.2f; k.rvDamp = 0.8625f; k.rvHigh = 13000.f; k.rvLow = 90.f; k.rvM0 = 0.35f; k.rvMix = 0.7f; k.rvSize = 0.375f; k.rvT0 = 0.175f; k.rvT1 = 0.8f; k.soft = 0.7f; k.tcDrv = 0.f; k.trAtt = -1.f; k.trSpd = 0.5f; k.trSus = 0.f; k.uni1 = 4; k.wobDb = 3.375f; k.wobF = 3550.f; k.wobQ = 0.55f; k.wobRate = 2.7f; k.lvl = -3.4f;
            k.volAuto = "1.40:0.0 1.60:-60.0";
            buildNewKick(*this, k); break;
        }
        case 52: // Generic Hard Gated: cola corta cortada con puerta (Wiqtory, G)
        {
            NK k; k.h = rawHB(); k.h.root = 31.f;
            k.h.aCurve = 0.1f; k.h.aDec = 1100.f; k.h.bDelay = 109.5f; k.h.bPe = 10.75f; k.h.bPeTime = 107.5f; k.h.click = 0.95f; k.h.clickDec = 0.7f; k.h.clickF = 7000.f; k.h.eoLevel = 0.f; k.h.hAmt = 0.65f; k.h.hCurve = -0.6625f; k.h.hDec = 15.f; k.h.hFm = 0.f; k.h.hHold = 83.f; k.h.hPf = 0.f; k.h.hPos = 0.f; k.h.hSag = 2.f; k.h.hSagMs = 60.f; k.h.hSemi = 46.25f; k.h.nDec = 38.75f; k.h.nHold = 107.25f; k.h.nHp = 600.f; k.h.noise = 1.f; k.h.pCurve = 0.2f; k.h.pwmDepth = 0.025f; k.h.subGap = 0.f; k.h.subLv = 0.7625f; k.h.swEnd = 1.5f; k.h.sweep = 40.f; k.h.sweepMs = 77.5f; k.h.tnLevel = 0.f;
            k.asym = 0.f; k.clkGain = 0.f; k.crDrv = 38.f; k.crM0 = 0.25f; k.crMix = 0.35f; k.crT0 = 0.275f; k.crT1 = 0.575f; k.det1 = 0.1525f; k.det2 = 0.4f; k.drv = 36.f; k.eqG = -7.875f; k.gateS = 0.3875f; k.hBurst = 16.f; k.hBurstMs = 3.f; k.hCut = 11.f; k.hCutF = 2725.f; k.hGap = 1.75f; k.hdD = 3.5f; k.hdRise = 60.f; k.hdT0 = 14.5f; k.hyDim = 0.475f; k.hyMix = 0.f; k.mq0 = -1.f; k.mq1 = 2.f; k.mq2 = -2.f; k.mq3 = 2.f; k.mq4 = 0.5f; k.mq5 = 3.f; k.mq6 = 2.5f; k.mq7 = -3.5f; k.nWidth = 0.5f; k.soft = 0.f; k.tcDrv = 2.f; k.trAtt = -1.f; k.trSpd = 0.5f; k.trSus = 0.f; k.uni1 = 2; k.lvl = -2.9f;
            buildNewKick(*this, k); break;
        }
        case 53: // Short Punch: cabeza corta y armonicos pares (PVC, G#)
        {
            NK k; k.h = rawHB(); k.h.root = 32.f;
            k.h.aCurve = 0.1f; k.h.aDec = 1100.f; k.h.bDelay = 40.f; k.h.bPe = 10.125f; k.h.bPeTime = 45.f; k.h.click = 1.f; k.h.clickDec = 5.6f; k.h.clickF = 4275.f; k.h.eoLevel = 0.f; k.h.hAmt = 0.875f; k.h.hCurve = 0.5f; k.h.hDec = 26.f; k.h.hFm = 0.0375f; k.h.hHold = 130.f; k.h.hPf = 0.f; k.h.hPos = 0.f; k.h.hSag = 6.f; k.h.hSagMs = 110.f; k.h.hSemi = 44.f; k.h.nDec = 3.25f; k.h.nHold = 2.f; k.h.nHp = 600.f; k.h.noise = 0.95f; k.h.pCurve = -0.2f; k.h.pwmDepth = 0.1625f; k.h.subGap = 12.f; k.h.subLv = 0.725f; k.h.swEnd = 12.f; k.h.sweep = 38.f; k.h.sweepMs = 118.75f; k.h.tnLevel = 0.f;
            k.asym = 0.f; k.clkGain = 1.f; k.crDrv = 25.f; k.crM0 = 0.f; k.crMix = 0.525f; k.crT0 = 0.3375f; k.crT1 = 0.35f; k.det1 = 0.31f; k.det2 = 0.385f; k.drv = 20.25f; k.eqG = 3.f; k.gateS = 0.38125f; k.hBurst = 6.f; k.hBurstMs = 6.5f; k.hCut = 8.f; k.hCutF = 4650.f; k.hGap = 3.f; k.hdD = 9.5f; k.hdRise = 35.f; k.hdT0 = 10.f; k.hyDim = 1.f; k.hyMix = 0.15f; k.mq0 = -1.f; k.mq1 = 0.5f; k.mq2 = -5.5f; k.mq3 = 5.f; k.mq4 = 1.f; k.mq5 = 6.f; k.mq6 = 0.f; k.mq7 = 7.5f; k.nWidth = 0.575f; k.soft = 0.9f; k.tcDrv = 8.f; k.trAtt = -3.f; k.trSpd = 0.25f; k.trSus = -6.f; k.uni1 = 2; k.lvl = -3.6f;
            buildNewKick(*this, k); break;
        }
        case 54: // Epic Long Tail: cola de reverb muy larga (RAPTVRE, F#)
        {
            NK k; k.h = rawHB(); k.h.root = 30.f;
            k.h.aCurve = 0.f; k.h.aDec = 5000.f; k.h.bDelay = 112.f; k.h.bPe = 20.25f; k.h.bPeTime = 96.25f; k.h.click = 0.375f; k.h.clickDec = 0.8f; k.h.clickF = 7200.f; k.h.eoLevel = 0.f; k.h.hAmt = 0.5f; k.h.hCurve = -0.0375f; k.h.hDec = 36.25f; k.h.hFm = 0.025f; k.h.hHold = 83.f; k.h.hPf = 0.f; k.h.hPos = 0.25f; k.h.hSag = 0.f; k.h.hSagMs = 110.f; k.h.hSemi = 38.75f; k.h.nDec = 65.f; k.h.nHold = 114.f; k.h.nHp = 925.f; k.h.noise = 0.9f; k.h.pCurve = -0.3f; k.h.pwmDepth = 0.025f; k.h.subGap = 0.f; k.h.subLv = 0.2875f; k.h.swEnd = 6.f; k.h.sweep = 40.f; k.h.sweepMs = 81.25f; k.h.tnLevel = 0.f;
            k.asym = 0.f; k.clkGain = 0.f; k.crDrv = 26.f; k.crM0 = 0.35f; k.crMix = 0.45f; k.crT0 = 0.075f; k.crT1 = 0.2f; k.det1 = 0.f; k.det2 = 0.f; k.drv = 18.5f; k.eqG = -1.3125f; k.hBurst = 6.f; k.hBurstMs = 5.f; k.hCut = 3.75f; k.hCutF = 5550.f; k.hGap = 2.875f; k.hdD = 6.5f; k.hdRise = 65.f; k.hdT0 = 17.5f; k.hyDim = 0.5f; k.hyMix = 0.f; k.mq0 = 0.5f; k.mq1 = -6.5f; k.mq2 = -1.f; k.mq3 = -2.5f; k.mq4 = -4.5f; k.mq5 = -2.5f; k.mq6 = 1.f; k.mq7 = -4.f; k.nWidth = 0.55f; k.rvDamp = 0.5125f; k.rvHigh = 11000.f; k.rvLow = 40.f; k.rvM0 = 0.5375f; k.rvMix = 0.2f; k.rvSize = 1.f; k.rvT0 = 0.425f; k.rvT1 = 1.75f; k.soft = 0.425f; k.tcDrv = 0.f; k.trAtt = -2.f; k.trSpd = 0.5f; k.trSus = 0.f; k.uni1 = 1; k.wobDb = 7.125f; k.wobF = 700.f; k.wobQ = 0.85f; k.wobRate = 3.3f; k.rvType = 3.f; k.lvl = -4.7f;
            k.volAuto = "0.20:0.0 0.55:-3.4 1.15:-1.4 1.45:-4.6 2.38:-7.5 2.88:-10.7 3.12:-14.5 3.38:-23.0 3.88:-43.8 4.38:-60.0";
            buildNewKick(*this, k); break;
        }
        case 55: // Kortex Chop: click largo y cola corta, armonicos pares (RY KORTEX, B)
        {
            NK k; k.h = rawHB(); k.h.root = 35.f;
            k.h.aCurve = 0.1f; k.h.aDec = 1100.f; k.h.bDelay = 127.f; k.h.bPe = 9.75f; k.h.bPeTime = 55.f; k.h.click = 0.625f; k.h.clickDec = 2.6f; k.h.clickF = 9975.f; k.h.eoLevel = 0.f; k.h.hAmt = 0.9f; k.h.hCurve = 0.1875f; k.h.hDec = 4.f; k.h.hFm = 0.175f; k.h.hHold = 99.f; k.h.hPf = 0.06f; k.h.hPos = 0.5f; k.h.hSag = 1.f; k.h.hSagMs = 80.f; k.h.hSemi = 30.75f; k.h.nDec = 10.625f; k.h.nHold = 23.25f; k.h.nHp = 700.f; k.h.noise = 0.825f; k.h.pCurve = 0.000000f; k.h.pwmDepth = 0.5125f; k.h.subGap = 0.f; k.h.subLv = 0.2375f; k.h.swEnd = 6.f; k.h.sweep = 24.f; k.h.sweepMs = 66.25f; k.h.tnLevel = 0.f;
            k.asym = 0.f; k.chord = 1; k.clkGain = 0.f; k.crDrv = 36.f; k.crM0 = 0.65f; k.crMix = 0.175f; k.crT0 = 0.1625f; k.crT1 = 0.6875f; k.det1 = 0.325f; k.det2 = 0.175f; k.drv = 29.25f; k.eqG = -7.3125f; k.gateS = 0.35f; k.hCut = 19.5f; k.hCutF = 1650.f; k.hGap = 5.5f; k.hdD = 14.f; k.hdRise = 50.f; k.hdT0 = 10.f; k.hyDim = 0.55f; k.hyMix = 0.2f; k.key = 6.f; k.mq0 = 5.5f; k.mq1 = 5.5f; k.mq2 = -2.f; k.mq3 = -3.5f; k.mq4 = 2.f; k.mq5 = 7.5f; k.mq6 = 6.5f; k.mq7 = 12.f; k.nWidth = 0.35f; k.oct = 2.f; k.res = 0.425f; k.ring = 1.15f; k.soft = 0.f; k.tcDrv = 8.f; k.trAtt = 5.f; k.trSpd = 0.5f; k.trSus = 0.f; k.uni1 = 4; k.lvl = -2.8f;
            k.volAuto = "0.20:0.0 0.55:-0.8 0.85:-3.7 0.95:-7.0 1.05:-17.4 1.25:-47.0 1.35:-55.2 1.45:-58.6 1.75:-60.0";
            buildNewKick(*this, k); break;
        }
        case 56: // Rumble Sub: grave limpio, sin crunch (LLISO Rumble, F)
        {
            NK k; k.h = rawHB(); k.h.root = 29.f;
            k.h.aCurve = -0.4625f; k.h.aDec = 1237.5f; k.h.bDelay = 72.f; k.h.bPe = 16.75f; k.h.bPeTime = 107.5f; k.h.click = 0.725f; k.h.clickDec = 5.6f; k.h.clickF = 2075.f; k.h.eoLevel = 0.f; k.h.hAmt = 0.85f; k.h.hCurve = -0.575f; k.h.hDec = 3.5f; k.h.hFm = 0.025f; k.h.hHold = 26.f; k.h.hPf = 0.f; k.h.hPos = 0.f; k.h.hSemi = 35.f; k.h.nDec = 5.f; k.h.nHold = 26.5f; k.h.nHp = 500.f; k.h.noise = 0.7f; k.h.pCurve = -0.15f; k.h.pwmDepth = 0.f; k.h.subGap = 6.f; k.h.subLv = 0.95f; k.h.swEnd = 4.5f; k.h.sweep = 26.f; k.h.sweepMs = 115.f; k.h.tnLevel = 0.f;
            k.asym = 0.5f; k.clkGain = 7.75f; k.crDrv = 18.f; k.crM0 = 0.05f; k.crMix = 0.075f; k.crT0 = 0.2125f; k.crT1 = 0.5375f; k.det1 = 0.13f; k.det2 = 0.265f; k.drv = 4.f; k.eqG = 0.375f; k.hBurst = 12.f; k.hBurstMs = 3.f; k.hCut = 11.f; k.hCutF = 1100.f; k.hGap = 3.5f; k.hdD = 3.5f; k.hdRise = 45.f; k.hdT0 = 11.5f; k.hyDim = 0.25f; k.hyMix = 0.f; k.mq0 = 7.f; k.mq1 = 5.5f; k.mq2 = 0.f; k.mq3 = 0.5f; k.mq4 = 2.f; k.mq5 = 8.f; k.mq6 = 5.f; k.mq7 = 1.f; k.nWidth = 0.25f; k.soft = 1.f; k.tcDrv = 1.f; k.trAtt = 3.f; k.trSpd = 0.875f; k.trSus = -5.5f; k.uni1 = 2; k.lvl = -2.5f;
            buildNewKick(*this, k); break;
        }
        case 57: // Wide Even Punch: cabeza larga, medios anchos (kicks 2, C)
        {
            NK k; k.h = rawHB(); k.h.root = 24.f;
            k.h.aCurve = 0.1f; k.h.aDec = 1100.f; k.h.bDelay = 180.f; k.h.bPe = 11.25f; k.h.bPeTime = 70.f; k.h.click = 1.f; k.h.clickDec = 6.f; k.h.clickF = 5300.f; k.h.eoLevel = 0.f; k.h.hAmt = 0.75f; k.h.hCurve = 0.5f; k.h.hDec = 11.5f; k.h.hFm = 0.1375f; k.h.hHold = 130.f; k.h.hPf = 0.08f; k.h.hPos = 0.5f; k.h.hSag = 5.f; k.h.hSagMs = 160.f; k.h.hSemi = 42.5f; k.h.nDec = 19.25f; k.h.nHold = 116.f; k.h.nHp = 1600.f; k.h.noise = 0.85f; k.h.pCurve = -0.4f; k.h.pwmDepth = 0.2f; k.h.subGap = 0.f; k.h.subLv = 0.7875f; k.h.swEnd = 4.5f; k.h.sweep = 18.f; k.h.sweepMs = 142.5f; k.h.tnLevel = 0.f;
            k.asym = 0.f; k.clkGain = 0.f; k.crDrv = 30.f; k.crM0 = 1.f; k.crMix = 0.875f; k.crT0 = 0.05f; k.crT1 = 0.2f; k.det1 = 0.2425f; k.det2 = 0.1275f; k.drv = 31.5f; k.eqG = -0.9375f; k.gateS = 0.45f; k.hCut = 5.f; k.hCutF = 1800.f; k.hGap = 1.5f; k.hdD = 3.5f; k.hdRise = 65.f; k.hdT0 = 8.5f; k.hyDim = 0.45f; k.hyMix = 0.f; k.mq0 = -3.f; k.mq1 = 2.f; k.mq2 = -1.f; k.mq3 = -4.5f; k.mq4 = 0.5f; k.mq5 = -2.5f; k.mq6 = -5.f; k.mq7 = 5.5f; k.nWidth = 0.6f; k.soft = 0.2f; k.tcDrv = 3.f; k.trAtt = 1.f; k.trSpd = 0.5f; k.trSus = 0.f; k.uni1 = 3; k.lvl = -3.4f;
            buildNewKick(*this, k); break;
        }
        case 58: // Noise Head: cabeza de ruido con caida de tono fuerte (Vertile, F#)
        {
            NK k; k.h = rawHB(); k.h.root = 30.f;
            k.h.aCurve = 0.1625f; k.h.aDec = 362.5f; k.h.bDelay = 142.f; k.h.bPe = 17.25f; k.h.bPeTime = 130.f; k.h.click = 0.825f; k.h.clickDec = 20.f; k.h.clickF = 5300.f; k.h.eoLevel = 0.f; k.h.hAmt = 0.625f; k.h.hCurve = 0.45f; k.h.hDec = 13.75f; k.h.hFm = 0.175f; k.h.hHold = 90.f; k.h.hPf = 0.f; k.h.hPos = 0.375f; k.h.hSag = 5.f; k.h.hSagMs = 130.f; k.h.hSemi = 44.f; k.h.nDec = 5.f; k.h.nHold = 32.25f; k.h.nHp = 2575.f; k.h.noise = 0.95f; k.h.pCurve = 0.1f; k.h.pwmDepth = 0.075f; k.h.subGap = 0.f; k.h.subLv = 0.2875f; k.h.swEnd = 18.f; k.h.sweep = 32.f; k.h.sweepMs = 107.5f; k.h.tnLevel = 0.f;
            k.asym = 0.f; k.clkGain = 0.f; k.crDrv = 36.f; k.crM0 = 0.75f; k.crMix = 0.875f; k.crT0 = 0.1625f; k.crT1 = 0.3125f; k.det1 = 0.145f; k.det2 = 0.58f; k.drv = 30.75f; k.eqG = -9.f; k.hCut = 10.5f; k.hCutF = 1250.f; k.hGap = 1.75f; k.hdD = 3.5f; k.hdRise = 55.f; k.hdT0 = 14.5f; k.hyDim = 1.f; k.hyMix = 0.3f; k.mq0 = 2.5f; k.mq1 = -6.5f; k.mq2 = 0.f; k.mq3 = -3.f; k.mq4 = 1.5f; k.mq5 = -5.f; k.mq6 = -7.5f; k.mq7 = -5.f; k.nWidth = 0.3f; k.soft = 0.35f; k.tcDrv = 1.f; k.trAtt = 5.f; k.trSpd = 0.5f; k.trSus = 0.f; k.uni1 = 4; k.lvl = -6.f;
            buildNewKick(*this, k); break;
        }
        case 59: // Euphoric Long: cola larguisima y suave (Untitled, F#)
        {
            NK k; k.h = rawHB(); k.h.root = 30.f;
            k.h.aCurve = 0.f; k.h.aDec = 7500.f; k.h.bDelay = 112.f; k.h.bPe = 11.25f; k.h.bPeTime = 79.375f; k.h.click = 0.9f; k.h.clickDec = 0.5f; k.h.clickF = 7375.f; k.h.eoLevel = 0.f; k.h.hAmt = 0.2f; k.h.hCurve = -0.5625f; k.h.hDec = 41.25f; k.h.hFm = 0.05f; k.h.hHold = 125.f; k.h.hPf = 0.f; k.h.hPos = 0.f; k.h.hSag = 0.f; k.h.hSagMs = 130.f; k.h.hSemi = 44.f; k.h.nDec = 51.25f; k.h.nHold = 96.5f; k.h.nHp = 500.f; k.h.noise = 0.55f; k.h.pCurve = -0.000000f; k.h.pwmDepth = 0.f; k.h.subGap = 0.f; k.h.subLv = 0.225f; k.h.swEnd = 3.f; k.h.sweep = 37.f; k.h.sweepMs = 58.75f; k.h.tnLevel = 0.f;
            k.asym = 0.1f; k.clkGain = 1.f; k.crDrv = 19.f; k.crM0 = 1.f; k.crMix = 0.325f; k.crT0 = 0.05f; k.crT1 = 0.2f; k.det1 = 0.f; k.det2 = 0.f; k.drv = 18.25f; k.eqG = -0.375f; k.hBurst = 14.f; k.hBurstMs = 5.f; k.hCut = 12.f; k.hCutF = 950.f; k.hGap = 0.375f; k.hdD = 3.5f; k.hdRise = 55.f; k.hdT0 = 13.f; k.hyDim = 0.475f; k.hyMix = 0.1625f; k.mq0 = 3.5f; k.mq1 = 3.f; k.mq2 = 1.f; k.mq3 = -1.5f; k.mq4 = -1.5f; k.mq5 = 1.5f; k.mq6 = 2.5f; k.mq7 = -1.5f; k.nWidth = 0.2f; k.rvDamp = 0.68125f; k.rvHigh = 18000.f; k.rvLow = 125.f; k.rvM0 = 0.575f; k.rvMix = 0.48f; k.rvSize = 0.825f; k.rvT0 = 0.175f; k.rvT1 = 0.3f; k.soft = 1.f; k.tcDrv = 5.f; k.trAtt = 1.f; k.trSpd = 0.5f; k.trSus = 0.f; k.uni1 = 1; k.wobDb = 6.75f; k.wobF = 1150.f; k.wobQ = 0.475f; k.wobRate = 4.5f; k.rvType = 3.f; k.lvl = -1.9f;
            k.volAuto = "0.20:0.0 0.35:-0.8 0.55:-6.6 0.65:-8.3 0.95:-6.1 1.62:-11.8 3.12:-16.9 5.88:-28.6 6.38:-60.0";
            buildNewKick(*this, k); break;
        }
        case 60: // Color Kick (Chroma): resonador de acorde Sus4 agudo (LLISO Color Kick, A)
        {
            NK k; k.h = rawHB(); k.h.root = 33.f;
            k.h.aCurve = 0.1f; k.h.aDec = 1100.f; k.h.bDelay = 149.5f; k.h.bPe = 10.5f; k.h.bPeTime = 40.f; k.h.click = 0.95f; k.h.clickDec = 6.f; k.h.clickF = 2475.f; k.h.eoLevel = 0.f; k.h.hAmt = 0.4f; k.h.hCurve = -0.000000f; k.h.hDec = 3.5f; k.h.hFm = 0.15f; k.h.hHold = 107.f; k.h.hPf = 0.06f; k.h.hPos = 0.f; k.h.hSag = 1.f; k.h.hSagMs = 110.f; k.h.hSemi = 47.f; k.h.nDec = 7.625f; k.h.nHold = 33.25f; k.h.nHp = 500.f; k.h.noise = 1.f; k.h.pCurve = 0.15f; k.h.pwmDepth = 0.175f; k.h.subGap = 3.f; k.h.subLv = 1.f; k.h.swEnd = 2.25f; k.h.sweep = 24.f; k.h.sweepMs = 81.25f; k.h.tnLevel = 0.f;
            k.asym = 0.f; k.chord = 7; k.clkGain = 6.f; k.crDrv = 36.f; k.crM0 = 0.55f; k.crMix = 0.65f; k.crT0 = 0.2125f; k.crT1 = 0.9125f; k.det1 = 0.2425f; k.det2 = 0.12f; k.drv = 28.f; k.eqG = -9.f; k.gateS = 0.37f; k.hCut = 9.f; k.hCutF = 4525.f; k.hGap = 1.f; k.hdD = 2.f; k.hdRise = 35.f; k.hdT0 = 10.f; k.hyDim = 0.5f; k.hyMix = 0.f; k.key = 4.f; k.mq0 = -1.5f; k.mq1 = 0.f; k.mq2 = -0.5f; k.mq3 = -1.5f; k.mq4 = -2.5f; k.mq5 = 1.5f; k.mq6 = -2.5f; k.mq7 = -3.5f; k.nWidth = 0.4f; k.oct = 4.f; k.res = 0.4625f; k.ring = 1.1f; k.soft = 0.725f; k.tcDrv = 2.f; k.trAtt = 4.f; k.trSpd = 0.5f; k.trSus = 0.f; k.uni1 = 4; k.chord = 7; k.key = 4.f; k.oct = 4.f; k.ring = 0.8f; k.lvl = -4.8f;
            k.volAuto = "0.20:0.0 0.35:-4.4 0.45:-5.3 0.55:-9.1 0.65:-16.7 0.85:-46.1 0.95:-54.8 1.05:-58.4 1.35:-60.0";
            buildNewKick(*this, k); break;
        }
        case 61: // Zaag: grave tipo diente de sierra, cabeza corta, cortado (E)
        {
            NK k; k.h = rawHB(); k.h.root = 28.f;
            k.h.aCurve = 0.1f; k.h.aDec = 1100.f; k.h.bDelay = 40.f; k.h.bPe = 4.f; k.h.bPeTime = 70.f; k.h.click = 0.85f; k.h.clickDec = 0.8f; k.h.clickF = 2475.f; k.h.eoLevel = 0.f; k.h.hAmt = 0.45f; k.h.hCurve = -0.0625f; k.h.hDec = 1.f; k.h.hFm = 0.f; k.h.hHold = 48.f; k.h.hPf = 0.f; k.h.hPos = 0.25f; k.h.hSag = 0.f; k.h.hSagMs = 65.f; k.h.hSemi = 50.75f; k.h.nDec = 5.f; k.h.nHold = 49.75f; k.h.nHp = 600.f; k.h.noise = 0.85f; k.h.pCurve = -0.3f; k.h.pwmDepth = 0.125f; k.h.subGap = 4.5f; k.h.subLv = 0.95f; k.h.swEnd = 12.f; k.h.sweep = 18.f; k.h.sweepMs = 100.f; k.h.tnLevel = 0.f;
            k.asym = 0.f; k.clkGain = 0.f; k.crDrv = 26.f; k.crM0 = 1.f; k.crMix = 0.75f; k.crT0 = 0.05f; k.crT1 = 0.8f; k.det1 = 0.16f; k.det2 = 0.1975f; k.drv = 30.5f; k.eqG = -7.125f; k.gateS = 0.3625f; k.hCut = 11.f; k.hCutF = 4950.f; k.hGap = 3.75f; k.hdD = 3.5f; k.hdRise = 30.f; k.hdT0 = 8.5f; k.hyDim = 0.5f; k.hyMix = 0.0375f; k.mq0 = 1.5f; k.mq1 = -3.f; k.mq2 = 3.5f; k.mq3 = -5.f; k.mq4 = 6.f; k.mq5 = 3.5f; k.mq6 = 4.f; k.mq7 = 8.f; k.nWidth = 0.55f; k.soft = 0.f; k.tcDrv = 4.f; k.trAtt = 1.f; k.trSpd = 0.5f; k.trSus = 0.f; k.uni1 = 4; k.lvl = -2.f;
            buildNewKick(*this, k); break;
        }
        case 62: // Chord Tail (F Major): cola larga con acorde de Fa mayor (kick hecho en Serum, F)
        {
            NK k; k.h = rawHB(); k.h.root = 29.f;
            k.h.aCurve = 0.f; k.h.aDec = 7500.f; k.h.bDelay = 134.5f; k.h.bPe = 12.f; k.h.bPeTime = 124.38f; k.h.click = 0.75f; k.h.clickDec = 3.1f; k.h.clickF = 2125.f; k.h.eoLevel = 0.f; k.h.hAmt = 0.7f; k.h.hCurve = -0.4375f; k.h.hDec = 9.f; k.h.hFm = 0.f; k.h.hHold = 92.f; k.h.hPf = 0.08f; k.h.hPos = 0.f; k.h.hSag = 1.f; k.h.hSagMs = 150.f; k.h.hSemi = 44.f; k.h.nDec = 11.75f; k.h.nHold = 104.f; k.h.nHp = 500.f; k.h.noise = 1.f; k.h.pCurve = -0.4f; k.h.pwmDepth = 0.05f; k.h.subGap = 6.f; k.h.subLv = 0.4375f; k.h.swEnd = 6.f; k.h.sweep = 14.f; k.h.sweepMs = 100.f; k.h.tnLevel = 0.f;
            k.asym = 0.f; k.chord = 4; k.clkGain = 5.f; k.crDrv = 16.f; k.crM0 = 0.3f; k.crMix = 0.325f; k.crT0 = 0.1875f; k.crT1 = 1.2f; k.det1 = 0.f; k.det2 = 0.145f; k.drv = 24.5f; k.eqG = 0.1875f; k.hBurst = 8.f; k.hBurstMs = 8.f; k.hCut = 0.f; k.hCutF = 4987.5f; k.hGap = 1.5f; k.hdD = 6.5f; k.hdRise = 65.f; k.hdT0 = 8.5f; k.hyDim = 0.425f; k.hyMix = 0.f; k.key = 5.f; k.mq0 = 2.5f; k.mq1 = 0.f; k.mq2 = 0.f; k.mq3 = 0.f; k.mq4 = 1.f; k.mq5 = -2.f; k.mq6 = -2.f; k.mq7 = 5.f; k.nWidth = 0.3f; k.oct = 2.f; k.res = 0.275f; k.ring = 0.825f; k.rvDamp = 0.4375f; k.rvHigh = 13000.f; k.rvLow = 95.f; k.rvM0 = 0.0875f; k.rvMix = 0.68f; k.rvSize = 0.92f; k.rvT0 = 0.175f; k.rvT1 = 0.55f; k.soft = 0.1f; k.tcDrv = 2.f; k.trAtt = 3.f; k.trSpd = 0.5f; k.trSus = 0.f; k.uni1 = 1; k.wobDb = 5.25f; k.wobF = 3100.f; k.wobQ = 0.7f; k.wobRate = 2.1f; k.chord = 4; k.key = 5.f; k.oct = 2.f; k.lvl = -1.8f;
            k.volAuto = "0.20:0.0 0.45:-1.9 0.75:-6.8 4.88:-22.1 5.62:-27.8 5.88:-27.6 6.38:-60.0";
            buildNewKick(*this, k); break;
        }
        default: break;
    }
    if (idx >= 34) S("g_keytrack", 0.f);   // los presets nuevos suenan igual con cualquier nota (la numeracion de octavas cambia entre DAWs); con KEY TRACK activado en GLOBAL la nota que toques transporta el kick
    if (idx >= 34) hbTailPreset(*this, idx);
    if (idx >= 34) hbFinal(*this, 0.01f);   // los presets nuevos terminan con un clipper duro sobre todo (techo -1 dB)
    if (idx >= 50) { auto u = fx.add(hk::FX_Util); u->set(5, 150.f); u->srcMask.store(63); }   // graves en mono tambien DESPUES del clip final (el clip por canal crea lado en los graves con el crunch)

    // ---- Tono marcado: EQ con picos ANTES de la distorsion (para que genere armonicos de la nota) y EQ de limpieza DESPUES
    if (idx >= 1 && idx != 33 && idx < 34)   // (los presets nuevos y el Clipped Raw Kick ya vienen ajustados: sin EQ automatico)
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

    if (idx < kNumBasePresets) applyReferenceRefine(*this, idx);
    fx.ensureShadows();   // las fuentes de cada efecto ya estan fijadas: prepara las copias del ruteo por fuentes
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
    // Igualar volumen entre presets: cambiar de preset no debe dar saltos de nivel. Los presets v5.9 salen al nivel de su referencia (RMS de los primeros 350 ms ~ -2..-5 dBFS, pico a 0);
    // el Inflator y el clip del master no son lineales, asi que se itera (hasta 4 pasadas) y se acepta a +-0,3 dB.
    for (int it = 0; it < 4; ++it)
    {
        ExportOptions o; o.useLast = false; o.lengthSec = 0.8f; o.holdMs = 400.f; o.removeDc = false; juce::AudioBuffer<float> b; int total = 0;   // sin el filtro DC de 8 Hz del export: el pico medido es el que sale por el plugin en el DAW
        if (!renderKickBuffer(o, b, total)) break;
        const int n = std::min(total, (int) (0.35 * sr)); double e = 0.0; float pk = 0.f;
        for (int c = 0; c < 2; ++c)
        {
            const float* d = b.getReadPointer(c);
            for (int i = 0; i < n; ++i) e += (double) d[i] * d[i];
            for (int i = 0; i < total; ++i) pk = std::max(pk, std::abs(d[i]));
        }
        const float rmsDb = juce::Decibels::gainToDecibels((float) std::sqrt(e / (2.0 * std::max(1, n))));
        const float pkDb = juce::Decibels::gainToDecibels(pk);
        if (!(rmsDb > -80.f && pkDb > -80.f)) break;
        const float cur = (float) *apvts.getRawParameterValue("m_gain");
        const float want = gLvlDb - rmsDb;                 // cuanto falta para el RMS objetivo
        const float cap = (gLvlDb > -10.f ? -0.1f : -1.0f) - pkDb;   // pico maximo: -0,1 dBFS (presets v5.9, como las referencias) o -1 dBFS (los antiguos)
        const float step = std::min(want, cap);
        if (std::abs(step) < 0.3f && it > 0) break;
        setParamReal("m_gain", juce::jlimit(-24.f, 12.f, cur + step));
    }
}

juce::String HardKickProcessor::factoryPresetDesc(int pub)
{
    return internalPresetDesc(kPublicPresets[juce::jlimit(0, (int) std::size(kPublicPresets) - 1, pub)]);
}

juce::String HardKickProcessor::internalPresetDesc(int idx)
{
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
        case 33: return "Heavily clipped raw kick modelled on a reference hardstyle kick: square-ish body, odd harmonics, two-part click.";
        case 34: return "Rawstyle kick built like a real tutorial kick: a ~600 Hz head for the first 100 ms, then a fixed-pitch F1 body hard-clipped with a +3 semitone oscillator that an LFO fades in and out (enriches the tail), plus a swelling ~440 Hz tail tone. Tune Root to your key.";
        case 35: return "Rawstyle screech: sync head with a resonant band-pass that sweeps open over the head (movement), then a clipped body.";
        case 36: return "Rawstyle growl: long head with formant filter and FM moved by free LFOs, so the growl keeps changing; clipped tail with an LFO-gated +3 semitone layer.";
        case 37: return "Euphoric punch: big pitch drop for a punchy 150-300 Hz hit, a fifth-up layer that breathes with an LFO, compression and a reverb that only lives at the start.";
        case 38: return "Euphoric kick with a wide, long, melodic tail (octave layer + kick-tail convolver).";
        case 39: return "Hardcore gabber: very fast deep pitch drop, hard clip plus wavefold, short and brutal.";
        case 40: return "Frenchcore: long pitch glide, extreme multi-stage saturation and bit crush.";
        case 41: return "Uptempo industrial: metallic head (inharmonic FM) with lots of noise on top of a hard, clipped body with a tritone layer.";
        case 42: return "Gated rawstyle: the body is chopped dry after a held plateau, for fast rolling rhythms.";
        case 43: return "Raw kick with a reverb punch that only lives at the start, so the body stays tight.";
        case 44: return "Old school hardstyle: slow audible pitch drop, Zero Square distortion and a bright click.";
        case 45: return "Modern raw kick: strong head, scooped 400 Hz mids and added air.";
        case 46: return "Asymmetric distortions in series: both even and odd harmonics, a crunchy raw kick.";
        case 47: return "Tight punchy kick: moderate clipping, a quiet fifth-up layer, strong punch and a touch of tape.";
        case 48: return "Long harmonic tail: the +3 semitone layer is at full level so the clipped tail keeps changing, with tube saturation and a harmonic kick-tail convolver. Needs space in the mix.";
        case 49: return "Transient shaper before the saturation and heavy compression for a snappy raw kick.";
        case 50: return "Classic raw kick with a long reverb tail that rings out (modelled on a tutorial reference, E).";
        case 51: return "Raw kick with a medium reverb tail: tight head, wide mids, mono lows (modelled on a raw reference, F#).";
        case 52: return "Short gated raw kick: the tail is cut cleanly at about 0.4 s (modelled on a generic hard reference, G).";
        case 53: return "Short punchy kick with a quick head and even harmonics (modelled on a short punch reference, G#).";
        case 54: return "Very long reverb tail for breakdowns and euphoric drops (modelled on a long-tail reference, F#).";
        case 55: return "Gated chop with a long click and a short tail (modelled on a gated reference).";
        case 56: return "Clean sub-heavy kick with little crunch and even harmonics (modelled on a rumble reference).";
        case 57: return "Long head, wide mids and a gated tail (modelled on a wide punchy reference).";
        case 58: return "Noisy head with a strong pitch drop (modelled on a noise-head reference).";
        case 59: return "Very long soft tail, rounded body (modelled on a euphoric long reference).";
        case 60: return "Chroma resonator on a Sus4 chord rings above the kick like the original Chroma plugin (modelled on a Chroma-made kick).";
        case 61: return "Saw-like sub with a short head and a gated tail (modelled on a zaag-style reference).";
        case 62: return "Long reverb tail that keeps an F major chord ringing (Chroma resonator on F-A-C) while it fades, modelled on a kick made in Serum.";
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
    static const int base[] = { 34, 37, 35, 39, 40, 41, 48, 47 };   // ids internos: Raw, Euphoric, Screech, Gabber, Frenchcore, Uptempo, Long Tail Harmonic (reverse bass), Clean Tight
    applyInternalPreset(base[juce::jlimit(0, 7, style)]);
    presetName = "Wizard - " + wizardStyles()[juce::jlimit(0, 7, style)];
    presetInfo.folder = {};
    static const float tl[] = { 0.12f, 0.3f, 0.5f }, dr[] = { 4.f, 10.f, 17.f, 27.f }, dc[] = { 280.f, 480.f, 800.f, 1400.f };
    setParamReal("t_level", tl[juce::jlimit(0, 2, punch)]);
    setParamReal("a_dec", dc[juce::jlimit(0, 3, tail)]);
    bool done = false;
    for (auto& u : fx.snapshot()) if (u->type == hk::FX_Dist && !done) { u->set(1, dr[juce::jlimit(0, 3, dirt)]); done = true; }
    if (!done) for (auto& u : fx.snapshot()) if (u->type == hk::FX_MbDist && !done) { u->set(2, juce::jlimit(0.f, 40.f, dr[juce::jlimit(0, 3, dirt)] * 1.4f)); done = true; }   // presets nuevos: la saturacion principal es la multibanda (graves)
    if (!done)
    {   // presets nuevos: la suciedad es el drive de los clippers del cuerpo (los que solo procesan el Osc 1); asi la cabeza, el click y el tono siguen limpios
        static const float body[] = { 9.f, 18.f, 27.f, 36.f };
        for (auto& u : fx.snapshot()) if (u->type == hk::FX_Clip && (u->srcMask.load() & 1) && !(u->srcMask.load() & 2)) { u->set(0, body[juce::jlimit(0, 3, dirt)]); done = true; }
    }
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

void HardKickProcessor::debugFillCapture()
{
    ExportOptions o; o.normalize = false; juce::AudioBuffer<float> b; int total = 0;
    if (!renderKickBuffer(o, b, total) || b.getNumChannels() < 2) return;
    const int n = std::min<int>(total, (int) capMid.size());
    for (int i = 0; i < n; ++i) { const float l = b.getSample(0, i), r = b.getSample(1, i); capMid[(size_t) i] = 0.5f * (l + r); capSide[(size_t) i] = 0.5f * (l - r); }
    capLen.store(n); capDone.store(true); ++capGen;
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
        if (!noteOn) { engine.noteOn(note, noteVel); fxCtx.note = effNote(note); noteSamples = 0; noteOn = true; }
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
