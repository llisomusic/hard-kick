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
    for (auto& s : scope) s.store(0.f);
    for (auto& s : scopeSide) s.store(0.f);
    formats.registerBasicFormats();
}

HardKickProcessor::~HardKickProcessor() = default;

void HardKickProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    sr = sampleRate;
    maxBlock = std::max(64, samplesPerBlock);
    engine.prepare(sampleRate, maxBlock);
    fx.prepare(sampleRate, maxBlock);
    for (int i = 0; i < 8; ++i) fx.autoSrc[i] = apvts.getRawParameterValue("fxa" + juce::String(i + 1));
    master.prepare(sampleRate);
    limiter.prepare(sampleRate);
}

void HardKickProcessor::doReset()
{
    engine.reset(); fx.reset(); master.reset(); limiter.reset();
    dcX[0] = dcX[1] = dcY[0] = dcY[1] = 0.f;
}

void HardKickProcessor::renderBlock(float* L, float* R, int n, bool writeScope)
{
    fx.process(L, R, n, fxCtx);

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
    if (mLimit.b()) limiter.process(L, R, n, hk::dbToGain(mCeil()));

    float pl = 0.f, pr = 0.f;
    int p = scopePos.load(std::memory_order_relaxed);
    for (int i = 0; i < n; ++i)
    {
        pl = std::max(pl, std::abs(L[i])); pr = std::max(pr, std::abs(R[i]));
        if (writeScope) { scope[(size_t) p].store(0.5f * (L[i] + R[i]), std::memory_order_relaxed); scopeSide[(size_t) p].store(0.5f * (L[i] - R[i]), std::memory_order_relaxed); p = (p + 1) % kScopeSize; }
    }
    if (writeScope) scopePos.store(p, std::memory_order_release);
    peakL.store(pl); peakR.store(pr);
}

void HardKickProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    buffer.clear();
    keyState.processNextMidiBuffer(midi, 0, n, true);

    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
            if (auto bpm = pos->getBpm()) { engine.setBpm(*bpm); fxCtx.bpm = *bpm > 1.0 ? *bpm : 140.0; }

    float* L = buffer.getWritePointer(0);
    float* R = buffer.getNumChannels() > 1 ? buffer.getWritePointer(1) : buffer.getWritePointer(0);

    int pos = 0;
    for (const auto meta : midi)
    {
        const int evPos = std::min(n, std::max(pos, meta.samplePosition));
        if (evPos > pos) { engine.render(L + pos, R + pos, evPos - pos); pos = evPos; }
        const auto msg = meta.getMessage();
        if (msg.isNoteOn()) engine.noteOn(msg.getNoteNumber(), msg.getFloatVelocity());
        else if (msg.isNoteOff()) engine.noteOff(msg.getNoteNumber());
        else if (msg.isAllNotesOff() || msg.isAllSoundOff()) engine.allNotesOff();
    }
    if (pos < n) engine.render(L + pos, R + pos, n - pos);
    renderBlock(L, R, n, true);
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

void HardKickProcessor::clearWavetable(int slot) { if (slot >= 0 && slot < 3) shared.setWT(slot, nullptr, {}); }

// ====================================================================== presets
void HardKickProcessor::setParamReal(const juce::String& id, float v)
{
    if (auto* p = apvts.getParameter(id)) p->setValueNotifyingHost(p->convertTo0to1(v));
    else jassertfalse;
}

void HardKickProcessor::resetToDefaults()
{
    for (auto* p : getParameters())
        if (auto* r = dynamic_cast<juce::RangedAudioParameter*>(p)) r->setValueNotifyingHost(r->getDefaultValue());
    shared.pitchCurve.setDefault(true);
    for (auto& c : shared.lfoCurve) c.setDefault(false);
    for (int i = 0; i < 4; ++i) shared.setSample(i, nullptr, {});
    for (int i = 0; i < 3; ++i) shared.setWT(i, nullptr, {});
    fx.clear();
}

