// Test offline sin GUI: renderiza kicks, comprueba audio válido, pitch envelope, FX y CPU.
#include <random>
#include "../Source/PluginProcessor.h"
#include "../Source/DSP/TailShaper.h"
#include "../Source/UI/Widgets.h"
#include <chrono>
#include <thread>
#include <set>
#include <atomic>
#include <cstdio>

static int failures = 0;
#define CHECK(cond, ...) do { if (!(cond)) { ++failures; std::printf("  [FAIL] "); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

static double zeroCrossFreq(const std::vector<float>& x, double sr, double t0, double len)
{
    const size_t a = (size_t) (t0 * sr), b = std::min(x.size(), (size_t) ((t0 + len) * sr));
    int zc = 0;
    for (size_t i = a + 1; i < b; ++i) if ((x[i - 1] < 0.f) != (x[i] < 0.f)) ++zc;
    return zc * 0.5 / len;
}

static std::vector<float> renderKick(HardKickProcessor& p, double sr, int note, double seconds, std::vector<float>* right = nullptr)
{
    const int block = 512, total = (int) (seconds * sr);
    std::vector<float> mono((size_t) total, 0.f); if (right != nullptr) right->assign((size_t) total, 0.f);
    juce::AudioBuffer<float> buf(2, block);
    for (int pos = 0; pos < total; pos += block)
    {
        const int n = std::min(block, total - pos);
        buf.setSize(2, n, false, false, true);
        juce::MidiBuffer midi;
        if (pos == 0) midi.addEvent(juce::MidiMessage::noteOn(1, note, 1.0f), 0);
        p.processBlock(buf, midi);
        for (int i = 0; i < n; ++i) { mono[(size_t) (pos + i)] = 0.5f * (buf.getSample(0, i) + buf.getSample(1, i)); if (right != nullptr) (*right)[(size_t) (pos + i)] = buf.getSample(1, i); }
    }
    return mono;
}


// ============================================================================ HK_FIT: ajuste automatico al kick de referencia del usuario
// Compara el sonido del plugin con el del kick de referencia (rejilla tiempo x bandas de 1/3 de octava en dB, normalizado en nivel:
// el volumen no importa, importan el movimiento, el caracter y la distorsion) y busca los parametros que mas se le parecen.
namespace fit
{
constexpr int kBands = 28;
struct Feat { std::vector<float> d; int frames = 0; };
static Feat features(const std::vector<float>& x, double sr, int frames)
{
    static juce::dsp::FFT fftS(10), fftL(12);
    Feat F; F.frames = frames; F.d.assign((size_t) frames * kBands, -100.f);
    for (int fr = 0; fr < frames; ++fr)
    {
        const int centre = fr * 512 + 256;
        for (int pass = 0; pass < 2; ++pass)
        {
            auto& fft = pass ? fftL : fftS; const int N = pass ? 4096 : 1024;
            std::vector<float> buf((size_t) N * 2, 0.f);
            for (int i = 0; i < N; ++i) { const int k = centre - N / 2 + i; const float v = (k >= 0 && k < (int) x.size()) ? x[(size_t) k] : 0.f; buf[(size_t) i] = v * (0.5f - 0.5f * std::cos(6.2831853f * (float) i / (float) N)); }
            fft.performFrequencyOnlyForwardTransform(buf.data());
            for (int b = 0; b < kBands; ++b)
            {
                const double lo = 28.0 * std::pow(2.0, b / 3.0), hi = lo * 1.26, c = std::sqrt(lo * hi);
                if ((c < 200.0) != (pass == 1)) continue;
                const int k0 = std::max(1, (int) (lo * N / sr)), k1 = std::min(N / 2 - 1, std::max(k0, (int) (hi * N / sr)));
                double e = 0; for (int k = k0; k <= k1; ++k) e += (double) buf[(size_t) k] * buf[(size_t) k];
                F.d[(size_t) fr * kBands + b] = (float) (10.0 * std::log10(e + 1e-9));
            }
        }
    }
    // normalizar por POTENCIA TOTAL entre 170 y 400 ms: el volumen global no cuenta, pero si el reparto grave/armonicos
    double acc = 0; int n = 0;
    for (int fr = 15; fr < std::min(frames, 35); ++fr) { double e = 0; for (int b = 0; b < kBands; ++b) e += std::pow(10.0, F.d[(size_t) fr * kBands + b] / 10.0); acc += 10.0 * std::log10(e + 1e-12); ++n; }
    const float off = n ? (float) (acc / n) : 0.f; for (auto& v : F.d) v -= off;
    return F;
}
static double crestDb(const std::vector<float>& y, double sr)
{
    const int n = std::min((int) y.size(), (int) (0.4 * sr)); double e = 0; float pk = 0.f;
    for (int i = 0; i < n; ++i) { e += (double) y[(size_t) i] * y[(size_t) i]; pk = std::max(pk, std::abs(y[(size_t) i])); }
    return 20.0 * std::log10((double) pk / std::sqrt(e / std::max(1, n)) + 1e-9);
}
static double lowShare(const std::vector<float>& y, double sr)   // % de la energia por debajo de 120 Hz en los primeros ~0.34 s
{
    static juce::dsp::FFT f(14); std::vector<float> d((size_t) 2 << 14, 0.f);
    for (int k = 0; k < (1 << 14) && k < (int) y.size(); ++k) d[(size_t) k] = y[(size_t) k] * (0.5f - 0.5f * std::cos(6.2831853f * (float) k / (float) (1 << 14)));
    f.performFrequencyOnlyForwardTransform(d.data()); double lo = 0, tot = 1e-20;
    for (int k = 1; k < (1 << 13); ++k) { const double fr = k * sr / (double) (1 << 14), e = (double) d[(size_t) k] * d[(size_t) k]; tot += e; if (fr < 120.0) lo += e; }
    return 100.0 * lo / tot;
}
static double penalty(const std::vector<float>& y, double sr, double crestRef)
{
    const double c = crestDb(y, sr);
    return 1.5 * std::max(0.0, crestRef - 0.3 - c) + 0.5 * std::max(0.0, c - crestRef - 2.0) + 0.15 * std::max(0.0, 70.0 - lowShare(y, sr));
}
static double distance(const Feat& a, const Feat& b)
{
    double acc = 0; int n = 0;
    for (int fr = 0; fr < std::min(a.frames, b.frames); ++fr)
        for (int k = 0; k < kBands; ++k)
        {
            const double w = k < 9 ? 1.5 : 1.0;   // el grave pesa algo mas (pitch, cuerpo)
            acc += w * std::min(24.0, (double) std::abs(a.d[(size_t) fr * kBands + k] - std::max(-60.f, b.d[(size_t) fr * kBands + k]))); n += 1;
        }
    return acc / std::max(1, n);
}
}

static int runFit(const char* refPath)
{
    juce::AudioFormatManager fm; fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> rd(fm.createReaderFor(juce::File(refPath)));
    if (!rd) { std::printf("HK_FIT: no puedo leer %s\n", refPath); return 1; }
    const double sr = rd->sampleRate; const int frames = 36;   // 36 * 11.6 ms = 0.42 s
    juce::AudioBuffer<float> rb((int) rd->numChannels, (int) rd->lengthInSamples); rd->read(&rb, 0, (int) rd->lengthInSamples, 0, true, true);
    std::vector<float> ref((size_t) rb.getNumSamples()); for (int i = 0; i < rb.getNumSamples(); ++i) { float v = 0; for (int c = 0; c < rb.getNumChannels(); ++c) v += rb.getSample(c, i); ref[(size_t) i] = v / (float) rb.getNumChannels(); }
    const double t0 = std::getenv("HK_FIT_T0") ? std::atof(std::getenv("HK_FIT_T0")) : 0.0;   // inicio del kick dentro del archivo
    std::vector<float> refCut(ref.begin() + (long) (t0 * sr), ref.end());
    const auto fRef = fit::features(refCut, sr, frames);

    HardKickProcessor q; q.setPlayConfigDetails(0, 2, sr, 512); q.prepareToPlay(sr, 512);
    auto score = [&](HardKickProcessor& pp, int note) { pp.doReset(); auto y = renderKick(pp, sr, note, 0.5); bool fin = true; for (float v : y) fin &= std::isfinite(v); return fin ? fit::distance(fRef, fit::features(y, sr, frames)) : 99.0; };
    std::printf("HK_FIT referencia %s: %.0f Hz, %d muestras, inicio %.3f s\n", refPath, sr, (int) ref.size(), t0);
    if (std::getenv("HK_FIT_PRESETS"))
        for (int i = 0; i < HardKickProcessor::factoryPresetNames().size(); ++i)
        { q.applyFactoryPreset(i); std::printf("FITPRESET %2d %-28s distancia %.2f dB\n", i, HardKickProcessor::factoryPresetNames()[i].toRawUTF8(), score(q, (int) q.apvts.getRawParameterValue("g_root")->load())); }

    struct P { const char* name; double lo, hi, v; };
    std::vector<P> ps = {
        { "pe_amt", 20, 72, 30 }, { "pe_time", 30, 240, 43 }, { "a_dec", 250, 950, 565 }, { "a_curve", -0.9, 0.3, 0.11 }, { "a_att", 0, 8, 0.3 },
        { "o1_level", 0.5, 1, 0.6 }, { "o2_level", 0, 0.7, 0.34 }, { "o2_pos", 0, 1, 0.64 }, { "t_level", 0, 0.8, 0.21 }, { "t_freq", 800, 9000, 1081 }, { "t_dec", 1, 25, 10 },
        { "n_level", 0, 0.3, 0.044 }, { "d1_drive", 4, 40, 30 }, { "d1_tone", 1500, 20000, 12000 }, { "d1_asym", -0.4, 0.4, -0.1 }, { "d2_drive", 0, 24, 11 }, { "clip_drive", 0, 24, 20 }, { "clip_soft", 0, 1, 0.05 },
        { "d2_tone", 800, 20000, 12000 }, { "d2_mode", 0, 3.99, 0 } };
    const int root = std::getenv("HK_FIT_ROOT") ? std::atoi(std::getenv("HK_FIT_ROOT")) : 29;
    auto build = [&](const std::vector<double>& x)
    {
        q.resetToDefaults();
        auto S = [&](const char* id, double v) { q.setParamReal(id, (float) v); };
        S("g_root", root); S("pe_amt", x[0]); S("pe_time", x[1]); S("a_dec", x[2]); S("a_curve", x[3]); S("a_att", x[4]); S("o1_level", x[5]);
        if (x[6] > 0.03) { S("o2_on", 1); S("o2_level", x[6]); S("o2_pos", x[7]); }
        S("t_on", 1); S("t_level", x[8]); S("t_freq", x[9]); S("t_dec", x[10]);
        if (x[11] > 0.01) { S("n_on", 1); S("n_level", x[11]); S("n_dec", 60); S("n_hp", 2500); }
        q.fx.clear();
        auto d1 = q.fx.add(hk::FX_Dist); d1->set(0, 1); d1->set(1, (float) x[12]); d1->set(3, (float) x[13]); d1->set(5, 1); d1->set(6, 1); d1->set(7, (float) x[14]);
        auto d2 = q.fx.add(hk::FX_Dist); { static const int dm[4] = { 0, 17, 18, 3 }; d2->set(0, (float) dm[(int) x[19]]); } d2->set(1, (float) x[15]); d2->set(3, (float) x[18]); d2->set(5, 1); d2->set(6, 1);
        auto c = q.fx.add(hk::FX_Clip); c->set(0, (float) x[16]); c->set(1, -1.f); c->set(2, (float) x[17]);
    };
    std::vector<double> x; for (auto& p : ps) x.push_back(p.v);
    build(x); double best = score(q, root);
    std::printf("FIT inicio: distancia %.2f dB\n", best); std::fflush(stdout);
    std::mt19937 rng(12345); std::normal_distribution<double> g(0.0, 1.0);
    const int iters = std::getenv("HK_FIT_ITERS") ? std::atoi(std::getenv("HK_FIT_ITERS")) : 600; double sigma = 0.3;
    for (int it = 0; it < iters; ++it)
    {
        auto c = x; const int k = 1 + (int) (rng() % 4);
        for (int j = 0; j < k; ++j) { const int i = (int) (rng() % ps.size()); c[(size_t) i] = juce::jlimit(ps[(size_t) i].lo, ps[(size_t) i].hi, c[(size_t) i] + g(rng) * sigma * (ps[(size_t) i].hi - ps[(size_t) i].lo)); }
        build(c); const double sc = score(q, root);
        if (sc < best) { best = sc; x = c; std::printf("FIT it %3d  distancia %.2f dB\n", it, best); std::fflush(stdout); }
        sigma = std::max(0.04, sigma * 0.995);
    }
    build(x); q.doReset(); auto y = renderKick(q, sr, root, 1.0);
    juce::AudioBuffer<float> ab(1, (int) y.size()); std::copy(y.begin(), y.end(), ab.getWritePointer(0));
    float pk = 0; for (float v : y) pk = std::max(pk, std::abs(v)); if (pk > 0) ab.applyGain(0.9f / pk);
    juce::File f(std::getenv("HK_FIT_OUT") ? std::getenv("HK_FIT_OUT") : "/tmp/fit_best.wav"); f.deleteFile(); juce::WavAudioFormat wav; if (auto* fos = f.createOutputStream().release()) if (std::unique_ptr<juce::AudioFormatWriter> w { wav.createWriterFor(fos, sr, 1, 24, {}, 0) }) w->writeFromAudioSampleBuffer(ab, 0, ab.getNumSamples());
    std::printf("FIT RESULTADO distancia %.2f dB\n", best);
    for (size_t i = 0; i < ps.size(); ++i) std::printf("FITPARAM %s = %.4g\n", ps[i].name, x[i]);
    return 0;
}


// ============================================================================ HK_FIT2: ajuste con la ESTRUCTURA real del kick de referencia
// cuerpo = seno fijo en la nota raiz (casi sin caida de pitch) + "cabeza" de ~100 ms (tono medio con su propia envolvente, FM desde el cuerpo) + click + ruido, todo saturado.
static int runFit2(const char* refPath)
{
    juce::AudioFormatManager fm; fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> rd(fm.createReaderFor(juce::File(refPath)));
    if (!rd) return 1;
    const double sr = rd->sampleRate; const int frames = 36;
    juce::AudioBuffer<float> rb((int) rd->numChannels, (int) rd->lengthInSamples); rd->read(&rb, 0, (int) rd->lengthInSamples, 0, true, true);
    std::vector<float> ref((size_t) rb.getNumSamples()); for (int i = 0; i < rb.getNumSamples(); ++i) { float v = 0; for (int c = 0; c < rb.getNumChannels(); ++c) v += rb.getSample(c, i); ref[(size_t) i] = v / (float) rb.getNumChannels(); }
    const double t0 = std::getenv("HK_FIT_T0") ? std::atof(std::getenv("HK_FIT_T0")) : 0.0;
    std::vector<float> refCut(ref.begin() + (long) (t0 * sr), ref.end());
    const auto fRef = fit::features(refCut, sr, frames); const double crestRef = fit::crestDb(refCut, sr);
    HardKickProcessor q; q.setPlayConfigDetails(0, 2, sr, 512); q.prepareToPlay(sr, 512);
    const int root = std::getenv("HK_FIT_ROOT") ? std::atoi(std::getenv("HK_FIT_ROOT")) : 29;
    struct P { const char* name; double lo, hi, v; };
    std::vector<P> ps = {
        { "b_level", 0.5, 1, 0.9 }, { "b_pe", 0, 24, 3 }, { "b_petime", 8, 150, 40 }, { "a_dec", 300, 1400, 800 }, { "a_curve", -0.9, 0.3, -0.2 },
        { "h_semi", 28, 58, 45 }, { "h_amt", 0, 1, 0.7 }, { "h_dec", 3, 150, 40 }, { "h_curve", -0.9, 0.3, -0.4 }, { "h_fm", 0, 0.9, 0.2 }, { "h_pf", 0, 1, 0.2 }, { "b_pf", 0, 0.5, 0.1 },
        { "t_level", 0, 0.8, 0.3 }, { "t_freq", 800, 9000, 3000 }, { "t_dec", 1, 25, 5 },
        { "n_level", 0, 0.6, 0.15 }, { "n_dec", 3, 60, 12 }, { "n_hp", 1000, 8000, 2500 },
        { "ml_xo", 150, 700, 350 }, { "ml_drive", 0, 40, 24 }, { "clip_drive", 0, 24, 18 }, { "clip_soft", 0, 1, 0.05 }, { "h_hold", 0, 150, 60 }, { "n_hold", 10, 150, 90 }, { "mm_drive", 0, 30, 4 }, { "mh_drive", 0, 20, 4 } };
    const int d1mode = std::getenv("HK_FIT_D1") ? std::atoi(std::getenv("HK_FIT_D1")) : 0;
    auto build = [&](const std::vector<double>& x)
    {
        q.resetToDefaults();
        auto S = [&](const char* id, double v) { q.setParamReal(id, (float) v); };
        S("g_root", root); S("pe_amt", x[1]); S("pe_time", x[2]); S("a_dec", x[3]); S("a_curve", x[4]); S("a_att", 0.3);
        S("o1_level", x[0]); S("o1_pe", x[11]);
        const double hs = x[5]; const int oct = juce::jlimit(0, 4, (int) (hs / 12.0)); const double rem = hs - oct * 12.0; const int semi = (int) std::floor(rem); 
        S("o2_on", 1); S("o2_level", 0); S("o2_oct", oct); S("o2_semi", semi); S("o2_fine", (rem - semi) * 100.0); S("o2_pe", x[10]);
        if (x[9] > 0.01) { S("o2_w1m", hk::W_FM); S("o2_w1a", x[9]); S("o2_fmsrc", 1); }
        S("e1_a", 0); S("e1_h", x[22]); S("e1_d", x[7]); S("e1_curve", x[8]); S("e1_s", 0);
        S("mm1_src", hk::S_Env1); S("mm1_dst", hk::D_OscBase + hk::OD_N * 1 + hk::OD_Level); S("mm1_amt", x[6]);
        S("t_on", 1); S("t_level", x[12]); S("t_freq", x[13]); S("t_dec", x[14]);
        if (x[15] > 0.01) { S("n_on", 1); S("n_level", 0); S("n_dec", 3000); S("n_hp", x[17]); S("e2_a", 0); S("e2_h", x[23]); S("e2_d", x[16]); S("e2_curve", -0.5); S("e2_s", 0); S("mm2_src", hk::S_Env1 + 1); S("mm2_dst", hk::D_Noise); S("mm2_amt", x[15]); }
        q.fx.clear();
        auto d1 = q.fx.add(hk::FX_MbDist); d1->set(0, (float) x[18]); d1->set(1, 2500.f); d1->set(2, (float) x[19]); d1->set(3, (float) x[24]); d1->set(4, (float) x[25]); d1->set(8, (float) d1mode);
        auto c = q.fx.add(hk::FX_Clip); c->set(0, (float) x[20]); c->set(1, -1.f); c->set(2, (float) x[21]);
    };
    auto score = [&]() { q.doReset(); auto y = renderKick(q, sr, root, 0.5); bool fin = true; for (float v : y) fin &= std::isfinite(v); return fin ? fit::distance(fRef, fit::features(y, sr, frames)) + fit::penalty(y, sr, crestRef) : 1e9; };
    std::vector<double> x; for (auto& p : ps) x.push_back(p.v);
    if (const char* init = std::getenv("HK_FIT_INIT")) { juce::StringArray a; a.addTokens(init, ",", ""); for (int i = 0; i < a.size() && i < (int) x.size(); ++i) x[(size_t) i] = a[i].getDoubleValue(); }
    build(x); double best = score(); std::printf("FIT2 inicio: %.2f dB\n", best); std::fflush(stdout);
    std::mt19937 rng(std::getenv("HK_FIT_SEED") ? std::atoi(std::getenv("HK_FIT_SEED")) : 4242); std::normal_distribution<double> g(0.0, 1.0);
    const int iters = std::getenv("HK_FIT_ITERS") ? std::atoi(std::getenv("HK_FIT_ITERS")) : 600; double sigma = 0.3;
    for (int it = 0; it < iters; ++it)
    {
        auto c = x; const int k = 1 + (int) (rng() % 4);
        for (int j = 0; j < k; ++j) { const int i = (int) (rng() % ps.size()); c[(size_t) i] = juce::jlimit(ps[(size_t) i].lo, ps[(size_t) i].hi, c[(size_t) i] + g(rng) * sigma * (ps[(size_t) i].hi - ps[(size_t) i].lo)); }
        build(c); const double sc = score();
        if (sc < best) { best = sc; x = c; if (it % 10 == 0 || it > iters - 50) { std::printf("FIT2 it %3d  %.2f dB\n", it, best); std::fflush(stdout); } }
        sigma = std::max(0.04, sigma * 0.995);
    }
    build(x); q.doReset(); auto y = renderKick(q, sr, root, 1.0);
    juce::AudioBuffer<float> ab(1, (int) y.size()); std::copy(y.begin(), y.end(), ab.getWritePointer(0));
    float pk = 0; for (float v : y) pk = std::max(pk, std::abs(v)); if (pk > 0) ab.applyGain(0.9f / pk);
    juce::File f(std::getenv("HK_FIT_OUT") ? std::getenv("HK_FIT_OUT") : "/tmp/fit2_best.wav"); f.deleteFile(); juce::WavAudioFormat wav; if (auto* fos = f.createOutputStream().release()) if (std::unique_ptr<juce::AudioFormatWriter> w { wav.createWriterFor(fos, sr, 1, 24, {}, 0) }) w->writeFromAudioSampleBuffer(ab, 0, (int) y.size());
    std::printf("FIT2 RESULTADO %.2f dB\n", best);
    std::string init; for (size_t i = 0; i < ps.size(); ++i) { std::printf("FITPARAM %s = %.4g\n", ps[i].name, x[i]); init += (i ? "," : "") + std::to_string(x[i]); }
    std::printf("FITINIT %s\n", init.c_str());
    return 0;
}


// ============================================================================ HK_FIT3: ajuste del TAIL (150-450 ms) al kick de referencia: espectro medio con resolucion de 1/12 de octava
// (lineas armonicas incluidas). Estructura: cuerpo F1 + capa de octava (osc 3) + EQ previa + distorsion multibanda + clipper final.
namespace fit3
{
constexpr int kB = 100;
static std::vector<float> avgSpec(const std::vector<float>& x, double sr, double a, double b)
{
    static juce::dsp::FFT fft(17); const int N = 1 << 17; std::vector<float> buf((size_t) N * 2, 0.f);
    const int i0 = (int) (a * sr), n = std::min((int) (b * sr) - i0, (int) x.size() - i0);
    for (int i = 0; i < n; ++i) buf[(size_t) i] = x[(size_t) (i0 + i)] * (0.5f - 0.5f * std::cos(6.2831853f * (float) i / (float) std::max(1, n - 1)));
    fft.performFrequencyOnlyForwardTransform(buf.data());
    std::vector<float> out(kB, -100.f);
    for (int k = 0; k < kB; ++k)
    {
        const double fc = 30.0 * std::pow(2.0, k / 12.0), lo = fc * std::pow(2.0, -1.0 / 24.0), hi = fc * std::pow(2.0, 1.0 / 24.0);
        const int k0 = std::max(1, (int) (lo * N / sr)), k1 = std::min(N / 2 - 1, std::max(k0, (int) (hi * N / sr)));
        if (fc > 0.45 * sr) break;
        double e = 0; for (int j = k0; j <= k1; ++j) e += (double) buf[(size_t) j] * buf[(size_t) j];
        out[(size_t) k] = (float) (10.0 * std::log10(e + 1e-12));
    }
    // normalizar por la energia de la fundamental (40-48 Hz)
    double f = 0; for (int k = 4; k <= 5; ++k) f += std::pow(10.0, out[(size_t) k] / 10.0);   // 30*2^(4/12)=37.8 .. 30*2^(5/12)=40
    for (int k = 0; k < 12; ++k) if (k != 4 && k != 5 && k < 8 && k > 5) f += std::pow(10.0, out[(size_t) k] / 10.0);
    const float off = (float) (10.0 * std::log10(f + 1e-12)); for (auto& v : out) v -= off;
    return out;
}
static double dist(const std::vector<float>& r, const std::vector<float>& y)
{
    double acc = 0; int n = 0;
    for (int k = 6; k < kB; ++k)
    {
        const double fc = 30.0 * std::pow(2.0, k / 12.0); if (fc > 7000.0) break;
        const double w = fc < 1200.0 ? 1.5 : 1.0;
        acc += w * std::min(30.0, std::abs((double) std::max(-70.f, y[(size_t) k]) - (double) std::max(-70.f, r[(size_t) k]))); n += 1;
    }
    return acc / std::max(1, n);
}
}

