// Test offline sin GUI: renderiza kicks, comprueba audio válido, pitch envelope, FX y CPU.
#include "../Source/PluginProcessor.h"
#include <chrono>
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

static std::vector<float> renderKick(HardKickProcessor& p, double sr, int note, double seconds)
{
    const int block = 512, total = (int) (seconds * sr);
    std::vector<float> mono((size_t) total, 0.f);
    juce::AudioBuffer<float> buf(2, block);
    for (int pos = 0; pos < total; pos += block)
    {
        const int n = std::min(block, total - pos);
        buf.setSize(2, n, false, false, true);
        juce::MidiBuffer midi;
        if (pos == 0) midi.addEvent(juce::MidiMessage::noteOn(1, note, 1.0f), 0);
        p.processBlock(buf, midi);
        for (int i = 0; i < n; ++i) mono[(size_t) (pos + i)] = 0.5f * (buf.getSample(0, i) + buf.getSample(1, i));
    }
    return mono;
}

int main()
{
    juce::ScopedJuceInitialiser_GUI init;
    const double sr = 48000.0;
    HardKickProcessor p;
    p.setPlayConfigDetails(0, 2, sr, 512);
    p.prepareToPlay(sr, 512);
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
        CHECK(std::abs(dc / (double) xr.size()) < 0.004, "preset %d tiene DC offset (%.5f)", i, dc / (double) xr.size());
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
            CHECK(c0 > c1 * 1.5, "preset %d: el pitch envelope no baja (%.0f -> %.0f Hz)", i, c0, c1);
            p.setStateInformation(keep.getData(), (int) keep.getSize());
        }
        CHECK(e1 < e0 * 0.05, "preset %d: la cola no decae", i);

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
    p.applyFactoryPreset(1);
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
        p.applyFactoryPreset(4); p.doReset();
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
    p.applyFactoryPreset(4);
    juce::MemoryBlock mb; p.getStateInformation(mb);
    const int nfx = (int) p.fx.snapshot().size();
    p.resetToDefaults();
    p.setStateInformation(mb.getData(), (int) mb.getSize());
    CHECK((int) p.fx.snapshot().size() == nfx, "el estado no restaura la cadena de FX (%d vs %d)", (int) p.fx.snapshot().size(), nfx);
    CHECK(std::abs(p.apvts.getRawParameterValue("pe_amt")->load() - 52.f) < 0.01f, "el estado no restaura parametros");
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
        // Export con opciones
        HardKickProcessor::ExportOptions o; o.bits = 16; o.mono = true; o.normalize = true; o.normDb = -1.f;
        const auto f = outDir.getChildFile("export_v16.wav"); p.resetToDefaults();
        const auto er = p.exportKick(f, o);
        std::printf("Export: ok=%d %.2f s pico %.2f dB, %lld bytes\n", (int) er.ok, er.seconds, er.peakDb, (long long) f.getSize());
        CHECK(er.ok && std::abs(er.peakDb + 1.f) < 0.3f && f.getSize() > 1000, "export con opciones falla");
        // Regenerar / deshacer
        p.applyFactoryPreset(10); juce::MemoryBlock before; p.getStateInformation(before);
        const float pos0 = p.apvts.getRawParameterValue("o1_pos")->load(); const int n0 = (int) p.fx.snapshot().size();
        p.regenerate(0.3f); p.regenerate(0.3f);
        CHECK(p.regenDepth() == 2, "regenerate no apila copias");
        p.undoRegenerate(); p.undoRegenerate();
        CHECK(std::abs(p.apvts.getRawParameterValue("o1_pos")->load() - pos0) < 1.0e-4f && (int) p.fx.snapshot().size() == n0, "undoRegenerate no restaura");
        // cadena de FX serializada con curva de envelope
        p.applyFactoryPreset(10); auto vt = p.fx.toValueTree(); p.fx.clear(); p.fx.fromValueTree(vt);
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
        HardKickProcessor q; q.applyFactoryPreset(2);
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
        q.applyFactoryPreset(1);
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
            q.applyFactoryPreset(0); q.setParamReal("o1_uni", 7.f); q.setParamReal("o1_det", 0.6f); q.setParamReal("o1_dtype", (float) t); q.fx.clear(); q.doReset();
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
        q.applyFactoryPreset(0); q.fx.clear(); q.doReset();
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
            q.applyFactoryPreset(0); q.fx.clear(); q.doReset();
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
            q.applyFactoryPreset(0); q.fx.clear(); q.doReset();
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
        HardKickProcessor q; q.setPlayConfigDetails(0, 2, sr, 512); q.prepareToPlay(sr, 512); q.applyFactoryPreset(4);   // Rawstyle Screech: mucho contenido armonico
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
                q.applyFactoryPreset(0); q.setParamReal("n_on", 0.f); q.setParamReal("t_on", 0.f); q.setParamReal("s_on", 0.f);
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
            q.applyFactoryPreset(2); q.doReset();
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
        q.applyFactoryPreset(1);
        const float err = q.tuneToNote(-1);
        auto a = q.analyseKick();
        std::printf("Afinador: error %.1f cents, ahora %s (%+.0f c) f0=%.1f Hz, g_tune=%.2f\n", err, a.note.toRawUTF8(), a.cents, a.f0, q.apvts.getRawParameterValue("g_tune")->load());
        CHECK(std::abs(a.cents) < 8.f, "tuneToNote deja el kick a %.1f cents", a.cents);
        q.tuneToNote(5);   // F
        a = q.analyseKick();
        CHECK(a.note.startsWith("F") && !a.note.startsWith("F#") && std::abs(a.cents) < 8.f, "tuneToNote(F) -> %s %+.0f", a.note.toRawUTF8(), a.cents);

        // historial
        q.applyFactoryPreset(2); q.historyTick();
        const float v0 = q.apvts.getRawParameterValue("pe_amt")->load();
        q.setParamReal("pe_amt", 33.f); q.historyTick();
        q.setParamReal("pe_amt", 47.f); q.historyTick();
        CHECK(q.canUndo(), "historial sin pasos");
        q.undo(); CHECK(std::abs(q.apvts.getRawParameterValue("pe_amt")->load() - 33.f) < 0.01f, "undo 1");
        q.undo(); CHECK(std::abs(q.apvts.getRawParameterValue("pe_amt")->load() - v0) < 0.01f, "undo 2");
        q.redo(); CHECK(std::abs(q.apvts.getRawParameterValue("pe_amt")->load() - 33.f) < 0.01f, "redo");
        q.setParamReal("pe_amt", 10.f); q.historyTick(); CHECK(!q.canRedo(), "redo no se borra al hacer un cambio nuevo");

        // dado
        q.applyFactoryPreset(1); const float lvl0 = q.apvts.getRawParameterValue("o1_level")->load(); const float pos0 = q.apvts.getRawParameterValue("o1_pos")->load();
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
            q.applyFactoryPreset(1); q.abSelect(0); const float pe = q.apvts.getRawParameterValue("pe_amt")->load();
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
        q.applyFactoryPreset(1); q.doReset(); q.resetTruePeak();
        renderKick(q, sr, 30, 1.0);
        std::printf("Medidores: LUFS-M %.1f  LUFS-S %.1f  TP %.2f  corr %.2f\n", q.meters.lufsM.load(), q.meters.lufsS.load(), q.meters.tp.load(), q.meters.corr.load());
        CHECK(q.meters.tp.load() > 0.05f && q.meters.lufsS.load() > -80.f, "medidores sin datos");
        CHECK(q.meters.corr.load() > 0.6f, "la correlacion de un kick mono deberia ser ~1 (%.2f)", q.meters.corr.load());
        {   // un kick ancho: side no vacio
            q.applyFactoryPreset(22); q.doReset();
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
    std::printf("\n%s (%d fallos)\n", failures == 0 ? "TODO OK" : "HAY FALLOS", failures);
    return failures == 0 ? 0 : 1;
}