juce::StringArray HardKickProcessor::factoryPresetNames()
{
    return { "Init Kick", "Raw Hardstyle Kick", "Euphoric Kick", "Gated Punch Kick", "Rawstyle Screech Kick", "Long Tail Harmonic Kick", "Asym Crunch Kick", "Hybrid Reverb Kick", "Punch Shaper Kick", "Lo-Fi Crunch Kick" };
}

void HardKickProcessor::applyFactoryPreset(int idx)
{
    resetToDefaults();
    currentProgram = idx;
    presetName = factoryPresetNames()[juce::jlimit(0, factoryPresetNames().size() - 1, idx)];
    auto S = [this](const char* id, float v) { setParamReal(id, v); };
    auto add = [this](int type, std::initializer_list<std::pair<int, float>> ps)
    { auto u = fx.add(type); for (auto& pr : ps) u->set(pr.first, pr.second); return u; };

    switch (idx)
    {
        case 1: // Raw Hardstyle Kick
            S("g_root", 30); S("pe_amt", 50); S("pe_time", 150); S("a_dec", 520); S("a_curve", -0.35f);
            S("o1_level", 0.9f); S("o2_on", 1); S("o2_level", 0.3f); S("o2_pos", 0.5f); S("o2_w1m", hk::W_FM); S("o2_w1a", 0.25f);
            S("t_level", 0.3f); S("t_freq", 4200); S("t_dec", 5);
            add(hk::FX_Dist, { { 0, 0 }, { 1, 16 }, { 5, 1 }, { 6, 1 } });
            add(hk::FX_EQ, { { 3, 2.f }, { 15, -3.f }, { 33, 1.5f } });
            add(hk::FX_Punch, { { 7, 0.18f } });
            add(hk::FX_Clip, { { 0, 4 }, { 1, -1.0f }, { 2, 0.25f } });
            S("m_ceil", -0.3f);
            break;
        case 2: // Euphoric Kick
            S("g_root", 31); S("pe_amt", 40); S("pe_time", 90); S("a_dec", 430); S("a_curve", -0.3f);
            S("o1_level", 0.85f); S("o1_uni", 3); S("o1_det", 0.12f); S("o1_blend", 0.4f);
            S("s_on", 1); S("s_level", 0.35f); S("s_oct", -1);
            S("t_level", 0.25f); S("t_freq", 3000); S("t_type", 3);
            add(hk::FX_Dist, { { 0, 0 }, { 1, 10 } });
            add(hk::FX_OTT, { { 0, 0.5f }, { 9, 0.4f } });
            add(hk::FX_Punch, { { 7, 0.3f }, { 0, 0.5f }, { 2, 260 } });
            add(hk::FX_Clip, { { 0, 3 }, { 1, -1.0f } });
            break;
        case 3: // Gated Punch Kick
            S("g_root", 29); S("pe_amt", 54); S("pe_time", 120); S("a_dec", 360); S("a_curve", -0.6f);
            S("o1_level", 0.9f); S("n_on", 1); S("n_level", 0.12f); S("n_dec", 40); S("n_hp", 1500);
            S("t_level", 0.4f); S("t_freq", 5500); S("t_dec", 4);
            S("f1_on", 1); S("f1_type", hk::FT_LP24); S("f1_cut", 6000); S("f1_src_o1", 1);
            add(hk::FX_Dist, { { 0, 1 }, { 1, 12 }, { 5, 0.8f } });
            add(hk::FX_Punch, { { 7, 0.45f }, { 2, 140 }, { 3, 25 }, { 8, 0.5f } });
            add(hk::FX_Clip, { { 0, 4 }, { 1, -1.0f } });
            break;
        case 4: // Rawstyle Screech Kick
            S("g_root", 30); S("pe_amt", 52); S("pe_time", 170); S("a_dec", 600); S("a_curve", -0.25f);
            S("o1_level", 0.8f);
            S("o2_on", 1); S("o2_level", 0.35f); S("o2_pos", 0.43f); S("o2_oct", 1); S("o2_w1m", hk::W_Sync); S("o2_w1a", 0.4f); S("o2_pe", 0.5f);
            S("l1_rate", 6); S("mm1_src", hk::S_Env1); S("mm1_dst", hk::D_OscBase + hk::OD_Pos); S("mm1_amt", 0.3f);
            S("e1_d", 400);
            add(hk::FX_Dist, { { 0, 2 }, { 1, 14 }, { 6, 2 } });
            add(hk::FX_Dist, { { 0, 0 }, { 1, 14 } });
            add(hk::FX_OTT, { { 0, 0.7f }, { 9, 0.5f } });
            add(hk::FX_EQ, { { 3, 2.5f }, { 27, 3.f } });
            add(hk::FX_Clip, { { 0, 4 }, { 1, -1.0f }, { 2, 0.2f } });
            break;
        case 5: // Long Tail Harmonic Kick: cola larga y rica (convolver + reverb)
            S("g_root", 30); S("pe_amt", 48); S("pe_time", 140); S("a_dec", 900); S("a_curve", -0.2f);
            S("o1_level", 0.8f); S("o2_on", 1); S("o2_level", 0.25f); S("o2_pos", 0.6f); S("o2_oct", 1); S("o2_w1m", hk::W_FM); S("o2_w1a", 0.2f);
            S("t_level", 0.3f); S("t_freq", 4000); S("t_dec", 5);
            add(hk::FX_Dist, { { 0, 6 }, { 1, 14 }, { 7, 0.35f }, { 5, 1 }, { 6, 1 } });
            add(hk::FX_Conv, { { 0, 0.28f }, { 2, 3 }, { 3, 3.2f }, { 4, 0.45f }, { 5, 150 } });
            add(hk::FX_Reverb, { { 0, 0.8f }, { 3, 0.15f }, { 5, 200 } });
            add(hk::FX_EQ, { { 3, 2.f }, { 15, -2.f } });
            add(hk::FX_Clip, { { 0, 4 }, { 1, -1.0f }, { 2, 0.25f } });
            S("m_ceil", -0.3f);
            break;
        case 6: // Asym Crunch Kick: distorsiones asimetricas en serie
            S("g_root", 30); S("pe_amt", 52); S("pe_time", 130); S("a_dec", 480); S("a_curve", -0.4f);
            S("o1_level", 0.85f); S("o2_on", 1); S("o2_level", 0.2f); S("o2_pos", 0.3f);
            S("t_level", 0.3f); S("t_freq", 3800);
            add(hk::FX_Dist, { { 0, 7 }, { 1, 18 }, { 7, 0.5f }, { 5, 1 }, { 6, 1 } });
            add(hk::FX_Dist, { { 0, 14 }, { 1, 8 }, { 7, -0.3f }, { 5, 0.6f }, { 6, 1 } });
            add(hk::FX_EQ, { { 3, 3.f }, { 15, -3.f } });
            add(hk::FX_Clip, { { 0, 4 }, { 1, -1.0f }, { 2, 0.3f } });
            break;
        case 7: // Hybrid Reverb Kick: reverb punch + convolver corto
            S("g_root", 31); S("pe_amt", 44); S("pe_time", 110); S("a_dec", 700); S("a_curve", -0.3f);
            S("o1_level", 0.85f); S("s_on", 1); S("s_level", 0.3f);
            S("t_level", 0.28f); S("t_freq", 3500);
            add(hk::FX_Dist, { { 0, 0 }, { 1, 12 } });
            add(hk::FX_Punch, { { 7, 0.4f }, { 2, 300 }, { 8, 0.4f } });
            add(hk::FX_Conv, { { 0, 0.2f }, { 2, 1 }, { 3, 1.6f }, { 4, 0.6f } });
            add(hk::FX_Clip, { { 0, 3 }, { 1, -1.0f } });
            break;
        case 8: // Punch Shaper Kick: transient shaper antes de la saturacion
            S("g_root", 30); S("pe_amt", 50); S("pe_time", 135); S("a_dec", 520); S("a_curve", -0.35f);
            S("o1_level", 0.82f); S("t_level", 0.22f); S("t_freq", 4500);
            add(hk::FX_Shaper, { { 0, 6.f }, { 1, -2.f }, { 2, 0.6f } });
            add(hk::FX_Dist, { { 0, 17 }, { 1, 14 }, { 5, 1 }, { 6, 1 } });
            add(hk::FX_Comp, { { 0, -14.f }, { 1, 4.f }, { 2, 18.f } });
            add(hk::FX_Clip, { { 0, 4 }, { 1, -1.0f }, { 2, 0.25f } });
            break;
        case 9: // Lo-Fi Crunch Kick: decimator + distorsion algebraica
            S("g_root", 31); S("pe_amt", 46); S("pe_time", 120); S("a_dec", 440); S("a_curve", -0.3f);
            S("o1_level", 0.8f); S("o2_on", 1); S("o2_level", 0.2f); S("o2_pos", 0.5f);
            add(hk::FX_Dist, { { 0, 18 }, { 1, 16 }, { 5, 1 }, { 6, 1 } });
            add(hk::FX_Decim, { { 0, 14000.f }, { 1, 10.f }, { 3, 0.5f } });
            add(hk::FX_EQ, { { 3, 2.f }, { 15, -2.f } });
            add(hk::FX_Clip, { { 0, 4 }, { 1, -1.0f }, { 2, 0.3f } });
            break;
        default: break;
    }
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
    return true;
}