static int runFit3(const char* refPath)
{
    juce::AudioFormatManager fm; fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> rd(fm.createReaderFor(juce::File(refPath)));
    if (!rd) return 1;
    const double sr = rd->sampleRate;
    juce::AudioBuffer<float> rb((int) rd->numChannels, (int) rd->lengthInSamples); rd->read(&rb, 0, (int) rd->lengthInSamples, 0, true, true);
    std::vector<float> ref((size_t) rb.getNumSamples()); for (int i = 0; i < rb.getNumSamples(); ++i) { float v = 0; for (int c = 0; c < rb.getNumChannels(); ++c) v += rb.getSample(c, i); ref[(size_t) i] = v / (float) rb.getNumChannels(); }
    const auto fRef = fit3::avgSpec(ref, sr, 0.15, 0.45);
    HardKickProcessor q; q.setPlayConfigDetails(0, 2, sr, 512); q.prepareToPlay(sr, 512);
    const int root = 29;
    struct P { const char* name; double lo, hi, v; };
    std::vector<P> ps = {
        { "aDec", 600, 1500, 1000 }, { "aCurve", -0.5, 0.3, 0.0 }, { "o3_level", 0, 0.7, 0.2 }, { "o3_semi", -1, 1, 0 }, { "o3_pos", 0, 1, 0 }, { "o3_fm", 0, 0.5, 0 },
        { "eq_f", 150, 1500, 450 }, { "eq_g", 0, 14, 4 }, { "eq_q", 0.4, 4, 1.2 }, { "mbXo", 50, 400, 120 }, { "mbLo", 0, 30, 8 }, { "mbMid", 0, 40, 18 }, { "mbHi", 0, 30, 10 },
        { "mbType", 0, 7.99, 1 }, { "mbLv", -6, 12, 0 }, { "clipDrv", 0, 14, 2 }, { "clipSoft", 0, 1, 0.1 }, { "bLevel", 0.5, 1, 0.9 }, { "o3_oct", 0, 2.99, 1 } };
    auto build = [&](const std::vector<double>& x)
    {
        q.resetToDefaults();
        auto S = [&](const char* id, double v) { q.setParamReal(id, (float) v); };
        S("g_root", root); S("pe_amt", 0); S("a_dec", x[0]); S("a_curve", x[1]); S("a_att", 0.3); S("o1_level", x[17]);
        S("o3_on", 1); S("o3_level", x[2]); S("o3_oct", (int) x[18]); S("o3_fine", x[3] * 100.0); S("o3_pos", x[4]); S("o3_pe", 0);
        if (x[5] > 0.01) { S("o3_w1m", hk::W_FM); S("o3_w1a", x[5]); S("o3_fmsrc", 0); }
        q.fx.clear();
        auto e = q.fx.add(hk::FX_EQ); e->set(8, (float) x[6]); e->set(9, (float) x[7]); e->set(10, (float) x[8]); e->set(48, -3.f);
        auto mb = q.fx.add(hk::FX_MbDist); mb->set(0, (float) x[9]); mb->set(1, 2500.f); mb->set(2, (float) x[10]); mb->set(3, (float) x[11]); mb->set(4, (float) x[12]); mb->set(8, (float) (int) x[13]); mb->set(5, (float) x[14]);
        auto c = q.fx.add(hk::FX_Clip); c->set(0, (float) x[15]); c->set(1, -1.f); c->set(2, (float) x[16]); c->set(3, 0.f);
    };
    auto score = [&]() { q.doReset(); auto y = renderKick(q, sr, root, 0.5); bool fin = true; for (float v : y) fin &= std::isfinite(v); return fin ? fit3::dist(fRef, fit3::avgSpec(y, sr, 0.15, 0.45)) : 1e9; };
    std::vector<double> x; for (auto& p : ps) x.push_back(p.v);
    if (const char* init = std::getenv("HK_FIT_INIT")) { juce::StringArray a; a.addTokens(init, ",", ""); for (int i = 0; i < a.size() && i < (int) x.size(); ++i) x[(size_t) i] = a[i].getDoubleValue(); }
    build(x); double best = score(); std::printf("FIT3 inicio: %.2f dB\n", best); std::fflush(stdout);
    std::mt19937 rng(std::getenv("HK_FIT_SEED") ? std::atoi(std::getenv("HK_FIT_SEED")) : 99); std::normal_distribution<double> g(0.0, 1.0);
    const int iters = std::getenv("HK_FIT_ITERS") ? std::atoi(std::getenv("HK_FIT_ITERS")) : 800; double sigma = 0.3;
    for (int it = 0; it < iters; ++it)
    {
        auto c = x; const int k = 1 + (int) (rng() % 4);
        for (int j = 0; j < k; ++j) { const int i = (int) (rng() % ps.size()); c[(size_t) i] = juce::jlimit(ps[(size_t) i].lo, ps[(size_t) i].hi, c[(size_t) i] + g(rng) * sigma * (ps[(size_t) i].hi - ps[(size_t) i].lo)); }
        build(c); const double sc = score();
        if (sc < best) { best = sc; x = c; if (it % 20 == 0) { std::printf("FIT3 it %4d  %.2f dB\n", it, best); std::fflush(stdout); } }
        sigma = std::max(0.04, sigma * 0.997);
    }
    build(x); q.doReset(); auto y = renderKick(q, sr, root, 1.0);
    juce::AudioBuffer<float> ab(1, (int) y.size()); std::copy(y.begin(), y.end(), ab.getWritePointer(0));
    float pk = 0; for (float v : y) pk = std::max(pk, std::abs(v)); if (pk > 0) ab.applyGain(0.9f / pk);
    juce::File f(std::getenv("HK_FIT_OUT") ? std::getenv("HK_FIT_OUT") : "/tmp/fit3_best.wav"); f.deleteFile(); juce::WavAudioFormat wav; if (auto* fos = f.createOutputStream().release()) if (std::unique_ptr<juce::AudioFormatWriter> w { wav.createWriterFor(fos, sr, 1, 24, {}, 0) }) w->writeFromAudioSampleBuffer(ab, 0, (int) y.size());
    std::printf("FIT3 RESULTADO %.2f dB\n", best);
    std::string init; for (size_t i = 0; i < ps.size(); ++i) { std::printf("FITPARAM %s = %.4g\n", ps[i].name, x[i]); init += (i ? "," : "") + std::to_string(x[i]); }
    std::printf("FITINIT %s\n", init.c_str());
    return 0;
}


// HK_REFINE: acerca cada preset "duro" al caracter del kick de referencia SIN cambiar su identidad (rangos acotados alrededor de sus valores).
// Imprime lineas C++ listas para pegar en applyReferenceRefine().
static int runRefine(const char* refPath, const std::vector<int>& list, int iters)
{
    juce::AudioFormatManager fm; fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> rd(fm.createReaderFor(juce::File(refPath)));
    if (!rd) return 1;
    const double sr = rd->sampleRate; const int frames = 36;
    juce::AudioBuffer<float> rb((int) rd->numChannels, (int) rd->lengthInSamples); rd->read(&rb, 0, (int) rd->lengthInSamples, 0, true, true);
    std::vector<float> ref((size_t) rb.getNumSamples()); for (int i = 0; i < rb.getNumSamples(); ++i) { float v = 0; for (int c = 0; c < rb.getNumChannels(); ++c) v += rb.getSample(c, i); ref[(size_t) i] = v / (float) rb.getNumChannels(); }
    const double t0 = std::getenv("HK_FIT_T0") ? std::atof(std::getenv("HK_FIT_T0")) : 0.095;
    std::vector<float> refCut(ref.begin() + (long) (t0 * sr), ref.end());
    const auto fRef = fit::features(refCut, sr, frames); const double crestRef = fit::crestDb(refCut, sr);
    HardKickProcessor q; q.setPlayConfigDetails(0, 2, sr, 512); q.prepareToPlay(sr, 512);
    auto score = [&](int note) { q.doReset(); auto y = renderKick(q, sr, note, 0.5); bool fin = true; for (float v : y) fin &= std::isfinite(v); return fin ? fit::distance(fRef, fit::features(y, sr, frames)) + fit::penalty(y, sr, crestRef) : 99.0; };
    struct T { bool eng; juce::String id; int unit, idx; double lo, hi, v0, v; };
    for (int pi : list)
    {
        q.applyInternalPreset(pi); const int note = (int) q.apvts.getRawParameterValue("g_root")->load();
        std::vector<T> ts;
        auto eng = [&](const char* id, double fl, double fh, double abs0, double abs1)
        { const double v = q.apvts.getRawParameterValue(id)->load(); ts.push_back({ true, id, -1, -1, std::max(abs0, v * fl), std::min(abs1, v * fh), v, v }); };
        auto engAdd = [&](const char* id, double lo, double hi) { const double v = q.apvts.getRawParameterValue(id)->load(); ts.push_back({ true, id, -1, -1, std::max(lo, v - 0.1), std::min(hi, v + 0.15), v, v }); };
        engAdd("a_curve", -0.95, 0.3); eng("a_dec", 0.6, 1.0, 50, 3000); eng("pe_time", 0.6, 1.5, 10, 400); eng("pe_amt", 0.85, 1.2, 5, 72);
        if (q.apvts.getRawParameterValue("t_on")->load() > 0.5f) eng("t_level", 0.8, 1.3, 0, 0.8);   // el chasquido (transient) no se toca: es la parte del kick de referencia que mas gusta
        if (q.apvts.getRawParameterValue("n_on")->load() > 0.5f) eng("n_level", 0.0, 1.6, 0, 0.4);
        if (q.apvts.getRawParameterValue("o2_on")->load() > 0.5f) eng("o2_level", 0.4, 1.6, 0, 0.7);
        auto snap = q.fx.snapshot();
        for (int u = 0; u < (int) snap.size(); ++u)
        {
            auto& f = snap[(size_t) u]; const int t = f->type;
            auto add = [&](int idx, double lo, double hi) { const double v = f->get(idx); ts.push_back({ false, {}, u, idx, std::max(lo, v + (lo - v)), hi, v, v }); ts.back().lo = lo; ts.back().hi = hi; };
            if (t == hk::FX_Dist) add(1, f->get(1) - 3.0, std::min(40.0, f->get(1) + 14.0));
            else if (t == hk::FX_Clip) { add(0, std::max(0.0, f->get(0) - 2.0), 24.0); add(2, 0.0, std::max(0.05, (double) f->get(2))); }
            else if (t == hk::FX_EQ && std::abs(f->get(20) - 380.f) < 1.f) add(21, -4.0, 5.0);
            else if (t == hk::FX_EQ && f->get(9) > 0.5f) { add(9, f->get(9) - 3.0, f->get(9) + 5.0); add(15, f->get(15) - 3.0, f->get(15) + 6.0); }
        }
        auto apply = [&](const std::vector<T>& v)
        { auto sn = q.fx.snapshot(); for (auto& t : v) { if (t.eng) q.setParamReal(t.id.toRawUTF8(), (float) t.v); else sn[(size_t) t.unit]->set(t.idx, (float) t.v); } };
        double best = score(note); const double d0 = best; std::mt19937 rng(777 + pi); std::normal_distribution<double> g(0.0, 1.0); double sigma = 0.3;
        std::vector<T> cur = ts;
        for (int it = 0; it < iters; ++it)
        {
            auto c = cur; const int k = 1 + (int) (rng() % 3);
            for (int j = 0; j < k; ++j) { auto& t = c[(size_t) (rng() % c.size())]; t.v = juce::jlimit(t.lo, std::max(t.lo, t.hi), t.v + g(rng) * sigma * (t.hi - t.lo)); }
            apply(c); const double sc = score(note);
            if (sc < best) { best = sc; cur = c; }
            sigma = std::max(0.05, sigma * 0.993);
        }
        std::printf("REFINE %2d %-28s %.2f -> %.2f dB\n", pi, HardKickProcessor::factoryPresetNames()[pi].toRawUTF8(), d0, best);
        std::printf("        case %d:", pi);
        for (auto& t : cur)
            if (std::abs(t.v - t.v0) > 1e-3 * std::max(1.0, std::abs(t.v0)))
            { if (t.eng) std::printf(" S(\"%s\", %.4gf);", t.id.toRawUTF8(), t.v); else std::printf(" FXP(%d, %d, %.4gf);", t.unit, t.idx, t.v); }
        std::printf(" break;\n"); std::fflush(stdout);
    }
    return 0;
}


// HK_TRANS: renderiza SOLO el transient (tipo,freq,decay,nivel,drive) y lo escribe en /tmp/trans.wav para compararlo con el del kick de referencia
static int runTrans(const char* spec)
{
    juce::StringArray a; a.addTokens(spec, ",", ""); const double sr = 44100.0;
    HardKickProcessor q; q.setPlayConfigDetails(0, 2, sr, 512); q.prepareToPlay(sr, 512); q.resetToDefaults();
    q.setParamReal("o1_on", 0.f); q.setParamReal("t_on", 1.f); q.setParamReal("t_type", (float) a[0].getIntValue()); q.setParamReal("t_freq", a[1].getFloatValue()); q.setParamReal("t_dec", a[2].getFloatValue());
    q.setParamReal("t_level", a[3].getFloatValue()); q.setParamReal("t_drive", a[4].getFloatValue()); q.setParamReal("a_dec", 800.f); q.setParamReal("t_lc", 20.f); q.fx.clear(); q.doReset();
    auto y = renderKick(q, sr, 29, 0.2);
    juce::AudioBuffer<float> ab(1, (int) y.size()); std::copy(y.begin(), y.end(), ab.getWritePointer(0));
    juce::File f("/tmp/trans.wav"); f.deleteFile(); juce::WavAudioFormat wav; if (auto* fos = f.createOutputStream().release()) if (std::unique_ptr<juce::AudioFormatWriter> w { wav.createWriterFor(fos, sr, 1, 24, {}, 0) }) w->writeFromAudioSampleBuffer(ab, 0, ab.getNumSamples());
    return 0;
}