// ====================================================================== estado
void HardKickProcessor::getStateInformation(juce::MemoryBlock& dest)
{
    auto root = apvts.copyState();
    juce::ValueTree extra("EXTRA");
    extra.setProperty("pitch", shared.pitchCurve.toString(), nullptr);
    for (int l = 0; l < hk::kNumLfo; ++l) extra.setProperty("lfo" + juce::String(l), shared.lfoCurve[l].toString(), nullptr);
    for (int i = 0; i < 4; ++i) extra.setProperty("sample" + juce::String(i), shared.samplePath[i], nullptr);
    for (int i = 0; i < 3; ++i) extra.setProperty("wt" + juce::String(i), shared.wtPath[i], nullptr);
    extra.setProperty("preset", presetName, nullptr);
    root.appendChild(extra, nullptr);
    root.appendChild(fx.toValueTree(), nullptr);
    if (auto xml = root.createXml()) copyXmlToBinary(*xml, dest);
}

void HardKickProcessor::setStateInformation(const void* data, int size)
{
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
            const juce::String path = extra.getProperty("wt" + juce::String(i)).toString();
            if (path.isNotEmpty()) loadWavetable(i, juce::File(path)); else clearWavetable(i);
        }
        presetName = extra.getProperty("preset", "Init Kick").toString();
    }
    if (fxt.isValid()) fx.fromValueTree(fxt); else fx.clear();
}

// ====================================================================== export offline
bool HardKickProcessor::exportKick(const juce::File& file, float seconds, int note)
{
    const int total = (int) (seconds * (float) sr);
    if (total <= 0) return false;
    suspendProcessing(true);
    doReset();
    juce::AudioBuffer<float> out(2, total);
    out.clear();
    int pos = 0;
    bool first = true;
    while (pos < total)
    {
        const int c = std::min(256, total - pos);
        if (first) { engine.noteOn(note, 1.f); first = false; }
        float* L = out.getWritePointer(0) + pos;
        float* R = out.getWritePointer(1) + pos;
        engine.render(L, R, c);
        renderBlock(L, R, c, false);
        pos += c;
    }
    doReset();
    suspendProcessing(false);

    // fundido final de 5 ms y normalización de seguridad
    const int fade = std::min(total, (int) (0.005 * sr));
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < fade; ++i) out.getWritePointer(c)[total - 1 - i] *= (float) i / (float) fade;
    const float pk = out.getMagnitude(0, total);
    if (pk > 1.f) out.applyGain(0.99f / pk);

    file.deleteFile();
    std::unique_ptr<juce::FileOutputStream> fos(file.createOutputStream());
    if (fos == nullptr) return false;
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> w(wav.createWriterFor(fos.get(), sr, 2, 24, {}, 0));
    if (w == nullptr) return false;
    fos.release();
    return w->writeFromAudioSampleBuffer(out, 0, total);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new HardKickProcessor(); }