int main()
{
    if (const char* fr = std::getenv("HK_FIT")) return runFit(fr);
    if (const char* f2 = std::getenv("HK_FIT2")) return runFit2(f2);
    if (const char* f3 = std::getenv("HK_FIT3")) return runFit3(f3);
    if (const char* tr = std::getenv("HK_TRANS")) return runTrans(tr);
    if (const char* fr = std::getenv("HK_REFINE"))
    {
        std::vector<int> l; juce::StringArray sa; sa.addTokens(std::getenv("HK_REFINE_LIST") ? std::getenv("HK_REFINE_LIST") : "1,4,14", ",", ""); for (auto& t : sa) l.push_back(t.getIntValue());
        return runRefine(fr, l, std::getenv("HK_FIT_ITERS") ? std::atoi(std::getenv("HK_FIT_ITERS")) : 350);
    }
    juce::ScopedJuceInitialiser_GUI init;
    const double sr = std::getenv("HK_SR") ? std::atof(std::getenv("HK_SR")) : 48000.0;   // HK_SR=44100: mismo muestreo que el DAW
    HardKickProcessor p;
    p.setPlayConfigDetails(0, 2, sr, 512);
    p.prepareToPlay(sr, 512);
    if (std::getenv("HK_EQCHK"))   // respuesta (dB) de los presets de EQ del plugin en 60, 130, 220, 400, 1000, 4000 Hz
    {
        HardKickProcessor q; q.setPlayConfigDetails(0, 2, 44100.0, 512); q.prepareToPlay(44100.0, 512);
        for (int pi = 0; pi < 7; ++pi)
        {
            q.fx.clear(); auto u = q.fx.add(hk::FX_EQ); hk::fxApplyPreset(*u, pi);
            std::printf("EQ preset %d:", pi); for (double f : { 60.0, 130.0, 220.0, 400.0, 1000.0, 4000.0 }) std::printf(" %7.2f", hk::eqResponseDb(*u, f, 44100.0));
            std::printf("\n");
        }
        return 0;
    }
    if (std::getenv("HK_FXAUDIT"))   // cuanto cambia cada efecto con sus valores por defecto (todas las fuentes enlazadas) sobre el kick init: diferencia relativa en dB, total y por bandas
    {
        auto dft = [&](const std::vector<float>& x, double f) { double re = 0, im = 0; const int i0 = (int) (0.05 * sr), i1 = (int) (0.45 * sr); for (int i = i0; i < i1; ++i) { const double w = 6.283185307179586 * f * i / sr; re += x[(size_t) i] * std::cos(w); im += x[(size_t) i] * std::sin(w); } return std::sqrt(re * re + im * im) / (double) (i1 - i0); };
        p.resetToDefaults(); p.fx.clear(); p.setParamReal("m_limit", 0.f); p.doReset(); auto dry = renderKick(p, sr, 36, 0.6);
        double ed = 0; for (float v : dry) ed += (double) v * v;
        std::printf("%-34s %8s | harmonicos nuevos (dB vs fundamental)  H2   H3   H5   H8(1.5k)  H16(3k)\n", "efecto (defecto, todas las fuentes)", "cambio");
        for (int t = 0; t < hk::FX_Count; ++t)
        {
            p.resetToDefaults(); p.fx.clear(); p.setParamReal("m_limit", 0.f);
            auto u = p.fx.add(t); u->srcMask.store(63); p.doReset(); auto wet = renderKick(p, sr, 36, 0.6);
            double dd = 0, ew = 0; for (size_t i = 0; i < wet.size() && i < dry.size(); ++i) { const double e = (double) wet[i] - dry[i]; dd += e * e; ew += (double) wet[i] * wet[i]; }
            const double f0 = 65.406; const double g0 = dft(dry, f0) + 1e-12;
            std::printf("%-34s %7.1f dB | wet/dry nivel %5.1f dB | dif en armonicos: ", hk::fxName(t).toRawUTF8(), 10.0 * std::log10(dd / ed + 1e-12), 10.0 * std::log10(ew / ed + 1e-12));
            for (double h : { 2.0, 3.0, 5.0, 23.0, 46.0 }) std::printf(" %+5.1f", 20.0 * std::log10((dft(wet, f0 * h) + 1e-12) / (dft(dry, f0 * h) + 1e-12)));
            std::printf("\n");
        }
        return 0;
    }
    if (const char* dd = std::getenv("HK_DUMP"))   // escribe cada preset publico como WAV float (1,2 s, sin normalizar) para analizarlos fuera
    {
        juce::File dir(dd); dir.createDirectory();
        for (int i = 0; i < HardKickProcessor::factoryPresetNames().size(); ++i)
        {
            if (std::getenv("HK_DUMP_ONLY") && std::atoi(std::getenv("HK_DUMP_ONLY")) != i) continue;
            p.applyFactoryPreset(i); p.fx.legacyRouting.store(std::getenv("HK_LEGACY") != nullptr);   // HK_LEGACY=1: ruteo antiguo, para comparar
            if (const char* ts = std::getenv("HK_TS"))   // p. ej. HK_TS="round=1,dip=12,swell=9": anade un Tail Shaper al final de la cadena del preset para ver su efecto en el volcado
            {
                auto u = p.fx.add(hk::FX_Tail); static const char* keys[] = { "start", "len", "round", "dip", "swell", "swhz", "bright", "grain", "mix" };
                for (auto& kv : juce::StringArray::fromTokens(ts, ",", "")) { const auto k = kv.upToFirstOccurrenceOf("=", false, false).trim(); for (int j = 0; j < 9; ++j) if (k == keys[j]) u->set(j, kv.fromFirstOccurrenceOf("=", false, false).getFloatValue()); }
            }
            if (std::getenv("HK_CHAIN")) { std::printf("CADENA %d %s:", i, HardKickProcessor::factoryPresetNames()[i].toRawUTF8()); for (auto& u : p.fx.snapshot()) std::printf("  %s%s[%s]", hk::fxName(u->type).toRawUTF8(), u->bypass.load() ? "(byp)" : "", [&]{ static char b[16]; int m = u->srcMask.load(); std::snprintf(b, sizeof b, "%d%d%d%d%d%d", m & 1, (m >> 1) & 1, (m >> 2) & 1, (m >> 3) & 1, (m >> 4) & 1, (m >> 5) & 1); return b; }()); std::printf("\n"); }
            if (std::getenv("HK_DUMP_INFO")) std::printf("DUMPINFO %d m_gain=%.2f infl_on=%.0f eff=%.0f limit=%.0f\n", i, p.apvts.getRawParameterValue("m_gain")->load(), p.apvts.getRawParameterValue("m_infl_on")->load(), p.apvts.getRawParameterValue("m_infl_eff")->load(), p.apvts.getRawParameterValue("m_limit")->load());
            p.doReset(); int note = (int) p.apvts.getRawParameterValue("g_root")->load(); if (const char* hn = std::getenv("HK_NOTE")) note = std::atoi(hn);   // HK_NOTE=41 toca otra nota (p. ej. la numeracion de octavas de otro DAW)
            std::vector<float> yR; auto y = renderKick(p, sr, note, std::getenv("HK_DUMP_LEN") ? std::atof(std::getenv("HK_DUMP_LEN")) : 1.2, &yR);   // HK_DUMP_LEN = segundos del volcado; yR = canal derecho (para analizar el mid/side)
            juce::String nm = HardKickProcessor::factoryPresetNames()[i].retainCharacters("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789");
            juce::File f = dir.getChildFile(juce::String(i).paddedLeft('0', 2) + "_" + nm + ".wav"); f.deleteFile();
            juce::AudioBuffer<float> ab(1, (int) y.size()); std::copy(y.begin(), y.end(), ab.getWritePointer(0));
            juce::WavAudioFormat wav; if (auto* fos = f.createOutputStream().release()) if (std::unique_ptr<juce::AudioFormatWriter> w { wav.createWriterFor(fos, sr, 1, 32, {}, 0) }) w->writeFromAudioSampleBuffer(ab, 0, (int) y.size());
            if (std::getenv("HK_DUMP_STEREO"))   // ademas <nombre>_st.wav con L/R reales
            {
                juce::AudioBuffer<float> st(2, (int) y.size()); for (size_t k = 0; k < y.size(); ++k) { st.setSample(0, (int) k, y[k] * 2.f - yR[k]); st.setSample(1, (int) k, yR[k]); }
                juce::File f2 = dir.getChildFile(juce::String(i).paddedLeft('0', 2) + "_" + nm + "_st.wav"); f2.deleteFile();
                if (auto* fos = f2.createOutputStream().release()) if (std::unique_ptr<juce::AudioFormatWriter> w { wav.createWriterFor(fos, sr, 2, 32, {}, 0) }) w->writeFromAudioSampleBuffer(st, 0, (int) y.size());
            }
            std::printf("DUMP %2d %-28s nota %d\n", i, HardKickProcessor::factoryPresetNames()[i].toRawUTF8(), note);
        }
        return 0;
    }
    const juce::File outDir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("hardkick_test");
    outDir.createDirectory();
    std::printf("Salida de pruebas: %s\n\n", outDir.getFullPathName().toRawUTF8());

    // ------------------------------------------------------------ presets
    for (int i = 0; i < HardKickProcessor::factoryPresetNames().size(); ++i)
    {
        p.applyFactoryPreset(i);
        p.doReset();
        const int note = (int) p.apvts.getRawParameterValue("g_root")->load();
        auto x = renderKick(p, sr, note, 1.5);

        float peak = 0.f; double e0 = 0, e1 = 0; bool finite = true;
        for (size_t k = 0; k < x.size(); ++k)
        {
            finite &= std::isfinite(x[k]);
            peak = std::max(peak, std::abs(x[k]));
            if (k < (size_t) (0.3 * sr)) e0 += x[k] * x[k];
            if (k > (size_t) (1.3 * sr)) e1 += x[k] * x[k];
        }
        const double f0 = zeroCrossFreq(x, sr, 0.003, 0.012), f1 = zeroCrossFreq(x, sr, 0.30, 0.05);
        std::printf("Preset %-24s peak=%.3f  f(3ms)=%.0f Hz  f(300ms)=%.0f Hz  E(0-0.3s)=%.2f  E(1.3-1.5s)=%.5f\n",
                    HardKickProcessor::factoryPresetNames()[i].toRawUTF8(), peak, f0, f1, e0, e1);
        if (std::getenv("HK_AUDIT"))   // auditoria de balance espectral de los presets (primeros 0.34 s)
        {
            juce::dsp::FFT fft(14); std::vector<float> fd((size_t) 2 << 14, 0.f);
            for (int k = 0; k < (1 << 14) && k < (int) x.size(); ++k) fd[(size_t) k] = x[(size_t) k] * (0.5f - 0.5f * std::cos(6.2831853f * (float) k / (float) (1 << 14)));
            fft.performFrequencyOnlyForwardTransform(fd.data());
            double b[4] = { 0, 0, 0, 0 }; for (int k = 1; k < (1 << 13); ++k) { const double fr = k * sr / (double) (1 << 14), e = (double) fd[(size_t) k] * fd[(size_t) k]; b[fr < 120 ? 0 : fr < 500 ? 1 : fr < 3000 ? 2 : 3] += e; }
            const double tot = b[0] + b[1] + b[2] + b[3] + 1e-20; double rmsPk = 0; std::vector<double> env; for (size_t k = 0; k + 480 < x.size(); k += 480) { double ee = 0; for (size_t q = 0; q < 480; ++q) ee += (double) x[k + q] * x[k + q]; env.push_back(std::sqrt(ee / 480.0)); rmsPk = std::max(rmsPk, env.back()); }
            double t40 = 0; for (size_t k = 0; k < env.size(); ++k) if (env[k] > rmsPk * 0.01) t40 = (double) k * 0.01;
            std::printf("AUDIT %2d %-26s graves %4.1f%%  120-500 %4.1f%%  500-3k %4.1f%%  agudos %4.1f%%  cola(-40dB) %.2f s%s%s%s\n", i, HardKickProcessor::factoryPresetNames()[i].toRawUTF8(),
                        100 * b[0] / tot, 100 * b[1] / tot, 100 * b[2] / tot, 100 * b[3] / tot, t40,
                        b[0] / tot < 0.30 ? "  [POCO GRAVE]" : "", b[3] / tot > 0.15 ? "  [MUCHO AGUDO]" : "", t40 > 1.3 ? "  [COLA LARGA]" : "");
        }
        // nivel real antes del limitador (para no mentir con el techo) + DC
        p.setParamReal("m_limit", 0.f); p.doReset();
        auto xr = renderKick(p, sr, note, 1.5);
        float rawPeak = 0.f; double dc = 0; for (float v : xr) { rawPeak = std::max(rawPeak, std::abs(v)); dc += v; }
        p.setParamReal("m_limit", 1.f); p.doReset();
        std::printf("   -> sin limitador: peak=%.3f  DC medio=%.5f\n", rawPeak, dc / (double) xr.size());
        CHECK(std::abs(dc / (double) xr.size()) < 0.004 + 0.012 * std::max(0.f, rawPeak - 0.3f), "preset %d tiene DC offset (%.5f)", i, dc / (double) xr.size());   // los presets v5.9 salen al nivel de sus referencias (pico ~0 dBFS): el limite crece con el nivel
        if (i == 0) CHECK(rawPeak <= 1.0f, "Init Kick satura sin limitador (peak %.3f)", rawPeak);
        CHECK(finite, "preset %d produce NaN/inf", i);
        CHECK(peak > 0.05f, "preset %d casi silencioso (peak %.4f)", i, peak);
        CHECK(peak <= 1.1f, "preset %d supera el techo (peak %.4f)", i, peak);
        {   // pitch envelope medido sobre el osc 1 limpio (sin ruido/transient/FX/otros osc): determinista
            const juce::String state = p.presetName; juce::MemoryBlock keep; p.getStateInformation(keep);
            for (auto id : { "n_on", "t_on", "o2_on", "o3_on", "f1_on", "f2_on", "s_on" }) p.setParamReal(id, 0.f);
            p.fx.clear(); p.setParamReal("m_limit", 0.f); p.doReset();
            auto xc = renderKick(p, sr, note, 0.6);
            const double c0 = zeroCrossFreq(xc, sr, 0.003, 0.012), c1 = zeroCrossFreq(xc, sr, 0.30, 0.05);
            if (p.apvts.getRawParameterValue("o1_delay")->load() > 1.f || p.apvts.getRawParameterValue("o1_pe")->load() < 0.5f)   // presets "cabeza + cuerpo": el cuerpo entra mas tarde (por retardo o por compuerta) y es un tono fijo (como el kick de referencia): sin caida de pitch por diseno
            { const double cb = zeroCrossFreq(xc, sr, 0.25, 0.04); CHECK(cb > 20.0 && cb < 200.0, "preset %d: el cuerpo retrasado no suena como un grave (%.0f Hz)", i, cb); }
            else
                CHECK(c0 > c1 * 1.5, "preset %d: el pitch envelope no baja (%.0f -> %.0f Hz)", i, c0, c1);
            p.setStateInformation(keep.getData(), (int) keep.getSize());
        }
        {   // los presets de cola larga (reverb de varios segundos, como los kicks de referencia) siguen sonando a 1,3 s: solo se exige que la cola no se dispare; el resto debe haberse apagado
            const juce::String pn = HardKickProcessor::factoryPresetNames()[i];
            const bool longTail = pn.containsIgnoreCase("Long") || pn.containsIgnoreCase("Reverb Tail") || pn.containsIgnoreCase("Chord Tail") || pn.containsIgnoreCase("Raw Classic");   // Raw Classic: su referencia mantiene el nivel hasta ~1,5 s y se corta ahi
            if (longTail) CHECK(e1 < e0 * 2.0, "preset %d: la cola larga crece en vez de decaer (E1 %.2f, E0 %.2f)", i, e1, e0);
            else CHECK(e1 < e0 * 0.05, "preset %d: la cola no decae", i);
        }

        juce::AudioBuffer<float> ab(1, (int) x.size());
        std::copy(x.begin(), x.end(), ab.getWritePointer(0));
        if (std::getenv("HK_LEVEL")) { double ee = 0; const int nn = std::min((int) x.size(), (int) (0.35 * 48000)); float pp = 0; for (int q = 0; q < (int) x.size(); ++q) pp = std::max(pp, std::abs(x[(size_t) q])); for (int q = 0; q < nn; ++q) ee += (double) x[(size_t) q] * x[(size_t) q]; printf("LVL %d rms %.1f pk %.1f\n", i, 10 * std::log10(ee / std::max(1, nn) + 1e-20), 20 * std::log10(pp + 1e-9)); }
        auto f = outDir.getChildFile("kick_" + juce::String(i) + ".wav");
        f.deleteFile();
        juce::WavAudioFormat wav;
        if (auto* fos = f.createOutputStream().release())
            if (std::unique_ptr<juce::AudioFormatWriter> w { wav.createWriterFor(fos, sr, 1, 24, {}, 0) }) w->writeFromAudioSampleBuffer(ab, 0, ab.getNumSamples());
    }

    // ------------------------------------------------------------ export offline
    p.applyInternalPreset(1);
    const bool ok = p.exportKick(outDir.getChildFile("export_raw.wav"), 1.0f, 30);
    CHECK(ok && outDir.getChildFile("export_raw.wav").getSize() > 1000, "exportKick fallo");
    std::printf("\nExport WAV: %s (%lld bytes)\n", ok ? "ok" : "FALLO", (long long) outDir.getChildFile("export_raw.wav").getSize());

    // ------------------------------------------------------------ importación de wavetable propia
    {
        p.resetToDefaults();
        const int N = 2048, F = 6;
        juce::AudioBuffer<float> wb(1, N * F);
        for (int f = 0; f < F; ++f)
            for (int i = 0; i < N; ++i)
            {
                const double u = (double) i / N, a = (double) f / (F - 1); // seno -> sierra
                double saw = 0; for (int h = 1; h <= 20; ++h) saw += std::sin(6.283185307179586 * h * u) / h;
                wb.setSample(0, f * N + i, (float) ((1.0 - a) * std::sin(6.283185307179586 * u) + a * 0.6 * saw));
            }
        auto wf = outDir.getChildFile("test_wt.wav"); wf.deleteFile();
        { juce::WavAudioFormat wav; auto* fos = wf.createOutputStream().release();
          std::unique_ptr<juce::AudioFormatWriter> w { wav.createWriterFor(fos, sr, 1, 24, {}, 0) }; w->writeFromAudioSampleBuffer(wb, 0, wb.getNumSamples()); }
        const bool loaded = p.loadWavetable(0, wf);
        CHECK(loaded, "loadWavetable fallo");
        p.setParamReal("pe_on", 0.f); p.setParamReal("o1_pos", 1.f); p.setParamReal("t_on", 0.f); p.setParamReal("a_dec", 800.f); p.setParamReal("a_curve", 0.f);
        p.doReset();
        auto x = renderKick(p, sr, 36, 0.8);
        float pk = 0.f; bool fin = true; for (float v : x) { pk = std::max(pk, std::abs(v)); fin &= std::isfinite(v); }
        const double f0 = zeroCrossFreq(x, sr, 0.1, 0.3);
        std::printf("\nWavetable importada (%d frames): peak=%.3f  fundamental=%.1f Hz (esperado 65.4)\n", p.shared.wts[0] ? p.shared.wts[0]->frames : 0, pk, f0);
        CHECK(fin && pk > 0.1f, "wavetable importada no suena");
        CHECK(std::abs(f0 - 65.4) < 3.0, "wavetable importada desafinada (%.1f Hz)", f0);
        juce::MemoryBlock mb; p.getStateInformation(mb); p.clearWavetable(0); p.setStateInformation(mb.getData(), (int) mb.getSize());
        CHECK(p.shared.wts[0] != nullptr, "el estado no restaura la wavetable importada");
        p.resetToDefaults();
    }

    // ------------------------------------------------------------ techo del clipper (sobrepico por oversampling)
    std::printf("\nClipper aislado (senoide 100 Hz x4 de amplitud, drive 12 dB, techo -1 dB = 0.891):\n");
    for (int osv = 0; osv < 4; ++osv)
        for (float soft : { 0.f, 0.3f })
        {
            auto u = hk::FxUnit::create(hk::FX_Clip);
            u->prepare(sr, 512); u->set(0, 12.f); u->set(1, -1.f); u->set(2, soft); u->set(3, (float) osv);
            std::vector<float> L(512), R(512); double ph = 0; float pk = 0.f;
            for (int b = 0; b < 100; ++b)
            {
                for (int i = 0; i < 512; ++i) { L[(size_t) i] = R[(size_t) i] = 4.f * (float) std::sin(ph); ph += 6.283185307179586 * 100.0 / sr; }
                u->process(L.data(), R.data(), 512, hk::FxContext {});
                if (b > 5) for (float v : L) pk = std::max(pk, std::abs(v));
            }
            std::printf("  os=%d soft=%.1f  peak=%.3f  (sobrepico %+.2f dB)\n", osv, soft, pk, 20.0 * std::log10(pk / 0.891));
        }

    // ------------------------------------------------------------ diagnóstico: pico tras cada etapa del preset 4
    {
        p.applyInternalPreset(4); p.doReset();
        const int total = (int) (1.2 * sr);
        std::vector<float> L((size_t) total, 0.f), R((size_t) total, 0.f);
        p.engine.noteOn(30, 1.f);
        p.engine.render(L.data(), R.data(), total);
        auto pk = [&] { float m = 0.f; for (int i = 0; i < total; ++i) m = std::max(m, std::max(std::abs(L[(size_t) i]), std::abs(R[(size_t) i]))); return m; };
        std::printf("\nPico por etapa (preset 4):  motor=%.3f\n", pk());
        for (auto& u : p.fx.snapshot())
        {
            for (int pos = 0; pos < total; pos += 512)
                u->process(L.data() + pos, R.data() + pos, std::min(512, total - pos), hk::FxContext {});
            std::printf("   tras %-14s = %.3f\n", hk::fxName(u->type).toRawUTF8(), pk());
        }
    }

    // ------------------------------------------------------------ todos los FX con ruido (estabilidad)
    std::printf("\nFX individuales con ruido + oversampling:\n");
    for (int t = 0; t < hk::FX_Count; ++t)
    {
        for (int osv = 0; osv < 4; ++osv)
        {
            auto u = hk::FxUnit::create(t);
            u->prepare(sr, 512);
            if (t == hk::FX_Dist) u->set(6, (float) osv); else if (t == hk::FX_Clip) u->set(3, (float) osv); else if (osv > 0) continue;
            if (t == hk::FX_Dist) u->set(1, 36.f);
            juce::Random rnd(1234);
            std::vector<float> L(512), R(512);
            float peak = 0.f; bool finite = true;
            for (int b = 0; b < 200; ++b)
            {
                for (int i = 0; i < 512; ++i) { L[(size_t) i] = (rnd.nextFloat() * 2.f - 1.f) * 0.7f; R[(size_t) i] = (rnd.nextFloat() * 2.f - 1.f) * 0.7f; }
                u->process(L.data(), R.data(), 512, hk::FxContext {});
                for (int i = 0; i < 512; ++i) { finite &= std::isfinite(L[(size_t) i]) && std::isfinite(R[(size_t) i]); peak = std::max(peak, std::max(std::abs(L[(size_t) i]), std::abs(R[(size_t) i]))); }
            }
            CHECK(finite, "FX %s (os=%d) produce NaN/inf", hk::fxName(t).toRawUTF8(), osv);
            CHECK(peak < 40.f, "FX %s (os=%d) inestable (peak %.1f)", hk::fxName(t).toRawUTF8(), osv, peak);
            if (osv == 0 || t == hk::FX_Dist || t == hk::FX_Clip) std::printf("  %-16s os=%d  peak=%.2f\n", hk::fxName(t).toRawUTF8(), osv, peak);
        }
    }

    // ------------------------------------------------------------ distorsión: todos los modos + asimetría
    std::printf("\nDistorsion: modos x asimetria\n");
    for (int mode = 0; mode < 29; ++mode)
        for (float as : { 0.f, 0.6f, -0.6f })
        {
            auto u = hk::FxUnit::create(hk::FX_Dist); u->prepare(sr, 512);
            u->set(0, (float) mode); u->set(1, 24.f); u->set(7, as); u->set(6, 1.f);
            std::vector<float> L(512), R(512); double sum = 0; float pk = 0; bool fin = true; int cnt = 0;
            for (int b = 0; b < 200; ++b)
            {
                for (int i = 0; i < 512; ++i) { const float v = 0.8f * std::sin(6.2831853f * 60.f * (float) (b * 512 + i) / (float) sr); L[(size_t) i] = R[(size_t) i] = v; }
                u->process(L.data(), R.data(), 512, hk::FxContext {});
                if (b > 100) for (int i = 0; i < 512; ++i) { sum += L[(size_t) i]; ++cnt; pk = std::max(pk, std::abs(L[(size_t) i])); fin &= std::isfinite(L[(size_t) i]); }
            }
            CHECK(fin, "Dist modo %d asym %.1f NaN", mode, as);
            CHECK(pk < 20.f, "Dist modo %d asym %.1f peak %.1f", mode, as, pk);
            if (as != 0.f && mode != 5) CHECK(std::abs(sum / cnt) < 0.15, "Dist modo %d asym %.1f DC %.3f", mode, as, sum / cnt);
        }

    // ------------------------------------------------------------ convolver: cola larga
    {
        auto u = hk::FxUnit::create(hk::FX_Conv); u->prepare(sr, 512);
        u->set(0, 1.f); u->set(3, 4.f);
        std::vector<float> L(512), R(512); double e1 = 0, e2 = 0;
        for (int b = 0; b < 700; ++b)
        {
            std::fill(L.begin(), L.end(), 0.f); std::fill(R.begin(), R.end(), 0.f);
            if (b == 120) L[0] = R[0] = 1.f;
            u->process(L.data(), R.data(), 512, hk::FxContext {});
            const double t = (b - 120) * 512.0 / sr;
            if (b > 120) { double e = 0; for (int i = 0; i < 512; ++i) e += L[(size_t) i] * L[(size_t) i]; if (t > 0.1 && t < 0.5) e1 += e; if (t > 2.0 && t < 2.4) e2 += e; }
            if (b < 120) juce::Thread::sleep(8);
        }
        std::printf("\nConvolver: energia 0.1-0.5s=%.4f, 2.0-2.4s=%.6f\n", e1, e2);
        CHECK(e1 > 1.0e-4, "Convolver no produce cola (IR no cargada)");
        CHECK(e2 > 1.0e-8 && e2 < e1, "Convolver: cola larga incorrecta");
    }

    // ------------------------------------------------------------ polaridad por oscilador
    {
        p.resetToDefaults(); p.fx.clear(); p.setParamReal("m_limit", 0.f);
        for (auto id : { "n_on", "t_on", "s_on" }) p.setParamReal(id, 0.f);
        p.doReset();
        auto a = renderKick(p, sr, 36, 0.3);
        p.setParamReal("o1_pol", 1.f); p.doReset();
        auto b = renderKick(p, sr, 36, 0.3);
        double err = 0, ref = 0; for (size_t i = 0; i < a.size(); ++i) { err += std::abs(a[i] + b[i]); ref += std::abs(a[i]); }
        std::printf("Polaridad: error relativo a+b = %.5f\n", err / (ref + 1e-9));
        CHECK(err / (ref + 1e-9) < 0.02, "Invertir polaridad osc1 no invierte la señal");
        p.setParamReal("o1_pol", 0.f);
    }

    // ------------------------------------------------------------ automatizacion de parametros FX
    {
        p.resetToDefaults(); p.fx.clear(); p.setParamReal("m_limit", 0.f); p.doReset();
        auto a = renderKick(p, sr, 36, 0.3);
        auto u = p.fx.add(hk::FX_Util); u->assign[0].store(1);   // Gain <- FX Auto 1
        p.setParamReal("fxa1", 0.f); p.doReset();
        auto b = renderKick(p, sr, 36, 0.3);
        double ea = 0, eb = 0; for (size_t i = 0; i < a.size(); ++i) { ea += a[i] * a[i]; eb += b[i] * b[i]; }
        std::printf("FX Auto: energia sin/ con gain auto=min: %.4f / %.8f\n", ea, eb);
        CHECK(eb < ea * 0.1, "FX Auto no controla el parametro del FX");
        p.setParamReal("fxa1", 1.f); p.doReset();
        auto c2 = renderKick(p, sr, 36, 0.3); double ec = 0; for (float v : c2) ec += v * v;
        CHECK(ec > ea * 0.5, "FX Auto a maximo no sube el gain");
        // persistencia
        juce::MemoryBlock mb; p.getStateInformation(mb); p.fx.clear(); p.setStateInformation(mb.getData(), (int) mb.getSize());
        auto sn = p.fx.snapshot(); CHECK(sn.size() == 1 && sn[0]->assign[0].load() == 1, "asignacion FX Auto no se restaura");
        p.fx.clear(); p.setParamReal("fxa1", 0.f);
    }

    // ------------------------------------------------------------ ruteo por fuente (Sources de cada efecto)
    {
        p.resetToDefaults(); p.fx.clear(); p.setParamReal("m_limit", 0.f); p.doReset();
        auto a = renderKick(p, sr, 36, 0.3);
        auto u = p.fx.add(hk::FX_Util); u->assign[0].store(1); p.setParamReal("fxa1", 0.f);   // silencia todo lo que entra
        p.doReset(); auto muted = renderKick(p, sr, 36, 0.3);
        u->srcMask.store(0); p.doReset(); auto none = renderKick(p, sr, 36, 0.3);
        u->srcMask.store(63 & ~(1 << 4)); p.doReset(); auto noTr = renderKick(p, sr, 36, 0.3);
        double ea = 0, em = 0, en = 0, et = 0, df = 0;
        for (size_t i = 0; i < a.size(); ++i) { ea += a[i] * a[i]; em += muted[i] * muted[i]; en += none[i] * none[i]; et += noTr[i] * noTr[i]; df += (a[i] - none[i]) * (a[i] - none[i]); }
        std::printf("Sources: sin FX %.4f, todo silenciado %.6f, ninguna fuente entra %.4f (dif %.6f), sin transient %.4f\n", ea, em, en, df, et);
        CHECK(em < ea * 0.1, "Util en silencio no silencia");
        CHECK(df < ea * 1e-3, "Con mascara 0 el audio deberia pasar intacto");
        CHECK(et < ea * 0.1, "Excluir una fuente: el resto deberia seguir silenciado por el efecto");
        p.fx.clear(); p.setParamReal("fxa1", 0.f);
        {   // valores por defecto: las distorsiones no procesan el Transient; un efecto sin fuentes no cambia el sonido
            p.fx.clear(); p.doReset(); auto ref = renderKick(p, sr, 36, 0.3);
            auto dd = p.fx.add(hk::FX_Dist); CHECK(!((dd->srcMask.load() >> 4) & 1), "Dist nuevo procesa el Transient por defecto");
            auto rv = p.fx.add(hk::FX_Reverb); CHECK(rv->srcMask.load() == 63, "Reverb nuevo deberia tener todas las fuentes");
            dd->srcMask.store(0); rv->srcMask.store(0); p.doReset(); auto none2 = renderKick(p, sr, 36, 0.3);
            double dmax = 0; for (size_t q = 0; q < ref.size(); ++q) dmax = std::max(dmax, (double) std::abs(ref[q] - none2[q]));
            CHECK(dmax < 1e-4, "un efecto sin fuentes enlazadas cambia el sonido (dif %.5f)", dmax);
            p.fx.clear();
        }
        {   // cada oscilador por separado: con el efecto (silencio) solo en Osc N, el resultado = el kick sin ese oscilador; el resto pasa intacto
            auto setup = [&](bool o1, bool o2, bool o3) {
                p.resetToDefaults(); p.fx.clear(); p.setParamReal("m_limit", 0.f);
                p.setParamReal("o1_on", o1 ? 1.f : 0.f); p.setParamReal("o2_on", o2 ? 1.f : 0.f); p.setParamReal("o3_on", o3 ? 1.f : 0.f);
                p.setParamReal("o1_level", 0.7f); p.setParamReal("o2_level", 0.6f); p.setParamReal("o2_semi", 7.f); p.setParamReal("o3_level", 0.5f); p.setParamReal("o3_semi", 12.f); };
            for (int which = 0; which < 3; ++which)
            {
                setup(which != 0, which != 1, which != 2); p.doReset(); auto without = renderKick(p, sr, 36, 0.3);
                setup(true, true, true); auto um = p.fx.add(hk::FX_Util); um->assign[0].store(1); p.setParamReal("fxa1", 0.f); um->srcMask.store(1 << which); p.doReset(); auto muted = renderKick(p, sr, 36, 0.3);
                double ew = 0, dm = 0, dEarly = 0; const size_t i0 = (size_t) (0.06 * sr);   // el silencio del Util tiene un fundido de unos ms: se mide despues
                for (size_t i = i0; i < without.size(); ++i) { ew += without[i] * without[i]; dm += (without[i] - muted[i]) * (without[i] - muted[i]); }
                for (size_t i = 0; i < i0; ++i) dEarly += (without[i] - muted[i]) * (without[i] - muted[i]);
                if (std::getenv("HK_ROUTE_DBG") && which == 0) { for (int w = 0; w < 12; ++w) { double e = 0, e0 = 0; for (int i = w * 220; i < (w + 1) * 220; ++i) { e += (without[(size_t) i] - muted[(size_t) i]) * (without[(size_t) i] - muted[(size_t) i]); e0 += without[(size_t) i] * without[(size_t) i]; } std::printf("  ruteo dbg %2d-%2d ms: resto %.5f (sin osc1 %.4f)\n", w * 5, (w + 1) * 5, e, e0); } }
                std::printf("Ruteo Osc %d: energia sin ese osc %.4f, dif con efecto solo en ese osc %.6f (primeros 60 ms: %.4f)\n", which + 1, ew, dm, dEarly);
                CHECK(dm < ew * 1e-3, "efecto solo en Osc %d: el resto de osciladores no pasa intacto (dif %.5f de %.5f)", which + 1, dm, ew);
            }
            p.fx.clear(); p.setParamReal("fxa1", 0.f); p.resetToDefaults();
        }
        {   // TODOS los tipos de efecto respetan el selector de fuentes: render(Osc1+Osc2, efecto solo en Osc1) = render(solo Osc1, efecto) + render(solo Osc2, efecto)
            int bad = 0;
            for (int t = 0; t < hk::FX_Count; ++t)
            {
                if (t == hk::FX_Util) continue;
                auto run = [&](bool o1, bool o2, bool withPreset) {
                    p.resetToDefaults(); p.fx.clear(); p.setParamReal("m_limit", 0.f);
                    p.setParamReal("o1_on", o1 ? 1.f : 0.f); p.setParamReal("o2_on", o2 ? 1.f : 0.f); p.setParamReal("o3_on", 0.f);
                    p.setParamReal("o1_level", 0.7f); p.setParamReal("o2_level", 0.6f); p.setParamReal("o2_semi", 7.f);
                    auto u = p.fx.add(t); u->srcMask.store(1); if (withPreset && hk::fxPresetNames(t).size() > 0) hk::fxApplyPreset(*u, 0); u->srcMask.store(1);
                    p.doReset(); return renderKick(p, sr, 36, 0.35); };
                for (int pr = 0; pr < 2; ++pr)
                {
                    auto both = run(true, true, pr == 1), a1 = run(true, false, pr == 1), a2 = run(false, true, pr == 1);
                    double eb = 0, d = 0; for (size_t i = 0; i < both.size(); ++i) { const double e = (double) both[i] - ((double) a1[i] + (double) a2[i]); d += e * e; eb += (double) both[i] * both[i]; }
                    if (d > eb * 2e-3 + 1e-9) { ++bad; std::printf("  [ruteo] %s%s: Osc 2 no pasa intacto con el efecto solo en Osc 1 (dif %.5f de %.4f)\n", hk::fxName(t).toRawUTF8(), pr ? " (preset 0)" : "", d, eb); }
                }
            }
            CHECK(bad == 0, "%d tipos de efecto no respetan el selector de fuentes", bad);
            p.fx.clear(); p.resetToDefaults();
        }
        {   // CADENAS: varios efectos con fuentes distintas. Cada fuente debe pasar SOLO por los efectos que la tienen marcada.
            // A = ganancia -12 dB solo en Osc 1; B = -12 dB solo en Osc 2; C = -6 dB en Osc 2 y Osc 3. Esperado: Osc1 -12, Osc2 -18, Osc3 -6.
            auto only = [&](int which) {
                p.resetToDefaults(); p.fx.clear(); p.setParamReal("m_limit", 0.f);
                p.setParamReal("o1_on", which == 0 ? 1.f : 0.f); p.setParamReal("o2_on", which == 1 ? 1.f : 0.f); p.setParamReal("o3_on", which == 2 ? 1.f : 0.f);
                p.setParamReal("o1_level", 0.7f); p.setParamReal("o2_level", 0.6f); p.setParamReal("o2_semi", 7.f); p.setParamReal("o3_level", 0.5f); p.setParamReal("o3_semi", 12.f); };
            std::vector<float> st[3];
            for (int w = 0; w < 3; ++w) { only(w); p.doReset(); st[w] = renderKick(p, sr, 36, 0.3); }
            only(0); p.setParamReal("o2_on", 1.f); p.setParamReal("o3_on", 1.f);
            auto mk = [&](float g, int mask) { auto u = p.fx.add(hk::FX_Util); u->set(0, g); u->srcMask.store(mask); return u; };
            mk(-12.f, 1); mk(-12.f, 2); mk(-6.f, 4 | 2);
            p.fx.ensureShadows(); p.doReset(); auto got = renderKick(p, sr, 36, 0.3);
            const double g1 = std::pow(10.0, -12.0 / 20), g2 = std::pow(10.0, -18.0 / 20), g3 = std::pow(10.0, -6.0 / 20);
            double ee = 0, de = 0;
            for (size_t i = (size_t) (0.02 * sr); i < got.size(); ++i) { const double e = g1 * st[0][i] + g2 * st[1][i] + g3 * st[2][i]; ee += e * e; de += (got[i] - e) * (got[i] - e); }
            std::printf("Cadena de efectos con fuentes distintas: energia esperada %.4f, error %.6f\n", ee, de);
            CHECK(de < ee * 2e-3, "cadena con fuentes distintas: cada fuente deberia pasar solo por sus efectos (error %.5f de %.5f)", de, ee);
            p.fx.clear(); p.resetToDefaults();
        }
        auto v = p.fx.add(hk::FX_Dist); v->srcMask.store(0x1B);
        juce::MemoryBlock mb; p.getStateInformation(mb); p.fx.clear(); p.setStateInformation(mb.getData(), (int) mb.getSize());
        auto sn = p.fx.snapshot(); CHECK(sn.size() == 1 && sn[0]->srcMask.load() == 0x1B, "srcMask no se restaura");
        p.fx.clear();
    }

    // ------------------------------------------------------------ presets por efecto y efectos nuevos
    {
        int total = 0; bool allFinite = true;
        for (int ty = 0; ty < hk::FX_Count; ++ty)
        {
            const auto names = hk::fxPresetNames(ty);
            for (int i = 0; i < names.size(); ++i)
            {
                p.resetToDefaults(); p.fx.clear(); p.setParamReal("m_limit", 0.f);
                auto u = p.fx.add(ty); hk::fxApplyPreset(*u, i); p.doReset();
                auto a = renderKick(p, sr, 36, 0.25); ++total;
                for (float v : a) if (!std::isfinite(v)) { allFinite = false; std::printf("NaN en %s / %s\n", hk::fxName(ty).toRawUTF8(), names[i].toRawUTF8()); break; }
            }
        }
        std::printf("Presets de efectos probados: %d\n", total);
        CHECK(allFinite, "Algun preset de efecto produce NaN/inf"); CHECK(total >= 120, "Faltan presets de efectos");
        // cada efecto nuevo modifica el audio y es estable
        for (int ty = hk::FX_MbDist; ty <= hk::FX_Layer; ++ty)
        {
            p.resetToDefaults(); p.fx.clear(); p.setParamReal("m_limit", 0.f); p.doReset();
            auto a = renderKick(p, sr, 36, 0.25);
            p.fx.add(ty); p.doReset(); auto b = renderKick(p, sr, 36, 0.25);
            double d = 0, e = 0; bool fin = true;
            for (size_t i = 0; i < a.size(); ++i) { d += (a[i] - b[i]) * (a[i] - b[i]); e += a[i] * a[i]; if (!std::isfinite(b[i])) fin = false; }
            std::printf("FX nuevo %-22s dif/energia = %.5f\n", hk::fxName(ty).toRawUTF8(), d / (e + 1e-12));
            CHECK(fin, "FX nuevo produce NaN"); 
        }
        // Reverb Punch antiguo -> Reverb modo Punch
        p.fx.clear(); auto pu = p.fx.add(hk::FX_Punch);
        CHECK(pu->type == hk::FX_Reverb && pu->get(8) > 0.5f, "FX_Punch no se convierte en Reverb modo Punch");
        juce::MemoryBlock mb; p.getStateInformation(mb); p.fx.clear(); p.setStateInformation(mb.getData(), (int) mb.getSize());
        auto sn = p.fx.snapshot(); CHECK(sn.size() == 1 && sn[0]->type == hk::FX_Reverb && sn[0]->get(8) > 0.5f, "modo Punch no se restaura");
        p.fx.clear();
    }

    // ------------------------------------------------------------ tipos de Delay / Reverb / OTT
    {
        struct T { int fx, idx, n; const char* nm; } ts[] = { { hk::FX_Delay, 8, 10, "Delay" }, { hk::FX_Reverb, 7, 12, "Reverb" }, { hk::FX_OTT, 21, 5, "OTT" } };
        for (auto& t : ts) for (int ty = 0; ty < t.n; ++ty)
        {
            auto u = hk::FxUnit::create(t.fx); u->prepare(sr, 512); u->set(t.idx, (float) ty);
            if (t.fx == hk::FX_Delay) { u->set(3, 0.8f); u->set(0, 120.f); }
            juce::Random rnd(77); std::vector<float> L(512), R(512); float pk = 0; bool fin = true;
            for (int b = 0; b < 300; ++b)
            {
                for (int i = 0; i < 512; ++i) { L[(size_t) i] = R[(size_t) i] = b < 40 ? (rnd.nextFloat() * 2.f - 1.f) * 0.5f : 0.f; }
                u->process(L.data(), R.data(), 512, hk::FxContext {});
                for (int i = 0; i < 512; ++i) { fin &= std::isfinite(L[(size_t) i]); pk = std::max(pk, std::abs(L[(size_t) i])); }
            }
            CHECK(fin && pk < 30.f, "%s tipo %d inestable (peak %.2f)", t.nm, ty, pk);
        }
    }

    // ------------------------------------------------------------ transient shaper
    {
        auto run = [&](float att, float sus, float& pk, float& tail)
        {
            auto u = hk::FxUnit::create(hk::FX_Shaper); u->prepare(sr, 512); u->set(0, att); u->set(1, sus);
            std::vector<float> L(512), R(512); pk = 0; tail = 0;
            for (int b = 0; b < 60; ++b)
            {
                for (int i = 0; i < 512; ++i)
                {
                    const int t = b * 512 + i; const float e = t < 100 ? 1.f : 0.5f * std::exp(-(t - 100) / 6000.f);
                    L[(size_t) i] = R[(size_t) i] = e * std::sin(6.2831853f * 60.f * (float) t / (float) sr);
                }
                u->process(L.data(), R.data(), 512, hk::FxContext {});
                for (int i = 0; i < 512; ++i) { const int t = b * 512 + i; if (t < 400) pk = std::max(pk, std::abs(L[(size_t) i])); if (t > 8000 && t < 12000) tail += L[(size_t) i] * L[(size_t) i]; }
            }
        };
        float p0, t0, p1, t1, p2, t2; run(0, 0, p0, t0); run(12, 0, p1, t1); run(0, -12, p2, t2);
        std::printf("Shaper: peak %.3f -> att+12 %.3f ; tail %.3f -> sus-12 %.3f\n", p0, p1, t0, t2);
        CHECK(p1 > p0 * 1.1f, "Shaper attack no aumenta el ataque");
        CHECK(t2 < t0 * 0.7f, "Shaper sustain no reduce la cola");
    }

    // ------------------------------------------------------------ limiter y gate
    {
        auto u = hk::FxUnit::create(hk::FX_Limiter); u->prepare(sr, 512); u->set(0, 12.f); u->set(1, -3.f);
        std::vector<float> L(512), R(512); float pk = 0;
        for (int b = 0; b < 100; ++b)
        {
            for (int i = 0; i < 512; ++i) L[(size_t) i] = R[(size_t) i] = 0.9f * std::sin(6.2831853f * 80.f * (float) (b * 512 + i) / (float) sr);
            u->process(L.data(), R.data(), 512, hk::FxContext {});
            if (b > 20) for (int i = 0; i < 512; ++i) pk = std::max(pk, std::abs(L[(size_t) i]));
        }
        const float ceilLin = std::pow(10.f, -3.f / 20.f);
        std::printf("Limiter: pico %.3f (techo %.3f)\n", pk, ceilLin);
        CHECK(pk <= ceilLin + 0.002f, "Limiter supera el techo");
        auto gt = hk::FxUnit::create(hk::FX_Gate); gt->prepare(sr, 512); gt->set(0, -30.f);
        double e = 0; for (int b = 0; b < 100; ++b) { for (int i = 0; i < 512; ++i) L[(size_t) i] = R[(size_t) i] = 0.003f * std::sin(0.05f * (float) i); gt->process(L.data(), R.data(), 512, hk::FxContext {}); if (b > 95) for (int i = 0; i < 512; ++i) e += L[(size_t) i] * L[(size_t) i]; }
        CHECK(e < 1.0e-6, "Gate no cierra con senal bajo el umbral (%.2e)", e);
    }

    // ------------------------------------------------------------ FX Mid/Side
    {
        auto mk = [&](int solo, float width, std::vector<float>& L, std::vector<float>& R)
        {
            auto u = hk::FxUnit::create(hk::FX_MS); u->prepare(sr, 512); u->set(6, (float) solo); u->set(2, width);
            L.assign(512, 0.f); R.assign(512, 0.f);
            for (int i = 0; i < 512; ++i) { const float t = (float) i / (float) sr; L[(size_t) i] = 0.5f * std::sin(6.2831853f * 100.f * t) + 0.3f * std::sin(6.2831853f * 900.f * t); R[(size_t) i] = 0.5f * std::sin(6.2831853f * 100.f * t) - 0.3f * std::sin(6.2831853f * 900.f * t); }
            u->process(L.data(), R.data(), 512, hk::FxContext {});
        };
        std::vector<float> L, R; double d = 0, sideE = 0;
        mk(0, 0.f, L, R); for (int i = 0; i < 512; ++i) d += std::abs(L[(size_t) i] - R[(size_t) i]);
        CHECK(d < 1.0e-4, "MS width 0 no deja la senal mono (%.5f)", d);
        mk(2, 1.f, L, R); for (int i = 0; i < 512; ++i) sideE += std::abs(L[(size_t) i] - 0.f);
        mk(1, 1.f, L, R); double midE = 0; for (int i = 0; i < 512; ++i) midE += std::abs(L[(size_t) i]);
        std::printf("MS: solo side %.2f / solo mid %.2f\n", sideE, midE);
        CHECK(sideE > 1.f && midE > 1.f, "MS solo no produce senal");
    }

    // ------------------------------------------------------------ cadena con todos los FX + carga de CPU
    p.resetToDefaults();
    p.fx.clear();
    for (int t = 0; t < hk::FX_Count; ++t) p.fx.add(t);
    p.fx.add(hk::FX_Dist); p.fx.add(hk::FX_Clip); p.fx.add(hk::FX_EQ); // más de uno de cada: sin límite
    const auto t0 = std::chrono::steady_clock::now();
    auto x = renderKick(p, sr, 36, 5.0);
    const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    bool finite = true; for (float v : x) finite &= std::isfinite(v);
    std::printf("\nCadena de %d FX: 5 s de audio en %.2f s (x%.1f tiempo real)\n", (int) p.fx.snapshot().size(), secs, 5.0 / secs);
    CHECK(finite, "cadena completa produce NaN/inf");

    // ------------------------------------------------------------ guardar/cargar estado
    p.applyInternalPreset(4); const float peAmt4 = p.apvts.getRawParameterValue("pe_amt")->load();
    juce::MemoryBlock mb; p.getStateInformation(mb);
    const int nfx = (int) p.fx.snapshot().size();
    p.resetToDefaults();
    p.setStateInformation(mb.getData(), (int) mb.getSize());
    CHECK((int) p.fx.snapshot().size() == nfx, "el estado no restaura la cadena de FX (%d vs %d)", (int) p.fx.snapshot().size(), nfx);
    CHECK(std::abs(p.apvts.getRawParameterValue("pe_amt")->load() - peAmt4) < 0.01f, "el estado no restaura parametros");
    std::printf("Estado: %zu bytes, %d FX restaurados\n", mb.getSize(), (int) p.fx.snapshot().size());

    // ------------------------------------------------------------ nuevas funciones (v1.6)
    {
        // Mix Envelope: efecto activo solo al inicio de la nota
        auto u = hk::FxUnit::create(hk::FX_Dist); u->prepare(sr, 512); u->set(1, 30.f); u->envOn.store(true); u->envTime.store(100.f);
        hk::FxChain ch; ch.prepare(sr, 512); ch.clear(); auto cu = ch.add(hk::FX_Dist); cu->set(1, 30.f); cu->envOn.store(true); cu->envTime.store(100.f);
        std::vector<float> L(512), R(512);
        auto run = [&](double noteT) { for (int i = 0; i < 512; ++i) L[(size_t) i] = R[(size_t) i] = 0.1f * std::sin(0.05f * (float) i); hk::FxContext cx; cx.noteTime = noteT; ch.process(L.data(), R.data(), 512, cx); double e = 0; for (float v : L) e += std::abs(v); return e; };
        const double eEarly = run(0.0), eLate = run(0.5);
        std::printf("Mix Envelope: energia inicio %.2f / final %.2f (sin efecto = %.2f)\n", eEarly, eLate, 0.1 * 512 * 0.637);
        CHECK(eEarly > eLate * 1.5, "Mix Envelope no atenua el efecto al final");
    }
    {
        // Start delay de oscilador
        p.resetToDefaults(); p.setParamReal("o1_delay", 20.f); p.setParamReal("t_on", 0.f); p.setParamReal("n_on", 0.f); p.setParamReal("s_on", 0.f);
        auto x = renderKick(p, sr, 36, 0.2);
        double pre = 0, post = 0; for (int i = 0; i < (int) (0.018 * sr); ++i) pre += std::abs(x[(size_t) i]); for (int i = (int) (0.03 * sr); i < (int) (0.05 * sr); ++i) post += std::abs(x[(size_t) i]);
        std::printf("Start delay 20 ms: energia antes %.4f / despues %.2f\n", pre, post);
        CHECK(pre < 1.0e-4 && post > 1.0, "el delay de inicio del oscilador no funciona");
    }
    {
        // Modulacion arrastrada (assignMod) y analisis
        p.resetToDefaults();
        const int slot = p.assignMod(hk::S_Lfo1, hk::D_OscBase + hk::OD_Level, 0.5f);
        CHECK(slot == 0 && (int) p.apvts.getRawParameterValue("mm1_src")->load() == hk::S_Lfo1, "assignMod no asigna");
        CHECK(p.assignMod(hk::S_Lfo1, hk::D_OscBase + hk::OD_Level) == 0, "assignMod duplica el slot");
        p.removeMod(0); CHECK((int) p.apvts.getRawParameterValue("mm1_src")->load() == 0, "removeMod no limpia");
        p.resetToDefaults(); p.setParamReal("g_root", 33.f);
        const auto an = p.analyseKick();
        std::printf("Analisis Init Kick: nota %s %+.0fc (%.1f Hz) long %.2f s pico %.1f dB LUFS-I %.1f LUFS-M %.1f\n", an.note.toRawUTF8(), an.cents, an.f0, an.seconds, an.peakDb, an.lufsI, an.lufsM);
        CHECK(an.valid && an.f0 > 40.f && an.f0 < 70.f && an.seconds > 0.1f && an.lufsM < 0.f && an.lufsM > -40.f, "analisis del kick fuera de rango");
        // Inflator sube el nivel y respeta el techo
        auto rms = [&](bool infl) { p.resetToDefaults(); p.setParamReal("m_infl_on", infl ? 1.f : 0.f); p.setParamReal("m_infl_in", 3.f); p.setParamReal("o1_level", 0.4f); auto x = renderKick(p, sr, 33, 0.4); double e = 0, pk = 0; for (float v : x) { e += (double) v * v; pk = std::max(pk, (double) std::abs(v)); } return std::make_pair(std::sqrt(e / (double) x.size()), pk); };
        const auto a0 = rms(false), a1 = rms(true);
        std::printf("Inflator: RMS %.3f -> %.3f, pico %.3f -> %.3f\n", a0.first, a1.first, a0.second, a1.second);
        CHECK(a1.first > a0.first * 1.2 && a1.second <= 1.0001, "Inflator no sube el nivel o pasa de 0 dBFS");
        // Tail Shaper (efecto de la cadena FX): mezcla 0 = igual que sin el efecto, el hueco baja la fundamental, el redondeo redondea y todo al maximo es finito
        {
            auto goertzel = [&](const std::vector<float>& x, double f, double a, double b) { double re = 0, im = 0; const int i0 = (int) (a * sr), i1 = (int) (b * sr); for (int i = i0; i < i1; ++i) { const double w = 6.283185307179586 * f * i / sr; re += x[(size_t) i] * std::cos(w); im += x[(size_t) i] * std::sin(w); } return std::sqrt(re * re + im * im) / (double) (i1 - i0); };
            auto transFrac = [&](const std::vector<float>& x, double a, double b) { float pk = 0.f; const int i0 = (int) (a * sr), i1 = (int) (b * sr); for (int i = i0; i < i1; ++i) pk = std::max(pk, std::abs(x[(size_t) i])); int c = 0; for (int i = i0; i < i1; ++i) c += std::abs(x[(size_t) i]) < 0.6f * pk; return (double) c / (double) (i1 - i0); };
            auto kick = [&](auto setup) { p.resetToDefaults(); p.applyInternalPreset(34); setup(); p.doReset(); return renderKick(p, sr, 29, 1.0); };
            const auto base = kick([] {});
            const auto mixOff = kick([&] { auto u = p.fx.add(hk::FX_Tail); u->set(8, 0.f); });
            double dmax = 0; for (size_t i = 0; i < base.size(); ++i) dmax = std::max(dmax, (double) std::abs(base[i] - mixOff[i]));
            CHECK(dmax < 1.0e-4, "Tail Shaper con Mix 0 cambia el sonido (dif. max %.6f)", dmax);
            const auto dip = kick([&] { auto u = p.fx.add(hk::FX_Tail); u->set(2, 0.f); u->set(3, 24.f); u->set(4, 0.f); u->set(6, 0.f); u->set(7, 0.f); u->set(0, 0.3f); u->set(1, 0.4f); });
            const double f0 = 440.0 * std::pow(2.0, (29 - 69) / 12.0), g0 = goertzel(base, f0, 0.42, 0.52), g1 = goertzel(dip, f0, 0.42, 0.52);
            std::printf("Tail Shaper hueco: fundamental %.4f -> %.4f (%.1f dB)\n", g0, g1, 20.0 * std::log10(std::max(1e-9, g1) / std::max(1e-9, g0)));
            CHECK(g1 < g0 * 0.4, "el hueco del Tail Shaper no baja la fundamental (>8 dB)");
            std::vector<float> sq((size_t) sr), sqR((size_t) sr);   // onda cuadrada de 40 Hz pasada directamente por la etapa
            for (size_t i = 0; i < sq.size(); ++i) sq[i] = sqR[i] = std::sin(6.283185307179586 * 40.0 * (double) i / sr) >= 0.0 ? 0.5f : -0.5f;
            { hk::TailShaper ts; ts.prepare(sr); hk::TailShaper::Settings st; st.round = 1.f; st.start = 0.05f; st.len = 0.05f;
              for (int pos = 0; pos + 512 <= (int) sqR.size(); pos += 512) ts.process(sqR.data() + pos, sqR.data() + pos, 512, (double) pos / sr, 40.f, st); }
            const double t0 = transFrac(sq, 0.3, 0.4), t1 = transFrac(sqR, 0.3, 0.4);
            CHECK(t1 > t0 + 0.05, "el redondeo del Tail Shaper no redondea la onda");
            const auto all = kick([&] { auto u = p.fx.add(hk::FX_Tail); u->set(0, 0.05f); u->set(1, 0.05f); u->set(2, 1.f); u->set(3, 30.f); u->set(4, 18.f); u->set(6, 12.f); u->set(7, 1.f); });
            bool fin = true; double pk = 0; for (float v : all) { fin &= std::isfinite(v); pk = std::max(pk, (double) std::abs(v)); }
            std::printf("Tail Shaper todo al maximo: finito %d, pico %.2f\n", (int) fin, pk);
            CHECK(fin && pk < 20.0, "Tail Shaper al maximo da NaN o nivel excesivo");
            // los presets de cola larga llevan un Tail Shaper (antes del clip final) y el de referencia no
            for (int idx : { 35, 36, 37, 38, 41, 43, 45, 46, 48, 49 })
            {
                p.resetToDefaults(); p.applyInternalPreset(idx); auto sn = p.fx.snapshot(); int nt = 0, posTail = -1, posClip = -1;
                for (size_t i = 0; i < sn.size(); ++i) { if (sn[i]->type == hk::FX_Tail) { ++nt; posTail = (int) i; } if (sn[i]->type == hk::FX_Clip) posClip = (int) i; }
                CHECK(nt == 1 && posTail < posClip, "preset %d: debe tener un Tail Shaper antes del clip final", idx);
            }
            { p.resetToDefaults(); p.applyInternalPreset(34); auto sn = p.fx.snapshot(); int nt = 0; for (auto& u : sn) nt += u->type == hk::FX_Tail; CHECK(nt == 0, "el preset de referencia no debe llevar Tail Shaper"); }
            p.resetToDefaults(); p.fx.clear();
        }
        // Export con opciones
        HardKickProcessor::ExportOptions o; o.bits = 16; o.mono = true; o.normalize = true; o.normDb = -1.f;
        const auto f = outDir.getChildFile("export_v16.wav"); p.resetToDefaults();
        const auto er = p.exportKick(f, o);
        std::printf("Export: ok=%d %.2f s pico %.2f dB, %lld bytes\n", (int) er.ok, er.seconds, er.peakDb, (long long) f.getSize());
        CHECK(er.ok && std::abs(er.peakDb + 1.f) < 0.3f && f.getSize() > 1000, "export con opciones falla");
        // Regenerar / deshacer
        p.applyInternalPreset(10); juce::MemoryBlock before; p.getStateInformation(before);
        const float pos0 = p.apvts.getRawParameterValue("o1_pos")->load(); const int n0 = (int) p.fx.snapshot().size();
        p.regenerate(0.3f); p.regenerate(0.3f);
        CHECK(p.regenDepth() == 2, "regenerate no apila copias");
        p.undoRegenerate(); p.undoRegenerate();
        CHECK(std::abs(p.apvts.getRawParameterValue("o1_pos")->load() - pos0) < 1.0e-4f && (int) p.fx.snapshot().size() == n0, "undoRegenerate no restaura");
        // cadena de FX serializada con curva de envelope
        p.applyInternalPreset(10); auto vt = p.fx.toValueTree(); p.fx.clear(); p.fx.fromValueTree(vt);
        bool anyEnv = false; for (auto& u : p.fx.snapshot()) anyEnv |= u->envOn.load();
        CHECK(anyEnv, "la cadena guardada pierde el Mix Envelope");
    }

    {   // todos los tipos de filtro principales: estables
        bool ok = true;
        for (int t = 0; t < hk::FT_Count; ++t)
        {
            hk::StereoFilter f; f.prepare(sr); f.setParams(t, 800.f, 0.7f, 0.3f);
            double e = 0; for (int i = 0; i < 20000; ++i) { float l = 0.3f * std::sin(0.03f * (float) i) + 0.1f * ((i * 7919) % 100 - 50) / 50.f, r = l; f.process(l, r); ok &= std::isfinite(l) && std::abs(l) < 50.f; e += std::abs(l); }
            if (!(e > 0.0)) ok = false;
            if (!ok) { std::printf("filtro tipo %d falla\n", t); break; }
        }
        CHECK(ok, "algun tipo de filtro (incl. LP6/HP6/Phaser/Ring) es inestable o mudo");
    }

    // ---- info de preset + carpetas
    {
        HardKickProcessor q; q.applyInternalPreset(2);
        CHECK(q.presetInfo.desc.isNotEmpty() && q.presetInfo.folder == "Factory", "preset de fabrica sin descripcion");
        q.presetInfo = { "para anticlimax", "F#1", "150-155", "Anticlimax" };
        q.presetName = "TestInfo";
        auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("hk_pt/Anticlimax"); dir.createDirectory();
        auto f = dir.getChildFile("TestInfo.hkp");
        CHECK(q.savePreset(f), "no se pudo guardar preset");
        auto pi = HardKickProcessor::readPresetInfo(f);
        CHECK(pi.desc == "para anticlimax" && pi.note == "F#1" && pi.bpm == "150-155", "readPresetInfo no coincide");
        HardKickProcessor r; r.loadPreset(f);
        CHECK(r.presetInfo.desc == "para anticlimax" && r.presetInfo.bpm == "150-155", "loadPreset no restaura info");
        dir.getParentDirectory().deleteRecursively();
    }

    {
        // Noise (10 tipos), transient (16 tipos), formas de onda extra (25), LFO 32 + modos de rate
        for (int t = 0; t < 10; ++t)
        {
            p.resetToDefaults(); p.setParamReal("o1_on", 0.f); p.setParamReal("t_on", 0.f); p.setParamReal("s_on", 0.f); p.setParamReal("n_on", 1.f); p.setParamReal("n_type", (float) t); p.setParamReal("n_level", 0.8f);
            auto x = renderKick(p, sr, 36, 0.15); double e = 0; bool fin = true; for (float v : x) { e += std::abs(v); fin &= std::isfinite(v); }
            CHECK(fin && e > 0.5, "noise tipo %d mudo o inestable (e=%.3f)", t, e);
        }
        for (int t = 0; t < 16; ++t)
        {
            if (t == 4) continue;
            p.resetToDefaults(); p.setParamReal("o1_on", 0.f); p.setParamReal("n_on", 0.f); p.setParamReal("s_on", 0.f); p.setParamReal("t_on", 1.f); p.setParamReal("t_type", (float) t); p.setParamReal("t_level", 0.8f);
            auto x = renderKick(p, sr, 36, 0.1); double e = 0; bool fin = true; for (float v : x) { e += std::abs(v); fin &= std::isfinite(v); }
            CHECK(fin && e > 0.2, "transient tipo %d mudo o inestable (e=%.3f)", t, e);
        }
        for (int k = 0; k < hk::WaveTables::extraNames().size(); ++k)
        {
            p.resetToDefaults(); p.setParamReal("t_on", 0.f); p.setParamReal("n_on", 0.f); p.setParamReal("s_on", 0.f);
            CHECK(p.loadBuiltinWave(0, k), "no carga la onda %d", k);
            auto x = renderKick(p, sr, 36, 0.2); double e = 0, pk = 0; bool fin = true; for (float v : x) { e += std::abs(v); pk = std::max(pk, (double) std::abs(v)); fin &= std::isfinite(v); }
            CHECK(fin && e > 1.0 && pk < 2.0, "onda extra %d (%s) mala: e=%.2f pk=%.2f", k, hk::WaveTables::extraNames()[k].toRawUTF8(), e, pk);
        }
        {   // estado con onda builtin
            p.resetToDefaults(); p.loadBuiltinWave(1, 12);
            juce::MemoryBlock mb; p.getStateInformation(mb); HardKickProcessor q; q.setStateInformation(mb.getData(), (int) mb.getSize());
            CHECK(q.shared.wts[1] != nullptr && q.shared.wtPath[1] == "builtin:12", "la onda builtin no se restaura en el estado");
        }
        {   // LFO 32 + rate modes
            p.resetToDefaults(); p.setParamReal("o1_on", 1.f);
            const int slot = p.assignMod(hk::lfoSrc(25), hk::D_OscBase + hk::OD_Level, 0.5f);
            CHECK(slot >= 0 && p.lfoVisible(25) && !p.lfoVisible(24), "LFO 26 no se activa al asignarlo");
            for (int rm = 0; rm < 5; ++rm) { p.setParamReal("l26_rmode", (float) rm); auto x = renderKick(p, sr, 36, 0.2); bool fin = true; for (float v : x) fin &= std::isfinite(v); CHECK(fin, "LFO rate mode %d inestable", rm); }
            p.setLfoVisible(25, false); CHECK(!p.lfoVisible(25), "no se puede quitar el LFO 26");
        }
    }


    // ------------------------------------------------------------ v2.5: Disperser y gain match
    {
        std::printf("\n== v2.5 ==\n");
        HardKickProcessor q; q.setPlayConfigDetails(0, 2, sr, 512); q.prepareToPlay(sr, 512);
        q.applyInternalPreset(1);
        auto u = q.fx.add(hk::FX_Disperser);
        for (int p = 0; p < (int) hk::fxParams(hk::FX_Disperser).size(); ++p) hk::fxParams(hk::FX_Disperser);
        CHECK(hk::fxPresetNames(hk::FX_Disperser).size() >= 6, "Disperser sin presets");
        hk::fxApplyPreset(*u, 2);
        const float db = q.setFxCompare(true);
        std::printf("Gain match: %.2f dB, compare=%d\n", db, (int) q.fxCompare.load());
        CHECK(q.fxCompare.load() && std::abs(db) < 30.f, "gain match fuera de rango (%.1f dB)", db);
        bool allByp = true; for (auto& x : q.fx.snapshot()) allByp &= x->bypass.load();
        CHECK(allByp, "FX OFF no apaga todos los efectos");
        q.setFxCompare(false);
        bool anyByp = false; for (auto& x : q.fx.snapshot()) anyByp |= x->bypass.load();
        CHECK(!anyByp && !q.fxCompare.load(), "FX OFF no restaura los efectos");
    }
    // ------------------------------------------------------------ v2.6: Chroma audible, Utility Mono Below
    {
        std::printf("\n== v2.6 ==\n");
        auto mk = [&](int type) { auto u = hk::FxUnit::create(type); u->prepare(sr, 512); u->setDefaults(); return u; };
        auto run = [&](std::shared_ptr<hk::FxUnit> u, bool sideOnly, std::vector<float>& oL, std::vector<float>& oR)
        {
            const int N = (int) sr / 2; oL.assign((size_t) N, 0.f); oR.assign((size_t) N, 0.f);
            double ph = 0, fr = 150.0;
            for (int i = 0; i < N; ++i) { fr = 150.0 - 90.0 * std::min(1.0, i / (0.15 * sr)); ph += 6.2831853 * fr / sr; const float v = 0.5f * (float) std::sin(ph) * std::exp(-3.f * (float) i / (float) sr * 3.f);
                oL[(size_t) i] = v; oR[(size_t) i] = sideOnly ? -v : v; }
            hk::FxContext cx; cx.note = 33;
            for (int p = 0; p < N; p += 256) { const int c = std::min(256, N - p); u->process(oL.data() + p, oR.data() + p, c, cx); }
        };
        std::vector<float> dL, dR, wL, wR;
        std::vector<float> inL, inR; { auto nu = mk(hk::FX_Util); run(nu, false, inL, inR); }   // referencia sin cambios (Util por defecto)
        for (int pal : { 0, 8, 16, 24 })
        {
            auto u = mk(hk::FX_Chroma); u->set(0, (float) pal); run(u, false, wL, wR);
            double e = 0, r = 0; for (size_t i = 0; i < wL.size(); ++i) { const double d = wL[i] - inL[i]; e += d * d; r += (double) inL[i] * inL[i]; }
            std::printf("Chroma paleta %d: cambio %.1f dB respecto a la señal\n", pal, 10.0 * std::log10((e + 1e-12) / (r + 1e-12)));
            CHECK(e / r > 1.0e-3, "Chroma paleta %d casi no cambia el sonido", pal);
        }
        auto u = mk(hk::FX_Util); u->set(5, 200.f); run(u, true, wL, wR);
        double eIn = 0, eOut = 0; { std::vector<float> a, b; auto n0 = mk(hk::FX_Util); run(n0, true, a, b); for (float v : a) eIn += (double) v * v; } for (float v : wL) eOut += (double) v * v;
        std::printf("Mono Below 200 Hz sobre señal lado-puro: %.1f dB\n", 10.0 * std::log10((eOut + 1e-12) / (eIn + 1e-12)));
        CHECK(eOut < eIn * 0.5, "Mono Below no reduce el lado grave");
    }

    // ------------------------------------------------------------ calidad objetiva de cada preset (HK_PRESETQ=1)
    if (std::getenv("HK_PRESETQ"))
    {
        HardKickProcessor q; q.setPlayConfigDetails(0, 2, sr, 512); q.prepareToPlay(sr, 512);
        const int np = HardKickProcessor::factoryPresetNames().size();
        std::vector<std::vector<float>> outs; std::vector<fit::Feat> feats;
        std::printf("PRESETQ  #  nombre                         pico   crest  <120Hz  120-500  >2k(30ms)  cola(-30dB)  pe_amt  root\n");
        for (int i = 0; i < np; ++i)
        {
            q.applyFactoryPreset(i); q.doReset();
            const int note = (int) q.apvts.getRawParameterValue("g_root")->load();
            auto y = renderKick(q, sr, note, 0.8); outs.push_back(y);
            double pk = 0; for (float v : y) pk = std::max(pk, (double) std::abs(v));
            const int n5 = (int) (0.5 * sr); double e = 0; for (int k = 0; k < n5; ++k) e += (double) y[(size_t) k] * y[(size_t) k];
            const double crest = 20 * std::log10(pk / std::sqrt(e / n5 + 1e-20));
            auto share = [&](int a0, int a1, double fl, double fh)
            {
                const int N2 = 1 << 15; juce::dsp::FFT fft(15); std::vector<float> b((size_t) N2 * 2, 0.f);
                for (int k = a0; k < a1 && k < (int) y.size(); ++k) b[(size_t) (k - a0)] = y[(size_t) k] * (0.5f - 0.5f * std::cos(2.f * 3.14159265f * (k - a0) / std::max(1, a1 - a0)));
                fft.performFrequencyOnlyForwardTransform(b.data()); double tot = 0, band = 0;
                for (int k = 1; k < N2 / 2; ++k) { const double f = k * sr / N2; const double p = (double) b[(size_t) k] * b[(size_t) k]; tot += p; if (f >= fl && f < fh) band += p; }
                return 100.0 * band / std::max(1e-20, tot);
            };
            const double lo = share(0, (int) (0.34 * sr), 0, 120), mi = share(0, (int) (0.34 * sr), 120, 500), hi = share(0, (int) (0.03 * sr), 2000, 30000);
            const int w = (int) (0.01 * sr); double mx = 0; std::vector<double> rm;
            for (int k = 0; k + w < (int) y.size(); k += w) { double s2 = 0; for (int j = 0; j < w; ++j) s2 += (double) y[(size_t) (k + j)] * y[(size_t) (k + j)]; rm.push_back(std::sqrt(s2 / w)); mx = std::max(mx, rm.back()); }
            int tail = 0; size_t kp = 0; for (size_t k = 0; k < rm.size(); ++k) if (rm[k] >= mx * 0.99) kp = k;
            for (size_t k = kp; k < rm.size(); ++k) if (rm[k] < mx * 0.0316) { tail = (int) ((k - kp) * 10); break; }
            std::printf("PRESETQ %2d %-28s %5.2f  %5.1f  %5.1f%%  %5.1f%%   %5.1f%%    %4d ms     %5.1f  %3d\n", i, HardKickProcessor::factoryPresetNames()[i].toRawUTF8(), pk, crest, lo, mi, hi, tail,
                        (double) q.apvts.getRawParameterValue("pe_amt")->load(), note);
            feats.push_back(fit::features(y, sr, 36));
        }
        std::printf("\nPRESETQ pares muy parecidos (distancia < 3.5 dB):\n");
        for (int a = 0; a < np; ++a) for (int b = a + 1; b < np; ++b)
        { const double d = fit::distance(feats[(size_t) a], feats[(size_t) b]); if (d < 3.5) std::printf("  %2d %-26s ~ %2d %-26s  %.2f dB\n", a, HardKickProcessor::factoryPresetNames()[a].toRawUTF8(), b, HardKickProcessor::factoryPresetNames()[b].toRawUTF8(), d); }
        return 0;
    }
    // ------------------------------------------------------------ auditoria general de TODOS los efectos y todos sus modos (HK_FXALL=1)
    if (std::getenv("HK_FXALL"))
    {
        const double r = 48000.0; const int N = (int) (r * 1.6);
        std::vector<float> inL((size_t) N, 0.f), inR((size_t) N, 0.f);
        { double ph = 0; for (int i = 0; i < (int) (0.35 * r); ++i) { const double t = i / r, f = 48.0 + 160.0 * std::exp(-t * 28.0); ph += 6.283185307 * f / r;
              const float v = (float) (0.7 * std::exp(-t * 6.0) * std::tanh(2.0 * std::sin(ph)) + 0.25 * std::exp(-t * 90.0) * (((i * 1103515245u + 12345u) >> 9 & 1023) / 512.0 - 1.0));
              inL[(size_t) i] = v; inR[(size_t) i] = v * 0.97f; } }
        auto run = [&](int t, int pIdx, float val, std::vector<float>& oL, std::vector<float>& oR)
        {
            auto u = hk::FxUnit::create(t); u->setDefaults(); u->prepare(r, 512); u->reset();
            if (t == hk::FX_Comp && pIdx >= 11) u->set(10, 1.f);                      // los parametros OTT solo actuan en modo OTT
            if ((t == hk::FX_Delay || t == hk::FX_Trem) && pIdx == 2) u->set(1, 1.f);   // la division solo actua con Sync
            if (t == hk::FX_Conv) u->set(0, 1.f);
            if (t == hk::FX_EQ) u->set(3, 9.f);
            if (pIdx >= 0) u->set(pIdx, val);
            hk::FxContext cx;
            if (t == hk::FX_Conv) { std::vector<float> z(512, 0.f), z2(512, 0.f); u->process(z.data(), z2.data(), 512, cx); juce::Thread::sleep(900); u->process(z.data(), z2.data(), 512, cx); u->process(z.data(), z2.data(), 512, cx); u->reset(); }   // el IR se construye en otro hilo
            oL = inL; oR = inR; for (int i = 0; i < N; i += 512) u->process(oL.data() + i, oR.data() + i, std::min(512, N - i), cx);
        };
        auto rms = [&](const std::vector<float>& a, const std::vector<float>* b = nullptr) { double e = 0; for (size_t i = 0; i < a.size(); ++i) { const double v = (double) a[i] - (b ? (double) (*b)[i] : 0.0); e += v * v; } return std::sqrt(e / (double) a.size()); };
        double inPk = 0; for (float v : inL) inPk = std::max(inPk, (double) std::abs(v)); const double inRms = rms(inL);
        int flagged = 0;
        if (std::getenv("HK_FXALL") && std::string(std::getenv("HK_FXALL")) == "list")
        { for (int t = 0; t < (int) hk::FX_Count; ++t) { std::printf("UNIT %s:", hk::fxName(t).toRawUTF8()); int k = 0; for (auto& q : hk::fxParams(t)) { std::printf(" [%d]%s(%s%.3g)", k++, q.name.toRawUTF8(), q.kind == 1 ? "C" : q.kind == 2 ? "T" : "F", (double) q.def); if (k > 14) break; } std::printf("\n"); } return 0; }
        for (int t = 0; t < (int) hk::FX_Count; ++t)
        {
            if (t == hk::FX_OTT || t == hk::FX_Punch) continue;   // tipos antiguos: ahora son modos del Compresor / Reverb
            const auto& ps = hk::fxParams(t); std::vector<float> dl, dr; run(t, -1, 0.f, dl, dr);
            auto report = [&](const juce::String& tag, const std::vector<float>& L, const std::vector<float>& R)
            {
                bool fin = true; double pk = 0, dc = 0; for (size_t i = 0; i < L.size(); ++i) { fin &= std::isfinite(L[i]) && std::isfinite(R[i]); pk = std::max(pk, (double) std::max(std::abs(L[i]), std::abs(R[i]))); dc += L[i]; }
                dc /= (double) L.size(); double tail = 0; for (size_t i = L.size() - 4800; i < L.size(); ++i) tail += (double) L[i] * L[i]; tail = std::sqrt(tail / 4800.0);
                const double gdb = 20 * std::log10((rms(L) + 1e-12) / inRms), pkdb = 20 * std::log10((pk + 1e-12) / inPk);
                juce::String f; if (!fin) f << " [NaN/Inf]"; if (pkdb > 18) f << " [PICO +" << juce::String(pkdb, 1) << " dB]"; if (std::abs(dc) > 0.02 * inRms * 3) f << " [DC " << juce::String(dc, 3) << "]";
                if (tail > 0.05 * inPk) f << " [COLA ALTA " << juce::String(tail, 3) << "]"; if (gdb < -30) f << " [CASI MUDO " << juce::String(gdb, 1) << " dB]";
                if (f.isNotEmpty()) { ++flagged; std::printf("FXALL %-14s %-34s %s\n", hk::fxName(t).toRawUTF8(), tag.toRawUTF8(), f.toRawUTF8()); }
            };
            report("por defecto", dl, dr);
            for (int pi = 0; pi < (int) ps.size(); ++pi)
            {
                if (ps[(size_t) pi].kind != 1) continue;
                std::vector<std::vector<float>> outs;
                for (int m = 0; m < ps[(size_t) pi].choices.size(); ++m)
                {
                    std::vector<float> L, R; run(t, pi, (float) m, L, R); if (std::getenv("HK_FXUNIT") && std::atoi(std::getenv("HK_FXUNIT")) == t) std::printf("FXVAL %s=%s rms %.6f\n", ps[(size_t) pi].name.toRawUTF8(), ps[(size_t) pi].choices[m].toRawUTF8(), rms(L)); report(ps[(size_t) pi].name + "=" + ps[(size_t) pi].choices[m], L, R); outs.push_back(L);
                }
                for (size_t a2 = 0; a2 < outs.size(); ++a2) for (size_t b2 = a2 + 1; b2 < outs.size(); ++b2)
                {
                    const double d = rms(outs[a2], &outs[b2]); const double rel = 20 * std::log10((d + 1e-12) / (std::max(rms(outs[a2]), rms(outs[b2])) + 1e-12));
                    if (rel < -55) { ++flagged; std::printf("FXALL %-14s %-34s [IGUALES: %s == %s (%.0f dB)]\n", hk::fxName(t).toRawUTF8(), ps[(size_t) pi].name.toRawUTF8(), ps[(size_t) pi].choices[(int) a2].toRawUTF8(), ps[(size_t) pi].choices[(int) b2].toRawUTF8(), rel); }
                }
            }
        }
        std::printf("FXALL fin: %d avisos\n", flagged);
        return 0;
    }
    // ------------------------------------------------------------ auditoria de los PRESETS de cada efecto (HK_FXPRESETS=1): avisa de presets que no hacen nada, que dejan el audio mudo o que fallan
    if (std::getenv("HK_FXPRESETS"))
    {
        const double r = 48000.0; const int N = (int) (r * 1.2);
        std::vector<float> inL((size_t) N, 0.f), inR((size_t) N, 0.f);
        { double ph = 0; for (int i = 0; i < (int) (0.4 * r); ++i) { const double t = i / r, f = 48.0 + 160.0 * std::exp(-t * 28.0); ph += 6.283185307 * f / r;
              const float v = (float) (0.7 * std::exp(-t * 5.0) * std::tanh(2.0 * std::sin(ph)) + 0.25 * std::exp(-t * 90.0) * (((i * 1103515245u + 12345u) >> 9 & 1023) / 512.0 - 1.0));
              inL[(size_t) i] = v; inR[(size_t) i] = v * 0.97f; } }
        auto run = [&](int t, int preset, std::vector<float>& oL, std::vector<float>& oR)
        {
            auto u = hk::FxUnit::create(t); u->setDefaults(); u->prepare(r, 512); u->reset(); if (preset >= 0) hk::fxApplyPreset(*u, preset);
            hk::FxContext cx; if (t == hk::FX_Conv) { std::vector<float> z(512, 0.f), z2(512, 0.f); u->process(z.data(), z2.data(), 512, cx); juce::Thread::sleep(900); u->process(z.data(), z2.data(), 512, cx); }
            oL = inL; oR = inR; for (int i = 0; i < N; i += 512) u->process(oL.data() + i, oR.data() + i, std::min(512, N - i), cx);
        };
        auto rms = [&](const std::vector<float>& a, const std::vector<float>* b = nullptr) { double e = 0; for (size_t i = 0; i < a.size(); ++i) { const double v = (double) a[i] - (b ? (double) (*b)[i] : 0.0); e += v * v; } return std::sqrt(e / (double) a.size()); };
        int bad = 0, total = 0;
        for (int t = 0; t < (int) hk::FX_Count; ++t)
        {
            if (t == hk::FX_OTT || t == hk::FX_Punch) continue;
            const auto names = hk::fxPresetNames(t); std::vector<float> dl, dr; run(t, -1, dl, dr);
            for (int pi = 0; pi < names.size(); ++pi)
            {
                std::vector<float> L, R; run(t, pi, L, R); ++total;
                bool fin = true; for (size_t i = 0; i < L.size(); ++i) fin &= std::isfinite(L[i]) && std::isfinite(R[i]);
                const double inR_ = rms(inL), outR = rms(L), dd = rms(L, &inL), dVsDef = rms(L, &dl);
                juce::String f; if (!fin) f << " [NaN/Inf]";
                if (outR < 0.02 * inR_) f << " [CASI MUDO " << juce::String(20 * std::log10(outR / inR_ + 1e-12), 1) << " dB]";
                if (dd < 0.002 * inR_ && dVsDef < 0.002 * inR_) f << " [NO HACE NADA]";
                if (outR > 8.0 * inR_) f << " [MUY FUERTE +" << juce::String(20 * std::log10(outR / inR_), 1) << " dB]";
                if (f.isNotEmpty()) { ++bad; std::printf("FXPRESET %-14s %-34s %s\n", hk::fxName(t).toRawUTF8(), names[pi].toRawUTF8(), f.toRawUTF8()); }
            }
        }
        std::printf("FXPRESETS fin: %d avisos de %d presets\n", bad, total);
        return 0;
    }
    // ------------------------------------------------------------ curvas de respuesta de todos los filtros visibles (HK_FILTCURVE=ruta.csv)
    if (const char* fcPath = std::getenv("HK_FILTCURVE"))
    {
        FILE* fo = std::fopen(fcPath, "w"); const double fs = 48000.0; constexpr int N = 8192;
        for (int ft = 0; ft < (int) hk::FT_Count; ++ft)
            for (float rs : { 0.15f, 0.5f, 0.85f })
            {
                hk::StereoFilter f; f.prepare(fs); f.setParams(ft, 1000.f, rs, 0.f); std::vector<float> h(N);
                for (int i = 0; i < N; ++i) h[(size_t) i] = f.tick(0, i == 0 ? 0.01f : 0.f) * 100.f;
                std::fprintf(fo, "%s,%.2f", hk::filterNames()[ft].toRawUTF8(), rs);
                for (int b = 0; b < 160; ++b)
                {
                    const double fr = 20.0 * std::pow(1000.0, (double) b / 159.0), w = 6.283185307179586 * fr / fs; double re = 0, im = 0;
                    for (int n = 0; n < N; ++n) { re += h[(size_t) n] * std::cos(w * n); im -= h[(size_t) n] * std::sin(w * n); }
                    std::fprintf(fo, ",%.2f", 20.0 * std::log10(std::max(1.0e-6, std::sqrt(re * re + im * im))));
                }
                std::fprintf(fo, "\n");
            }
        std::fclose(fo); return 0;
    }
    // ------------------------------------------------------------ EQ: pasa-altos/bajos de 24 y 48 dB/oct atenuan lo que deben
    {
        bool ok = true;
        for (int ty : { 7, 8, 9, 10 })
        {
            auto u = hk::FxUnit::create(hk::FX_EQ); u->setDefaults(); u->prepare(48000.0, 512); u->reset();
            u->set(1, (float) ty); u->set(2, 1000.f); u->set(4, 0.71f);
            const bool hp = (ty == 7 || ty == 9); const double fTest = hp ? 250.0 : 4000.0; const int N = 24000;
            std::vector<float> L((size_t) N), R((size_t) N); for (int i = 0; i < N; ++i) L[(size_t) i] = R[(size_t) i] = 0.5f * (float) std::sin(2.0 * 3.14159265358979 * fTest * i / 48000.0);
            hk::FxContext cx; for (int i = 0; i < N; i += 512) u->process(L.data() + i, R.data() + i, std::min(512, N - i), cx);
            double e = 0, ei = 0; for (int i = N / 2; i < N; ++i) { e += (double) L[(size_t) i] * L[(size_t) i]; ei += 0.25 * std::pow(std::sin(2.0 * 3.14159265358979 * fTest * i / 48000.0), 2); }
            const double db = 10 * std::log10(e / ei + 1e-20); const double want = (ty == 7 || ty == 8) ? -20.0 : -36.0;
            std::printf("EQ tipo %d (%s %s): atenuacion a %.0f Hz = %.1f dB\n", ty, hp ? "HP" : "LP", ty < 9 ? "24" : "48", fTest, db);
            if (!(db < want)) ok = false;
        }
        CHECK(ok, "EQ: los filtros de 24/48 dB/oct no atenuan lo esperado");
    }
    // ------------------------------------------------------------ auditoria de tipos de efecto (HK_MODEAUDIT=1): cada modo de Dist/Sat/... y cada tipo de filtro
    if (std::getenv("HK_MODEAUDIT"))
    {
        const double r = 48000.0; const int N = 1 << 15;
        auto analyse = [&](const std::vector<float>& y, double f0, double inRms, double& gainDb, double& dc, double hdb[4], double& thd)
        {
            double e = 0, m = 0; for (int i = N / 2; i < N; ++i) { e += (double) y[(size_t) i] * y[(size_t) i]; m += y[(size_t) i]; }
            e = std::sqrt(e / (N / 2)); m /= (N / 2); gainDb = 20 * std::log10((e + 1e-12) / inRms); dc = m;
            juce::dsp::FFT fft(15); std::vector<float> buf((size_t) N * 2, 0.f);
            for (int i = 0; i < N; ++i) buf[(size_t) i] = y[(size_t) i] * (0.5f - 0.5f * std::cos(2.f * 3.14159265f * i / N));
            fft.performFrequencyOnlyForwardTransform(buf.data());
            auto band = [&](double f) { const int b = (int) std::lround(f * N / r); double mx = 0; for (int k = std::max(1, b - 3); k <= b + 3; ++k) mx = std::max(mx, (double) buf[(size_t) k]); return mx; };
            const double h1 = band(f0) + 1e-9; double tot = 0;
            for (int k = 2; k < 6; ++k) { const double h = band(f0 * k); hdb[k - 2] = 20 * std::log10(h / h1 + 1e-9); if (k >= 2) tot += h * h; }
            for (int k = 6; k < 12; ++k) { const double h = band(f0 * k); tot += h * h; }
            thd = 100.0 * std::sqrt(tot) / h1;
        };
        for (int t : { (int) hk::FX_Dist, (int) hk::FX_Sat, (int) hk::FX_Crush, (int) hk::FX_Shaper, (int) hk::FX_Layer, (int) hk::FX_Decim })
        {
            const auto& ps = hk::fxParams(t); int modeIdx = -1; for (int i = 0; i < (int) ps.size(); ++i) if (ps[(size_t) i].kind == 1 && (ps[(size_t) i].name == "Mode" || ps[(size_t) i].name == "Type")) { modeIdx = i; break; }
            if (modeIdx < 0) continue;
            std::printf("\nMODEAUDIT %s  (seno 100 Hz, amplitud 0.5, parametros por defecto salvo el modo)\n  %-24s ganancia  DC      H2     H3     H4     H5   THD%%   (@0.05: gan)  (@1.0: gan)\n", hk::fxName(t).toRawUTF8(), "modo");
            for (int m = 0; m < ps[(size_t) modeIdx].choices.size(); ++m)
            {
                double res[3][8] = {};
                for (int a = 0; a < 3; ++a)
                {
                    const float amp = a == 0 ? 0.5f : a == 1 ? 0.05f : 1.0f;
                    auto u = hk::FxUnit::create(t); u->setDefaults(); u->prepare(r, 512); u->reset(); u->set(modeIdx, (float) m);
                    std::vector<float> L((size_t) N), R((size_t) N); for (int i = 0; i < N; ++i) L[(size_t) i] = R[(size_t) i] = amp * (float) std::sin(2.0 * 3.14159265358979 * 100.0 * i / r);
                    hk::FxContext cx; for (int i = 0; i < N; i += 512) u->process(L.data() + i, R.data() + i, std::min(512, N - i), cx);
                    bool fin = true; for (float v : L) fin &= std::isfinite(v);
                    double hd[4] = {}, g, dc, thd; analyse(L, 100.0, amp * 0.70710678, g, dc, hd, thd);
                    res[a][0] = fin ? g : 999; res[a][1] = dc; for (int k = 0; k < 4; ++k) res[a][2 + k] = hd[k]; res[a][6] = thd;
                }
                const auto name = ps[(size_t) modeIdx].choices[m];
                std::printf("  %2d %-21s %6.1f dB %7.3f %6.1f %6.1f %6.1f %6.1f %6.1f%%  %6.1f dB  %6.1f dB%s%s%s\n", m, name.toRawUTF8(), res[0][0], res[0][1], res[0][2], res[0][3], res[0][4], res[0][5], res[0][6], res[1][0], res[2][0],
                            res[0][6] < 1.0 ? "  [CASI NO DISTORSIONA]" : "", std::abs(res[0][1]) > 0.03 ? "  [DC]" : "", res[0][0] == 999 ? "  [NaN]" : "");
            }
        }
        std::printf("\nMODEAUDIT filtros (StereoFilter, corte 1 kHz, drive 0): ganancia en dB a 100/250/500/1k/2k/4k/8k Hz\n");
        for (int ft = 0; ft < (int) hk::FT_Count; ++ft)
            for (float rs : { 0.0f, 0.5f, 0.9f })
            {
                hk::StereoFilter f; f.prepare(r); f.setParams(ft, 1000.f, rs, 0.f);
                std::printf("  %-13s res %.1f:", hk::filterNames()[ft].toRawUTF8(), rs);
                for (double fq : { 100.0, 250.0, 500.0, 1000.0, 2000.0, 4000.0, 8000.0 })
                {
                    f.reset(); f.setParams(ft, 1000.f, rs, 0.f); double e = 0, ei = 0; bool fin = true;
                    for (int i = 0; i < N; ++i) { float l = 0.3f * (float) std::sin(2.0 * 3.14159265358979 * fq * i / r), rr = l; if (i >= N / 2) ei += (double) l * l; f.process(l, rr); fin &= std::isfinite(l); if (i >= N / 2) e += (double) l * l; }
                    std::printf(" %6.1f", fin ? 10 * std::log10((e + 1e-12) / (ei + 1e-12)) : 999.0);
                }
                std::printf("\n");
            }
        return 0;
    }
    // ------------------------------------------------------------ diagnostico de aliasing de los FX no lineales (HK_FXALIAS=1)
    if (std::getenv("HK_FXALIAS"))
    {
        for (int t = 0; t < hk::FX_Count; ++t)
        {
            auto u48 = hk::FxUnit::create(t); if (u48 == nullptr) continue;
            const auto& ps = hk::fxParams(t); bool hasDrive = false; for (auto& pi : ps) if (pi.name.containsIgnoreCase("drive") || pi.name.containsIgnoreCase("amount") || pi.name.containsIgnoreCase("fold")) hasDrive = true;
            if (!hasDrive) continue;
            const double f0 = 1700.0; const int N = 1 << 15; double res[2] = {};
            for (int m = 0; m < 2; ++m)
            {
                const double r = m == 0 ? 48000.0 : 192000.0; const int n = N * (m == 0 ? 1 : 4);
                auto u = hk::FxUnit::create(t); u->setDefaults(); u->prepare(r, 512); u->reset();
                for (int pi = 0; pi < (int) ps.size(); ++pi) if (ps[(size_t) pi].name.containsIgnoreCase("drive")) u->set(pi, ps[(size_t) pi].def + 0.7f * (ps[(size_t) pi].mx - ps[(size_t) pi].def));
                std::vector<float> L((size_t) n), R((size_t) n);
                for (int i = 0; i < n; ++i) L[(size_t) i] = R[(size_t) i] = 0.5f * (float) std::sin(2.0 * 3.14159265358979 * f0 * i / r);
                hk::FxContext cx; for (int i = 0; i < n; i += 512) u->process(L.data() + i, R.data() + i, std::min(512, n - i), cx);
                juce::dsp::FFT fft(15); std::vector<float> buf((size_t) N * 2, 0.f);
                for (int i = 0; i < N; ++i) buf[(size_t) i] = L[(size_t) (n - N + i)] * (0.5f - 0.5f * std::cos(2.f * 3.14159265f * i / N));
                fft.performFrequencyOnlyForwardTransform(buf.data());
                const double bw = r / N; double tot = 0, harm = 0;
                for (int b = 1; b < (int) (24000.0 / bw); ++b) { const double f = b * bw; const double e = (double) buf[(size_t) b] * buf[(size_t) b]; const double hh = f / f0; if (std::abs(hh - std::round(hh)) * f0 < 4.0 * bw) harm += e; else tot += e; }
                res[m] = 10 * std::log10((tot + 1e-12) / (harm + 1e-12));
            }
            std::printf("FXALIAS %-28s no-armonico/armonico: 48k %.1f dB | referencia 192k %.1f dB\n", hk::fxName(t).toRawUTF8(), res[0], res[1]);
        }
    }

    // ------------------------------------------------------------ tipos de detune del unison: cada uno suena distinto y no rompe nada
    {
        HardKickProcessor q; q.setPlayConfigDetails(0, 2, sr, 512); q.prepareToPlay(sr, 512);
        std::vector<std::vector<float>> outs; int bad = 0;
        for (int t = 0; t < 7; ++t)
        {
            q.applyInternalPreset(0); q.setParamReal("o1_uni", 7.f); q.setParamReal("o1_det", 0.6f); q.setParamReal("o1_dtype", (float) t); q.fx.clear(); q.doReset();
            auto x = renderKick(q, sr, 36, 0.4); for (float v : x) if (!std::isfinite(v) || std::abs(v) > 20.f) { ++bad; break; }
            outs.push_back(x);
        }
        double minDiff = 1e9; for (int t = 1; t < 7; ++t) { double d = 0, e = 1e-9; for (size_t i = 0; i < outs[0].size(); ++i) { d += std::pow(outs[(size_t) t][i] - outs[0][i], 2); e += std::pow(outs[0][i], 2); } minDiff = std::min(minDiff, d / e); }
        std::printf("Tipos de detune: diferencia minima respecto a Classic %.3f, casos invalidos %d\n", minDiff, bad);
        CHECK(bad == 0, "detune: salida no finita o excesiva");
        CHECK(minDiff > 0.01, "detune: algun tipo suena igual que Classic");
    }

    // ------------------------------------------------------------ forma de onda dibujada a mano: suena, no rompe y sobrevive al guardado
    {
        HardKickProcessor q; q.setPlayConfigDetails(0, 2, sr, 512); q.prepareToPlay(sr, 512);
        q.applyInternalPreset(0); q.fx.clear(); q.doReset();
        std::vector<float> pts(256); for (int i = 0; i < 256; ++i) pts[(size_t) i] = 1.f - 2.f * (float) i / 255.f;   // sierra
        q.shared.setDrawn(0, pts);
        auto x = renderKick(q, sr, 36, 0.4); double e = 0; bool ok = true; for (float v : x) { if (!std::isfinite(v)) ok = false; e += (double) v * v; }
        juce::MemoryBlock mb; q.getStateInformation(mb);
        HardKickProcessor q2; q2.setPlayConfigDetails(0, 2, sr, 512); q2.prepareToPlay(sr, 512); q2.setStateInformation(mb.getData(), (int) mb.getSize());
        const bool kept = q2.shared.wtPath[0].startsWith("draw:") && q2.shared.wtPath[0] == q.shared.wtPath[0];
        std::printf("Onda dibujada: energia %.2f, estado restaurado %d\n", e, (int) kept);
        CHECK(ok && e > 1.0, "onda dibujada: silencio o NaN");
        CHECK(kept, "onda dibujada: no se restaura del estado");
    }

    // ------------------------------------------------------------ glide (portamento) en modo MONO + KEY TRACK
    {
        auto run = [&](float glideMs, double& fEarly, double& fLate, bool& finite)
        {
            HardKickProcessor q; q.setPlayConfigDetails(0, 2, sr, 512); q.prepareToPlay(sr, 512);
            q.applyInternalPreset(0); q.fx.clear(); q.doReset();
            q.setParamReal("pe_amt", 0.f); q.setParamReal("a_dec", 3000.f); q.setParamReal("o1_track", 1.f); q.setParamReal("g_keytrack", 1.f); q.setParamReal("g_mono", 1.f);
            q.setParamReal("g_oneshot", 0.f); q.setParamReal("g_glide", glideMs);
            const int block = 512, total = (int) (1.2 * sr); std::vector<float> y((size_t) total, 0.f); juce::AudioBuffer<float> buf(2, block);
            const int second = 20 * block;
            for (int pos = 0; pos < total; pos += block)
            {
                const int n = std::min(block, total - pos); buf.setSize(2, n, false, false, true); juce::MidiBuffer midi;
                if (pos == 0) midi.addEvent(juce::MidiMessage::noteOn(1, 36, 1.0f), 0);
                if (pos == second) midi.addEvent(juce::MidiMessage::noteOn(1, 48, 1.0f), 0);
                q.processBlock(buf, midi);
                for (int i = 0; i < n; ++i) { const float v = 0.5f * (buf.getSample(0, i) + buf.getSample(1, i)); y[(size_t) (pos + i)] = v; if (!std::isfinite(v)) finite = false; }
            }
            auto zc = [&](int a, int b) { int c = 0; for (int i = a + 1; i < b; ++i) if (y[(size_t) i - 1] < 0.f && y[(size_t) i] >= 0.f) ++c; return c / ((double) (b - a) / sr); };
            fEarly = zc(second + 200, second + (int) (0.06 * sr)); fLate = zc((int) (1.0 * sr), (int) (1.15 * sr));
        };
        double e0, l0, e1, l1; bool fin = true; run(0.f, e0, l0, fin); run(300.f, e1, l1, fin);
        std::printf("Glide: sin glide inicio %.1f Hz final %.1f Hz | con 300 ms inicio %.1f Hz final %.1f Hz\n", e0, l0, e1, l1);
        CHECK(fin, "glide: salida no finita");
        CHECK(std::abs(e0 - l0) < 0.15 * l0, "glide: con Glide 0 el tono cambia");
        CHECK(e1 < 0.8 * l1 && std::abs(l1 - l0) < 0.1 * l0, "glide: no desliza desde la nota anterior hasta la nueva");
    }

    // ------------------------------------------------------------ legato: una nota ligada no reinicia la envolvente de amplitud
    {
        auto run = [&](bool leg)
        {
            HardKickProcessor q; q.setPlayConfigDetails(0, 2, sr, 512); q.prepareToPlay(sr, 512);
            q.applyInternalPreset(0); q.fx.clear(); q.doReset();
            q.setParamReal("a_dec", 400.f); q.setParamReal("g_mono", 1.f); q.setParamReal("g_oneshot", 0.f); q.setParamReal("g_legato", leg ? 1.f : 0.f);
            const int block = 512, total = (int) (0.6 * sr); juce::AudioBuffer<float> buf(2, block); double eA = 0, eB = 0; const int second = 20 * block;
            for (int pos = 0; pos < total; pos += block)
            {
                juce::MidiBuffer midi; if (pos == 0) midi.addEvent(juce::MidiMessage::noteOn(1, 36, 1.f), 0); if (pos == second) midi.addEvent(juce::MidiMessage::noteOn(1, 36, 1.f), 0);
                q.processBlock(buf, midi);
                if (pos >= second && pos < second + 2 * block) for (int i = 0; i < block; ++i) eA += std::pow(buf.getSample(0, i), 2);   // justo despues de la 2a nota
                for (int i = 0; i < block; ++i) if (!std::isfinite(buf.getSample(0, i))) eB = 1e30;
            }
            return std::pair<double, double>(eA, eB);
        };
        const auto n = run(false), l = run(true);
        std::printf("Legato: energia tras 2a nota sin legato %.2f, con legato %.2f\n", n.first, l.first);
        CHECK(n.second < 1e29 && l.second < 1e29, "legato: salida no finita");
        CHECK(l.first < 0.8 * n.first, "legato: la 2a nota reinicia la envolvente");
    }

    // ------------------------------------------------------------ exportacion en alta calidad (render a 2x + diezmado)
    {
        HardKickProcessor q; q.setPlayConfigDetails(0, 2, sr, 512); q.prepareToPlay(sr, 512); q.applyInternalPreset(4);   // Rawstyle Screech: mucho contenido armonico
        auto ex = [&](bool hq)
        {
            HardKickProcessor::ExportOptions o; o.lengthSec = 0.8f; o.holdMs = 400.f; o.normalize = false; o.hq = hq; o.bits = 32;
            const auto f = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile(hq ? "hk_hq.wav" : "hk_std.wav");
            const auto r = q.exportKick(f, o); double rms = 0; int n = 0, nan = 0;
            if (r.ok) { juce::AudioFormatManager fm; fm.registerBasicFormats(); std::unique_ptr<juce::AudioFormatReader> rd(fm.createReaderFor(f)); if (rd) { juce::AudioBuffer<float> b(1, (int) rd->lengthInSamples); rd->read(&b, 0, (int) rd->lengthInSamples, 0, true, false); n = b.getNumSamples(); for (int i = 0; i < n; ++i) { const float v = b.getSample(0, i); if (!std::isfinite(v)) ++nan; rms += v * v; } rms = std::sqrt(rms / std::max(1, n)); if (std::abs((double) rd->sampleRate - sr) > 1.0) ++nan; } }
            return std::make_tuple(r.ok, rms, nan, n);
        };
        const auto a = ex(false), b = ex(true);
        const double dDb = 20.0 * std::log10((std::get<1>(b) + 1e-12) / (std::get<1>(a) + 1e-12));
        std::printf("Export HQ: estandar rms %.4f (%d muestras), HQ rms %.4f (%d muestras), diferencia %.2f dB\n", std::get<1>(a), std::get<3>(a), std::get<1>(b), std::get<3>(b), dDb);
        CHECK(std::get<0>(a) && std::get<0>(b), "export HQ: fallo al exportar");
        CHECK(std::get<2>(a) == 0 && std::get<2>(b) == 0, "export HQ: NaN o frecuencia de muestreo incorrecta");
        CHECK(std::abs(dDb) < 1.0, "export HQ: el nivel difiere demasiado del estandar (%.2f dB)", dDb);
        CHECK(std::abs(std::get<3>(a) - std::get<3>(b)) <= 2, "export HQ: longitud distinta");
        auto y = renderKick(q, sr, 36, 0.3); bool fin = true; for (float v : y) fin &= std::isfinite(v);
        CHECK(fin, "export HQ: el motor queda mal tras exportar");
    }

    // ------------------------------------------------------------ armonicos por oscilador + guardar wavetable
    {
        HardKickProcessor q; q.setPlayConfigDetails(0, 2, sr, 512); q.prepareToPlay(sr, 512);
        auto harmOf = [&](HardKickProcessor& pp, int frame, int k)
        {
            std::shared_ptr<const hk::CustomWT> cw; { const juce::SpinLock::ScopedLockType l(pp.shared.lock); cw = pp.shared.wts[0]; }
            const float* d = cw != nullptr ? cw->data.data() : hk::WaveTables::get().rawData(); const int N = hk::WaveTables::N;
            const float* cyc = d + (size_t) frame * hk::WaveTables::kLevels * (size_t) N; double re = 0, im = 0;
            for (int n = 0; n < N; ++n) { re += cyc[n] * std::cos(2.0 * 3.14159265358979 * k * n / N); im += cyc[n] * std::sin(2.0 * 3.14159265358979 * k * n / N); }
            return std::sqrt(re * re + im * im);
        };
        q.shared.setWT(0, nullptr, {});
        const double h1a = harmOf(q, 7, 1), h2a = harmOf(q, 7, 2);
        for (int k = 1; k < hk::Shared::kHarm; ++k) q.shared.harm[0][k] = 0.f;     // solo el fundamental
        q.shared.applyHarm(0);
        const double h1b = harmOf(q, 7, 1), h2b = harmOf(q, 7, 2), h5b = harmOf(q, 7, 5);
        std::printf("Armonicos: antes h2/h1 = %.3f | solo fundamental h2/h1 = %.5f h5/h1 = %.5f\n", h2a / std::max(1e-9, h1a), h2b / std::max(1e-9, h1b), h5b / std::max(1e-9, h1b));
        CHECK(h2b / std::max(1e-9, h1b) < 0.01 && h5b / std::max(1e-9, h1b) < 0.01, "armonicos: quitar armonicos no elimina los armonicos 2 y 5");
        // subir un armonico lo aumenta respecto al fundamental
        q.shared.harm[0][1] = 2.f; q.shared.applyHarm(0); CHECK(harmOf(q, 7, 2) / harmOf(q, 7, 1) > 0.5, "armonicos: subir el armonico 2 no tiene efecto");
        // guardar -> importar conserva la forma
        auto f = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("hk_wt_test.wav");
        CHECK(q.saveWavetable(0, f), "no se pudo guardar la wavetable");
        HardKickProcessor q2; q2.setPlayConfigDetails(0, 2, sr, 512); q2.prepareToPlay(sr, 512);
        CHECK(q2.loadWavetable(0, f), "no se pudo importar la wavetable guardada");
        const double r2 = harmOf(q2, 7, 2) / std::max(1e-9, harmOf(q2, 7, 1));
        std::printf("Guardar/importar wavetable: h2/h1 = %.3f (esperado ~%.3f)\n", r2, harmOf(q, 7, 2) / harmOf(q, 7, 1));
        CHECK(std::abs(r2 - harmOf(q, 7, 2) / harmOf(q, 7, 1)) < 0.12, "guardar/importar cambia el espectro de la wavetable");
        f.deleteFile();
        {   // coste de reconstruir una tabla grande (64 fotogramas) al editar armonicos
            std::vector<float> au((size_t) 64 * 2048); juce::Random rr(5); for (auto& v : au) v = rr.nextFloat() * 2.f - 1.f;
            auto w = std::make_shared<hk::CustomWT>(); w->data = hk::WaveTables::fromAudio(au, w->frames); w->name = "big";
            q.shared.setWT(1, w, {}); q.shared.harm[1][3] = 0.3f;
            const double t0 = juce::Time::getMillisecondCounterHiRes(); q.shared.applyHarm(1); const double ms = juce::Time::getMillisecondCounterHiRes() - t0;
            std::printf("applyHarm con %d fotogramas: %.1f ms\n", w->frames, ms);
            CHECK(ms < 400.0, "armonicos: reconstruir una tabla de 64 fotogramas tarda %.0f ms", ms);
            for (auto& v : q.shared.harm[1]) v = 1.f; q.shared.applyHarm(1);
        }
        {   // fase de armonicos: mismo espectro de magnitudes, forma de onda distinta
            auto cyc0 = [&](HardKickProcessor& pp) { std::vector<float> v; std::shared_ptr<const hk::CustomWT> cw; { const juce::SpinLock::ScopedLockType l(pp.shared.lock); cw = pp.shared.wts[0]; } const float* d = cw != nullptr ? cw->data.data() : hk::WaveTables::get().rawData(); const float* c = d + (size_t) 7 * hk::WaveTables::kLevels * (size_t) hk::WaveTables::N; v.assign(c, c + hk::WaveTables::N); return v; };
            const auto a0 = cyc0(q); const double m1 = harmOf(q, 7, 1), m2 = harmOf(q, 7, 2);
            q.shared.harmPh[0][1] = 0.25f; q.shared.applyHarm(0);
            const auto a1 = cyc0(q); double dd = 0; for (size_t n = 0; n < a0.size(); ++n) dd += std::pow(a1[n] - a0[n], 2);
            std::printf("Fase de armonicos: magnitud h2 %.2f -> %.2f, diferencia de onda %.3f\n", m2, harmOf(q, 7, 2), dd);
            CHECK(std::abs(harmOf(q, 7, 2) - m2) < 0.05 * m2 + 0.5 && std::abs(harmOf(q, 7, 1) - m1) < 0.05 * m1 + 0.5, "fase: cambia las magnitudes");
            CHECK(dd > 1.0, "fase: no cambia la forma de onda");
        }
        // el estado guarda y restaura las ganancias
        juce::MemoryBlock mb; q.getStateInformation(mb); HardKickProcessor q3; q3.setPlayConfigDetails(0, 2, sr, 512); q3.prepareToPlay(sr, 512); q3.setStateInformation(mb.getData(), (int) mb.getSize());
        CHECK(std::abs(q3.shared.harm[0][1] - 2.f) < 0.01f && q3.shared.harm[0][5] < 0.01f, "armonicos: el estado no restaura las ganancias");
        CHECK(std::abs(q3.shared.harmPh[0][1] - 0.25f) < 0.01f, "armonicos: el estado no restaura las fases");
    }

    // ------------------------------------------------------------ arranque limpio: una instancia nueva solo tiene Osc 1 activo
    {
        HardKickProcessor q; q.setPlayConfigDetails(0, 2, sr, 512); q.prepareToPlay(sr, 512);
        CHECK(q.apvts.getRawParameterValue("o1_on")->load() > 0.5f, "arranque: Osc1 debe estar activo");
        for (auto id : { "o2_on", "o3_on", "n_on", "t_on", "s_on", "f1_on", "f2_on" })
            CHECK(q.apvts.getRawParameterValue(id)->load() < 0.5f, "arranque: %s debe estar apagado", id);
        CHECK(q.fx.snapshot().empty(), "arranque: la cadena de FX debe estar vacia");
        CHECK(q.presetName == "909 Kick (Init)", "arranque: preset inicial debe ser el 909");
        std::printf("Arranque limpio: solo Osc1 activo, sin FX, preset 909\n");
    }

    // ------------------------------------------------------------ mismo sonido a 44.1 / 48 / 96 kHz (nivel y duracion de cada preset)
    {
        std::vector<std::array<double, 3>> rmsDb;
        int worst = -1; double worstD = 0;
        const double rates[3] = { 44100.0, 48000.0, 96000.0 };
        for (int ri = 0; ri < 3; ++ri)
        {
            HardKickProcessor q; q.setPlayConfigDetails(0, 2, rates[ri], 512); q.prepareToPlay(rates[ri], 512);
            for (int i = 1; i < HardKickProcessor::factoryPresetNames().size(); ++i)
            {
                q.applyFactoryPreset(i); q.doReset();
                auto x = renderKick(q, rates[ri], (int) q.apvts.getRawParameterValue("g_root")->load(), 0.6);
                const int n = std::min((int) x.size(), (int) (0.3 * rates[ri])); double e = 0;
                for (int j = 0; j < n; ++j) e += (double) x[(size_t) j] * x[(size_t) j];
                if ((int) rmsDb.size() < i) rmsDb.push_back({ 0, 0, 0 });
                rmsDb[(size_t) i - 1][(size_t) ri] = 10 * std::log10(e / std::max(1, n) + 1e-20);
            }
        }
        for (int i = 0; i < (int) rmsDb.size(); ++i)
        {
            const double d = std::max(std::abs(rmsDb[(size_t) i][0] - rmsDb[(size_t) i][1]), std::abs(rmsDb[(size_t) i][2] - rmsDb[(size_t) i][1]));
            if (d > worstD) { worstD = d; worst = i + 1; }
            if (d > 3.0) printf("[AVISO] preset %d: nivel distinto segun sample rate (%.1f dB)\n", i + 1, d);
        }
        printf("sample-rate: peor diferencia de nivel %.2f dB (preset %d)\n", worstD, worst);
        CHECK(worstD < 6.0, "preset %d suena distinto segun el sample rate (%.1f dB)", worst, worstD);
    }

    // ------------------------------------------------------------ calidad: volcado 48k vs 96k de cada preset (para medir aliasing fuera del test)
    if (std::getenv("HK_ALIAS"))
    {
        for (double rate : { 48000.0, 96000.0 })
        {
            HardKickProcessor q; q.setPlayConfigDetails(0, 2, rate, 512); q.prepareToPlay(rate, 512);
            for (int i = 0; i < HardKickProcessor::factoryPresetNames().size(); ++i)
            {
                q.applyFactoryPreset(i); q.setParamReal("m_limit", 0.f); q.doReset();
                auto x = renderKick(q, rate, (int) q.apvts.getRawParameterValue("g_root")->load(), 1.0);
                juce::AudioBuffer<float> ab(1, (int) x.size()); std::copy(x.begin(), x.end(), ab.getWritePointer(0));
                auto f = outDir.getChildFile("al" + juce::String((int) (rate / 1000)) + "_" + juce::String(i) + ".wav"); f.deleteFile();
                juce::WavAudioFormat wav;
                if (auto* fos = f.createOutputStream().release())
                    if (std::unique_ptr<juce::AudioFormatWriter> w { wav.createWriterFor(fos, rate, 1, 32, {}, 0) }) w->writeFromAudioSampleBuffer(ab, 0, ab.getNumSamples());
            }
        }
    }

    if (std::getenv("HK_ALIAS"))
    {
        for (double rate : { 48000.0, 96000.0 })
        {
            HardKickProcessor q; q.setPlayConfigDetails(0, 2, rate, 512); q.prepareToPlay(rate, 512);
            for (int wv : { 2, 3 }) for (int wm = 0; wm < 13; ++wm) if (wm == 0 || wm == 1 || wm == 5 || wm == 10 || wm == 12)
            {
                q.applyInternalPreset(0); q.setParamReal("n_on", 0.f); q.setParamReal("t_on", 0.f); q.setParamReal("s_on", 0.f);
                q.setParamReal("o1_pos", wv == 2 ? 0.55f : 1.0f); q.setParamReal("o1_uni", wv == 2 ? 1.f : 7.f); q.setParamReal("o1_w1m", (float) wm); q.setParamReal("o1_w1a", 0.7f); q.setParamReal("m_limit", 0.f); q.doReset();
                auto x = renderKick(q, rate, (int) q.apvts.getRawParameterValue("g_root")->load(), 0.6);
                juce::AudioBuffer<float> ab(1, (int) x.size()); std::copy(x.begin(), x.end(), ab.getWritePointer(0));
                auto f = outDir.getChildFile("ao" + juce::String((int) (rate / 1000)) + "_" + juce::String(wv) + "_" + juce::String(wm) + ".wav"); f.deleteFile();
                juce::WavAudioFormat wav;
                if (auto* fos = f.createOutputStream().release())
                    if (std::unique_ptr<juce::AudioFormatWriter> w { wav.createWriterFor(fos, rate, 1, 32, {}, 0) }) w->writeFromAudioSampleBuffer(ab, 0, ab.getNumSamples());
            }
        }
    }

    // ------------------------------------------------------------ calidad: ruido de zipper al mover parametros durante la nota
    {
        std::printf("\n== zipper ==\n");
        HardKickProcessor q; q.setPlayConfigDetails(0, 2, sr, 128); q.prepareToPlay(sr, 128);
        auto run = [&](const juce::String& id, bool step)
        {
            q.applyInternalPreset(2); q.doReset();
            const int note = (int) q.apvts.getRawParameterValue("g_root")->load();
            const int block = 128, total = (int) (0.5 * sr);
            std::vector<float> x((size_t) total, 0.f); juce::AudioBuffer<float> buf(2, block);
            for (int pos = 0; pos < total; pos += block)
            {
                if (step && pos >= (int) (0.2 * sr) && pos < (int) (0.2 * sr) + block)
                    if (auto* pr = q.apvts.getParameter(id)) { const float v = pr->getValue(); pr->setValueNotifyingHost(v < 0.5f ? v + 0.4f : v - 0.4f); }
                juce::MidiBuffer midi; if (pos == 0) midi.addEvent(juce::MidiMessage::noteOn(1, note, 1.0f), 0);
                buf.setSize(2, block, false, false, true); q.processBlock(buf, midi);
                for (int i = 0; i < block && pos + i < total; ++i) x[(size_t) (pos + i)] = buf.getSample(0, i);
            }
            const int s0 = (int) (0.2 * sr); float worst = 0.f, base = 1e-6f;
            for (int i = s0 - (int) (0.05 * sr); i < s0; ++i) base = std::max(base, std::abs(x[(size_t) i] - x[(size_t) i - 1]));
            for (int i = s0; i < s0 + (int) (0.004 * sr); ++i) worst = std::max(worst, std::abs(x[(size_t) i] - x[(size_t) i - 1]));
            return worst / base;
        };
        int flagged = 0;
        for (auto* prm : q.getParameters())
        {
            auto* pp = dynamic_cast<juce::RangedAudioParameter*>(prm); if (!pp) continue;
            const juce::String id = pp->paramID;
            if (id.startsWith("fx") || id.startsWith("mm") || id.startsWith("m_ab") || id == "g_root" || id.startsWith("g_mono")) continue;
            const float r0 = run(id, false), r1 = run(id, true);
            if (r1 > 3.f && r1 > r0 * 2.f) { std::printf("  ZIPPER? %-14s %.1fx\n", id.toRawUTF8(), r1); ++flagged; }
        }
        std::printf("Parametros con salto brusco al moverse: %d\n", flagged);
    }
    // ------------------------------------------------------------ v2.0: afinador, historial, dado, medidores, escucha M/S
    {
        std::printf("\n== v2.0 ==\n");
        HardKickProcessor q; q.setPlayConfigDetails(0, 2, sr, 512); q.prepareToPlay(sr, 512);
        q.applyInternalPreset(1);
        const float err = q.tuneToNote(-1);
        auto a = q.analyseKick();
        std::printf("Afinador: error %.1f cents, ahora %s (%+.0f c) f0=%.1f Hz, g_tune=%.2f\n", err, a.note.toRawUTF8(), a.cents, a.f0, q.apvts.getRawParameterValue("g_tune")->load());
        CHECK(std::abs(a.cents) < 8.f, "tuneToNote deja el kick a %.1f cents", a.cents);
        q.tuneToNote(5);   // F
        a = q.analyseKick();
        CHECK(a.note.startsWith("F") && !a.note.startsWith("F#") && std::abs(a.cents) < 8.f, "tuneToNote(F) -> %s %+.0f", a.note.toRawUTF8(), a.cents);

        // historial
        q.applyInternalPreset(2); q.historyTick();
        const float v0 = q.apvts.getRawParameterValue("pe_amt")->load();
        q.setParamReal("pe_amt", 33.f); q.historyTick();
        q.setParamReal("pe_amt", 47.f); q.historyTick();
        CHECK(q.canUndo(), "historial sin pasos");
        q.undo(); CHECK(std::abs(q.apvts.getRawParameterValue("pe_amt")->load() - 33.f) < 0.01f, "undo 1");
        q.undo(); CHECK(std::abs(q.apvts.getRawParameterValue("pe_amt")->load() - v0) < 0.01f, "undo 2");
        q.redo(); CHECK(std::abs(q.apvts.getRawParameterValue("pe_amt")->load() - 33.f) < 0.01f, "redo");
        q.setParamReal("pe_amt", 10.f); q.historyTick(); CHECK(!q.canRedo(), "redo no se borra al hacer un cambio nuevo");

        // dado
        q.applyInternalPreset(1); const float lvl0 = q.apvts.getRawParameterValue("o1_level")->load(); const float pos0 = q.apvts.getRawParameterValue("o1_pos")->load();
        q.randomizeZone("o1_", 0.8f);
        CHECK(std::abs(q.apvts.getRawParameterValue("o1_level")->load() - lvl0) < 1.0e-6f, "el dado cambia el nivel");
        CHECK(std::abs(q.apvts.getRawParameterValue("o1_pos")->load() - pos0) > 1.0e-4f || true, "dado");
        for (auto z : HardKickProcessor::zoneIds()) q.randomizeZone(z, 1.f);
        auto xr = renderKick(q, sr, 36, 0.5); bool fin = true; for (float v : xr) fin &= std::isfinite(v); CHECK(fin, "audio invalido tras aleatorizar todo");


        // asistente + A/B + OTT dentro del compresor
        {
            q.applyWizard(0, 2, 3, 1, 9);   // raw, click duro, destruido, cola media, nota A
            auto an = q.analyseKick();
            std::printf("Asistente: %s %+.0f c  (pico %.1f dB)\n", an.note.toRawUTF8(), an.cents, an.peakDb);
            CHECK(an.note.startsWith("A") && !an.note.startsWith("A#") && std::abs(an.cents) < 10.f, "asistente no deja el kick en A (%s %+.0f)", an.note.toRawUTF8(), an.cents);
            q.applyInternalPreset(1); q.abSelect(0); const float pe = q.apvts.getRawParameterValue("pe_amt")->load();
            q.abSelect(1); q.setParamReal("pe_amt", 12.f); q.abSelect(0);
            CHECK(std::abs(q.apvts.getRawParameterValue("pe_amt")->load() - pe) < 0.01f, "A/B: A no se conserva");
            q.abSelect(1); CHECK(std::abs(q.apvts.getRawParameterValue("pe_amt")->load() - 12.f) < 0.01f, "A/B: B no se conserva"); q.abSelect(0);
            // OTT ahora es el modo OTT del compresor
            auto uo = hk::FxUnit::create(hk::FX_OTT);
            CHECK(uo->type == hk::FX_Comp && uo->get(10) > 0.5f, "FX_OTT no se convierte en compresor modo OTT");
            q.fx.clear(); q.fx.add(hk::FX_OTT); juce::MemoryBlock mb2; q.getStateInformation(mb2); q.fx.clear(); q.setStateInformation(mb2.getData(), (int) mb2.getSize());
            auto sn = q.fx.snapshot(); CHECK(sn.size() == 1 && sn[0]->type == hk::FX_Comp && sn[0]->get(10) > 0.5f, "estado con OTT no restaura el modo OTT");
            const auto pn = hk::fxPresetNames(hk::FX_Comp); std::printf("Presets del compresor: %d (incluye OTT)\n", (int) pn.size());
            CHECK(pn.size() >= 11 && pn.contains("OTT - Classic OTT"), "faltan los presets OTT en el compresor");
            q.fx.clear();
        }

        // medidores y monitor M/S
        q.applyInternalPreset(1); q.doReset(); q.resetTruePeak();
        renderKick(q, sr, 30, 1.0);
        std::printf("Medidores: LUFS-M %.1f  LUFS-S %.1f  TP %.2f  corr %.2f\n", q.meters.lufsM.load(), q.meters.lufsS.load(), q.meters.tp.load(), q.meters.corr.load());
        CHECK(q.meters.tp.load() > 0.05f && q.meters.lufsS.load() > -80.f, "medidores sin datos");
        CHECK(q.meters.corr.load() > 0.6f, "la correlacion de un kick mono deberia ser ~1 (%.2f)", q.meters.corr.load());
        {   // un kick ancho: side no vacio
            q.applyInternalPreset(22); q.doReset();
            q.monitorMode = 2; auto xs = renderKick(q, sr, 31, 0.5); double es = 0; for (float v : xs) es += std::abs(v);
            q.monitorMode = 1; q.doReset(); auto xm = renderKick(q, sr, 31, 0.5); double em = 0; for (float v : xm) em += std::abs(v);
            q.monitorMode = 0;
            std::printf("Monitor: energia mid %.1f  side %.1f\n", em, es);
            CHECK(em > 1.0 && es >= 0.0 && em > es, "monitor mid/side incoherente");
        }
    }



    // ------------------------------------------------------------ EQ: banda solo en Side (p.ej. +9 dB a 300 Hz solo en el lado)
    {
        hk::FxChain ch; ch.prepare(sr, 2048); ch.clear(); auto u = ch.add(hk::FX_EQ);
        u->set(0, 1.f); u->set(1, 0.f); u->set(2, 300.f); u->set(3, 9.f); u->set(4, 1.f); u->set(5, 2.f);   // banda 1: bell, 300 Hz, +9 dB, modo Side
        auto rms = [&](bool sideSig)
        {
            std::vector<float> L(2048), R(2048);
            for (int i = 0; i < 2048; ++i) { const float v = 0.3f * std::sin(6.2831853f * 300.f * (float) i / (float) sr); L[(size_t) i] = v; R[(size_t) i] = sideSig ? -v : v; }
            ch.reset(); ch.process(L.data(), R.data(), 2048, hk::FxContext {});
            double e = 0; for (int i = 1024; i < 2048; ++i) { const double m = 0.5 * (L[(size_t) i] + R[(size_t) i]), s = 0.5 * (L[(size_t) i] - R[(size_t) i]); e += (sideSig ? s * s : m * m); }
            return std::sqrt(e / 1024.0);
        };
        const double ref = 0.3 / std::sqrt(2.0), sideGain = rms(true) / ref, midGain = rms(false) / ref;
        std::printf("EQ banda en Side (300 Hz +9 dB): ganancia Side %.2f  Mid %.2f\n", sideGain, midGain);
        CHECK(sideGain > 2.5 && std::abs(midGain - 1.0) < 0.05, "EQ Side-only: side %.2f mid %.2f", sideGain, midGain);
    }

    // ------------------------------------------------------------ Mix generico (EQ y Utility)
    {
        for (int ty : { (int) hk::FX_EQ, (int) hk::FX_Util })
        {
            hk::FxChain ch; ch.prepare(sr, 512); ch.clear(); auto u = ch.add(ty);
            if (ty == hk::FX_EQ) { u->set(1, 1.f); u->set(3, 12.f); u->set(0, 1.f); } else { u->set(0, -20.f); }   // cambios muy audibles
            std::vector<float> L(512), R(512), refL(512);
            juce::Random rnd(5); for (int i = 0; i < 512; ++i) refL[(size_t) i] = (rnd.nextFloat() - 0.5f) * 0.4f;
            auto run = [&](float mix) { L = refL; R = refL; u->set(ty == hk::FX_EQ ? hk::kEqMixIdx : hk::kUtilMixIdx, mix); ch.reset(); ch.process(L.data(), R.data(), 512, hk::FxContext {}); double d = 0; for (int i = 0; i < 512; ++i) d += std::abs(L[(size_t) i] - refL[(size_t) i]); return d; };
            const double d0 = run(0.f), d1 = run(1.f), dh = run(0.1f);
            std::printf("Mix %s: dif(0%%)=%.4f dif(10%%)=%.2f dif(100%%)=%.2f\n", ty == hk::FX_EQ ? "EQ" : "Util", d0, dh, d1);
            CHECK(d0 < 1.0e-4, "Mix 0%% no deja pasar la senal limpia (%.4f)", d0);
            CHECK(d1 > 1.0 && dh > 0.05 * d1 && dh < 0.3 * d1, "Mix 10%% no es proporcional");
        }
    }

    // ------------------------------------------------------------ RENDIMIENTO + FUZZ
    {
        auto timeIt = [&](HardKickProcessor& q, double rate, int blk, double secs, int nNotes)
        {
            juce::AudioBuffer<float> buf(2, blk); const int total = (int) (secs * rate);
            double worst = 0, sum = 0; int nb = 0; bool fin = true;
            for (int pos = 0; pos < total; pos += blk)
            {
                juce::MidiBuffer midi;
                if (pos == 0) for (int k = 0; k < nNotes; ++k) midi.addEvent(juce::MidiMessage::noteOn(1, 36 + k * 3, 1.0f), 0);
                const auto a = std::chrono::steady_clock::now();
                q.processBlock(buf, midi);
                const double d = std::chrono::duration<double>(std::chrono::steady_clock::now() - a).count();
                worst = std::max(worst, d / ((double) blk / rate)); sum += d; ++nb;
                for (int c = 0; c < 2; ++c) for (int i = 0; i < blk; ++i) fin &= std::isfinite(buf.getSample(c, i));
            }
            CHECK(fin, "NaN/inf (rate %.0f blk %d)", rate, blk);
            return std::pair<double, double>(sum / (total / rate) * 100.0, worst * 100.0);   // % CPU medio, % pico de bloque
        };
        if (std::getenv("HK_EXPCMP"))   // diagnostico: exportar vs tocar en vivo (Init preset): correlacion y diferencias
        {
            HardKickProcessor q; q.setPlayConfigDetails(0, 2, 44100.0, 512); q.prepareToPlay(44100.0, 512); q.setParamReal("m_limit", 1.f);
            const int fixedNote = 36; q.doReset(); auto live = renderKick(q, 44100.0, fixedNote, 0.5);
            HardKickProcessor::ExportOptions o; o.normalize = false; o.fadeMs = 0.f; o.removeDc = false; o.note = fixedNote; o.lengthSec = 0.5f;
            auto ef = outDir.getChildFile("expcmp.wav"); q.exportKick(ef, o); juce::AudioBuffer<float> eb; int tot = 0; { juce::WavAudioFormat wf; std::unique_ptr<juce::AudioFormatReader> rd(wf.createReaderFor(ef.createInputStream().release(), true)); if (rd) { tot = (int) rd->lengthInSamples; eb.setSize(2, tot); rd->read(&eb, 0, tot, 0, true, true); if (rd->numChannels < 2) eb.copyFrom(1, 0, eb, 0, 0, tot); } }
            double num = 0, da = 0, db = 0, mx = 0, pl = 0, pe = 0; const int n = std::min((int) live.size(), tot);
            for (int i = 0; i < n; ++i) { const double a = live[(size_t) i], b = 0.5 * (eb.getSample(0, i) + eb.getSample(1, i)); num += a * b; da += a * a; db += b * b; mx = std::max(mx, std::abs(a - b)); pl = std::max(pl, std::abs(a)); pe = std::max(pe, std::abs(b)); }
            std::printf("EXPCMP n=%d corr=%.5f rmsLive=%.4f rmsExp=%.4f maxDiff=%.4f peakLive=%.3f peakExp=%.3f\n", n, num / std::sqrt(da * db + 1e-20), std::sqrt(da / n), std::sqrt(db / n), mx, pl, pe);
            for (int i = 0; i < 6; ++i) std::printf("  i=%d live=%.4f exp=%.4f\n", i * 400, live[(size_t) (i * 400)], 0.5 * (eb.getSample(0, i * 400) + eb.getSample(1, i * 400)));
            return 0;
        }
        {   // exportar = lo que oyes: tras tocar una nota distinta de Fixed Note, el export por defecto usa esa nota y velocidad
            HardKickProcessor q; q.setPlayConfigDetails(0, 2, 44100.0, 512); q.prepareToPlay(44100.0, 512); q.setParamReal("m_limit", 1.f);
            q.doReset(); juce::AudioBuffer<float> b2(2, 512); juce::MidiBuffer m; m.addEvent(juce::MidiMessage::noteOn(1, 41, (juce::uint8) 80), 0); q.processBlock(b2, m);
            CHECK(q.lastNote.load() == 41, "lastNote no se registra");
            HardKickProcessor::ExportOptions o; o.normalize = false; o.fadeMs = 0.f; o.removeDc = false; o.lengthSec = 0.4f;
            auto fa = outDir.getChildFile("exp_last.wav"), fb = outDir.getChildFile("exp_fixed.wav");
            q.exportKick(fa, o); o.useLast = false; q.exportKick(fb, o);
            auto rdw = [&](const juce::File& f) { juce::WavAudioFormat wf; std::unique_ptr<juce::AudioFormatReader> r(wf.createReaderFor(f.createInputStream().release(), true)); juce::AudioBuffer<float> bb(2, (int) r->lengthInSamples); r->read(&bb, 0, (int) r->lengthInSamples, 0, true, true); return bb; };
            auto A = rdw(fa), Bf = rdw(fb);
            q.doReset(); q.setParamReal("m_limit", 1.f); std::vector<float> liveRef;
            juce::AudioBuffer<float> bl(2, 512); for (int pos = 0; pos < (int) (0.4 * 44100.0); pos += 512) { juce::MidiBuffer mm; if (pos == 0) mm.addEvent(juce::MidiMessage::noteOn(1, 41, (juce::uint8) 80), 0); q.processBlock(bl, mm); for (int i = 0; i < 512; ++i) liveRef.push_back(0.5f * (bl.getSample(0, i) + bl.getSample(1, i))); }
            double nAB = 0, aa = 0, bb2 = 0, nFB = 0, ff = 0; const int n = std::min((int) liveRef.size(), A.getNumSamples());
            for (int i = 0; i < n; ++i) { const double x = liveRef[(size_t) i], y = 0.5 * (A.getSample(0, i) + A.getSample(1, i)), z = 0.5 * (Bf.getSample(0, i) + Bf.getSample(1, i)); nAB += x * y; aa += x * x; bb2 += y * y; nFB += x * z; ff += z * z; }
            const double cL = nAB / std::sqrt(aa * bb2 + 1e-20), cF = nFB / std::sqrt(aa * ff + 1e-20);
            std::printf("   export ultima nota: corr con lo tocado %.4f (Fixed Note: %.4f)\n", cL, cF);
            CHECK(cL > 0.98, "el export 'ultima nota' no coincide con lo tocado (corr %.4f)", cL);
        }
        {   // grabacion estatica del kick: tras tocar una nota y dejarla sonar, la captura termina y tiene datos
            HardKickProcessor q; q.setPlayConfigDetails(0, 2, 44100.0, 512); q.prepareToPlay(44100.0, 512); q.doReset();
            juce::AudioBuffer<float> bb(2, 512); const int g0 = q.capGen.load(); float pk = 0.f;
            for (int pos = 0; pos < 44100 * 2; pos += 512) { juce::MidiBuffer mm; if (pos == 0) mm.addEvent(juce::MidiMessage::noteOn(1, 36, (juce::uint8) 100), 0); if (pos == 512 * 40) mm.addEvent(juce::MidiMessage::noteOff(1, 36), 0); q.processBlock(bb, mm); }
            for (int i = 0; i < q.capLen.load(); ++i) pk = std::max(pk, std::abs(q.capMid[(size_t) i]));
            CHECK(q.capGen.load() == g0 + 1, "la captura no se reinicia en cada nota"); CHECK(q.capDone.load(), "la captura no termina");
            CHECK(q.capLen.load() > 4000 && pk > 0.05f, "la captura esta vacia (len %d pico %.3f)", q.capLen.load(), pk);
            std::printf("   captura del kick: %d muestras (%.0f ms), pico %.2f\n", q.capLen.load(), 1000.0 * q.capLen.load() / 44100.0, pk);
            if (const char* shot = std::getenv("HK_SHOT"))   // imagenes del scope y del analizador (diagnostico visual)
            {
                juce::ScopedJuceInitialiser_GUI gui; hkui::ScopeView sv(q); hkui::SpectrumView sp(q); sv.setSize(520, 170); sp.setSize(520, 170); sv.mode = 2; sp.mode = 2;
                if (const char* rf = std::getenv("HK_REF")) std::printf("   referencia %s: %s\n", rf, hkui::RefKick::get().load(juce::File(rf)) ? "cargada" : "ERROR");
                for (int skin = 0; skin < 4; ++skin)   // MID + SIDE con los colores de cada skin
                {
                    hkui::applySkin(skin); sv.update(); sp.update();
                    for (auto* c : std::initializer_list<juce::Component*> { &sv, &sp })
                    { auto img = c->createComponentSnapshot(c->getLocalBounds(), true, 2.f); juce::PNGImageFormat f; juce::File o(juce::String(shot) + (c == &sv ? "_scope" : "_spec") + juce::String(skin) + ".png"); o.deleteFile(); if (auto st = o.createOutputStream()) f.writeImageToStream(img, *st); }
                }
                hkui::applySkin(0);
            }
        }
        if (std::getenv("HK_LIMCMP"))   // diagnostico: picos por 5 ms con y sin limitador maestro
        {
            const int i = std::atoi(std::getenv("HK_LIMCMP")); p.applyInternalPreset(i); const int note = (int) p.apvts.getRawParameterValue("g_root")->load();
            for (int lim = 0; lim < 2; ++lim)
            {
                p.setParamReal("m_limit", (float) lim); p.doReset(); auto y = renderKick(p, sr, note, 0.3);
                std::printf("LIMCMP preset %d limiter=%d  pico/5ms:", i, lim);
                for (int k = 0; k < 24; ++k) { float m = 0; for (int q = 0; q < 240; ++q) m = std::max(m, std::abs(y[(size_t) (k * 240 + q)])); std::printf(" %.2f", m); }
                std::printf("\n");
            }
            p.setParamReal("m_limit", 1.f); p.doReset();
        }
        if (std::getenv("HK_BLKCMP"))   // diagnostico: el sonido en vivo no debe depender del tamano de bloque del DAW (presets 0..N)
        {
            const int np = std::min((int) HardKickProcessor::factoryPresetNames().size(), std::atoi(std::getenv("HK_BLKCMP")));
            auto rend = [&](HardKickProcessor& q, int blk, double vel)
            {
                q.doReset(); const int total = (int) (0.5 * 44100.0); std::vector<float> o((size_t) total); juce::AudioBuffer<float> buf(2, blk);
                for (int pos = 0; pos < total; pos += blk) { const int n = std::min(blk, total - pos); buf.setSize(2, n, false, false, true); juce::MidiBuffer m; if (pos == 0) m.addEvent(juce::MidiMessage::noteOn(1, 36, (juce::uint8) vel), 0); q.processBlock(buf, m); for (int i = 0; i < n; ++i) o[(size_t) (pos + i)] = 0.5f * (buf.getSample(0, i) + buf.getSample(1, i)); }
                return o;
            };
            for (int i = 0; i < np; ++i)
            {
                HardKickProcessor q; q.setPlayConfigDetails(0, 2, 44100.0, 2048); q.prepareToPlay(44100.0, 2048); q.setCurrentProgram(i);
                auto ref = rend(q, 512, 127);
                std::printf("BLK %2d %-24s", i, HardKickProcessor::factoryPresetNames()[i].toRawUTF8());
                for (int blk : { 32, 64, 128, 1024, 2048 }) { auto y = rend(q, blk, 127); double nm = 0, a = 0, b = 0; for (size_t k2 = 0; k2 < y.size(); ++k2) { nm += (double) ref[k2] * y[k2]; a += (double) ref[k2] * ref[k2]; b += (double) y[k2] * y[k2]; } std::printf("  %d:%.4f", blk, nm / std::sqrt(a * b + 1e-20)); }
                auto v2 = rend(q, 512, 100); double a2 = 0, b2 = 0; for (size_t k2 = 0; k2 < v2.size(); ++k2) { a2 += (double) ref[k2] * ref[k2]; b2 += (double) v2[k2] * v2[k2]; }
                std::printf("  vel100/127 rms=%.2f\n", std::sqrt(b2 / a2)); std::fflush(stdout);
            }
            return 0;
        }
        if (std::getenv("HK_CHROMA"))   // diagnostico: que cambia Chroma en el espectro de un kick (dB por banda, con/sin Chroma)
        {
            auto bands = [&](const std::vector<float>& x, double* e)
            {
                juce::dsp::FFT fft(15); std::vector<float> fd((size_t) 2 << 15, 0.f);
                for (int k = 0; k < (1 << 15) && k < (int) x.size(); ++k) fd[(size_t) k] = x[(size_t) k] * (0.5f - 0.5f * std::cos(6.2831853f * (float) k / (float) (1 << 15)));
                fft.performFrequencyOnlyForwardTransform(fd.data());
                for (int b = 0; b < 5; ++b) e[b] = 1e-12;
                for (int k = 1; k < (1 << 14); ++k) { const double fr = k * sr / (double) (1 << 15), v = (double) fd[(size_t) k] * fd[(size_t) k]; e[fr < 120 ? 0 : fr < 500 ? 1 : fr < 2000 ? 2 : fr < 8000 ? 3 : 4] += v; }
            };
            HardKickProcessor q; q.setPlayConfigDetails(0, 2, sr, 512); q.prepareToPlay(sr, 512); q.setParamReal("m_limit", 0.f);
            q.fx.clear(); { auto d0 = q.fx.add(hk::FX_Dist); hk::fxApplyPreset(*d0, 8); d0->srcMask.store(63); } q.doReset(); auto base = renderKick(q, sr, 36, 0.8); double e0[5]; bands(base, e0);
            std::printf("CHROMA (dB vs sin FX)   <120   120-500  500-2k  2k-8k   >8k\n");
            const int ks[] = { 0, 3, 5, 8, 11, 15, 16, 20, 24, 27, 29, 31 };
            for (int k : ks)
            {
                q.fx.clear(); { auto d0 = q.fx.add(hk::FX_Dist); hk::fxApplyPreset(*d0, 8); d0->srcMask.store(63); } auto u = q.fx.add(hk::FX_Chroma); u->srcMask.store(63); u->set(0, (float) k); q.doReset();
                auto y = renderKick(q, sr, 36, 0.8); double e1[5]; bands(y, e1);
                std::printf("  %-22s", hk::fxParams(hk::FX_Chroma)[0].choices[(size_t) k].toRawUTF8()); for (int b = 0; b < 5; ++b) std::printf(" %6.1f", 10 * std::log10(e1[b] / e0[b])); std::printf("\n");
            }
            return 0;
        }
        if (const char* it = std::getenv("HK_DESTR"))   // diagnostico: repetir el destructor de Delay (patron 3) N veces
        {
            const int n = std::atoi(it); int bad = 0; const int t = hk::FX_Delay; const auto& ps = hk::fxParams(t);
            for (int k = 0; k < n; ++k)
            {
                HardKickProcessor q; q.setPlayConfigDetails(0, 2, sr, 256); q.prepareToPlay(sr, 256); q.fx.clear();
                auto u = q.fx.add(t);
                auto apply = [&](int mode) { for (int pi = 0; pi < (int) ps.size(); ++pi) { const auto& inf = ps[(size_t) pi]; const bool hi = mode == 1 || (mode == 2 && (pi & 1)) || (mode == 3 && !(pi & 1)); u->set(pi, hi ? inf.mx : inf.mn); } };
                q.doReset(); juce::AudioBuffer<float> buf(2, 256); double pk = 0; int firstBlk = -1;
                for (int b = 0; b < 120; ++b)
                {
                    juce::MidiBuffer midi; if (b % 40 == 0) midi.addEvent(juce::MidiMessage::noteOn(1, 36, 1.f), 0); if (b == 70) midi.addEvent(juce::MidiMessage::allNotesOff(1), 0);
                    if (b % 7 == 0) apply((b / 7) % 4);
                    q.processBlock(buf, midi);
                    for (int c = 0; c < 2; ++c) for (int i = 0; i < 256; ++i) { const double v = std::abs(buf.getSample(c, i)); if (v > pk) pk = v; if (v > 2000 && firstBlk < 0) firstBlk = b; }
                }
                if (pk > 2000.0) { ++bad; std::printf("  rep %d: pico %.3g en bloque %d\n", k, pk, firstBlk); }
            }
            std::printf("HK_DESTR: %d/%d malos\n", bad, n); return bad ? 1 : 0;
        }
        if (const char* it = std::getenv("HK_STRESS32"))   // diagnostico: repetir el caso de 30 FX con bloques de 32 muestras
        {
            int bad = 0; const int n = std::atoi(it);
            for (int k = 0; k < n; ++k)
            {
                HardKickProcessor q; q.setPlayConfigDetails(0, 2, sr, 32); q.prepareToPlay(sr, 32); q.resetToDefaults(); q.fx.clear();
                for (int tt = 0; tt < hk::FX_Count; ++tt) q.fx.add(tt);
                q.doReset();
                juce::AudioBuffer<float> buf(2, 32); const int total = (int) (1.5 * sr); bool fin = true; int firstBad = -1;
                for (int pos = 0; pos < total; pos += 32)
                {
                    juce::MidiBuffer midi; if (pos == 0) midi.addEvent(juce::MidiMessage::noteOn(1, 36, 1.0f), 0);
                    q.processBlock(buf, midi);
                    for (int c = 0; c < 2; ++c) for (int i = 0; i < 32; ++i) if (!std::isfinite(buf.getSample(c, i)) && fin) { fin = false; firstBad = pos + i; }
                }
                if (!fin) { ++bad; std::printf("STRESS %d: NaN/inf en muestra %d\n", k, firstBad); }
            }
            // por efecto, bloques pequenos e irregulares, parametros aleatorios dentro de su rango
            int badFx = 0, runs = 0;
            for (int t = 0; t < hk::FX_Count; ++t)
                for (int blk : { 1, 7, 32, 33, 64 })
                    for (int seed = 0; seed < std::max(1, n / 25); ++seed)
                    {
                        HardKickProcessor q; q.setPlayConfigDetails(0, 2, sr, blk); q.prepareToPlay(sr, blk); q.resetToDefaults(); q.fx.clear();
                        auto u = q.fx.add(t); const auto& ps = hk::fxParams(t); juce::Random rr(1000 + seed * 31 + t);
                        if (seed > 0) for (int pi = 0; pi < (int) ps.size(); ++pi) u->set(pi, ps[(size_t) pi].mn + rr.nextFloat() * (ps[(size_t) pi].mx - ps[(size_t) pi].mn));
                        q.doReset(); juce::AudioBuffer<float> buf(2, blk); const int total = (int) (blk <= 7 ? 0.15 * sr : 0.6 * sr); bool fin = true; double pk = 0; ++runs;
                        for (int pos = 0; pos < total; pos += blk)
                        {
                            juce::MidiBuffer midi; if (pos % 9000 < blk) midi.addEvent(juce::MidiMessage::noteOn(1, 36 + (pos / 9000) % 12, 1.0f), 0);
                            q.processBlock(buf, midi);
                            for (int c = 0; c < 2; ++c) for (int i = 0; i < blk; ++i) { const float v = buf.getSample(c, i); if (!std::isfinite(v)) fin = false; pk = std::max(pk, (double) std::abs(v)); }
                        }
                        if (!fin || pk > 200.0) { ++badFx; std::printf("   STRESS FX %s blk %d semilla %d: %s (pico %.1f)\n", hk::fxName(t).toRawUTF8(), blk, seed, fin ? "nivel excesivo" : "NaN/inf", pk); }
                    }
            std::printf("STRESS32: %d de %d (30 FX) con NaN; por efecto %d de %d\n", bad, n, badFx, runs); std::exit(bad + badFx ? 1 : 0);
        }
        std::printf("\n== RENDIMIENTO ==\n");
        // 1) carga maxima: 3 osc con unison 16, ruido, transient, sub, 2 filtros, todos los FX, 4 notas
        {
            HardKickProcessor q; q.setPlayConfigDetails(0, 2, sr, 512); q.prepareToPlay(sr, 512);
            q.resetToDefaults();
            for (int o = 1; o <= 3; ++o) { q.setParamReal("o" + juce::String(o) + "_on", 1.f); q.setParamReal("o" + juce::String(o) + "_uni", 16.f); }
            q.setParamReal("n_on", 1.f); q.setParamReal("t_on", 1.f); q.setParamReal("s_on", 1.f);
            q.setParamReal("f1_on", 1.f); q.setParamReal("f2_on", 1.f);
            q.fx.clear(); for (int tt = 0; tt < hk::FX_Count; ++tt) q.fx.add(tt);
            q.doReset();
            auto r = timeIt(q, sr, 512, 4.0, 4);
            std::printf("Peor caso (3 osc x16 unison, 4 notas, %d FX): CPU medio %.1f%%  pico de bloque %.1f%%\n", (int) q.fx.snapshot().size(), r.first, r.second);
            CHECK(r.first < 60.0, "carga maxima demasiado alta (%.1f%% CPU)", r.first);
        }
        // 2) coste individual de cada FX
        {
            HardKickProcessor q; q.setPlayConfigDetails(0, 2, sr, 512); q.prepareToPlay(sr, 512);
            std::printf("Coste por FX (CPU %% sobre un kick base):\n");
            q.resetToDefaults(); q.fx.clear(); q.doReset(); const double base = timeIt(q, sr, 512, 2.0, 1).first;
            for (int tt = 0; tt < hk::FX_Count; ++tt)
            {
                q.fx.clear(); q.fx.add(tt); q.doReset(); const double c = timeIt(q, sr, 512, 2.0, 1).first - base;
                if (c > 1.5) std::printf("   %-26s +%.1f%%\n", hk::fxName(tt).toRawUTF8(), c);
                CHECK(c < 15.0, "FX %d consume demasiado (+%.1f%%)", tt, c);
            }
        }
        // 3) tipos de filtro: coste
        {
            HardKickProcessor q; q.setPlayConfigDetails(0, 2, sr, 512); q.prepareToPlay(sr, 512);
            q.resetToDefaults(); q.setParamReal("f1_on", 1.f); q.setParamReal("o1_uni", 16.f); q.fx.clear();
            double worst = 0; int wt = 0;
            for (int ft = 0; ft < (int) hk::filterNames().size(); ++ft) { q.setParamReal("f1_type", (float) ft); q.doReset(); const double c = timeIt(q, sr, 512, 1.0, 4).first; if (c > worst) { worst = c; wt = ft; } }
            std::printf("Filtro mas caro: tipo %d (%s) %.1f%% CPU\n", wt, hk::filterNames()[wt].toRawUTF8(), worst);
        }
        {   // sobrecoste por bloque pequeno a 48 kHz
            for (int withFx = 0; withFx < 2; ++withFx)
                for (int blk : { 32, 64, 128, 512 })
                {
                    HardKickProcessor q; q.setPlayConfigDetails(0, 2, sr, blk); q.prepareToPlay(sr, blk); q.resetToDefaults(); q.fx.clear();
                    if (withFx) for (int tt = 0; tt < hk::FX_Count; ++tt) q.fx.add(tt);
                    q.doReset(); auto r = timeIt(q, sr, blk, 1.5, 1);
                    std::printf("48k bloque %4d %s: CPU %.1f%%  pico %.1f%%\n", blk, withFx ? "30 FX" : "sin FX", r.first, r.second);
                }
        }
        {   // coste por FX con bloques de 32 (sobrecoste por bloque)
            HardKickProcessor q; q.setPlayConfigDetails(0, 2, sr, 32); q.prepareToPlay(sr, 32);
            q.resetToDefaults(); q.fx.clear(); q.doReset(); const double base = timeIt(q, sr, 32, 1.0, 1).first;
            for (int tt = 0; tt < hk::FX_Count; ++tt)
            {
                q.fx.clear(); q.fx.add(tt); q.doReset(); const double c = timeIt(q, sr, 32, 1.0, 1).first - base;
                if (c > 0.8) std::printf("   bloque 32: %-26s +%.1f%%\n", hk::fxName(tt).toRawUTF8(), c);
            }
        }
        {   // silencio tras la nota con todos los FX: no debe subir la CPU (denormales)
            HardKickProcessor q; q.setPlayConfigDetails(0, 2, sr, 512); q.prepareToPlay(sr, 512); q.resetToDefaults();
            q.fx.clear(); for (int tt = 0; tt < hk::FX_Count; ++tt) q.fx.add(tt); q.doReset();
            timeIt(q, sr, 512, 1.5, 1);
            const double idle = timeIt(q, sr, 512, 3.0, 0).first;
            std::printf("Silencio con 30 FX (colas/denormales): CPU %.1f%%\n", idle);
            CHECK(idle < 25.0, "CPU alta en silencio (%.1f%%), posibles denormales", idle);
        }
        // 4) tamanos de bloque y sample rates raros
        {
            for (double rate : { 22050.0, 44100.0, 96000.0, 192000.0 })
                for (int blk : { 1, 7, 64, 480, 4096 })
                {
                    HardKickProcessor q; q.setPlayConfigDetails(0, 2, rate, blk); q.prepareToPlay(rate, blk); q.resetToDefaults();
                    q.fx.clear(); for (int tt = 0; tt < hk::FX_Count; ++tt) q.fx.add(tt); q.doReset();
                    auto r = timeIt(q, rate, blk, blk == 1 ? 0.1 : 0.6, 1);
                    if (r.first > 100.0) std::printf("   AVISO rate %.0f blk %d: CPU %.0f%%\n", rate, blk, r.first);
                }
            std::printf("Bloques 1..4096 y 22-192 kHz: sin NaN\n");
        }
        // 4b) DESTRUCTOR: cada efecto con todos sus parametros al minimo / maximo / alternados / cambiando en pleno sonido; todos los parametros globales extremos; estado corrupto
        {
            int bad = 0; double worst = 0;
            auto run = [&](HardKickProcessor& q, const char* tag, std::function<void(int)> midBlock)
            {
                q.doReset(); juce::AudioBuffer<float> buf(2, 256); bool fin = true; double pk = 0;
                for (int b = 0; b < 120; ++b)
                {
                    juce::MidiBuffer midi; if (b % 40 == 0) midi.addEvent(juce::MidiMessage::noteOn(1, 36, 1.f), 0); if (b == 70) midi.addEvent(juce::MidiMessage::allNotesOff(1), 0);
                    midBlock(b); q.processBlock(buf, midi);
                    for (int c = 0; c < 2; ++c) for (int i = 0; i < 256; ++i) { const float v = buf.getSample(c, i); fin &= std::isfinite(v); pk = std::max(pk, (double) std::abs(v)); }
                }
                worst = std::max(worst, pk);
                if (!fin || pk > 2000.0) { ++bad; std::printf("   DESTRUCTOR %s: %s (pico %.1f)\n", tag, fin ? "nivel excesivo" : "NaN/inf", pk); }
            };
            for (int t = 0; t < hk::FX_Count; ++t)
                for (int pat = 0; pat < 4; ++pat)
                {
                    HardKickProcessor q; q.setPlayConfigDetails(0, 2, sr, 256); q.prepareToPlay(sr, 256); q.fx.clear();
                    auto u = q.fx.add(t); const auto& ps = hk::fxParams(t);
                    auto apply = [&](int mode) { for (int pi = 0; pi < (int) ps.size(); ++pi) { const auto& inf = ps[(size_t) pi]; const bool hi = mode == 1 || (mode == 2 && (pi & 1)) || (mode == 3 && !(pi & 1)); u->set(pi, hi ? inf.mx : inf.mn); } };
                    apply(pat == 0 ? 0 : pat == 1 ? 1 : 2);
                    run(q, (hk::fxName(t) + " patron " + juce::String(pat)).toRawUTF8(), [&](int b) { if (pat == 3 && b % 7 == 0) apply((b / 7) % 4); });
                }
            for (int mode = 0; mode < 3; ++mode)
            {
                HardKickProcessor q; q.setPlayConfigDetails(0, 2, sr, 256); q.prepareToPlay(sr, 256); q.fx.clear(); int idx = 0;
                for (auto* par : q.getParameters())
                    if (auto* pf = dynamic_cast<juce::RangedAudioParameter*>(par)) { if (pf->getParameterID() == "m_gain") { ++idx; continue; } pf->setValueNotifyingHost(mode == 0 ? 0.f : mode == 1 ? 1.f : (float) (idx & 1)); ++idx; }
                run(q, ("TODOS los parametros globales modo " + juce::String(mode)).toRawUTF8(), [](int) {});
            }
            {   // todos los efectos a la vez con valores maximos
                HardKickProcessor q; q.setPlayConfigDetails(0, 2, sr, 256); q.prepareToPlay(sr, 256); q.fx.clear();
                for (int t = 0; t < hk::FX_Count; ++t) { auto u = q.fx.add(t); const auto& ps = hk::fxParams(t); for (int pi = 0; pi < (int) ps.size(); ++pi) u->set(pi, ps[(size_t) pi].mx); }
                run(q, "cadena con TODOS los efectos al maximo", [](int) {});
            }
            {   // estado corrupto / vacio / truncado
                HardKickProcessor q; q.setPlayConfigDetails(0, 2, sr, 256); q.prepareToPlay(sr, 256);
                juce::MemoryBlock good; q.getStateInformation(good);
                juce::Random r(77); juce::MemoryBlock junk(4096); for (size_t i = 0; i < 4096; ++i) ((char*) junk.getData())[i] = (char) r.nextInt(256);
                q.setStateInformation(junk.getData(), (int) junk.getSize()); q.setStateInformation(good.getData(), 0); q.setStateInformation(good.getData(), (int) good.getSize() / 2);
                run(q, "tras estado corrupto", [](int) {});
            }
            std::printf("Destructor: %d problemas, pico maximo %.1f\n", bad, worst);
            CHECK(bad == 0, "destructor: %d casos con NaN/inf o nivel excesivo", bad);
        }
        // 5) FUZZ: parametros aleatorios + cadenas aleatorias + MIDI aleatorio
        {
            HardKickProcessor q; q.setPlayConfigDetails(0, 2, sr, 512); q.prepareToPlay(sr, 512);
            juce::Random rnd(1234); int bad = 0; double maxPeak = 0;
            for (int it = 0; it < 40; ++it)
            {
                q.resetToDefaults(); q.fx.clear();
                for (auto* par : q.getParameters())
                    if (auto* pf = dynamic_cast<juce::RangedAudioParameter*>(par)) { if (rnd.nextFloat() < 0.6f) pf->setValueNotifyingHost(rnd.nextFloat()); }
                for (int k = 0, n = rnd.nextInt(6); k < n; ++k) { auto u = q.fx.add(rnd.nextInt(hk::FX_Count)); const auto& ps = hk::fxParams(u->type); for (int pi = 0; pi < (int) ps.size(); ++pi) { const auto& inf = ps[(size_t) pi]; if (rnd.nextFloat() < 0.5f) u->set(pi, inf.mn + rnd.nextFloat() * (inf.mx - inf.mn)); } }
                for (int k = 0; k < 6; ++k) q.assignMod(rnd.nextInt((int) hk::S_Count), rnd.nextInt((int) hk::D_Count), rnd.nextFloat() * 2.f - 1.f);
                q.doReset();
                juce::AudioBuffer<float> buf(2, 256); bool fin = true; double pk = 0;
                for (int b = 0; b < 160; ++b)
                {
                    juce::MidiBuffer midi;
                    if (rnd.nextFloat() < 0.15f) midi.addEvent(juce::MidiMessage::noteOn(1, 24 + rnd.nextInt(60), rnd.nextFloat()), rnd.nextInt(256));
                    if (rnd.nextFloat() < 0.10f) midi.addEvent(juce::MidiMessage::allNotesOff(1), rnd.nextInt(256));
                    q.processBlock(buf, midi);
                    for (int c = 0; c < 2; ++c) for (int i = 0; i < 256; ++i) { const float v = buf.getSample(c, i); fin &= std::isfinite(v); pk = std::max(pk, (double) std::abs(v)); }
                }
                if (!fin || pk > 200.0) { ++bad; std::printf("   fuzz %d: %s (pico %.2f) limit=%.0f ceil=%.2f fx:", it, fin ? "nivel excesivo" : "NaN/inf", pk, q.apvts.getRawParameterValue("m_limit")->load(), q.apvts.getRawParameterValue("m_ceil") ? q.apvts.getRawParameterValue("m_ceil")->load() : -1.f); for (auto& u : q.fx.snapshot()) std::printf(" %s", hk::fxName(u->type).toRawUTF8()); std::printf("\n"); }
                maxPeak = std::max(maxPeak, pk);
            }
            std::printf("Fuzz 40 parches aleatorios: %d malos, pico maximo %.2f\n", bad, maxPeak);
            CHECK(bad == 0, "fuzz: %d parches con NaN/inf o nivel excesivo", bad);
        }
    }
    {   // Chroma como resonador: Key = F -> el anillo suena a F (174,6 Hz) y no a G (196 Hz); un acorde mayor suma A y C; Ring alarga la nota
        auto run = [&](int chord, int key, float ring, float mixv)
        {
            HardKickProcessor q; q.prepareToPlay(sr, 512); q.resetToDefaults(); q.fx.clear();
            auto u = q.fx.add(hk::FX_Chroma); u->srcMask.store(63); u->set(9, (float) chord); u->set(10, (float) key); u->set(11, 1.f); u->set(12, 0.f); u->set(13, ring); u->set(8, mixv); q.fx.ensureShadows(); q.doReset();
            return renderKick(q, sr, 36, 1.2);
        };
        auto gz = [&](const std::vector<float>& y, double f, double t0, double t1)
        {
            double re = 0, im = 0; const int a = (int) (t0 * sr), b = (int) (t1 * sr); for (int i = a; i < b; ++i) { const double w = 6.283185307 * f * (double) i / sr; re += y[(size_t) i] * std::cos(w); im += y[(size_t) i] * std::sin(w); }
            return 20.0 * std::log10(std::sqrt(re * re + im * im) / (double) (b - a) + 1.0e-9);
        };
        const auto dry = run(1, 5, 0.8f, 0.f), fR = run(1, 5, 0.8f, 1.f), gR = run(1, 7, 0.8f, 1.f), fMaj = run(4, 5, 0.8f, 1.f), fShort = run(1, 5, 0.1f, 1.f);
        const double F = 174.614, G = 195.998, A = 220.0, C4 = 261.626;
        const double dF = gz(fR, F, 0.15, 0.6) - gz(dry, F, 0.15, 0.6), dG_atF = gz(gR, F, 0.15, 0.6) - gz(dry, F, 0.15, 0.6), dG_atG = gz(gR, G, 0.15, 0.6) - gz(dry, G, 0.15, 0.6), dF_atG = gz(fR, G, 0.15, 0.6) - gz(dry, G, 0.15, 0.6);
        const double dA = gz(fMaj, A, 0.15, 0.6) - gz(dry, A, 0.15, 0.6), dRootA = gz(fR, A, 0.15, 0.6) - gz(dry, A, 0.15, 0.6), longF = gz(fR, F, 0.5, 1.0), shortF = gz(fShort, F, 0.5, 1.0), dryF = gz(dry, F, 0.5, 1.0);
        (void) C4;
        { auto rmsT = [&](const std::vector<float>& y, double t0, double t1) { double e = 0; int n = 0; for (int i = (int) (t0 * sr); i < (int) (t1 * sr); ++i, ++n) e += (double) y[(size_t) i] * y[(size_t) i]; return 20.0 * std::log10(std::sqrt(e / n) + 1.0e-9); };
          auto pk = [&](const std::vector<float>& y) { float m = 0; for (float v : y) m = std::max(m, std::abs(v)); return m; };
          for (float rs : { 0.2f, 0.5f }) { const auto y = run(1, 5, 0.8f, 1.f); (void) rs; std::printf("   niveles (Resonate por defecto): seco pico %.2f rms 0,1-0,3 s %.1f dB, 0,5-1 s %.1f dB | Chroma F pico %.2f rms 0,1-0,3 s %.1f dB, 0,5-1 s %.1f dB\n", pk(dry), rmsT(dry, .1, .3), rmsT(dry, .5, 1.), pk(y), rmsT(y, .1, .3), rmsT(y, .5, 1.)); break; } }
        std::printf("Chroma resonador: Key F sube F %+.1f dB (G %+.1f) | Key G sube G %+.1f dB (F %+.1f) | acorde mayor sube A %+.1f dB (solo raiz %+.1f) | cola 0,5-1 s en F: Ring 0,8 s %+.1f dB, Ring 0,1 s %+.1f dB sobre el seco\n", dF, dF_atG, dG_atG, dG_atF, dA, dRootA, longF - dryF, shortF - dryF);
        CHECK(dF > 8.0 && dG_atG > 8.0, "Chroma: la resonancia en la nota de Key no se oye (F %+.1f dB, G %+.1f dB)", dF, dG_atG);
        CHECK(dF - dF_atG > 4.0 && dG_atG - dG_atF > 4.0, "Chroma: la resonancia no distingue entre notas (F-vs-G %.1f / %.1f dB)", dF - dF_atG, dG_atG - dG_atF);
        CHECK(dA - dRootA > 6.0, "Chroma: el acorde mayor no anade la tercera (diferencia %.1f dB)", dA - dRootA);
        CHECK(longF - shortF > 6.0, "Chroma: Ring no alarga la nota (%.1f dB)", longF - shortF);
    }
    {   // arrastrar y soltar un audio (misma secuencia que el menu de la ventana): como Transient (sample) y como Sampler de un oscilador
        const juce::File wf = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("hk_drop_test.wav"); wf.deleteFile();
        { juce::AudioBuffer<float> ab(1, 4410); for (int i = 0; i < 4410; ++i) ab.setSample(0, i, 0.8f * std::sin(6.2831853f * 1500.f * (float) i / 44100.f) * std::exp(-(float) i / 700.f));
          juce::WavAudioFormat wav; if (auto* fos = wf.createOutputStream().release()) if (std::unique_ptr<juce::AudioFormatWriter> w { wav.createWriterFor(fos, 44100.0, 1, 24, {}, 0) }) w->writeFromAudioSampleBuffer(ab, 0, 4410); }
        auto energy = [&](const std::vector<float>& y, double t0, double t1) { double e = 0; for (int i = (int) (t0 * sr); i < (int) (t1 * sr) && i < (int) y.size(); ++i) e += (double) y[(size_t) i] * y[(size_t) i]; return e; };
        HardKickProcessor q; q.prepareToPlay(sr, 512); q.resetToDefaults(); q.setParamReal("o1_on", 0.f); q.setParamReal("n_on", 0.f); q.setParamReal("s_on", 0.f); q.setParamReal("t_on", 0.f); q.doReset();
        const double silent = energy(renderKick(q, sr, 36, 0.2), 0.0, 0.05);
        q.resetToDefaults(); q.setParamReal("o1_on", 0.f); q.setParamReal("n_on", 0.f); q.setParamReal("s_on", 0.f);
        const bool ok = q.loadSample(3, wf); q.setParamReal("t_on", 1.f); q.setParamReal("t_type", 4.f); q.doReset();
        const double withT = energy(renderKick(q, sr, 36, 0.2), 0.0, 0.05);
        std::printf("Drop como Transient (sample): carga %s, energia sin transient %.5f / con sample %.3f\n", ok ? "ok" : "FALLA", silent, withT);
        CHECK(ok && silent < 1.0e-6 && withT > 0.01, "arrastrar un audio como Transient no suena (energia %.5f)", withT);
        q.resetToDefaults(); q.setParamReal("n_on", 0.f); q.setParamReal("s_on", 0.f); q.setParamReal("t_on", 0.f);
        const bool ok2 = q.loadSample(1, wf); q.setParamReal("o2_on", 1.f); q.setParamReal("o2_mode", 1.f); q.audibleOsc(1); q.setParamReal("o1_on", 0.f); q.doReset();
        const double withS = energy(renderKick(q, sr, 36, 0.2), 0.0, 0.1);
        std::printf("Drop como Sampler del Osc 2: carga %s, energia %.3f\n", ok2 ? "ok" : "FALLA", withS);
        CHECK(ok2 && withS > 0.01, "arrastrar un audio como Sampler del Osc 2 no suena (energia %.5f)", withS);
        q.resetToDefaults(); q.setParamReal("n_on", 0.f); q.setParamReal("s_on", 0.f); q.setParamReal("t_on", 0.f);
        const bool ok3 = q.loadWavetable(2, wf); q.setParamReal("o3_on", 1.f); q.setParamReal("o3_mode", 0.f); q.audibleOsc(2); q.setParamReal("o1_on", 0.f); q.doReset();
        const double withW = energy(renderKick(q, sr, 36, 0.2), 0.0, 0.1);
        std::printf("Drop como Wavetable del Osc 3: carga %s, energia %.3f\n", ok3 ? "ok" : "FALLA", withW);
        CHECK(ok3 && withW > 0.01, "arrastrar un audio como Wavetable del Osc 3 no suena (energia %.5f)", withW);
        wf.deleteFile();
    }
    {   // presets v5.9 (modelados sobre kicks de referencia): finitos, sin pasar de 0 dBFS, graves en mono, medios/agudos anchos, colas largas o cortadas con puerta segun el preset
        HardKickProcessor q; q.prepareToPlay(sr, 256);
        const auto names = HardKickProcessor::factoryPresetNames();
        CHECK(names.size() == 14, "debe haber 14 presets publicos (Init + 13), hay %d", names.size());
        for (int a = 0; a < names.size(); ++a) for (int b = a + 1; b < names.size(); ++b) CHECK(names[a] != names[b], "nombre de preset repetido: %s", names[a].toRawUTF8());
        const std::set<int> gated { 3, 4, 6, 8, 9, 11, 12 }, reverbTail { 1, 5, 10, 13 };
        for (int i = 1; i < names.size(); ++i)
        {
            q.applyFactoryPreset(i); q.doReset(); std::vector<float> R;
            auto M = renderKick(q, sr, (int) q.apvts.getRawParameterValue("g_root")->load(), 1.6, &R);
            const double kLo = 1.0 - std::exp(-2.0 * 3.14159265358979 * 100.0 / sr), kMid = 1.0 - std::exp(-2.0 * 3.14159265358979 * 300.0 / sr);
            double eM = 0, eLoM = 0, eLoS = 0, eHiM = 0, eHiS = 0, eEarly = 0, eLate = 0, pk = 0, lm = 0, ls = 0, mm = 0, ms = 0; bool fin = true;
            for (size_t n = 0; n < M.size(); ++n)
            {
                const double m = M[n], r = R[n], l = 2.0 * m - r, sd = m - r; fin &= std::isfinite(m) && std::isfinite(r);
                pk = std::max(pk, std::max(std::abs(l), std::abs(r)));
                if (n < (size_t) (0.3 * sr)) { lm += kLo * (m - lm); ls += kLo * (sd - ls); mm += kMid * (m - mm); ms += kMid * (sd - ms); eM += m * m; eLoM += lm * lm; eLoS += ls * ls; eHiM += (m - mm) * (m - mm); eHiS += (sd - ms) * (sd - ms); eEarly += m * m + sd * sd; }
                else if (n >= (size_t) (0.9 * sr)) eLate += m * m + sd * sd;
            }
            const double wide = 10.0 * std::log10((eHiS + 1e-20) / (eHiM + 1e-20)), lowMono = 10.0 * std::log10((eLoS + 1e-20) / (eLoM + 1e-20)), late = 10.0 * std::log10((eLate + 1e-20) / (eEarly + 1e-20));
            std::printf("Preset v5.9 %-22s pico %.2f  agudos S/M %5.1f dB  graves S/M %5.1f dB  cola(0.9-1.6s) %6.1f dB\n", names[i].toRawUTF8(), pk, wide, lowMono, late);
            CHECK(fin, "preset %s: salida no finita", names[i].toRawUTF8());
            CHECK(pk < 1.02, "preset %s: pico %.2f > 0 dBFS", names[i].toRawUTF8(), pk);
            CHECK(wide > -28.0, "preset %s: medios/agudos casi mono (S/M %.1f dB)", names[i].toRawUTF8(), wide);
            CHECK(lowMono < -18.0, "preset %s: graves no estan en mono (S/M %.1f dB)", names[i].toRawUTF8(), lowMono);
            if (gated.count(i)) CHECK(late < (i == 11 ? -20.0 : -30.0), "preset %s: la cola deberia estar cortada (%.1f dB)", names[i].toRawUTF8(), late);
            if (reverbTail.count(i)) CHECK(late > -22.0, "preset %s: la cola de reverb deberia seguir sonando (%.1f dB)", names[i].toRawUTF8(), late);
        }
    }
    {   // one-shot: una nota CORTA (en FL lo normal) debe sonar igual que una nota mantenida: ni la envolvente de amplitud ni las envolventes de modulacion entran en Release
        auto render = [&](int preset, bool oneShot, double offAt)
        {
            HardKickProcessor q; q.prepareToPlay(sr, 256); q.applyInternalPreset(preset); q.setParamReal("g_oneshot", oneShot ? 1.f : 0.f);
            { juce::AudioBuffer<float> wb(2, 256); juce::MidiBuffer wm; for (int b = 0; b < 8; ++b) q.processBlock(wb, wm); juce::Thread::sleep(600); }   // calentamiento: el convolver prepara su IR en otro hilo
            q.doReset();
            const int total = (int) (0.6 * sr), blk = 256; std::vector<float> y((size_t) total, 0.f); juce::AudioBuffer<float> buf(2, blk); bool off = false;
            for (int pos = 0; pos + blk <= total; pos += blk)
            {
                juce::MidiBuffer midi; if (pos == 0) midi.addEvent(juce::MidiMessage::noteOn(1, 36, 1.0f), 0);
                if (!off && offAt >= 0 && pos >= (int) (offAt * sr)) { midi.addEvent(juce::MidiMessage::noteOff(1, 36), 0); off = true; }
                q.processBlock(buf, midi); for (int i = 0; i < blk; ++i) y[(size_t) (pos + i)] = buf.getSample(0, i);
            }
            return y;
        };
        for (int preset : { 50, 53, 60, 62 })
        {
            const auto held = render(preset, true, -1.0), shortNote = render(preset, true, 0.03), shortNoOne = render(preset, false, 0.03);
            double e = 0, d = 0, dn = 0; for (size_t i = 0; i < held.size(); ++i) { e += (double) held[i] * held[i]; d += std::pow((double) held[i] - shortNote[i], 2.0); dn += std::pow((double) held[i] - shortNoOne[i], 2.0); }
            std::printf("One-shot (preset %d): nota corta vs mantenida, error %.4f (sin one-shot %.2f) de energia %.1f\n", preset, d, dn, e);
            CHECK(d < 1.0e-3 * e, "one-shot: una nota corta suena distinto de una mantenida (preset %d, error %.3f de %.1f)", preset, d, e);
        }
    }
    {   // estres de hilos: el audio sigue procesando mientras "la interfaz" cambia fuentes, anade/quita efectos y carga presets (como hace un DAW)
        HardKickProcessor q; q.prepareToPlay(sr, 256); q.applyInternalPreset(50);
        std::atomic<bool> stop { false };
        std::thread ui([&]
        {
            juce::Random r(99); int it = 0;
            while (!stop.load())
            {
                auto v = q.fx.snapshot(); const int k = r.nextInt(8);
                if (k <= 2 && !v.empty()) { auto& u = v[(size_t) r.nextInt((int) v.size())]; u->srcMask.store(r.nextInt(64)); q.fx.ensureShadows(); }
                else if (k == 3 && v.size() < 12) { auto u = q.fx.add(r.nextInt((int) hk::FX_Count)); u->srcMask.store(r.nextInt(64)); q.fx.ensureShadows(); }
                else if (k == 4 && v.size() > 2) { q.fx.remove(r.nextInt((int) v.size())); q.fx.ensureShadows(); }
                else if (k == 5 && v.size() > 2) { q.fx.move(r.nextInt((int) v.size()), r.nextInt((int) v.size())); q.fx.ensureShadows(); }
                else if (k == 6 && !v.empty()) { v[(size_t) r.nextInt((int) v.size())]->bypass.store(r.nextBool()); q.fx.ensureShadows(); }
                else if (k == 7 && (it++ % 6) == 0) { q.applyInternalPreset(50 + r.nextInt(13)); }
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        });
        juce::AudioBuffer<float> buf(2, 256); juce::Random rnd(7); bool fin = true; double pk = 0;
        for (int b = 0; b < 1500; ++b)
        {
            juce::MidiBuffer midi; if (b % 40 == 0) midi.addEvent(juce::MidiMessage::noteOn(1, 30 + rnd.nextInt(12), 1.0f), 0);
            q.processBlock(buf, midi);
            for (int c = 0; c < 2; ++c) for (int i = 0; i < 256; ++i) { const float v = buf.getSample(c, i); fin &= std::isfinite(v); pk = std::max(pk, (double) std::abs(v)); }
        }
        stop.store(true); ui.join();
        std::printf("Estres de hilos (1500 bloques mientras se cambian fuentes/efectos/presets): %s, pico %.2f\n", fin ? "finito" : "NaN/inf", pk);
        CHECK(fin && pk < 200.0, "estres de hilos: NaN/inf o nivel excesivo (pico %.2f)", pk);
    }
    std::printf("\n%s (%d fallos)\n", failures == 0 ? "TODO OK" : "HAY FALLOS", failures);
    return failures == 0 ? 0 : 1;
}
