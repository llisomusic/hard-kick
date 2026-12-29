#include <deque>
#include <string>
#include "FxChain.h"
#include "../DSP/TailShaper.h"
#include <juce_dsp/juce_dsp.h>

namespace hk
{
// ====================================================================== tablas de parámetros
namespace
{
FxParamInfo F(const char* n, float mn, float mx, float d, float c = -1.0e9f, const char* unit = "")
{ FxParamInfo i; i.name = n; i.mn = mn; i.mx = mx; i.def = d; i.centre = c; i.unit = unit; return i; }
FxParamInfo C(const char* n, const juce::StringArray& ch, int d)
{ FxParamInfo i; i.name = n; i.mn = 0; i.mx = (float) (ch.size() - 1); i.def = (float) d; i.kind = 1; i.choices = ch; return i; }
FxParamInfo T(const char* n, bool d)
{ FxParamInfo i; i.name = n; i.mn = 0; i.mx = 1; i.def = d ? 1.f : 0.f; i.kind = 2; return i; }

const juce::StringArray osNames { "Off", "2x", "4x", "8x" };
const juce::StringArray eqTypes { "Bell", "Low Shelf", "High Shelf", "High Pass", "Low Pass", "Notch", "Band", "High Pass 24", "Low Pass 24", "High Pass 48", "Low Pass 48" };

const juce::StringArray& chromaNames()
{
    static const juce::StringArray s {
        "Dark - Charcoal", "Dark - Ember", "Dark - Ink", "Dark - Mahogany", "Dark - Midnight", "Dark - Obsidian", "Dark - Smoke", "Dark - Storm",
        "Light - Cloud", "Light - Dawn", "Light - Frost", "Light - Ivory", "Light - Pale Gold", "Light - Pearl", "Light - Sand", "Light - Sky",
        "Soft - Honey", "Soft - Lavender", "Soft - Lilac", "Soft - Mint", "Soft - Peach", "Soft - Powder", "Soft - Rose", "Soft - Sage",
        "Vivid - Crimson", "Vivid - Cyan", "Vivid - Electric Blue", "Vivid - Magenta", "Vivid - Neon Green", "Vivid - Orange", "Vivid - Scarlet", "Vivid - Violet" };
    return s;
}

std::vector<FxParamInfo> buildInfo(int type)
{
    std::vector<FxParamInfo> v;
    switch (type)
    {
        case FX_Dist:
            v = { C("Mode", { "Soft (tanh)", "Hard Clip", "Wavefold", "Tube", "Sine", "Bitcrush", "Asym Tanh", "Diode", "Half-Wave Rect", "Full-Wave Rect", "Chebyshev 3", "Chebyshev 5", "Sine Fold", "Parabolic", "Tape (2nd)", "Asym Clip", "Foldback", "Arctan", "Algebraic", "Hyperbolic", "Triangle Fold", "Exp Soft", "Zero Square", "Soft Square", "X-Shaper", "X-Shaper (Asym)", "Sine Shaper", "Stomp Box", "Tape Stage" }, 0), F("Drive", 0, 48, 12, -1e9f, "dB"),
                  F("Bias", -1, 1, 0), F("Tone", 500, 20000, 20000, 3000, "Hz"), F("Output", -24, 12, 0, -1e9f, "dB"),
                  F("Mix", 0, 1, 1), C("Oversample", osNames, 2), F("Asymmetry", -1, 1, 0) }; break;
        case FX_Clip:
            v = { F("Drive", 0, 36, 6, -1e9f, "dB"), F("Ceiling", -24, 0, -0.5f, -1e9f, "dB"), F("Softness", 0, 1, 0.3f),
                  C("Oversample", osNames, 2), F("Mix", 0, 1, 1), T("Hard Ceiling", true) }; break;
        case FX_Comp:
            v = { F("Threshold", -60, 0, -18, -1e9f, "dB"), F("Ratio", 1, 20, 4, 4), F("Attack", 0.05f, 200, 10, 10, "ms"),
                  F("Release", 5, 1000, 120, 100, "ms"), F("Knee", 0, 24, 6, -1e9f, "dB"), F("Makeup", 0, 24, 0, -1e9f, "dB"),
                  F("Mix", 0, 1, 1), C("Detect", { "Peak", "RMS" }, 0),
                  C("Type", { "Clean", "FET (punchy)", "Opto (smooth)", "Vari-Mu (vintage)" }, 0), F("SC High-pass", 20, 500, 20, 100, "Hz"),
                  C("Mode", { "Compressor", "OTT multiband" }, 0) };
            for (auto p : buildInfo(FX_OTT)) { p.name = "OTT " + p.name; v.push_back(p); }   // indices 11..23 = parametros del modo OTT
            break;
        case FX_OTT:
            v = { F("Depth", 0, 1, 1), F("Time", 0, 1, 0.5f), F("In", -12, 12, 0, -1e9f, "dB"), F("Out", -12, 12, 0, -1e9f, "dB"),
                  F("Low", -12, 12, 0, -1e9f, "dB"), F("Mid", -12, 12, 0, -1e9f, "dB"), F("High", -12, 12, 0, -1e9f, "dB"),
                  F("Xover Lo", 40, 800, 120, 120, "Hz"), F("Xover Hi", 400, 8000, 2500, 2500, "Hz"), F("Mix", 0, 1, 1),
                  C("Mode", { "Classic", "Soft", "Hard", "Upward only", "Downward only" }, 0), F("Upward", 0, 2, 1), F("Downward", 0, 2, 1),
                  C("Stereo", { "Stereo (L/R)", "Mid / Side" }, 0), F("Side Low", -18, 18, 0, -1e9f, "dB"), F("Side Mid", -18, 18, 0, -1e9f, "dB"), F("Side High", -18, 18, 0, -1e9f, "dB") }; break;
        case FX_Reverb:
            v = { F("Size", 0, 1, 0.5f), F("Damp", 0, 1, 0.5f), F("Width", 0, 1, 1), F("Mix", 0, 1, 0.25f),
                  F("Pre-delay", 0, 200, 0, 50, "ms"), F("Low Cut", 20, 2000, 100, 300, "Hz"), F("High Cut", 1000, 20000, 12000, 6000, "Hz"),
                  C("Type", { "Hall", "Room", "Plate", "Cathedral", "Bright", "Freeze", "Spring", "Chamber", "Ambience", "Dark Hall", "Shimmer (octave up)", "Infinite" }, 0),
                  C("Mode", { "Classic", "Punch (gated)" }, 0), F("Gate Len", 20, 1000, 180, 150, "ms"), F("Gate Rel", 2, 500, 40, 50, "ms"),
                  F("Duck", 0, 1, 0.3f), F("Trigger", -60, 0, -30, -1e9f, "dB") }; break;
        case FX_Punch:
            v = { F("Size", 0, 1, 0.35f), F("Damp", 0, 1, 0.5f), F("Gate Len", 20, 1000, 180, 150, "ms"), F("Gate Rel", 2, 500, 40, 50, "ms"),
                  F("Pre-delay", 0, 50, 0, -1e9f, "ms"), F("Low Cut", 20, 1000, 150, 200, "Hz"), F("High Cut", 1000, 20000, 9000, 5000, "Hz"),
                  F("Mix", 0, 1, 0.35f), F("Duck", 0, 1, 0.3f), F("Width", 0, 1, 1), F("Trigger", -60, 0, -30, -1e9f, "dB") }; break;
        case FX_Delay:
            v = { F("Time", 1, 2000, 250, 300, "ms"), T("Sync", false), C("Division", divNames(), 6), F("Feedback", 0, 0.95f, 0.35f),
                  F("Mix", 0, 1, 0.25f), T("Ping-Pong", true), F("Low Cut", 20, 2000, 100, 300, "Hz"), F("High Cut", 500, 20000, 8000, 4000, "Hz"),
                  C("Type", { "Digital", "Tape", "Dark", "Dual (L/R offset)", "Multi-tap", "Analog (BBD)", "Lo-Fi", "Reverse", "Diffuse", "Triplet taps" }, 0), F("Wobble", 0, 1, 0.3f) }; break;
        case FX_Chorus:
            v = { F("Rate", 0.05f, 10, 0.6f, 1), F("Depth", 0, 1, 0.5f), F("Delay", 5, 30, 12, -1e9f, "ms"), F("Feedback", -0.95f, 0.95f, 0),
                  F("Mix", 0, 1, 0.5f), F("Stereo", 0, 1, 0.5f) }; break;
        case FX_Flanger:
            v = { F("Rate", 0.05f, 10, 0.25f, 1), F("Depth", 0, 1, 0.6f), F("Delay", 0.3f, 8, 2, -1e9f, "ms"), F("Feedback", -0.95f, 0.95f, 0.5f),
                  F("Mix", 0, 1, 0.5f), F("Stereo", 0, 1, 0.5f) }; break;
        case FX_Phaser:
            v = { F("Rate", 0.05f, 10, 0.4f, 1), F("Depth", 0, 1, 0.6f), F("Centre", 100, 8000, 1000, 800, "Hz"), F("Feedback", -0.95f, 0.95f, 0.4f), F("Mix", 0, 1, 0.5f) }; break;
        case FX_Filter:
            v = { C("Type", filterNames(), FT_LP24), F("Cutoff", 20, 20000, 1000, 1000, "Hz"), F("Res", 0, 1, 0.15f), F("Drive", 0, 1, 0), F("Mix", 0, 1, 1) }; break;
        case FX_EQ:
            {
                static const float fr[8] = { 40, 100, 250, 600, 1500, 4000, 9000, 16000 };
                static const int ty[8] = { 1, 0, 0, 0, 0, 0, 0, 2 };
                for (int b = 0; b < kEqBands; ++b)
                {
                    const juce::String n = "B" + juce::String(b + 1) + " ";
                    v.push_back(T((n + "On").toRawUTF8(), true));
                    v.push_back(C((n + "Type").toRawUTF8(), eqTypes, ty[b]));
                    v.push_back(F((n + "Freq").toRawUTF8(), 20, 20000, fr[b], 1000, "Hz"));
                    v.push_back(F((n + "Gain").toRawUTF8(), -24, 24, 0, -1e9f, "dB"));
                    v.push_back(F((n + "Q").toRawUTF8(), 0.1f, 18, ty[b] == 0 ? 1.f : 0.71f, 1));
                    v.push_back(C((n + "Mode").toRawUTF8(), { "Stereo", "Mid", "Side" }, 0));
                }
                v.push_back(F("Output", -24, 24, 0, -1e9f, "dB"));
                v.push_back(T("Analyzer", true));
                v.push_back(F("Mix", 0, 1, 1));
            }
            break;
        case FX_Util:
            v = { F("Gain", -60, 24, 0, -12, "dB"), F("Pan", -1, 1, 0), F("Width", 0, 2, 1), F("Mid", -24, 24, 0, -1e9f, "dB"), F("Side", -24, 24, 0, -1e9f, "dB"),
                  F("Mono Below", 0, 500, 0, 120, "Hz"), T("Invert L", false), T("Invert R", false), T("Swap L/R", false), T("Mono", false), F("Mix", 0, 1, 1) }; break;
        case FX_Conv:
            v = { F("Mix", 0, 1, 0.3f), F("Pre-delay", 0, 200, 0, 50, "ms"),
                  C("IR", { "Hall", "Dark Hall", "Bright Plate", "Cathedral", "Custom file", "Kick Tail - Euphoric", "Kick Tail - Raw", "Kick Tail - Harmonic", "Kick Tail - Old School", "Kick Tail - Reverse Swell" }, 0),
                  F("Length", 0.3f, 10.f, 3.f, 3.f, "s"), F("Damp", 0, 1, 0.5f), F("Low Cut", 20, 2000, 100, 300, "Hz"),
                  F("High Cut", 1000, 20000, 14000, 6000, "Hz"), F("Width", 0, 1, 1) }; break;
        case FX_Shaper:
            v = { F("Attack", -12, 12, 0, -1e9f, "dB"), F("Sustain", -12, 12, 0, -1e9f, "dB"), F("Speed", 0, 1, 0.5f),
                  F("Output", -12, 12, 0, -1e9f, "dB"), F("Mix", 0, 1, 1) }; break;
        case FX_Gate:
            v = { F("Threshold", -80, 0, -40, -1e9f, "dB"), F("Attack", 0.05f, 50, 1, 5, "ms"), F("Hold", 0, 500, 50, 80, "ms"),
                  F("Release", 5, 2000, 150, 200, "ms"), F("Range", -80, 0, -80, -1e9f, "dB"), F("Mix", 0, 1, 1) }; break;
        case FX_Limiter:
            v = { F("Gain", 0, 24, 0, -1e9f, "dB"), F("Ceiling", -12, 0, -0.3f, -1e9f, "dB"), F("Release", 5, 1000, 80, 100, "ms"), F("Mix", 0, 1, 1) }; break;
        case FX_Trem:
            v = { F("Rate", 0.1f, 30, 4, 4, "Hz"), T("Sync", false), C("Division", divNames(), 6), F("Depth", 0, 1, 0.5f),
                  C("Shape", { "Sine", "Triangle", "Square", "Saw" }, 0), C("Mode", { "Tremolo", "Auto-Pan" }, 0), F("Mix", 0, 1, 1) }; break;
        case FX_MS:
            v = { F("Mid Gain", -24, 12, 0, -1e9f, "dB"), F("Side Gain", -24, 12, 0, -1e9f, "dB"), F("Width", 0, 2, 1),
                  F("Mid Low Cut", 20, 500, 20, 100, "Hz"), F("Side Low Cut", 20, 1000, 20, 150, "Hz"), F("Side High Cut", 1000, 20000, 20000, 8000, "Hz"),
                  C("Solo", { "Off", "Mid only", "Side only" }, 0), F("Mix", 0, 1, 1) }; break;
        case FX_Ring:
            v = { F("Freq", 20, 8000, 200, 400, "Hz"), C("Shape", { "Sine", "Square", "Saw" }, 0), F("Mix", 0, 1, 0.5f), F("Drive", 0, 1, 0) }; break;
        case FX_Hyper:
            v = { F("Rate", 0.05f, 8, 0.6f, 1), F("Detune", 0, 1, 0.45f), F("Unison", 2, 8, 4), F("Hyper Mix", 0, 1, 0.5f),
                  F("Dimension", 0, 1, 0.5f), F("Stereo", 0, 1, 0.8f), F("Mix", 0, 1, 1) }; break;
        case FX_Decim:
            v = { F("Rate", 500, 48000, 6000, 8000, "Hz"), F("Bits", 1, 16, 10), F("Jitter", 0, 1, 0), F("Mix", 0, 1, 1) }; break;
        case FX_MbDist:
            v = { F("Xover Lo", 40, 400, 150, 150, "Hz"), F("Xover Hi", 800, 8000, 2500, 2500, "Hz"),
                  F("Low Drive", 0, 36, 0, -1e9f, "dB"), F("Mid Drive", 0, 36, 12, -1e9f, "dB"), F("High Drive", 0, 36, 6, -1e9f, "dB"),
                  F("Low Level", -24, 12, 0, -1e9f, "dB"), F("Mid Level", -24, 12, 0, -1e9f, "dB"), F("High Level", -24, 12, 0, -1e9f, "dB"),
                  C("Type", { "Soft (tanh)", "Hard clip", "Fold", "Tube (asym)" }, 0), F("Output", -24, 12, 0, -1e9f, "dB"), F("Mix", 0, 1, 1) }; break;
        case FX_Pitch:
            v = { F("Semitones", -24, 24, 0), F("Fine", -100, 100, 0, -1e9f, "ct"), F("Dive", -24, 24, 0), F("Dive Time", 5, 1000, 120, 150, "ms"),
                  F("Window", 10, 120, 20, 40, "ms"), F("Mix", 0, 1, 1) }; break;
        case FX_Formant:
            v = { F("Vowel", 0, 4, 0), F("Shift", -12, 12, 0, -1e9f, "st"), F("Resonance", 0.5f, 12, 4, 4), F("Drive", 0, 1, 0.2f),
                  F("Output", -12, 12, 0, -1e9f, "dB"), F("Mix", 0, 1, 1) }; break;
        case FX_Sat:
            v = { C("Type", { "Tube", "Tape", "Transistor", "Diode", "Triode", "Pentode", "Op-Amp", "Transformer", "Tape Hi-Fi", "Overdrive", "Fuzz", "Rectifier", "Sine Fold", "Soft Cubic" }, 0), F("Drive", 0, 36, 9, -1e9f, "dB"), F("Bias", -1, 1, 0),
                  F("Tone", 500, 20000, 20000, 3000, "Hz"), F("Output", -24, 12, 0, -1e9f, "dB"), F("Mix", 0, 1, 1) }; break;
        case FX_Crush:
            v = { F("Bits", 1, 16, 6), F("Downsample", 1, 64, 3, 8), F("Dither", 0, 1, 0), F("Drive", 0, 24, 0, -1e9f, "dB"),
                  F("Post LP", 500, 20000, 20000, 3000, "Hz"), F("Mix", 0, 1, 1) }; break;
        case FX_Duck:
            v = { F("Depth", 0, 1, 0.8f), F("Delay", 0, 200, 0, 50, "ms"), F("Attack", 0.5f, 200, 5, 20, "ms"), F("Hold", 0, 500, 20, 60, "ms"),
                  F("Release", 5, 1500, 250, 250, "ms"), F("Curve", -1, 1, 0.3f) }; break;
        case FX_Chroma:
            v = { C("Palette", chromaNames(), 0), F("Hue", 0, 360, 0, -1e9f, "deg"), F("Saturation", 0, 1, 0.7f), F("Luminance", -1, 1, 0),
                  F("Depth", 0, 1, 0.8f), F("Space", 0, 1, 0.2f), F("Resonate", 0, 1, 0.2f), F("Output", -12, 12, 0, -1e9f, "dB"), F("Mix", 0, 1, 1),
                  C("Chord", { "Free (Hue)", "Root", "Octaves", "Power (5th)", "Major", "Minor", "Sus2", "Sus4", "Major 7", "Minor 7", "Dominant 7", "Diminished", "Augmented", "Minor 9" }, 1),
                  C("Key", { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }, 0), F("Octave", -1, 4, 1, 1), T("Follow Note", false), F("Ring", 0.05f, 4.f, 0.8f, 0.8f, "s") }; break;
        case FX_Layer:
        {
            // Distorsion por capas (estilo "Logic Dist"): hasta 4 etapas de distorsion en serie o en paralelo, cada una con su tipo, drive, color, tono y nivel
            const juce::StringArray tys = { "Overdrive", "Distortion", "Clip", "Fuzz", "Tube", "Bitcrusher", "Ring Mod", "Wavefold" };
            v = { C("Routing", { "Serial (layers feed each other)", "Parallel (layers summed)" }, 0), F("Mix", 0, 1, 1), F("Output", -24, 12, 0, -1e9f, "dB") };
            for (int l = 0; l < 4; ++l)
            {
                const juce::String n = "L" + juce::String(l + 1) + " ";
                v.push_back(T((n + "On").toRawUTF8(), l < 2));
                v.push_back(C((n + "Type").toRawUTF8(), tys, l == 0 ? 0 : l == 1 ? 2 : l == 2 ? 1 : 4));
                v.push_back(F((n + "Drive").toRawUTF8(), 0, 1, l == 0 ? 0.25f : l == 1 ? 0.2f : 0.3f));   // por defecto suave: sin subir el volumen ni llenar de armonicos
                v.push_back(F((n + "Color").toRawUTF8(), 0, 1, 0.3f));
                v.push_back(F((n + "Tone").toRawUTF8(), 200, 20000, 20000, 3000, "Hz"));
                v.push_back(F((n + "Level").toRawUTF8(), -24, 12, 0, -1e9f, "dB"));
                v.push_back(F((n + "Mix").toRawUTF8(), 0, 1, 1));
            }
            break;
        }
        case FX_Disperser:
            v = { F("Frequency", 20, 12000, 800, 800, "Hz"), F("Pinch", -1, 1, 0.3f), F("Stages", 1, 64, 16), F("Feedback", 0, 0.85f, 0), F("Output", -12, 12, 0, -1e9f, "dB"), F("Mix", 0, 1, 1) }; break;
        case FX_Tail:
            // la cola del kick evoluciona con el tiempo desde la nota (curvas en TailShaper.h): redondeo, hueco de la fundamental, tono de medios, brillo y grano
            v = { F("Start", 0.05f, 1.5f, 0.3f, 0.4f, "s"), F("Length", 0.05f, 1.5f, 0.4f, 0.4f, "s"), F("Round", 0, 1, 0.5f), F("Fundamental Dip", 0, 30, 8, 12, "dB"),
                  F("Mid Tone", 0, 18, 6, -1e9f, "dB"), F("Mid Tone Freq", 150, 1500, 450, 450, "Hz"), F("Brightness", 0, 12, 3, -1e9f, "dB"), F("Grain", 0, 1, 0.25f), F("Mix", 0, 1, 1) }; break;
        case FX_Widen:
            v = { F("Split", 80, 2000, 250, 300, "Hz"), F("Low Width", 0, 1.5f, 0), F("High Width", 0, 2, 1.3f), F("Output", -12, 12, 0, -1e9f, "dB"), F("Mix", 0, 1, 1) }; break;
        default: break;
    }
    return v;
}
} // namespace

const juce::String& fxName(int type)
{
    static const juce::String n[] = { "Distortion", "Clipper", "Compressor", "OTT Multiband", "Reverb", "Reverb Punch", "Delay", "Chorus", "Flanger", "Phaser", "Filter", "EQ", "Utility", "Convolver", "Transient Shaper", "Decimator", "Gate", "Limiter", "Tremolo / Auto-Pan", "Ring Mod", "Mid/Side", "Hyper / Dimension", "Multiband Distortion", "Pitch Shifter", "Formant Filter", "Saturator", "Bitcrusher", "Ducker (Sidechain)", "Stereo Widener", "Chroma (Colour)", "Layered Distortion (Logic Dist)", "Disperser (Phase Smear)", "Tail Shaper (evolving tail)" };
    return n[juce::jlimit(0, (int) FX_Count - 1, type)];
}

int fxOttToCompIndex(int i) { return 11 + juce::jlimit(0, 12, i); }
int fxPunchToReverbIndex(int i) { static const int map[11] = { 0, 1, 9, 10, 4, 5, 6, 3, 11, 2, 12 }; return map[juce::jlimit(0, 10, i)]; }

const char* fxCategory(int type)
{
    switch (type)
    {
        // "" = entrada directa del menu (sin submenu)
        case FX_Dist: case FX_Sat: case FX_Chroma: case FX_Layer: case FX_Tail: case FX_EQ: case FX_Conv: case FX_Delay: case FX_Reverb: case FX_Punch: return "";
        case FX_Clip: case FX_Decim: case FX_Crush: case FX_MbDist: return "Lo-Fi / Waveshaping";
                case FX_Comp: case FX_Gate: case FX_Limiter: case FX_OTT: case FX_Shaper: case FX_Duck: return "Dynamics";
        case FX_Filter: case FX_Formant: return "Filters";
        case FX_Chorus: case FX_Flanger: case FX_Phaser: case FX_Ring: case FX_Trem: case FX_Pitch: case FX_Disperser: return "Modulation / Pitch";
        default: return "Stereo / Utility";
    }
}

const std::vector<FxParamInfo>& fxParams(int type)
{
    static std::vector<FxParamInfo> all[FX_Count];
    static bool init = false;
    if (!init) { for (int i = 0; i < FX_Count; ++i) all[i] = buildInfo(i); init = true; }
    return all[juce::jlimit(0, (int) FX_Count - 1, type)];
}

void FxUnit::set(int i, float v) noexcept
{
    if (i < 0 || i >= kFxParams) return;
    const auto& ps = fxParams(type);
    if (i < (int) ps.size())
    {
        const auto& inf = ps[(size_t) i];
        if (!std::isfinite(v)) v = inf.def;
        v = juce::jlimit(inf.mn, inf.mx, v);
    }
    else if (!std::isfinite(v)) v = 0.f;
    p[i].store(v, std::memory_order_relaxed);
}

void FxUnit::setDefaults()
{
    const auto& info = fxParams(type);
    for (size_t i = 0; i < info.size() && i < (size_t) kFxParams; ++i) set((int) i, info[i].def);
}

// ====================================================================== Utility
void UtilityCore::prepare(double s) { sr = (float) s; reset(); }
void UtilityCore::reset() { smInit = false; gSm = dbToGain(gainDb); mb1.reset(); mb2.reset(); lastMb = -1.f; }

void UtilityCore::process(float* L, float* R, int n)
{
    const float gT = gainDb <= -59.9f ? 0.f : dbToGain(gainDb);
    const float pa = (juce::jlimit(-1.f, 1.f, pan) + 1.f) * 0.7853982f;
    const float plT = std::cos(pa) * 1.41421356f, prT = std::sin(pa) * 1.41421356f;
    const float mgT = dbToGain(midDb), sgT = dbToGain(sideDb);
    if (!smInit) { plS = plT; prS = prT; mgS = mgT; sgS = sgT; wS = width; smInit = true; }
    const bool mbOn = monoBelow > 1.f;
    if (mbOn && monoBelow != lastMb) { const auto c = BiquadCoef::make(3, sr, monoBelow, 0, 0.70710678); mb1.c = c; mb2.c = c; lastMb = monoBelow; }
    const float sm = 1.f - std::exp(-1.f / (0.004f * sr));
    for (int i = 0; i < n; ++i)
    {
        gSm += (gT - gSm) * sm; plS += (plT - plS) * sm; prS += (prT - prS) * sm; mgS += (mgT - mgS) * sm; sgS += (sgT - sgS) * sm; wS += (width - wS) * sm;
        const float pl = plS, pr = prS, mg = mgS, sg = sgS;
        float l = L[i], r = R[i];
        if (swap) std::swap(l, r);
        if (invL) l = -l;
        if (invR) r = -r;
        float m = 0.5f * (l + r), s = 0.5f * (l - r);
        if (mono) s = 0.f;
        if (mbOn) s = mb2.process(mb1.process(s));   // quita del lado todo lo que hay por debajo de la frecuencia (pendiente 24 dB/oct)
        m *= mg; s *= sg * wS;
        l = (m + s) * gSm * pl; r = (m - s) * gSm * pr;
        L[i] = l; R[i] = r;
    }
}

// ====================================================================== unidades
namespace
{
inline float lerpf(float a, float b, float t) noexcept { return a + (b - a) * t; }

// ---------------------------------------------------------------- distorsión y clipper
class DistUnit : public FxUnit
{
public:
    explicit DistUnit(int t) : FxUnit(t) {}

    void prepare(double sampleRate, int maxBlock) override
    {
        sr = (float) sampleRate;
        for (int i = 0; i < 3; ++i)
        {
            os[i] = std::make_unique<juce::dsp::Oversampling<float>>(2, (size_t) (i + 1), juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, false);
            os[i]->initProcessing((size_t) maxBlock);
        }
        dry[0].assign((size_t) maxBlock, 0.f); dry[1].assign((size_t) maxBlock, 0.f);
        reset();
    }
    void reset() override { for (auto& o : os) if (o) o->reset(); lp[0] = lp[1] = 0.f; dcX[0] = dcX[1] = dcY[0] = dcY[1] = 0.f; }

    static inline float shape(int mode, float x) noexcept
    {
        switch (mode)
        {
            case 1: return std::max(-1.f, std::min(1.f, x));
            case 2: return std::asin(std::sin(x)) * 0.63661977f;
            case 3: return x >= 0.f ? 1.f - std::exp(-x) : -(1.f - std::exp(x * 0.8f)) * 1.25f;
            case 4: return std::sin(std::max(-1.5707963f, std::min(1.5707963f, x)));
            case 6: return x >= 0.f ? fastTanh(x) : 0.6f * fastTanh(x * 0.6f);
            case 7: return x >= 0.f ? 1.f - std::exp(-x) : -(1.f - std::exp(x * 4.f)) * 0.15f;
            case 8: return fastTanh(x > 0.f ? x : 0.f) * 1.3f;
            case 9: return fastTanh(std::abs(x));
            case 10: { const float y = std::max(-1.f, std::min(1.f, x)); return 4.f * y * y * y - 3.f * y; }
            case 11: { const float y = std::max(-1.f, std::min(1.f, x)), y2 = y * y; return y * (16.f * y2 * y2 - 20.f * y2 + 5.f); }
            case 12: return std::sin(x);
            case 13: { const float y = std::max(-1.f, std::min(1.f, x)); return 1.5f * y - 0.5f * y * y * y; }
            case 14: { const float t = fastTanh(x); return t + 0.25f * t * t - 0.125f; }
            case 15: return std::max(-0.5f, std::min(1.f, x));
            case 16: { if (x < 0.f) return -fastTanh(-x * 0.9f) * 1.05f;                                // Foldback: pliega solo el semiciclo positivo, el negativo se redondea (armonicos pares)
                       float y = x; for (int k = 0; k < 6 && y > 1.f; ++k) y = (y > 1.f ? 2.f - y : -2.f - y); return y; }
            case 17: return 0.63661977f * std::atan(x * 1.5707963f);
            case 18: return x / std::sqrt(1.f + x * x);
            case 19: return x / (1.f + std::abs(x));
            case 20: { const float u = x * 0.25f + 0.25f; const float fr = u - std::floor(u); return 1.f - 2.f * std::abs(2.f * fr - 1.f); }
            case 21: return x >= 0.f ? 1.f - std::exp(-x * 0.7f) : -(1.f - std::exp(x * 1.6f)) * 0.8f;
            case 22: { const float ax = std::abs(x); const float y = 1.04f * ax / (ax + 0.04f); return x >= 0.f ? y : -y; } // Zero-Square: casi cuadrada desde el cruce por cero
            case 23: return fastTanh(x * 6.f);
            case 24: return fastTanh(x + 0.35f * std::sin(3.f * x));
            case 25: return x >= 0.f ? fastTanh(x + 0.35f * std::sin(3.f * x)) : fastTanh(x * 0.7f + 0.25f * std::sin(2.f * x));
            case 26: return std::sin(x * 1.5707963f);
            case 27: return fastTanh(x * 2.f + 0.25f) - fastTanh(0.25f);
            case 28: { const float t = fastTanh(x * 0.9f); return 1.12f * (t - 0.07f * t * t * t) + 0.05f * x / (1.f + x * x); }
            default: return fastTanh(x);
        }
    }

    void process(float* L, float* R, int n, const FxContext&) override
    {
        const bool clip = type == FX_Clip;
        const int osIdx = juce::jlimit(0, 3, (int) std::lround(get(clip ? 3 : 6)));
        const float mix = get(clip ? 4 : 5);
        std::copy(L, L + n, dry[0].begin()); std::copy(R, R + n, dry[1].begin());

        float* ch[2] = { L, R };
        juce::dsp::AudioBlock<float> blk(ch, 2, (size_t) n);

        const int mode = clip ? 0 : (int) std::lround(get(0));
        const float drive = dbToGain(get(clip ? 0 : 1));
        const float bias = clip ? 0.f : get(2);
        const float ceil = clip ? dbToGain(get(1)) : 1.f;
        const float soft = clip ? get(2) : 0.f;
        const float outG = clip ? 1.f : dbToGain(get(4));
        const float crushLv = std::exp2(juce::jlimit(1.f, 8.f, 8.5f - get(1) * 0.3f));   // 12 dB (por defecto) = ~5 bits; mas drive = menos bits
        const float bOff = (mode != 5 && !clip) ? shape(mode, bias) : 0.f;
        const float asym = clip ? 0.f : juce::jlimit(-0.95f, 0.95f, get(7));
        const bool needDc = !clip && (asym != 0.f || bias != 0.f || mode == 3 || mode == 6 || mode == 7 || mode == 8 || mode == 9 || mode == 14 || mode == 15 || mode == 16 || mode == 21 || mode == 25 || mode == 27);

        auto run = [&](float* d, int cnt)
        {
            for (int i = 0; i < cnt; ++i)
            {
                const float x = d[i];
                float y;
                if (clip) { const float xs = x * drive / ceil; y = ceil * lerpf(std::max(-1.f, std::min(1.f, xs)), fastTanh(xs), soft); }
                else if (mode == 5) y = std::round(juce::jlimit(-1.f, 1.f, x) * crushLv) / crushLv;
                else { float xd = x * drive + bias; if (asym != 0.f) xd *= (xd >= 0.f ? 1.f + asym : 1.f - asym); y = shape(mode, xd) - bOff; }
                d[i] = y;
            }
        };

        if (osIdx == 0 || os[osIdx - 1] == nullptr)
        {
            run(L, n); run(R, n);
        }
        else
        {
            auto up = os[osIdx - 1]->processSamplesUp(blk);
            for (size_t c = 0; c < up.getNumChannels(); ++c) run(up.getChannelPointer(c), (int) up.getNumSamples());
            os[osIdx - 1]->processSamplesDown(blk);
        }

        if (clip && get(5) > 0.5f) // techo real: recorta el sobrepico del filtro de bajada del oversampling
            for (int i = 0; i < n; ++i) { L[i] = std::max(-ceil, std::min(ceil, L[i])); R[i] = std::max(-ceil, std::min(ceil, R[i])); }

        if (!clip)
        {
            const float tone = get(3);
            const float a = tone >= 19900.f ? 1.f : 1.f - std::exp(-6.2831853f * tone / sr);
            for (int i = 0; i < n; ++i)
            {
                lp[0] += a * (L[i] - lp[0]); lp[1] += a * (R[i] - lp[1]);
                float a0 = lp[0], a1 = lp[1];
                if (needDc) { const float y0 = a0 - dcX[0] + 0.9994f * dcY[0], y1 = a1 - dcX[1] + 0.9994f * dcY[1]; dcX[0] = a0; dcX[1] = a1; dcY[0] = y0; dcY[1] = y1; a0 = y0; a1 = y1; }
                L[i] = a0 * outG; R[i] = a1 * outG;
            }
        }
        if (mix < 0.999f)
            for (int i = 0; i < n; ++i) { L[i] = lerpf(dry[0][(size_t) i], L[i], mix); R[i] = lerpf(dry[1][(size_t) i], R[i], mix); }
    }

private:
    float sr = 44100.f, lp[2] {}, dcX[2] {}, dcY[2] {};
    std::unique_ptr<juce::dsp::Oversampling<float>> os[3];
    std::vector<float> dry[2];
};

// ---------------------------------------------------------------- compresor
std::shared_ptr<FxUnit> makeOttUnit();
class CompUnit : public FxUnit
{
public:
    explicit CompUnit(int t) : FxUnit(t) { ott = makeOttUnit(); }
    void prepare(double s, int mb) override { sr = (float) s; ott->prepare(s, mb); reset(); }
    void reset() override { ott->reset(); envDb = -90.f; grDb = 0.f; rms = 0.f; scLp[0] = scLp[1] = 0.f; }
    void process(float* L, float* R, int n, const FxContext& cx) override
    {
        if (get(10) > 0.5f)   // modo OTT multibanda: se delega en la unidad OTT
        {
            for (int i = 0; i < 17; ++i) ott->set(i, get(11 + i));
            ott->process(L, R, n, cx);
            return;
        }
        const int ctype = (int) std::lround(get(8));
        const float thr = get(0), makeup = dbToGain(get(5)), mix = get(6);
        float ratio = std::max(1.f, get(1)), knee = get(4), atkMs = std::max(0.05f, get(2)), relMs = std::max(1.f, get(3));
        if (ctype == 1) { ratio *= 1.5f; knee = 0.f; atkMs *= 0.5f; }
        else if (ctype == 2) { knee = std::max(knee, 12.f); }
        else if (ctype == 3) { knee = std::max(knee, 18.f); atkMs *= 2.f; ratio = 1.f + (ratio - 1.f) * 0.7f; }
        const bool useRms = get(7) > 0.5f || ctype >= 2;
        const float scA = 1.f - std::exp(-6.2831853f * get(9) / sr);
        const float aA = std::exp(-1.f / (atkMs * 0.001f * sr));
        const float rmsA = std::exp(-1.f / (0.01f * sr));
        for (int i = 0; i < n; ++i)
        {
            const float inL = L[i], inR = R[i];
            float dl = inL, dr = inR;
            if (scA < 0.99f) { scLp[0] += scA * (inL - scLp[0]); scLp[1] += scA * (inR - scLp[1]); dl = inL - scLp[0]; dr = inR - scLp[1]; }
            float lvl;
            if (useRms) { rms = rmsA * rms + (1.f - rmsA) * 0.5f * (dl * dl + dr * dr); lvl = std::sqrt(rms); }
            else lvl = std::max(std::abs(dl), std::abs(dr));
            const float ldb = 20.f * std::log10(lvl + 1.0e-6f);
            const float over = ldb - thr;
            float target;
            if (2.f * over < -knee) target = 0.f;
            else if (2.f * std::abs(over) <= knee) { const float x = over + knee * 0.5f; target = (1.f - 1.f / ratio) * x * x / (2.f * std::max(knee, 0.001f)); }
            else target = (1.f - 1.f / ratio) * over;
            const float relEff = ctype == 2 ? relMs * (1.f + grDb * 0.15f) : relMs;
            const float aR = std::exp(-1.f / (relEff * 0.001f * sr));
            const float a = target > grDb ? aA : aR;
            grDb = a * grDb + (1.f - a) * target;
            const float g = dbToGain(-grDb) * makeup;
            L[i] = lerpf(inL, inL * g, mix); R[i] = lerpf(inR, inR * g, mix);
        }
    }
private:
    std::shared_ptr<FxUnit> ott;
    float sr = 44100.f, envDb = -90.f, grDb = 0.f, rms = 0.f, scLp[2] {};
};

// ---------------------------------------------------------------- OTT multibanda (3 bandas LR4)
class OttUnit : public FxUnit
{
public:
    explicit OttUnit(int t) : FxUnit(t) {}
    void prepare(double s, int) override { sr = (float) s; reset(); }
    void reset() override { for (auto& a : st) for (auto& b : a) for (auto& c : b) c.reset(); for (auto& e : env) e = 0.f; }

    void process(float* L, float* R, int n, const FxContext&) override
    {
        const float depth = get(0), time = get(1), inG = dbToGain(get(2)), outG = dbToGain(get(3)), mix = get(9);
        const float bandG[3] = { dbToGain(get(4)), dbToGain(get(5)), dbToGain(get(6)) };
        const bool ms = get(13) > 0.5f;   // modo Mid/Side: canal 0 = Mid (usa Low/Mid/High), canal 1 = Side (usa Side Low/Mid/High)
        const float sideG[3] = { dbToGain(get(14)), dbToGain(get(15)), dbToGain(get(16)) };
        const float k = 1.41421356f;
        auto coef = [&](float f, float& a1, float& a2, float& a3)
        { const float g = std::tan(3.14159265f * std::min(f, 0.45f * sr) / sr); a1 = 1.f / (1.f + g * (g + k)); a2 = g * a1; a3 = g * a2; };
        float la1, la2, la3, ha1, ha2, ha3;
        coef(get(7), la1, la2, la3); coef(get(8), ha1, ha2, ha3);
        const float attMs = 0.5f + time * 15.f, relMs = 20.f + time * 220.f;
        const float aA = std::exp(-1.f / (attMs * 0.001f * sr)), aR = std::exp(-1.f / (relMs * 0.001f * sr));
        const int omode = (int) std::lround(get(10));
        const float modeK = omode == 1 ? 0.6f : (omode == 2 ? 1.4f : 1.f);
        const float downSlope = (1.f - 1.f / (1.f + depth * 7.f)) * modeK * get(12) * (omode == 3 ? 0.f : 1.f);
        const float upSlope = (1.f - 1.f / (1.f + depth * 3.f)) * modeK * get(11) * (omode == 4 ? 0.f : 1.f);
        float* io[2] = { L, R };
        for (int i = 0; i < n; ++i)
        {
            float bands[3][2];
            for (int c = 0; c < 2; ++c)
            {
                const float src = ms ? (c == 0 ? 0.5f * (io[0][i] + io[1][i]) : 0.5f * (io[0][i] - io[1][i])) : io[c][i];
                const float x = src * inG;
                float bp, lp, lo1, lo2;
                // split en f1: low = LP4 (2 SVF en cascada), rest = HP4
                st[c][0][0].tick(x, la1, la2, la3, bp, lp); const float hp = x - k * bp - lp;
                st[c][0][1].tick(lp, la1, la2, la3, bp, lo1);
                st[c][1][0].tick(hp, la1, la2, la3, bp, lp); const float hp2 = hp - k * bp - lp;
                st[c][1][1].tick(hp2, la1, la2, la3, bp, lp); const float rest = hp2 - k * bp - lp;
                // split en f2 del resto: mid = LP4, high = HP4
                st[c][2][0].tick(rest, ha1, ha2, ha3, bp, lp); const float hq = rest - k * bp - lp;
                st[c][2][1].tick(lp, ha1, ha2, ha3, bp, lo2);
                st[c][3][0].tick(hq, ha1, ha2, ha3, bp, lp); const float hq2 = hq - k * bp - lp;
                st[c][3][1].tick(hq2, ha1, ha2, ha3, bp, lp); const float hi2 = hq2 - k * bp - lp;
                bands[0][c] = lo1; bands[1][c] = lo2; bands[2][c] = hi2;
            }
            float outs[2] = { 0.f, 0.f };
            for (int b = 0; b < 3; ++b)
            {
                const float lvl = std::max(std::abs(bands[b][0]), std::abs(bands[b][1]));
                const float a = lvl > env[b] ? aA : aR;
                env[b] = a * env[b] + (1.f - a) * lvl;
                const float ldb = 20.f * std::log10(env[b] + 1.0e-6f);
                float gdb = 0.f;
                if (ldb > -20.f) gdb = -(ldb + 20.f) * downSlope;
                else if (ldb < -45.f) gdb = std::min(18.f * depth, (-45.f - ldb) * upSlope);
                const float g = dbToGain(gdb);
                outs[0] += bands[b][0] * g * bandG[b]; outs[1] += bands[b][1] * g * (ms ? sideG[b] : bandG[b]);
            }
            if (ms) { const float m = outs[0], s = outs[1]; outs[0] = m + s; outs[1] = m - s; }
            for (int c = 0; c < 2; ++c) io[c][i] = lerpf(io[c][i], outs[c] * outG, mix);
        }
    }
private:
    float sr = 44100.f, env[3] {};
    Svf st[2][4][2];
};

// ---------------------------------------------------------------- reverb
std::shared_ptr<FxUnit> makePunchUnit();
class ReverbUnit : public FxUnit
{
public:
    explicit ReverbUnit(int t) : FxUnit(t) { punch = makePunchUnit(); }
    void prepare(double s, int maxBlock) override
    {
        punch->prepare(s, maxBlock);
        sr = (float) s; reverb.setSampleRate(s);
        for (int c = 0; c < 2; ++c) { wet[c].assign((size_t) maxBlock, 0.f); pd[c].assign((size_t) (s * 0.25) + 8, 0.f); }
        reset();
    }
    void reset() override { punch->reset(); reverb.reset(); for (int c = 0; c < 2; ++c) { hp[c] = lp[c] = shHp[c] = 0.f; std::fill(pd[c].begin(), pd[c].end(), 0.f); } pdPos = 0; }
    void process(float* L, float* R, int n, const FxContext& cx) override
    {
        if (get(8) > 0.5f)   // modo Punch: se delega en la unidad de reverb con puerta
        {
            static const int map[11] = { 0, 1, 9, 10, 4, 5, 6, 3, 11, 2, 12 };   // indice Punch -> indice Reverb
            for (int i = 0; i < 11; ++i) punch->set(i, get(map[i]));
            punch->process(L, R, n, cx);
            return;
        }
        juce::Reverb::Parameters pr;
        float size = get(0), damp = get(1), width = get(2);
        float freeze = 0.f; bool shimmer = false;
        switch ((int) std::lround(get(7)))
        {
            case 1: size *= 0.55f; damp = std::min(1.f, damp + 0.2f); break;
            case 2: size *= 0.8f; damp *= 0.3f; break;
            case 3: size = 0.6f + 0.4f * size; damp *= 0.6f; break;
            case 4: damp *= 0.2f; break;
            case 5: freeze = 1.f; break;
            case 6: size = 0.18f + 0.25f * size; damp *= 0.15f; width *= 0.5f; break;                  // Spring: corto, brillante, casi mono
            case 7: size = 0.3f + 0.3f * size; damp = 0.4f + 0.3f * damp; break;                       // Chamber
            case 8: size = 0.08f + 0.2f * size; damp = 0.5f; break;                                    // Ambience: reflexiones cortas
            case 9: size = 0.6f + 0.4f * size; damp = std::min(1.f, 0.7f + 0.3f * damp); break;        // Dark Hall
            case 10: size = 0.6f + 0.4f * size; damp *= 0.4f; shimmer = true; break;                   // Shimmer: la cola gana una octava arriba
            case 11: size = 1.f; damp *= 0.1f; break;                                                  // Infinite: cola larguisima
            default: break;
        }
        pr.roomSize = size; pr.damping = damp; pr.width = width; pr.wetLevel = 1.f; pr.dryLevel = 0.f; pr.freezeMode = freeze;
        reverb.setParameters(pr);
        const int pds = (int) (get(4) * 0.001f * sr);
        const int len = (int) pd[0].size();
        for (int i = 0; i < n; ++i)
        {
            const int rp = (pdPos - pds + len) % len;
            pd[0][(size_t) pdPos] = L[i]; pd[1][(size_t) pdPos] = R[i];
            wet[0][(size_t) i] = pd[0][(size_t) rp]; wet[1][(size_t) i] = pd[1][(size_t) rp];
            pdPos = (pdPos + 1) % len;
        }
        reverb.processStereo(wet[0].data(), wet[1].data(), n);
        const float hpA = 1.f - std::exp(-6.2831853f * get(5) / sr);
        const float lpA = 1.f - std::exp(-6.2831853f * get(6) / sr);
        const float mix = get(3);
        for (int i = 0; i < n; ++i)
        {
            float w[2] = { wet[0][(size_t) i], wet[1][(size_t) i] };
            if (shimmer) for (int c = 0; c < 2; ++c) { const float rct = std::abs(w[c]); shHp[c] += 0.05f * (rct - shHp[c]); w[c] += 1.4f * (rct - shHp[c]); }   // rectificacion = octava arriba
            for (int c = 0; c < 2; ++c) { hp[c] += hpA * (w[c] - hp[c]); w[c] -= hp[c]; lp[c] += lpA * (w[c] - lp[c]); w[c] = lp[c]; }
            L[i] += w[0] * mix * 1.0f; R[i] += w[1] * mix * 1.0f;
        }
    }
private:
    std::shared_ptr<FxUnit> punch;
    float sr = 44100.f, hp[2] {}, lp[2] {}, shHp[2] {};
    juce::Reverb reverb;
    std::vector<float> wet[2], pd[2];
    int pdPos = 0;
};


// ---------------------------------------------------------------- convolver (IR sintéticos largos o WAV propio)
class ConvUnit : public FxUnit, private juce::Thread
{
public:
    explicit ConvUnit(int t) : FxUnit(t), juce::Thread("HK IR builder") {}
    ~ConvUnit() override { stopThread(2000); }
    void prepare(double s, int maxBlock) override
    {
        sr = (float) s;
        juce::dsp::ProcessSpec spec { s, (juce::uint32) maxBlock, 2 };
        conv.prepare(spec);
        for (int c = 0; c < 2; ++c) { wet[c].assign((size_t) maxBlock, 0.f); pd[c].assign((size_t) (s * 0.25) + 8, 0.f); }
        reset(); lastKey.store(-1); ready = true;
        if (!isThreadRunning()) startThread();
        notify();
    }
    void reset() override { conv.reset(); for (int c = 0; c < 2; ++c) { hp[c] = lp[c] = 0.f; std::fill(pd[c].begin(), pd[c].end(), 0.f); } pdPos = 0; }
    void restoreExtra() override { customFile = juce::File(extra); lastKey.store(-1); }
    bool loadFile(const juce::File& f) override
    {
        if (!f.existsAsFile()) return false;
        extra = f.getFullPathName(); customFile = f; set(2, 4.f); lastKey.store(-1); notify(); return true;
    }
    void process(float* L, float* R, int n, const FxContext&) override
    {
        if (!ready) return;
        const int ir = (int) std::lround(get(2));
        const int key = ir * 1000000 + (int) std::lround(get(3) * 20.f) * 1000 + (int) std::lround(get(4) * 100.f) + (ir == 4 ? 7 : 0) + (int) (customRev.load());
        if (key != lastKey.load()) { lastKey.store(key); pending.store(key); notify(); }
        const int pds = (int) (get(1) * 0.001f * sr), len = (int) pd[0].size();
        for (int i = 0; i < n; ++i)
        {
            const int rp = (pdPos - pds + len) % len;
            pd[0][(size_t) pdPos] = L[i]; pd[1][(size_t) pdPos] = R[i];
            wet[0][(size_t) i] = pd[0][(size_t) rp]; wet[1][(size_t) i] = pd[1][(size_t) rp];
            pdPos = (pdPos + 1) % len;
        }
        float* ch[2] = { wet[0].data(), wet[1].data() };
        juce::dsp::AudioBlock<float> blk(ch, 2, (size_t) n);
        conv.process(juce::dsp::ProcessContextReplacing<float>(blk));
        const float hpA = 1.f - std::exp(-6.2831853f * get(5) / sr), lpA = 1.f - std::exp(-6.2831853f * get(6) / sr);
        const float mix = get(0), wd = get(7);
        for (int i = 0; i < n; ++i)
        {
            float w[2] = { wet[0][(size_t) i], wet[1][(size_t) i] };
            for (int c = 0; c < 2; ++c) { hp[c] += hpA * (w[c] - hp[c]); w[c] -= hp[c]; lp[c] += lpA * (w[c] - lp[c]); w[c] = lp[c]; }
            const float m = 0.5f * (w[0] + w[1]), sd = 0.5f * (w[0] - w[1]) * wd;
            L[i] += (m + sd) * mix; R[i] += (m - sd) * mix;
        }
    }
private:
    // IRs sinteticas pensadas para colas de kick (hardstyle euforico / rawstyle / old school / reverse)
    void buildKickIr(int ir, float length, float damp, int N, juce::AudioBuffer<float>& buf)
    {
        juce::Random rnd(777 + ir);
        for (int c = 0; c < 2; ++c)
        {
            float* d = buf.getWritePointer(c); float lpS = 0.f, hpS = 0.f, bp1 = 0.f, bp2 = 0.f;
            juce::Random r2(4321 + ir * 17 + c * 101);
            if (ir == 7)   // armonica: parciales decayendo sobre la serie armonica de f0 (cola rica en armonicos)
            {
                const float f0 = 50.f; std::fill(d, d + N, 0.f);
                for (int h = 1; h <= 28; ++h)
                {
                    const float fr = f0 * (float) h * (1.f + (r2.nextFloat() - 0.5f) * 0.004f);
                    if (fr > 9000.f) break;
                    const float dec = length * (0.55f / (1.f + (float) h * (0.12f + damp * 0.25f))) , amp = 1.f / std::pow((float) h, 0.55f);
                    const float ph0 = r2.nextFloat() * 6.2831853f; const float w = 6.2831853f * fr / sr;
                    for (int i = 0; i < N; ++i) { const float t = (float) i / sr; d[i] += amp * std::sin(ph0 + w * (float) i) * std::pow(10.f, -3.f * t / std::max(0.05f, dec)); }
                }
                for (int i = 0; i < N; ++i) { const float t = (float) i / sr; lpS += 0.15f * (r2.nextFloat() * 2.f - 1.f - lpS); d[i] += lpS * 0.25f * std::pow(10.f, -3.f * t / (length * 0.5f)); d[i] *= std::min(1.f, (float) i / (0.003f * sr)); }
                continue;
            }
            for (int i = 0; i < N; ++i)
            {
                const float t = (float) i / sr; const float nz = r2.nextFloat() * 2.f - 1.f; float y = 0.f;
                if (ir == 5)        // euforico: nube densa y oscura que se cierra suave
                {
                    const float env = std::pow(10.f, -3.f * t / length) * std::min(1.f, t / 0.010f);
                    const float cutoff = juce::jmap(damp, 0.f, 1.f, 10000.f, 1800.f) * std::exp(-t * 1.3f / std::max(0.4f, length * 0.5f)) + 220.f;
                    lpS += (1.f - std::exp(-6.2831853f * cutoff / sr)) * (nz - lpS); hpS += (1.f - std::exp(-6.2831853f * 90.f / sr)) * (lpS - hpS);
                    y = (lpS - hpS) * env;
                }
                else if (ir == 6)   // raw: mas corta, brillante y granulada
                {
                    const float env = std::pow(10.f, -3.f * t / (length * 0.55f)) * std::min(1.f, t / 0.002f);
                    const float cutoff = juce::jmap(damp, 0.f, 1.f, 14000.f, 3000.f) * std::exp(-t * 2.2f / std::max(0.3f, length * 0.4f)) + 500.f;
                    lpS += (1.f - std::exp(-6.2831853f * cutoff / sr)) * (nz - lpS);
                    const float g = lpS * (1.f + 2.f * std::abs(lpS)); y = std::tanh(g * 1.4f) * env;
                }
                else if (ir == 8)   // old school: anillo corto de banda media
                {
                    const float env = std::pow(10.f, -3.f * t / std::max(0.12f, length * 0.28f)) * std::min(1.f, t / 0.001f);
                    const float f1 = 2.f * std::sin(3.14159265f * 260.f / sr), f2 = 2.f * std::sin(3.14159265f * 900.f / sr);
                    bp1 += f1 * (nz - bp1 * 0.35f - lpS); lpS += f1 * bp1; bp2 += f2 * (nz - bp2 * 0.5f - hpS); hpS += f2 * bp2;
                    y = (lpS * 0.7f + hpS * 0.4f) * env;
                }
                else                // reverse swell: la cola crece y se corta
                {
                    const float u = t / (length * 0.75f); if (u > 1.f) { d[i] = 0.f; continue; }
                    const float env = std::pow(u, 2.2f) * (u > 0.94f ? (1.f - u) / 0.06f : 1.f);
                    lpS += 0.08f * (nz - lpS); hpS += 0.02f * (lpS - hpS); y = (lpS - hpS) * env;
                }
                d[i] = y;
            }
            if (ir != 9) { const float taps[5] = { 0.007f, 0.013f, 0.021f, 0.034f, 0.047f }; for (int k = 0; k < 5; ++k) { const int pos = (int) ((taps[k] + (c ? 0.0013f : 0.f)) * sr); if (pos < N) d[pos] += (k & 1 ? -0.6f : 0.6f) / (1.f + 0.4f * (float) k); } }
        }
    }

    void run() override
    {
        while (!threadShouldExit())
        {
            wait(500);
            const int k = pending.exchange(-1);
            if (k < 0 || threadShouldExit()) continue;
            const int ir = (int) std::lround(get(2));
            if (ir == 4)
            {
                if (customFile.existsAsFile())
                    conv.loadImpulseResponse(customFile, juce::dsp::Convolution::Stereo::yes, juce::dsp::Convolution::Trim::yes, 0, juce::dsp::Convolution::Normalise::yes);
                continue;
            }
            const float length = get(3), damp = get(4);
            const int N = (int) (length * sr) + 16;
            juce::AudioBuffer<float> buf(2, N);
            if (ir >= 5)
            {
                buildKickIr(ir, length, damp, N, buf);
                conv.loadImpulseResponse(std::move(buf), (double) sr, juce::dsp::Convolution::Stereo::yes, juce::dsp::Convolution::Trim::no, juce::dsp::Convolution::Normalise::yes);
                continue;
            }
            static const float rt[4] = { 1.f, 1.35f, 0.7f, 1.7f };   // factor de decaimiento por tipo
            static const float bright[4] = { 0.5f, 0.25f, 0.85f, 0.4f };
            juce::Random rnd(1234 + ir);
            for (int c = 0; c < 2; ++c)
            {
                float* d = buf.getWritePointer(c); float lpS = 0.f;
                const float tau = length * 0.1447f / rt[ir > 3 ? 0 : ir] * 1.0f; // exp(-t/tau) cae 60 dB en t=length/…
                (void) tau;
                for (int i = 0; i < N; ++i)
                {
                    const float t = (float) i / sr;
                    const float env = std::pow(10.f, -3.f * t / length);           // -60 dB en 'length'
                    const float cutoff = juce::jmap(damp, 0.f, 1.f, 16000.f, 900.f) * bright[ir] * 2.f * std::exp(-t * (0.4f + damp * 1.6f) / std::max(0.3f, length * 0.35f));
                    const float a = 1.f - std::exp(-6.2831853f * juce::jlimit(200.f, 18000.f, cutoff) / sr);
                    const float nz = rnd.nextFloat() * 2.f - 1.f;
                    lpS += a * (nz - lpS);
                    const float fadeIn = juce::jmin(1.f, (float) i / (0.004f * sr));
                    d[i] = lpS * env * fadeIn;
                }
                // reflexiones tempranas
                const float taps[6] = { 0.011f, 0.019f, 0.027f, 0.041f, 0.057f, 0.073f };
                for (int k2 = 0; k2 < 6; ++k2)
                { const int pos = (int) ((taps[k2] + (c ? 0.0017f : 0.f)) * sr); if (pos < N) d[pos] += (k2 & 1 ? -1.f : 1.f) * 0.8f / (1.f + k2 * 0.5f); }
            }
            conv.loadImpulseResponse(std::move(buf), (double) sr, juce::dsp::Convolution::Stereo::yes, juce::dsp::Convolution::Trim::no, juce::dsp::Convolution::Normalise::yes);
        }
    }
    float sr = 44100.f, hp[2] {}, lp[2] {};
    juce::dsp::Convolution conv;
    std::vector<float> wet[2], pd[2];
    int pdPos = 0; std::atomic<int> lastKey { -1 }; bool ready = false;
    std::atomic<int> pending { -1 }; std::atomic<int> customRev { 0 };
    juce::File customFile;
};

// ---------------------------------------------------------------- transient shaper
class ShaperUnit : public FxUnit
{
public:
    explicit ShaperUnit(int t) : FxUnit(t) {}
    void prepare(double s, int) override { sr = (float) s; reset(); }
    void reset() override { fast = slow = 0.f; g = 1.f; }
    void process(float* L, float* R, int n, const FxContext&) override
    {
        const float sp = 0.5f + (1.f - get(2)) * 2.f;       // speed: mayor = ventana mas corta
        auto k = [&](float ms) { return std::exp(-1.f / (ms * 0.001f * sr)); };
        const float fa = k(0.5f * sp), fr = k(8.f * sp), sa = k(15.f * sp), sr_ = k(120.f * sp), gs = k(2.f);
        const float att = get(0), sus = get(1), outG = dbToGain(get(3)), mix = get(4);
        for (int i = 0; i < n; ++i)
        {
            const float x = std::max(std::abs(L[i]), std::abs(R[i]));
            fast = x > fast ? fa * fast + (1.f - fa) * x : fr * fast + (1.f - fr) * x;
            slow = x > slow ? sa * slow + (1.f - sa) * x : sr_ * slow + (1.f - sr_) * x;
            const float d = (fast - slow) / (std::max(fast, slow) + 1.0e-5f);   // >0 ataque, <0 sostenido
            const float gdb = d > 0.f ? d * att : -d * sus;
            const float tg = dbToGain(gdb);
            g = gs * g + (1.f - gs) * tg;
            L[i] = lerpf(L[i], L[i] * g * outG, mix); R[i] = lerpf(R[i], R[i] * g * outG, mix);
        }
    }
private:
    float sr = 44100.f, fast = 0.f, slow = 0.f, g = 1.f;
};

// ---------------------------------------------------------------- decimator (sample rate + bits)
class DecimUnit : public FxUnit
{
public:
    explicit DecimUnit(int t) : FxUnit(t) {}
    void prepare(double s, int) override { sr = (float) s; reset(); }
    void reset() override { ph = 0.f; held[0] = held[1] = 0.f; }
    void process(float* L, float* R, int n, const FxContext&) override
    {
        const float step = std::min(1.f, get(0) / sr), bits = get(1), jit = get(2), mix = get(3);
        const float lv = std::exp2(std::max(1.f, bits) - 1.f);
        float* io[2] = { L, R };
        for (int i = 0; i < n; ++i)
        {
            ph += step * (1.f + jit * (rnd.nextFloat() - 0.5f));
            if (ph >= 1.f) { ph -= 1.f; for (int c = 0; c < 2; ++c) held[c] = bits >= 15.9f ? io[c][i] : std::round(io[c][i] * lv) / lv; }
            for (int c = 0; c < 2; ++c) io[c][i] = lerpf(io[c][i], held[c], mix);
        }
    }
private:
    float sr = 44100.f, ph = 0.f, held[2] {};
    juce::Random rnd { 99 };
};

// ---------------------------------------------------------------- gate
class GateUnit : public FxUnit
{
public:
    explicit GateUnit(int t) : FxUnit(t) {}
    void prepare(double s, int) override { sr = (float) s; reset(); }
    void reset() override { g = 1.f; hold = 0; env = 0.f; }
    void process(float* L, float* R, int n, const FxContext&) override
    {
        const float thr = dbToGain(get(0)), range = dbToGain(get(4)), mix = get(5);
        const float aA = std::exp(-1.f / (std::max(0.05f, get(1)) * 0.001f * sr)), aR = std::exp(-1.f / (std::max(2.f, get(3)) * 0.001f * sr));
        const int holdN = (int) (get(2) * 0.001f * sr);
        for (int i = 0; i < n; ++i)
        {
            const float x = std::max(std::abs(L[i]), std::abs(R[i]));
            env = x > env ? x : env * 0.9995f;
            float target;
            if (env > thr) { hold = holdN; target = 1.f; } else if (hold > 0) { --hold; target = 1.f; } else target = range;
            const float a = target > g ? aA : aR;
            g = a * g + (1.f - a) * target;
            L[i] = lerpf(L[i], L[i] * g, mix); R[i] = lerpf(R[i], R[i] * g, mix);
        }
    }
private:
    float sr = 44100.f, g = 1.f, env = 0.f; int hold = 0;
};

// ---------------------------------------------------------------- limiter (lookahead corto, sin latencia reportada: 1 ms)
class LimUnit : public FxUnit
{
public:
    explicit LimUnit(int t) : FxUnit(t) {}
    void prepare(double s, int) override { sr = (float) s; la = std::max(1, (int) (0.001 * s)); for (auto& b : buf) b.assign((size_t) la + 1, 0.f); reset(); }
    void reset() override { for (auto& b : buf) std::fill(b.begin(), b.end(), 0.f); w = 0; g = 1.f; }
    void process(float* L, float* R, int n, const FxContext&) override
    {
        const float in = dbToGain(get(0)), ceil = dbToGain(get(1)), mix = get(3);
        const float rel = std::exp(-1.f / (std::max(5.f, get(2)) * 0.001f * sr));
        float* io[2] = { L, R };
        const int len = la + 1;
        for (int i = 0; i < n; ++i)
        {
            const float dry[2] = { io[0][i], io[1][i] };
            buf[0][(size_t) w] = dry[0] * in; buf[1][(size_t) w] = dry[1] * in;
            const float pk = std::max(std::abs(dry[0]), std::abs(dry[1])) * in;
            const float need = pk > ceil ? ceil / pk : 1.f;
            g = need < g ? need : rel * g + (1.f - rel) * need;      // ataque inmediato, release suave
            const int rp = (w + 1) % len;                            // muestra retrasada la
            for (int c = 0; c < 2; ++c) { const float o = buf[c][(size_t) rp] * g; io[c][i] = lerpf(dry[c], std::max(-ceil, std::min(ceil, o)), mix); }
            w = (w + 1) % len;
        }
    }
private:
    float sr = 44100.f, g = 1.f; int la = 44, w = 0; std::vector<float> buf[2];
};

// ---------------------------------------------------------------- tremolo / auto-pan
class TremUnit : public FxUnit
{
public:
    explicit TremUnit(int t) : FxUnit(t) {}
    void prepare(double s, int) override { sr = (float) s; ph = 0.f; }
    void reset() override { ph = 0.f; }
    static float shapeF(int sh, float p)
    {
        switch (sh) { case 1: return 1.f - 4.f * std::abs(p - 0.5f) ; case 2: return p < 0.5f ? 1.f : -1.f; case 3: return 1.f - 2.f * p; default: return std::sin(6.2831853f * p); }
    }
    void process(float* L, float* R, int n, const FxContext& cx) override
    {
        float hz = get(0);
        if (get(1) > 0.5f) hz = (float) (cx.bpm / 60.0 / divBeats((int) std::lround(get(2))));
        const float depth = get(3), mix = get(6); const int sh = (int) std::lround(get(4)); const bool pan = get(5) > 0.5f;
        for (int i = 0; i < n; ++i)
        {
            ph += hz / sr; if (ph >= 1.f) ph -= 1.f;
            const float m = shapeF(sh, ph);
            float gl, gr;
            if (pan) { gl = 1.f - depth * 0.5f * (1.f + m); gr = 1.f - depth * 0.5f * (1.f - m); }
            else { gl = gr = 1.f - depth * 0.5f * (1.f - m); }
            L[i] = lerpf(L[i], L[i] * gl, mix); R[i] = lerpf(R[i], R[i] * gr, mix);
        }
    }
private:
    float sr = 44100.f, ph = 0.f;
};

// ---------------------------------------------------------------- Tail Shaper: la cola evoluciona con el tiempo desde la nota
class TailUnit : public FxUnit
{
public:
    explicit TailUnit(int t) : FxUnit(t) {}
    void prepare(double s, int mb) override { ts.prepare(s); sizeFor(std::max(mb, 16384)); }
    void reset() override { ts.reset(); }
    void process(float* L, float* R, int n, const FxContext& cx) override
    {
        TailShaper::Settings st;
        st.start = get(0); st.len = get(1); st.round = get(2); st.dipDb = get(3); st.swellDb = get(4); st.swellHz = get(5); st.brightDb = get(6); st.grain = get(7);
        const float mix = get(8);
        if (!TailShaper::anyActive(st) || mix <= 0.0005f) return;
        const float root = 440.f * std::pow(2.f, (float) (cx.note - 69) / 12.f);
        if (mix < 0.9995f && (int) dryL.size() >= n)
        {
            std::copy(L, L + n, dryL.begin()); std::copy(R, R + n, dryR.begin());
            ts.process(L, R, n, cx.noteTime, root, st);
            for (int i = 0; i < n; ++i) { L[i] = dryL[(size_t) i] + (L[i] - dryL[(size_t) i]) * mix; R[i] = dryR[(size_t) i] + (R[i] - dryR[(size_t) i]) * mix; }
        }
        else ts.process(L, R, n, cx.noteTime, root, st);
    }
    void sizeFor(int maxBlock) { dryL.assign((size_t) std::max(64, maxBlock), 0.f); dryR.assign((size_t) std::max(64, maxBlock), 0.f); }
private:
    TailShaper ts; std::vector<float> dryL, dryR;
};

// ---------------------------------------------------------------- ring modulator
class RingUnit : public FxUnit
{
public:
    explicit RingUnit(int t) : FxUnit(t) {}
    void prepare(double s, int) override { sr = (float) s; ph = 0.f; }
    void reset() override { ph = 0.f; }
    void process(float* L, float* R, int n, const FxContext&) override
    {
        const float hz = get(0), mix = get(2), drive = 1.f + get(3) * 4.f; const int sh = (int) std::lround(get(1));
        for (int i = 0; i < n; ++i)
        {
            ph += hz / sr; if (ph >= 1.f) ph -= 1.f;
            const float m = sh == 1 ? (ph < 0.5f ? 1.f : -1.f) : (sh == 2 ? 2.f * ph - 1.f : std::sin(6.2831853f * ph));
            const float wl = fastTanh(L[i] * drive) * m, wr = fastTanh(R[i] * drive) * m;
            L[i] = lerpf(L[i], wl, mix); R[i] = lerpf(R[i], wr, mix);
        }
    }
private:
    float sr = 44100.f, ph = 0.f;
};

// ---------------------------------------------------------------- mid/side control
class MsUnit : public FxUnit
{
public:
    explicit MsUnit(int t) : FxUnit(t) {}
    void prepare(double s, int) override { sr = (float) s; reset(); }
    void reset() override { for (auto& v : st) v = 0.f; }
    void process(float* L, float* R, int n, const FxContext&) override
    {
        const float mg = dbToGain(get(0)), sg = dbToGain(get(1)), wd = get(2), mix = get(7);
        const float mhA = 1.f - std::exp(-6.2831853f * get(3) / sr), shA = 1.f - std::exp(-6.2831853f * get(4) / sr), slA = 1.f - std::exp(-6.2831853f * get(5) / sr);
        const int solo = (int) std::lround(get(6));
        const bool mhOn = get(3) > 21.f, shOn = get(4) > 21.f, slOn = get(5) < 19900.f;
        for (int i = 0; i < n; ++i)
        {
            float m = 0.5f * (L[i] + R[i]), sd = 0.5f * (L[i] - R[i]);
            if (mhOn) { st[0] += mhA * (m - st[0]); m -= st[0]; }
            if (shOn) { st[1] += shA * (sd - st[1]); sd -= st[1]; }
            if (slOn) { st[2] += slA * (sd - st[2]); sd = st[2]; }
            m *= mg; sd *= sg * wd;
            float oL, oR;
            if (solo == 1) { oL = oR = m; } else if (solo == 2) { oL = oR = sd; } else { oL = m + sd; oR = m - sd; }
            L[i] = lerpf(L[i], oL, mix); R[i] = lerpf(R[i], oR, mix);
        }
    }
private:
    float sr = 44100.f, st[3] {};
};

// ---------------------------------------------------------------- reverb punch (reverb corta con gate + ducking)
class PunchUnit : public FxUnit
{
public:
    explicit PunchUnit(int t) : FxUnit(t) {}
    void prepare(double s, int maxBlock) override
    {
        sr = (float) s; reverb.setSampleRate(s);
        for (int c = 0; c < 2; ++c) { wet[c].assign((size_t) maxBlock, 0.f); pd[c].assign((size_t) (s * 0.06) + 8, 0.f); }
        reset();
    }
    void reset() override
    {
        reverb.reset(); gate = 0.f; timer = 0; armed = true; duckEnv = 0.f; pdPos = 0;
        for (int c = 0; c < 2; ++c) { hp[c] = lp[c] = 0.f; std::fill(pd[c].begin(), pd[c].end(), 0.f); }
    }
    void process(float* L, float* R, int n, const FxContext&) override
    {
        juce::Reverb::Parameters pr;
        pr.roomSize = 0.2f + 0.75f * get(0); pr.damping = get(1); pr.width = get(9); pr.wetLevel = 1.f; pr.dryLevel = 0.f; pr.freezeMode = 0.f;
        reverb.setParameters(pr);
        const int pds = (int) (get(4) * 0.001f * sr);
        const int len = (int) pd[0].size();
        for (int i = 0; i < n; ++i)
        {
            const int rp = (pdPos - pds + len) % len;
            pd[0][(size_t) pdPos] = L[i]; pd[1][(size_t) pdPos] = R[i];
            wet[0][(size_t) i] = pd[0][(size_t) rp]; wet[1][(size_t) i] = pd[1][(size_t) rp];
            pdPos = (pdPos + 1) % len;
        }
        reverb.processStereo(wet[0].data(), wet[1].data(), n);

        const int gateLen = (int) (get(2) * 0.001f * sr);
        const float relA = std::exp(-1.f / (std::max(0.002f, get(3) * 0.001f) * sr));
        const float openA = std::exp(-1.f / (0.0005f * sr));
        const float thr = dbToGain(get(10)), duck = get(8), mix = get(7);
        const float duckDecay = std::exp(-1.f / (0.02f * sr));
        const float hpA = 1.f - std::exp(-6.2831853f * get(5) / sr), lpA = 1.f - std::exp(-6.2831853f * get(6) / sr);
        for (int i = 0; i < n; ++i)
        {
            const float det = std::max(std::abs(L[i]), std::abs(R[i]));
            if (armed && det > thr) { timer = gateLen; armed = false; }
            else if (!armed && det < thr * 0.5f) armed = true;
            duckEnv = std::max(det, duckEnv * duckDecay);
            const float target = timer > 0 ? 1.f : 0.f;
            if (timer > 0) --timer;
            gate = target > gate ? openA * gate + (1.f - openA) * target : relA * gate;
            const float dg = 1.f - duck * std::min(1.f, duckEnv * 2.f);
            const float g = gate * dg * mix;
            float w[2] = { wet[0][(size_t) i], wet[1][(size_t) i] };
            for (int c = 0; c < 2; ++c) { hp[c] += hpA * (w[c] - hp[c]); w[c] -= hp[c]; lp[c] += lpA * (w[c] - lp[c]); w[c] = lp[c]; }
            L[i] += w[0] * g; R[i] += w[1] * g;
        }
    }
private:
    float sr = 44100.f, gate = 0.f, duckEnv = 0.f, hp[2] {}, lp[2] {};
    int timer = 0, pdPos = 0;
    bool armed = true;
    juce::Reverb reverb;
    std::vector<float> wet[2], pd[2];
};

// ---------------------------------------------------------------- delay
class DelayUnit : public FxUnit
{
public:
    explicit DelayUnit(int t) : FxUnit(t) {}
    void prepare(double s, int) override { sr = (float) s; len = (int) (s * 2.2) + 4; for (auto& b : buf) b.assign((size_t) len, 0.f); for (int c = 0; c < 2; ++c) { ap[c][0].assign((size_t) (s * 0.0071) + 2, 0.f); ap[c][1].assign((size_t) (s * 0.0213) + 2, 0.f); } reset(); }
    void reset() override { for (auto& b : buf) std::fill(b.begin(), b.end(), 0.f); w = 0; sm = smR = -1.f; lfo = 0.f; rph = 0.f; for (int c = 0; c < 2; ++c) { hp[c] = lp[c] = lp2[c] = 0.f; for (auto& a : ap[c]) std::fill(a.begin(), a.end(), 0.f); } }
    void process(float* L, float* R, int n, const FxContext& cx) override
    {
        float ms = get(0);
        if (get(1) > 0.5f) ms = (float) (60000.0 / cx.bpm * divBeats((int) std::lround(get(2))));
        const int type = (int) std::lround(get(8));
        const float wob = get(9);
        const float target = std::min(ms * 0.001f * sr, (float) (len - 4));
        const float targetR = type == 3 ? target * 0.75f : target;
        const bool rev = type == 7;
        if (sm < 0.f) { sm = target; smR = targetR; }
        const float fb = get(3), mix = get(4);
        const bool pp = get(5) > 0.5f;
        const float hpA = 1.f - std::exp(-6.2831853f * get(6) / sr), lpA = 1.f - std::exp(-6.2831853f * get(7) / sr);
        const float extraLpHz = type == 1 ? 4500.f : type == 2 ? 2200.f : type == 5 ? 3200.f : type == 6 ? 2800.f : 0.f;
        const float xA = extraLpHz > 0.f ? 1.f - std::exp(-6.2831853f * extraLpHz / sr) : 1.f;
        const float slew = 1.f - std::exp(-1.f / (0.05f * sr));
        const float lfoInc = 6.2831853f * 0.7f / sr;
        float* io[2] = { L, R };
        auto rd = [&](int c, float dly)
        {
            float rp = (float) w - dly; while (rp < 0.f) rp += (float) len; if (rp >= (float) len) rp -= (float) len; if (rp < 0.f) rp = 0.f;
            const int i0 = std::min((int) rp, len - 1); const int i1 = (i0 + 1) % len; const float fr = rp - (float) i0;
            return buf[c][(size_t) i0] + (buf[c][(size_t) i1] - buf[c][(size_t) i0]) * fr;
        };
        for (int i = 0; i < n; ++i)
        {
            sm += (target - sm) * slew; smR += (targetR - smR) * slew;
            lfo += lfoInc; if (lfo > 6.2831853f) lfo -= 6.2831853f;
            const float mod = type == 1 ? wob * 0.0025f * sr * (std::sin(lfo) + 0.3f * std::sin(lfo * 3.1f)) : type == 5 ? wob * 0.001f * sr * std::sin(lfo * 1.7f) : 0.f;
            float d[2] = { rd(0, std::max(1.f, sm + mod)), rd(1, std::max(1.f, smR + ((type == 1 || type == 5) ? -mod : 0.f))) };
            if (rev)   // Reverse: dos cabezas que leen hacia atras con ventana seno al cuadrado
            {
                const float D = std::max(64.f, sm);
                for (int c = 0; c < 2; ++c)
                {
                    const float p0 = rph, p1 = rph + 0.5f - std::floor(rph + 0.5f);
                    const float w0 = std::sin(3.14159265f * p0), w1 = std::sin(3.14159265f * p1);
                    d[c] = rd(c, std::max(1.f, p0 * D)) * w0 * w0 + rd(c, std::max(1.f, p1 * D)) * w1 * w1;
                }
                rph += 2.f / D; if (rph >= 1.f) rph -= 1.f;
            }
            float taps[2] = { 0.f, 0.f };
            if (type == 4) for (int c = 0; c < 2; ++c) taps[c] = 0.6f * rd(c, sm * 0.5f) + 0.4f * rd(c, sm * 0.25f);
            if (type == 9) for (int c = 0; c < 2; ++c) taps[c] = 0.6f * rd(c, sm * 0.6667f) + 0.4f * rd(c, sm * 0.3333f);
            const float in[2] = { io[0][i], io[1][i] };
            for (int c = 0; c < 2; ++c)
            {
                float f = pp ? d[1 - c] : d[c];
                hp[c] += hpA * (f - hp[c]); f -= hp[c]; lp[c] += lpA * (f - lp[c]); f = lp[c];
                if (extraLpHz > 0.f) { lp2[c] += xA * (f - lp2[c]); f = lp2[c]; }
                if (type == 1) f = fastTanh(f * 1.4f) * 0.8f;
                else if (type == 5) f = fastTanh(f * 1.2f) * 0.9f;
                else if (type == 6) f = std::round(f * 48.f) / 48.f;
                else if (type == 8)   // Diffuse: dos all-pass de Schroeder emborronan cada repeticion
                    for (int k = 0; k < 2; ++k) { auto& z = ap[c][k]; const float g = 0.55f; const float y = -g * f + z[(size_t) apPos[k]]; z[(size_t) apPos[k]] = f + g * y; f = y; }
                const float src = pp ? (c == 0 ? 0.5f * (in[0] + in[1]) : 0.f) : in[c];
                buf[c][(size_t) w] = src + f * fb;
            }
            for (int c = 0; c < 2; ++c) io[c][i] = in[c] + (d[c] + taps[c]) * mix;
            w = (w + 1) % len; for (int k = 0; k < 2; ++k) apPos[k] = (apPos[k] + 1) % (int) ap[0][k].size();
        }
    }
private:
    float sr = 44100.f, sm = -1.f, smR = -1.f, lfo = 0.f, rph = 0.f, hp[2] {}, lp[2] {}, lp2[2] {};
    std::vector<float> ap[2][2]; int apPos[2] { 0, 0 };
    int len = 1, w = 0;
    std::vector<float> buf[2];
};

// ---------------------------------------------------------------- chorus / flanger
class ModDelayUnit : public FxUnit
{
public:
    explicit ModDelayUnit(int t) : FxUnit(t) {}
    void prepare(double s, int) override { sr = (float) s; len = (int) (s * 0.05) + 8; for (auto& b : buf) b.assign((size_t) len, 0.f); reset(); }
    void reset() override { for (auto& b : buf) std::fill(b.begin(), b.end(), 0.f); w = 0; ph = 0.f; fbS[0] = fbS[1] = 0.f; }
    void process(float* L, float* R, int n, const FxContext&) override
    {
        const float rate = get(0), depth = get(1), base = get(2) * 0.001f * sr, fb = get(3), mix = get(4), st = get(5) * 0.5f;
        float* io[2] = { L, R };
        for (int i = 0; i < n; ++i)
        {
            ph += rate / sr; if (ph >= 1.f) ph -= 1.f;
            float out[2];
            for (int c = 0; c < 2; ++c)
            {
                const float lfo = std::sin(6.2831853f * (ph + (c == 1 ? st : 0.f)));
                const float dly = std::max(1.f, base * (1.f + depth * 0.8f * lfo));
                float rp = (float) w - dly; if (rp < 0.f) rp += (float) len; if (rp >= (float) len) rp -= (float) len; if (rp < 0.f) rp = 0.f;
                const int i0 = std::min((int) rp, len - 1); const int i1 = (i0 + 1) % len; const float fr = rp - (float) i0;
                out[c] = buf[c][(size_t) i0] + (buf[c][(size_t) i1] - buf[c][(size_t) i0]) * fr;
            }
            for (int c = 0; c < 2; ++c)
            {
                buf[c][(size_t) w] = io[c][i] + fastTanh(out[c] * fb);
                io[c][i] = lerpf(io[c][i], out[c], mix) + (type == FX_Flanger ? 0.f : 0.f);
            }
            w = (w + 1) % len;
        }
    }
private:
    float sr = 44100.f, ph = 0.f, fbS[2] {};
    int len = 1, w = 0;
    std::vector<float> buf[2];
};

// ---------------------------------------------------------------- phaser
class PhaserUnit : public FxUnit
{
public:
    explicit PhaserUnit(int t) : FxUnit(t) {}
    void prepare(double s, int maxBlock) override { juce::dsp::ProcessSpec sp { s, (juce::uint32) maxBlock, 2 }; ph.prepare(sp); reset(); }
    void reset() override { ph.reset(); }
    void process(float* L, float* R, int n, const FxContext&) override
    {
        ph.setRate(get(0)); ph.setDepth(get(1)); ph.setCentreFrequency(get(2)); ph.setFeedback(get(3)); ph.setMix(get(4));
        float* ch[2] = { L, R };
        juce::dsp::AudioBlock<float> blk(ch, 2, (size_t) n);
        juce::dsp::ProcessContextReplacing<float> ctx(blk);
        ph.process(ctx);
    }
private:
    juce::dsp::Phaser<float> ph;
};

// ---------------------------------------------------------------- filtro
class FilterUnit : public FxUnit
{
public:
    explicit FilterUnit(int t) : FxUnit(t) {}
    void prepare(double s, int) override { f.prepare(s); }
    void reset() override { f.reset(); }
    void process(float* L, float* R, int n, const FxContext&) override
    {
        const float mix = get(4);
        int done = 0;
        while (done < n)
        {
            const int c = std::min(32, n - done);
            f.setParams((int) std::lround(get(0)), get(1), get(2), get(3));
            for (int i = 0; i < c; ++i)
            {
                float l = L[done + i], r = R[done + i];
                float fl = l, fr = r; f.process(fl, fr);
                L[done + i] = lerpf(l, fl, mix); R[done + i] = lerpf(r, fr, mix);
            }
            done += c;
        }
    }
private:
    StereoFilter f;
};

// ---------------------------------------------------------------- EQ visual
class EqUnit : public FxUnit
{
public:
    explicit EqUnit(int t) : FxUnit(t) {}
    void prepare(double s, int) override { sr = s; reset(); }
    void reset() override { for (auto& b : bq) for (auto& x : b) x.reset(); for (auto& b : bqx) for (auto& x : b) for (auto& y : x) y.reset(); }
    void process(float* L, float* R, int n, const FxContext&) override
    {
        int mid[kEqBands];
        for (int b = 0; b < kEqBands; ++b)
        {
            const int o = b * 6;
            const int ty = (int) std::lround(get(o + 1));
            const bool on = get(o) > 0.5f && !((ty == 0 || ty == 1 || ty == 2) && std::abs(get(o + 3)) < 0.005f);
            active[b] = on;
            mid[b] = (int) std::lround(get(o + 5));
            if (!on) continue;
            BiquadCoef cs[4]; eqCoefs(ty, sr, get(o + 2), get(o + 3), get(o + 4), cs);
            nst[b] = eqStages(ty);
            bq[b][0].c = cs[0]; bq[b][1].c = cs[0];
            for (int k = 1; k < nst[b]; ++k) { bqx[b][0][k - 1].c = cs[k]; bqx[b][1][k - 1].c = cs[k]; }
        }
        const float og = dbToGain(get(kEqOutIdx));
        for (int i = 0; i < n; ++i)
        {
            float l = L[i], r = R[i];
            for (int b = 0; b < kEqBands; ++b)
            {
                if (!active[b]) continue;
                auto run = [this, b](int ch, float v) { v = bq[b][ch].process(v); for (int k = 1; k < nst[b]; ++k) v = bqx[b][ch][k - 1].process(v); return v; };
                if (mid[b] == 0) { l = run(0, l); r = run(1, r); }
                else
                {
                    float m = 0.5f * (l + r), s = 0.5f * (l - r);
                    if (mid[b] == 1) m = run(0, m); else s = run(1, s);
                    l = m + s; r = m - s;
                }
            }
            L[i] = l * og; R[i] = r * og;
        }
    }
private:
    double sr = 44100.0;
    bool active[kEqBands] {};
    int nst[kEqBands] {};
    Biquad bq[kEqBands][2], bqx[kEqBands][2][3];
};

class UtilUnit : public FxUnit
{
public:
    explicit UtilUnit(int t) : FxUnit(t) {}
    void prepare(double s, int) override { core.prepare(s); }
    void reset() override { core.reset(); }
    void process(float* L, float* R, int n, const FxContext&) override
    {
        core.gainDb = get(0); core.pan = get(1); core.width = get(2); core.midDb = get(3); core.sideDb = get(4); core.monoBelow = get(5);
        core.invL = get(6) > 0.5f; core.invR = get(7) > 0.5f; core.swap = get(8) > 0.5f; core.mono = get(9) > 0.5f;
        core.process(L, R, n);
    }
private:
    UtilityCore core;
};

// Hyper (unison de voces con delay modulado y desafinadas) + Dimension (ensanchado estilo chorus Dimension-D)
class HyperUnit : public FxUnit
{
public:
    explicit HyperUnit(int t) : FxUnit(t) {}
    void prepare(double s, int) override { sr = (float) s; len = (int) (s * 0.06) + 8; for (auto& b : buf) b.assign((size_t) len, 0.f); reset(); }
    void reset() override { for (auto& b : buf) std::fill(b.begin(), b.end(), 0.f); w = 0; for (auto& p : ph) p = 0.f; dph = 0.f; }
    void process(float* L, float* R, int n, const FxContext&) override
    {
        const float rate = get(0), det = get(1); const int nv = juce::jlimit(2, 8, (int) std::lround(get(2)));
        const float hmix = get(3), dim = get(4), stereo = get(5), mix = get(6);
        float* io[2] = { L, R };
        const float depth = (0.6f + det * 5.f) * 0.001f * sr, base = 9.f * 0.001f * sr;
        float gl[8], gr[8];
        for (int v = 0; v < nv; ++v)
        {
            const float x = ((float) v / (float) (nv - 1)) * 2.f - 1.f;
            const float pan = x * stereo; const float a = (pan + 1.f) * 0.7853982f;
            gl[v] = std::cos(a); gr[v] = std::sin(a);
        }
        const float norm = 1.f / std::sqrt((float) nv * 0.5f);
        for (int i = 0; i < n; ++i)
        {
            const float mono = 0.5f * (io[0][i] + io[1][i]);
            float hl = 0.f, hr = 0.f;
            for (int v = 0; v < nv; ++v)
            {
                ph[v] += rate * (1.f + 0.07f * (float) v) / sr; if (ph[v] >= 1.f) ph[v] -= 1.f;
                const float lfo = std::sin(6.2831853f * (ph[v] + (float) v / (float) nv));
                const float dly = std::max(1.f, base * (0.6f + 0.1f * (float) v) + depth * lfo);
                float rp = (float) w - dly; if (rp < 0.f) rp += (float) len; if (rp >= (float) len) rp -= (float) len; if (rp < 0.f) rp = 0.f;
                const int i0 = std::min((int) rp, len - 1); const int i1 = (i0 + 1) % len; const float fr = rp - (float) i0;
                const float y = buf[0][(size_t) i0] + (buf[0][(size_t) i1] - buf[0][(size_t) i0]) * fr;
                hl += y * gl[v]; hr += y * gr[v];
            }
            hl *= norm; hr *= norm;
            const float sl = lerpf(io[0][i], hl, hmix), sr_ = lerpf(io[1][i], hr, hmix);
            // Dimension: dos taps cortos con LFO lento en oposicion de fase, mezclados en cruz
            dph += 0.35f / sr; if (dph >= 1.f) dph -= 1.f;
            const float dl = std::sin(6.2831853f * dph), dr = -dl;
            float tap[2];
            for (int c = 0; c < 2; ++c)
            {
                const float dd = std::max(1.f, (7.f + 2.5f * (c == 0 ? dl : dr)) * 0.001f * sr);
                float rp = (float) w - dd; if (rp < 0.f) rp += (float) len; if (rp >= (float) len) rp -= (float) len; if (rp < 0.f) rp = 0.f;
                const int i0 = std::min((int) rp, len - 1); const int i1 = (i0 + 1) % len; const float fr = rp - (float) i0;
                tap[c] = buf[1][(size_t) i0] + (buf[1][(size_t) i1] - buf[1][(size_t) i0]) * fr;
            }
            const float outL = sl + dim * (tap[0] * 0.7f - tap[1] * 0.3f), outR = sr_ + dim * (tap[1] * 0.7f - tap[0] * 0.3f);
            buf[0][(size_t) w] = mono; buf[1][(size_t) w] = mono;
            io[0][i] = lerpf(io[0][i], outL, mix); io[1][i] = lerpf(io[1][i], outR, mix);
            w = (w + 1) % len;
        }
    }
private:
    float sr = 44100.f, ph[8] {}, dph = 0.f;
    int len = 1, w = 0;
    std::vector<float> buf[2];
};

// ---------------------------------------------------------------- utilidades de nuevos efectos
struct Xover4   // Linkwitz-Riley 4o orden (LP/HP en cascada), 2 canales
{
    Biquad lp[2][2], hp[2][2];
    void set(double fs, double f)
    {
        const auto l = BiquadCoef::make(4, fs, f, 0, 0.70710678), h = BiquadCoef::make(3, fs, f, 0, 0.70710678);
        for (int c = 0; c < 2; ++c) for (int s = 0; s < 2; ++s) { lp[c][s].c = l; hp[c][s].c = h; }
    }
    void reset() { for (int c = 0; c < 2; ++c) for (int s = 0; s < 2; ++s) { lp[c][s].reset(); hp[c][s].reset(); } }
    inline void split(int c, float x, float& lo, float& hi) noexcept { lo = lp[c][1].process(lp[c][0].process(x)); hi = hp[c][1].process(hp[c][0].process(x)); }
};

// ---------------------------------------------------------------- distorsion multibanda
class MbDistUnit : public FxUnit
{
public:
    explicit MbDistUnit(int t) : FxUnit(t) {}
    void prepare(double s, int) override { sr = s; reset(); }
    void reset() override { xa.reset(); xb.reset(); lastLo = lastHi = -1.f; }
    static float shape(float x, int type) noexcept
    {
        switch (type)
        {
            case 1: return juce::jlimit(-1.f, 1.f, x);
            case 2: { float y = x; for (int i = 0; i < 4 && std::abs(y) > 1.f; ++i) y = y > 1.f ? 2.f - y : (y < -1.f ? -2.f - y : y); return juce::jlimit(-1.f, 1.f, y); }
            case 3: return x >= 0.f ? fastTanh(x) : 0.6f * fastTanh(x * 0.6f) / 0.6f * 0.8f;
            default: return fastTanh(x);
        }
    }
    void process(float* L, float* R, int n, const FxContext&) override
    {
        if (get(0) != lastLo) { xa.set(sr, get(0)); lastLo = get(0); }
        if (get(1) != lastHi) { xb.set(sr, get(1)); lastHi = get(1); }
        const int type = (int) std::lround(get(8));
        const float dr[3] = { dbToGain(get(2)), dbToGain(get(3)), dbToGain(get(4)) }, lv[3] = { dbToGain(get(5)), dbToGain(get(6)), dbToGain(get(7)) };
        const float out = dbToGain(get(9)), mix = get(10);
        float* io[2] = { L, R };
        for (int i = 0; i < n; ++i)
            for (int c = 0; c < 2; ++c)
            {
                const float x = io[c][i];
                float lo, rest, mid, hi; xa.split(c, x, lo, rest); xb.split(c, rest, mid, hi);
                const float b[3] = { lo, mid, hi };
                float y = 0.f;
                for (int k = 0; k < 3; ++k) y += (dr[k] > 1.001f ? shape(b[k] * dr[k], type) / std::sqrt(dr[k]) : b[k]) * lv[k];
                io[c][i] = lerpf(x, y * out, mix);
            }
    }
private:
    double sr = 44100.0; Xover4 xa, xb; float lastLo = -1.f, lastHi = -1.f;
};

// ---------------------------------------------------------------- pitch shifter (delay doble con ventana)
class PitchUnit : public FxUnit
{
public:
    explicit PitchUnit(int t) : FxUnit(t) {}
    void prepare(double s, int) override { sr = (float) s; for (auto& b : buf) b.assign((size_t) (s * 0.3) + 8, 0.f); reset(); }
    void reset() override { for (auto& b : buf) std::fill(b.begin(), b.end(), 0.f); w = 0; phase = 0.f; }
    void process(float* L, float* R, int n, const FxContext& cx) override
    {
        const float W = get(4) * 0.001f * sr, mix = get(5);
        const int len = (int) buf[0].size();
        float* io[2] = { L, R };
        for (int i = 0; i < n; ++i)
        {
            const double t = cx.noteTime + (double) i / sr;
            const float st = get(0) + get(1) * 0.01f + get(2) * std::exp(-(float) t / std::max(0.005f, get(3) * 0.001f));
            const float ratio = std::exp2(st / 12.f);
            for (int c = 0; c < 2; ++c) buf[c][(size_t) w] = io[c][i];
            float y[2] = { 0.f, 0.f };
            for (int tap = 0; tap < 2; ++tap)
            {
                float p = phase + 0.5f * (float) tap; if (p >= 1.f) p -= 1.f;
                const float wn = std::sin(3.14159265f * p); const float g = wn * wn;
                float rp = (float) w - p * W; while (rp < 0.f) rp += (float) len; if (rp >= (float) len) rp -= (float) len; if (rp < 0.f) rp = 0.f;
                const int i0 = std::min((int) rp, len - 1); const float fr = rp - (float) i0; const int i1 = (i0 + 1) % len;
                for (int c = 0; c < 2; ++c) y[c] += g * (buf[c][(size_t) i0] + (buf[c][(size_t) i1] - buf[c][(size_t) i0]) * fr);
            }
            phase += (1.f - ratio) / std::max(16.f, W); phase -= std::floor(phase);
            w = (w + 1) % len;
            for (int c = 0; c < 2; ++c) io[c][i] = lerpf(io[c][i], y[c], mix);
        }
    }
private:
    float sr = 44100.f, phase = 0.f; int w = 0; std::vector<float> buf[2];
};

// ---------------------------------------------------------------- filtro de formantes (vocales)
class FormantUnit : public FxUnit
{
public:
    explicit FormantUnit(int t) : FxUnit(t) {}
    void prepare(double s, int) override { sr = s; reset(); }
    void reset() override { for (auto& a : bq) for (auto& b : a) b.reset(); cnt = 0; }
    void process(float* L, float* R, int n, const FxContext&) override
    {
        static const float V[5][3] = { { 800, 1150, 2900 }, { 400, 1600, 2700 }, { 350, 1700, 2700 }, { 450, 800, 2830 }, { 325, 700, 2530 } };
        const float vw = juce::jlimit(0.f, 3.999f, get(0)); const int v0 = (int) vw; const float fr = vw - (float) v0;
        const float sh = std::exp2(get(1) / 12.f), q = get(2), drive = 1.f + get(3) * 6.f, out = dbToGain(get(4)), mix = get(5);
        const float amp[3] = { 1.f, 0.7f, 0.5f };
        if (cnt <= 0)
        {
            for (int k = 0; k < 3; ++k)
            {
                const float f = lerpf(V[v0][k], V[v0 + 1][k], fr) * sh;
                const auto cf = BiquadCoef::make(6, sr, f, 0, q * (k == 0 ? 1.f : 1.5f));
                for (int c = 0; c < 2; ++c) bq[c][k].c = cf;
            }
            cnt = 32;
        }
        cnt -= n > 0 ? 1 : 0;
        float* io[2] = { L, R };
        for (int i = 0; i < n; ++i)
            for (int c = 0; c < 2; ++c)
            {
                const float x = fastTanh(io[c][i] * drive) / std::sqrt(drive);
                float y = 0.f; for (int k = 0; k < 3; ++k) y += bq[c][k].process(x) * amp[k] * 2.5f;
                io[c][i] = lerpf(io[c][i], y * out, mix);
            }
    }
private:
    double sr = 44100.0; Biquad bq[2][3]; int cnt = 0;
};

// ---------------------------------------------------------------- saturador
class SatUnit : public FxUnit
{
public:
    explicit SatUnit(int t) : FxUnit(t) {}
    void prepare(double s, int) override { sr = (float) s; reset(); }
    void reset() override { lp[0] = lp[1] = dc[0] = dc[1] = tl[0] = tl[1] = 0.f; }
    void process(float* L, float* R, int n, const FxContext&) override
    {
        const int type = (int) std::lround(get(0));
        const float tlA = 1.f - std::exp(-6.2831853f * 150.f / sr);
        const float drive = dbToGain(get(1)), bias = get(2) * 0.5f, out = dbToGain(get(4)), mix = get(5);
        const float a = 1.f - std::exp(-6.2831853f * std::min(get(3), 0.45f * sr) / sr), dcA = 1.f - std::exp(-6.2831853f * 6.f / sr);
        float* io[2] = { L, R };
        for (int i = 0; i < n; ++i)
            for (int c = 0; c < 2; ++c)
            {
                const float x = io[c][i] * drive + bias; float y;
                switch (type)
                {
                    case 1: y = x / (1.f + std::abs(x * 0.8f)) + 0.12f * x * x / (1.f + x * x); break;                // cinta: curva suave + algo de armonicos pares
                    case 2: y = x >= 0.f ? fastTanh(x) : -0.9f * fastTanh(-x * 1.4f); break;                          // transistor: semiciclos desiguales (armonicos pares + impares)
                    case 4: y = fastTanh(x + 0.25f) - fastTanh(0.25f); break;                                         // triodo
                    case 5: y = x >= 0.f ? x / std::cbrt(1.f + x * x * x) : 0.95f * x / std::sqrt(1.f + x * x); break;  // pentodo: rodilla distinta en cada semiciclo
                    case 6: { const float ax = std::abs(x); const float v = ax < 0.7f ? ax : 0.7f + 0.3f * fastTanh((ax - 0.7f) / 0.3f); y = x < 0.f ? -v : v; break; }   // op-amp: lineal hasta el carril y recorte duro
                    case 7: { tl[c] += tlA * (x - tl[c]); const float hi = x - tl[c]; y = fastTanh(tl[c] * 1.6f) / 1.6f + 0.9f * hi; break; }   // transformador: satura sobre todo los graves
                    case 8: y = fastTanh(0.8f * x) * 1.1f + 0.06f * fastTanh(3.f * x); break;                         // cinta hi-fi
                    case 9: y = x >= 0.f ? 1.f - std::exp(-1.5f * x) : -(1.f - std::exp(1.5f * x)); break;            // overdrive
                    case 10: y = fastTanh(4.f * x); break;                                                            // fuzz
                    case 11: y = 0.3f * x + 0.7f * std::abs(x); break;                                                // rectificador
                    case 12: y = std::sin(1.5707963f * juce::jlimit(-3.f, 3.f, x)); break;                            // sine fold
                    case 13: y = std::abs(x) < 1.f ? 1.5f * (x - x * x * x / 3.f) : (x > 0.f ? 1.f : -1.f); break;    // cubico suave
                    case 3: y = x >= 0.f ? 1.f - std::exp(-x) : -0.7f * (1.f - std::exp(x * 1.3f)); break;           // diodo
                    default: y = fastTanh(x) + 0.08f * fastTanh(2.f * x * x); break;                                   // valvula
                }
                dc[c] += dcA * (y - dc[c]); y -= dc[c];
                y /= std::max(1.f, std::sqrt(drive) * 0.7f);
                lp[c] += a * (y - lp[c]);
                io[c][i] = lerpf(io[c][i], (a >= 0.99f ? y : lp[c]) * out, mix);
            }
    }
private:
    float sr = 44100.f, lp[2] {}, dc[2] {}, tl[2] {};
};

// ---------------------------------------------------------------- bitcrusher
class CrushUnit : public FxUnit
{
public:
    explicit CrushUnit(int t) : FxUnit(t) {}
    void prepare(double s, int) override { sr = (float) s; reset(); }
    void reset() override { cnt = 0; held[0] = held[1] = lp[0] = lp[1] = 0.f; }
    void process(float* L, float* R, int n, const FxContext&) override
    {
        const float bits = get(0), lv = std::exp2(std::max(1.f, bits) - 1.f); const int ds = std::max(1, (int) std::lround(get(1)));
        const float dith = get(2), drive = dbToGain(get(3)), mix = get(5);
        const float a = 1.f - std::exp(-6.2831853f * std::min(get(4), 0.45f * sr) / sr);
        float* io[2] = { L, R };
        for (int i = 0; i < n; ++i)
        {
            if (cnt <= 0)
            {
                cnt = ds;
                for (int c = 0; c < 2; ++c)
                {
                    float x = juce::jlimit(-1.f, 1.f, io[c][i] * drive);
                    if (bits < 15.9f) x = std::round((x + dith * (rng.nextFloat() - rng.nextFloat()) / lv) * lv) / lv;
                    held[c] = x;
                }
            }
            --cnt;
            for (int c = 0; c < 2; ++c) { lp[c] += a * (held[c] - lp[c]); io[c][i] = lerpf(io[c][i], a >= 0.99f ? held[c] : lp[c], mix); }
        }
    }
private:
    float sr = 44100.f, held[2] {}, lp[2] {}; int cnt = 0; juce::Random rng { 5 };
};

// ---------------------------------------------------------------- ducker (sidechain interno disparado por la nota)
class DuckUnit : public FxUnit
{
public:
    explicit DuckUnit(int t) : FxUnit(t) {}
    void process(float* L, float* R, int n, const FxContext& cx) override
    {
        const float depth = get(0), dl = get(1) * 0.001f, at = std::max(0.0005f, get(2) * 0.001f), hd = get(3) * 0.001f, rl = std::max(0.005f, get(4) * 0.001f), cv = get(5);
        for (int i = 0; i < n; ++i)
        {
            const float t = (float) (cx.noteTime + (double) i / sr) - dl;
            float e;
            if (t < 0.f) e = 0.f;
            else if (t < at) e = t / at;
            else if (t < at + hd) e = 1.f;
            else { const float u = juce::jlimit(0.f, 1.f, (t - at - hd) / rl); e = 1.f - shapeU(u, cv); }
            const float g = 1.f - depth * e;
            L[i] *= g; R[i] *= g;
        }
    }
    void prepare(double s, int) override { sr = (float) s; }
private:
    static float shapeU(float u, float c) noexcept { return c >= 0.f ? std::pow(u, 1.f + c * 2.f) : 1.f - std::pow(1.f - u, 1.f - c * 2.f); }
    float sr = 44100.f;
};


// ---------------------------------------------------------------- distorsion por capas ("Logic Dist")
class LayerUnit : public FxUnit
{
public:
    explicit LayerUnit(int t) : FxUnit(t) {}
    void prepare(double s, int) override { sr = (float) s; reset(); }
    void reset() override { for (auto& a : lp) for (auto& b : a) b = 0.f; for (auto& a : dc) for (auto& b : a) b = 0.f; for (auto& a : hold) for (auto& b : a) b = 0.f; for (auto& a : cnt) for (auto& b : a) b = 0; ph = 0.f; }
    void process(float* L, float* R, int n, const FxContext&) override
    {
        const bool par = get(0) > 0.5f; const float mix = get(1), og = dbToGain(get(2));
        struct Ly { bool on; int type; float drive, color, a, lvl, lmix; };
        Ly ly[4]; int active = 0;
        for (int l = 0; l < 4; ++l)
        {
            const int b = 3 + 7 * l;
            ly[l] = { get(b) > 0.5f, (int) std::lround(get(b + 1)), get(b + 2), get(b + 3), 1.f - std::exp(-6.2831853f * std::min(get(b + 4), 0.45f * sr) / sr), dbToGain(get(b + 5)), get(b + 6) };
            active += ly[l].on ? 1 : 0;
        }
        if (active == 0) return;
        const float parNorm = 1.f / std::sqrt((float) active);
        float* io[2] = { L, R };
        for (int i = 0; i < n; ++i)
        {
            ph += 6.2831853f * 220.f / sr; if (ph > 6.2831853f) ph -= 6.2831853f;
            for (int c = 0; c < 2; ++c)
            {
                const float dry = io[c][i]; float y = dry, sum = 0.f;
                for (int l = 0; l < 4; ++l)
                {
                    if (!ly[l].on) continue;
                    const float in = par ? dry : y;
                    float w = shape(ly[l].type, in, ly[l].drive, ly[l].color, c, l);
                    lp[c][l] += ly[l].a * (w - lp[c][l]); w = lp[c][l];                     // tono: paso bajo tras la distorsion
                    dc[c][l] += 0.0005f * (w - dc[c][l]); w -= dc[c][l];                    // quita el DC que crean las asimetrias
                    w = in + (w * ly[l].lvl - in) * ly[l].lmix;
                    if (par) sum += w; else y = w;
                }
                const float res = (par ? sum * parNorm : y) * og;
                io[c][i] = dry + (res - dry) * mix;
            }
        }
    }
private:
    float shape(int type, float x, float drive, float color, int c, int l)
    {
        const float g = dbToGain(drive * 48.f);
        switch (type)
        {
            case 0: return fastTanh(x * g * 0.7f) * 0.9f;                                                       // Overdrive: curva suave
            case 1: { const float v = x * g * (1.f + color); return 0.64f * std::atan(v * 1.4f + color * 0.2f) - 0.13f * color; }   // Distortion: arcotangente, color = asimetria
            case 2: { const float v = x * g; const float hard = juce::jlimit(-1.f, 1.f, v); return hard + (fastTanh(v) - hard) * color * 0.8f; }  // Clip duro (color = codo mas suave)
            case 3: { const float v = x * g; const float f = (1.f - std::exp(-std::abs(v) * 2.f)) * (v < 0.f ? -1.f : 1.f); return f + color * (std::abs(f) * 2.f - 1.f) * 0.3f; }  // Fuzz con octava
            case 4: { const float bias = color * 0.35f; const float v = x * g * 0.8f + bias; return fastTanh(v) - fastTanh(bias) + 0.25f * color * v * v / (1.f + v * v); }  // Tube asimetrico
            case 5: { const float steps = std::exp2(std::max(2.f, 16.f - drive * 13.f)); const int ds = 1 + (int) (color * 15.f);
                      if (cnt[c][l]++ % ds == 0) hold[c][l] = std::round(x * steps * 0.5f) / (steps * 0.5f); return hold[c][l]; }   // Bitcrusher: drive = bits, color = reduccion de samplerate
            case 6: { const float f = std::exp2(color * 6.f); return x + (x * std::sin(ph * f * 0.2272f * 4.f) - x) * std::min(1.f, drive * 1.5f); }   // Ring mod (portadora 50 Hz - 3 kHz segun color)
            case 7: { const float v = x * (1.f + drive * 9.f) + color * 0.2f; return std::sin(v * 1.5707963f) * 0.95f; }   // Wavefold
            default: return x;
        }
    }
    float sr = 44100.f, ph = 0.f, lp[2][4] {}, dc[2][4] {}, hold[2][4] {}; int cnt[2][4] {};
};

// ---------------------------------------------------------------- Disperser: cascada de all-pass (dispersion de fase tipo Kilohearts)
class DisperserUnit : public FxUnit
{
public:
    explicit DisperserUnit(int t) : FxUnit(t) {}
    void prepare(double s, int) override { sr = s; reset(); }
    void reset() override { for (auto& c : z) for (auto& v : c) v = 0.f; fb[0] = fb[1] = 0.f; }
    void process(float* L, float* R, int n, const FxContext&) override
    {
        const float freq = get(0), pinch = get(1), fbk = get(3), out = dbToGain(get(4)), mix = get(5);
        const int N = juce::jlimit(1, 64, (int) std::lround(get(2)));
        for (int k = 0; k < N; ++k)
        {
            const float f = juce::jlimit(20.f, (float) (sr * 0.45), freq * std::exp2(pinch * 4.f * (((float) k + 0.5f) / (float) N - 0.5f)));
            const float t = std::tan(3.14159265f * f / (float) sr);
            a[k] = (t - 1.f) / (t + 1.f);
        }
        float* ch[2] = { L, R };
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < n; ++i)
            {
                const float dry = ch[c][i];
                float x = dry + fbk * fb[c];
                for (int k = 0; k < N; ++k) { const float y = a[k] * x + z[c][k]; z[c][k] = x - a[k] * y; x = y; }
                fb[c] = std::tanh(x);
                ch[c][i] = lerpf(dry, x * out, mix);
            }
    }
private:
    double sr = 44100.0; float a[64] {}, z[2][64] {}, fb[2] {};
};

// ---------------------------------------------------------------- stereo widener por bandas
class WidenUnit : public FxUnit
{
public:
    explicit WidenUnit(int t) : FxUnit(t) {}
    void prepare(double s, int) override { sr = s; reset(); }
    void reset() override { xo.reset(); last = -1.f; }
    void process(float* L, float* R, int n, const FxContext&) override
    {
        if (get(0) != last) { xo.set(sr, get(0)); last = get(0); }
        const float wl = get(1), wh = get(2), out = dbToGain(get(3)), mix = get(4);
        for (int i = 0; i < n; ++i)
        {
            float lo[2], hi[2];
            xo.split(0, L[i], lo[0], hi[0]); xo.split(1, R[i], lo[1], hi[1]);
            const float ml = 0.5f * (lo[0] + lo[1]), sl = 0.5f * (lo[0] - lo[1]) * wl, mh = 0.5f * (hi[0] + hi[1]), sh = 0.5f * (hi[0] - hi[1]) * wh;
            const float l = (ml + sl + mh + sh) * out, r = (ml - sl + mh - sh) * out;
            L[i] = lerpf(L[i], l, mix); R[i] = lerpf(R[i], r, mix);
        }
    }
private:
    double sr = 44100.0; Xover4 xo; float last = -1.f;
};


// ---------------------------------------------------------------- Chroma: excitador de espectro por "colores" (paleta + hue/sat/lum)
class ChromaUnit : public FxUnit
{
public:
    explicit ChromaUnit(int t) : FxUnit(t) {}
    void prepare(double s, int) override
    {
        sr = s; for (auto& d : dl) d.assign((size_t) (s * 0.06) + 8, 0.f);
        reset();
    }
    void reset() override { for (auto& d : dl) std::fill(d.begin(), d.end(), 0.f); wp = 0; for (auto& a : rc) for (auto& b : a) b.reset(); for (auto& a : flt) for (auto& b : a) b.reset(); cnt = 0; hpS[0] = hpS[1] = lpS[0] = lpS[1] = 0.f; for (auto& a : exS) a[0] = a[1] = 0.f; }
    struct Prof { float low, high, mid, sat, even, tail; };
    static Prof profile(int k)
    {
        const int g = k / 8, i = k % 8; const float u = (float) i / 7.f;
        switch (g)
        {
            case 0: return { 2.f + 2.f * u, -2.f - 3.f * u, -1.f, 0.55f, 0.7f, 0.3f };          // oscuros: graves llenos, agudos suaves
            case 1: return { -1.f, 2.f + 3.f * u, 1.f, 0.25f, 0.3f, 0.7f };                    // claros: aire
            case 2: return { 1.f, 1.f + u, 1.f, 0.3f, 0.6f, 0.5f };                             // suaves
            default: return { 1.f, 2.f, 2.5f + 2.f * u, 0.85f, 0.15f, 0.5f };                   // vivos: presencia y armonicos impares
        }
    }
    void process(float* L, float* R, int n, const FxContext& cx) override
    {
        const int k = juce::jlimit(0, 31, (int) std::lround(get(0)));
        const auto pf = profile(k);
        const float hue = std::fmod((float) ((k % 8) * 45) + get(1) + 360.f, 360.f);
        const float focus = 120.f * std::exp2(hue / 360.f * 6.f);                 // 120 Hz .. ~7.7 kHz
        const float sat = get(2) * pf.sat * 2.f, lum = get(3), depth = get(4), space = get(5) * depth, res = get(6) * depth, out = dbToGain(get(7)), mix = get(8);
        if (cnt <= 0)
        {
            const auto cl = BiquadCoef::make(1, sr, 180, (pf.low) * depth * 2.f, 0.7), ch = BiquadCoef::make(2, sr, 5000, (pf.high + lum * 8.f) * depth * 2.f, 0.7),
                       cm = BiquadCoef::make(0, sr, focus, pf.mid * depth * 2.f, 0.9);
            const auto r1 = BiquadCoef::make(6, sr, focus, 0, 6.0 + res * 24.0), r2 = BiquadCoef::make(6, sr, std::min(focus * 2.f, 15000.f), 0, 6.0 + res * 24.0);
            for (int c = 0; c < 2; ++c) { flt[c][0].c = cl; flt[c][1].c = ch; flt[c][2].c = cm; flt[c][3].c = r1; flt[c][4].c = r2; }
            static const int iv[14][4] = { { 0, 0, 0, 0 }, { 0, 0, 0, 0 }, { 0, 12, 24, 36 }, { 0, 7, 12, 19 }, { 0, 4, 7, 12 }, { 0, 3, 7, 12 }, { 0, 2, 7, 12 }, { 0, 5, 7, 12 },
                                           { 0, 4, 7, 11 }, { 0, 3, 7, 10 }, { 0, 4, 7, 10 }, { 0, 3, 6, 9 }, { 0, 4, 8, 12 }, { 0, 3, 7, 14 } };
            chordOn = get(9) > 0.5f;
            if (chordOn)
            {
                const int ch = juce::jlimit(1, 13, (int) std::lround(get(9)));
                float root;
                if (get(12) < 0.5f) root = 65.406f * std::exp2((float) (int) std::lround(get(10)) / 12.f) * std::exp2(std::round(get(11)));
                else root = 440.f * std::exp2(((float) cx.note - 69.f) / 12.f) * std::exp2(std::round(get(11)) - 1.f);
                const int nn = ch == 1 ? 1 : 4;
                // resonador de verdad: el tiempo de caida (Ring, en segundos hasta -60 dB) fija el Q de cada nota (Q = pi f t60 / ln 1000) y cada una se compensa en ganancia
                const double ring = juce::jlimit(0.05, 4.0, (double) get(13) > 0.0 ? (double) get(13) : 0.8);
                for (int q = 0; q < 4; ++q)
                {
                    const double fq = juce::jlimit(30.f, 16000.f, root * std::exp2((float) iv[ch][q] / 12.f)), Q = juce::jlimit(4.0, 600.0, 3.14159265 * fq * ring / 6.9078);
                    const double al = std::sin(6.2831853 * fq / sr) / (2.0 * Q);
                    rcG[q] = (float) juce::jlimit(1.0, 40.0, 1.0 / std::sqrt(al));
                    for (int c2 = 0; c2 < 2; ++c2) rc[c2][q].c = BiquadCoef::make(6, sr, fq, 0, Q);
                }
                nChord = nn;
            }
            {   // el color de la paleta tambien limita DONDE caen los armonicos nuevos: oscuros = calidos (paso bajo bajo), claros = aire (solo agudos), vivos = presencia
                const int g = k / 8; const float u = (float) (k % 8) / 7.f;
                const float fc = g == 0 ? 1200.f + 900.f * u : g == 1 ? 3500.f + 1500.f * u : g == 2 ? 3000.f + 1500.f * u : juce::jlimit(2500.f, 9000.f, focus * 2.f);
                exA = 1.f - std::exp(-6.2831853f * fc / (float) sr); exHp = (g == 1);
            }
            hpA = 1.f - std::exp(-6.2831853f * std::max(400.f, focus * 0.6f) / (float) sr);
            lpA = 1.f - std::exp(-6.2831853f * juce::jlimit(2000.f, 12000.f, focus * 2.5f) / (float) sr);
            cnt = 1;   // coeficientes al dia en cada bloque
        }
        --cnt;
        static const float tapMs[2][4] = { { 3.1f, 7.3f, 13.7f, 21.9f }, { 4.3f, 9.1f, 16.1f, 25.3f } };
        static const float tapG[4] = { 0.5f, 0.4f, 0.3f, 0.2f };
        const int len = (int) dl[0].size();
        float* io[2] = { L, R };
        for (int i = 0; i < n; ++i)
            for (int c = 0; c < 2; ++c)
            {
                const float x = io[c][i];
                float y = flt[c][2].process(flt[c][1].process(flt[c][0].process(x)));
                // armonicos: mezcla par (x^2) / impar (tanh) filtrada con paso alto, solo se suma la parte nueva
                const float d = y * (1.f + sat * depth * 5.f);
                const float shaped = pf.even * (d * std::abs(d) / (1.f + std::abs(d)) ) * 1.5f + (1.f - pf.even) * (fastTanh(d) - d * 0.f);
                hpS[c] += hpA * (shaped - hpS[c]);
                float exc = shaped - hpS[c];
                exS[c][0] += exA * (exc - exS[c][0]); exS[c][1] += exA * (exS[c][0] - exS[c][1]);
                exc = exHp ? exc - exS[c][1] : exS[c][1];
                y += exc * sat * depth * 0.8f;
                if (chordOn) { float rs = 0.f; for (int q = 0; q < nChord; ++q) rs += rc[c][q].process(y) * rcG[q]; y += res * 1.5f * fastTanh(rs * (nChord > 1 ? 0.3f : 0.5f)); }   // fastTanh: el anillo nunca revienta aunque lo excite un golpe fuerte
                else y += (flt[c][3].process(y) + 0.6f * flt[c][4].process(y)) * res * 1.6f;
                // espacio: primeras reflexiones
                const int wpi = (wp + i) % len; dl[c][(size_t) wpi] = y;
                float sp = 0.f;
                for (int t = 0; t < 4; ++t) { int rp = wpi - (int) (tapMs[c][t] * 0.001f * (float) sr); if (rp < 0) rp += len; rp = juce::jlimit(0, len - 1, rp); sp += dl[c][(size_t) rp] * tapG[t]; }
                lpS[c] += lpA * (sp - lpS[c]);
                y += lpS[c] * space * (0.5f + pf.tail);
                io[c][i] = lerpf(x, y * out, mix);
            }
        // el puntero de escritura avanza una vez por muestra (ambos canales ya procesados)
        wp = (wp + n) % len;
    }
private:
    double sr = 44100.0; std::vector<float> dl[2]; int wp = 0, cnt = 0; Biquad flt[2][5]; Biquad rc[2][4]; float rcG[4] { 1.f, 1.f, 1.f, 1.f }; float hpS[2] {}, lpS[2] {}, exS[2][2] {}, hpA = 0.1f, lpA = 0.3f, exA = 0.2f; bool exHp = false, chordOn = false; int nChord = 4;
};

std::shared_ptr<FxUnit> makeOttUnit() { return std::make_shared<OttUnit>(FX_OTT); }
std::shared_ptr<FxUnit> makePunchUnit() { return std::make_shared<PunchUnit>(FX_Punch); }

} // namespace


// Envoltorio de sobremuestreo: ejecuta una unidad no lineal a 2x o 4x la frecuencia de muestreo para que sus armonicos
// no se plieguen (aliasing). Los parametros se copian al interior antes de cada bloque.
class OsWrapUnit : public FxUnit
{
public:
    OsWrapUnit(int t, std::shared_ptr<FxUnit> in, int stages) : FxUnit(t), inner(std::move(in)), nStages(stages) {}
    void prepare(double sr, int maxBlock) override
    {
        factor = 1 << nStages;
        os = std::make_unique<juce::dsp::Oversampling<float>>(2, (size_t) nStages, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, false);
        os->initProcessing((size_t) maxBlock);
        inner->prepare(sr * factor, maxBlock * factor);
    }
    void reset() override { if (os) os->reset(); inner->reset(); }
    void process(float* L, float* R, int n, const FxContext& cx) override
    {
        if (os == nullptr || n <= 0) return;
        for (int i = 0; i < kFxParams; ++i) inner->p[i].store(get(i), std::memory_order_relaxed);
        float* ch[2] = { L, R };
        juce::dsp::AudioBlock<float> blk(ch, 2, (size_t) n);
        auto up = os->processSamplesUp(blk);
        inner->process(up.getChannelPointer(0), up.getChannelPointer(1), (int) up.getNumSamples(), cx);
        os->processSamplesDown(blk);
    }
private:
    std::shared_ptr<FxUnit> inner; int nStages = 1, factor = 2; std::unique_ptr<juce::dsp::Oversampling<float>> os;
};

std::shared_ptr<FxUnit> FxUnit::create(int type)
{
    std::shared_ptr<FxUnit> u;
    switch (type)
    {
        case FX_Dist: case FX_Clip: u = std::make_shared<DistUnit>(type); break;
        case FX_Comp: u = std::make_shared<CompUnit>(type); break;
        case FX_OTT: u = std::make_shared<CompUnit>(FX_Comp); break;   // compatibilidad: ahora es el modo OTT del Compresor
        case FX_Reverb: u = std::make_shared<ReverbUnit>(type); break;
        case FX_Punch: u = std::make_shared<ReverbUnit>(FX_Reverb); break;   // compatibilidad: ahora es el modo Punch del Reverb
        case FX_Delay: u = std::make_shared<DelayUnit>(type); break;
        case FX_Chorus: case FX_Flanger: u = std::make_shared<ModDelayUnit>(type); break;
        case FX_Phaser: u = std::make_shared<PhaserUnit>(type); break;
        case FX_Filter: u = std::make_shared<FilterUnit>(type); break;
        case FX_EQ: u = std::make_shared<EqUnit>(type); break;
        case FX_Conv: u = std::make_shared<ConvUnit>(type); break;
        case FX_Shaper: u = std::make_shared<ShaperUnit>(type); break;
        case FX_Gate: u = std::make_shared<GateUnit>(type); break;
        case FX_Limiter: u = std::make_shared<LimUnit>(type); break;
        case FX_Trem: u = std::make_shared<TremUnit>(type); break;
        case FX_Ring: u = std::make_shared<RingUnit>(type); break;
        case FX_MS: u = std::make_shared<MsUnit>(type); break;
        case FX_Decim: u = std::make_shared<DecimUnit>(type); break;
        case FX_Hyper: u = std::make_shared<HyperUnit>(type); break;
        case FX_MbDist: u = std::make_shared<OsWrapUnit>(type, std::make_shared<MbDistUnit>(type), 1); break;
        case FX_Pitch: u = std::make_shared<PitchUnit>(type); break;
        case FX_Formant: u = std::make_shared<FormantUnit>(type); break;
        case FX_Sat: u = std::make_shared<OsWrapUnit>(type, std::make_shared<SatUnit>(type), 2); break;
        case FX_Crush: u = std::make_shared<CrushUnit>(type); break;
        case FX_Duck: u = std::make_shared<DuckUnit>(type); break;
        case FX_Widen: u = std::make_shared<WidenUnit>(type); break;
        case FX_Disperser: u = std::make_shared<DisperserUnit>(type); break;
        case FX_Chroma: u = std::make_shared<ChromaUnit>(type); break;
        case FX_Layer: u = std::make_shared<OsWrapUnit>(type, std::make_shared<LayerUnit>(type), 2); break;
        case FX_Tail: u = std::make_shared<TailUnit>(type); break;
        default: u = std::make_shared<UtilUnit>(FX_Util); break;
    }
    u->setDefaults();
    if (type == FX_OTT) u->set(10, 1.f);
    if (type == FX_Punch)
    {
        const float d[13] = { 0.35f, 0.5f, 1.f, 0.35f, 0.f, 150.f, 9000.f, 0.f, 1.f, 180.f, 40.f, 0.3f, -30.f };
        for (int i = 0; i < 13; ++i) if (i != 7) u->set(i, d[i]);
        u->envOn.store(true); u->envTime.store(350.f);
    }   // el Reverb Punch solo suena al inicio (curva editable)
    // las distorsiones nunca procesan el Transient por defecto (bit 4): el click debe pasar limpio
    if (type == FX_Dist || type == FX_Clip || type == FX_Sat || type == FX_MbDist || type == FX_Crush || type == FX_Decim || type == FX_Layer || type == FX_Shaper)
        u->srcMask.store(63 & ~16);
    return u;
}


// ====================================================================== presets por efecto (nombre + "indice:valor ...")
namespace
{
struct PresetDef { const char* name; const char* vals; };
const std::vector<PresetDef>& presetDefs(int type)
{
    static const std::vector<PresetDef> none;
    static const std::vector<PresetDef> disp {
        { "Click To Zap", "0:1200 1:0.2 2:32 3:0 5:1" }, { "Fat Transient Smear", "0:500 1:0.3 2:24 3:0 5:0.7" }, { "Laser Chirp", "0:2500 1:0.1 2:48 3:0.2 5:1" },
        { "Metallic Ring", "0:900 1:0.4 2:20 3:0.6 5:0.6" }, { "Subtle Punch Softener", "0:300 1:0.4 2:12 3:0 5:0.8" }, { "Tail Phase Wash", "0:150 1:0.6 2:40 3:0.3 5:0.5" } };
    static const std::vector<PresetDef> dist { { "Clean Warmth", "0:3 1:6" }, { "Hardstyle Raw", "0:1 1:14 3:12000" }, { "Screech Fold", "0:2 1:13" }, { "Tape Glue", "0:14 1:8" },
        { "Gritty Diode", "0:7 1:12 7:0.3" }, { "Heavy Stomp", "0:27 1:14" }, { "Sine Fold", "0:12 1:12" }, { "Parallel Crunch", "0:0 1:16 5:0.4" }, { "Arctan Smooth", "0:17 1:10" } };
    static const std::vector<PresetDef> clip { { "Soft Glue", "0:3 1:-1 2:0.6" }, { "Loud Hardstyle", "0:6 1:-0.3 2:0.3" }, { "Hard Brick", "0:8 1:-0.5 2:0.15" }, { "Gentle Touch", "0:2 1:-1 2:0.8" } };
    static const std::vector<PresetDef> comp { { "Punch Glue", "0:-14 1:3 2:20 3:100 8:1" }, { "Kick Squash", "0:-24 1:8 2:5 3:80 5:6 8:1" }, { "Smooth Opto", "0:-16 1:2.5 2:30 3:200 8:2" },
        { "Parallel Smash", "0:-30 1:10 2:1 3:60 5:8 6:0.4" }, { "Vintage Vari-Mu", "0:-18 1:3 2:15 3:150 8:3" } };
    static const std::vector<PresetDef> ottRaw { { "Classic OTT", "0:1" }, { "Side Boost 200-1000 Hz (Mid/Side)", "0:0.3 13:1 7:200 8:1000 15:5 9:1" }, { "Wide Highs Only (Mid/Side)", "0:0.4 13:1 16:6" }, { "Gentle OTT", "0:0.4 9:0.6" }, { "Hard Squash", "0:1 10:2" }, { "Soft Glue", "0:0.35 10:1" }, { "Upward Only", "10:3" }, { "Bass Heavy", "4:4 6:-2" } };
    static const std::vector<PresetDef> compAll = [&]
    {
        auto v = comp;
        for (auto& p : ottRaw)
        {
            static std::deque<std::string> pool;   // los PresetDef guardan const char*: el texto debe vivir siempre
            juce::String s = "10:1";
            for (auto& t : juce::StringArray::fromTokens(p.vals, " ", "")) s << " " << (11 + t.upToFirstOccurrenceOf(":", false, false).getIntValue()) << ":" << t.fromFirstOccurrenceOf(":", false, false);
            pool.push_back(("OTT - " + juce::String(p.name)).toStdString()); const char* nm = pool.back().c_str(); pool.push_back(s.toStdString()); v.push_back({ nm, pool.back().c_str() });
        }
        return v;
    }();
    static const std::vector<PresetDef> rev { { "Bright Plate", "0:0.45 7:2 3:0.25" }, { "Cathedral", "0:0.9 7:3 3:0.35 4:30" }, { "Freeze Pad", "7:5 3:0.4" }, { "Punch - 80s Gate", "8:1 0:0.5 9:200 10:8 3:0.5" },
        { "Punch - Euphoric", "8:1 0:0.45 9:260 10:60 3:0.4 11:0.4" }, { "Punch - Long", "8:1 0:0.6 9:500 10:150 3:0.45" }, { "Punch - Raw Tail", "8:1 0:0.3 9:180 10:40 11:0.3 5:200" },
        { "Punch - Tight", "8:1 0:0.2 9:120 10:25 3:0.3" }, { "Small Room", "0:0.25 7:1 3:0.2" }, { "Warm Hall", "0:0.8 1:0.7 3:0.3" } };
    static const std::vector<PresetDef> del { { "Slap", "0:90 3:0.15 4:0.2" }, { "Tape Echo", "0:320 3:0.45 8:1" }, { "Dark Dub", "8:2 3:0.6 7:4000" }, { "Wide Multi-tap", "8:4 4:0.3" }, { "Ping-Pong", "5:1 0:380 3:0.4" } };
    static const std::vector<PresetDef> cho { { "Subtle Wide", "0:0.4 1:0.3 4:0.35" }, { "Lush Ensemble", "0:0.8 1:0.7 4:0.6 5:1" }, { "Vibrato", "0:5 1:0.4 4:1" } };
    static const std::vector<PresetDef> fla { { "Jet Sweep", "0:0.15 1:0.8 3:0.7" }, { "Soft Flange", "0:0.3 1:0.4 3:0.3 4:0.4" }, { "Metallic", "2:1 3:0.85 1:0.3" } };
    static const std::vector<PresetDef> pha { { "Slow Swirl", "0:0.2 1:0.7 2:800 3:0.5" }, { "Fast Wobble", "0:2 1:0.8 2:1500 3:0.3" }, { "Deep Sweep", "1:1 3:0.8" } };
    static const std::vector<PresetDef> fil { { "Dark Low Pass", "0:1 1:800" }, { "Clean High Pass 30", "0:3 1:30 2:0.1" }, { "Telephone", "0:4 1:1500 2:0.4" }, { "Comb Metal", "0:7 1:400 2:0.7" }, { "Sub Cut 40", "0:3 1:40" },
        { "Acid Resonant Ladder", "0:10 1:900 2:0.8 3:0.4" }, { "Anti-Fizz LP 8k (steep)", "0:16 1:8000 2:0.05" }, { "Band Growl 800", "0:19 1:800 2:0.75 3:0.3" },
        { "Comb Rain", "0:8 1:1500 2:0.6" }, { "Diode Squelch", "0:24 1:700 2:0.75 3:0.3" }, { "High Shelf Air", "0:22 1:8000 2:0.5" }, { "Kick Tail Dark LP48", "0:16 1:3500 2:0.1" },
        { "Lo-Fi LP 6 dB", "0:11 1:2500" }, { "Low Shelf Boost 100", "0:21 1:100 2:0.55" }, { "Notch Boxy 400", "0:20 1:400 2:0.5" }, { "Phase Smear", "0:23 1:700 2:0.7" },
        { "Phaser Notches", "0:13 1:1200 2:0.6" }, { "Radio", "0:19 1:1800 2:0.5" }, { "Remove Sub HP 150 (steep)", "0:17 1:150 2:0.1" }, { "Resonant Peak 250 (body)", "0:6 1:250 2:0.6" },
        { "Resonant Peak 60 (sub)", "0:6 1:60 2:0.7" }, { "Ring Mod Metal", "0:14 1:300 2:0.5" }, { "Riser - HP Resonant (automate Cutoff)", "0:3 1:300 2:0.7" }, { "Rumble Cleaner HP 30 (steep)", "0:18 1:30 2:0.05" },
        { "Sallen-Key Smooth", "0:25 1:2200 2:0.45" }, { "Sub Only LP 120", "0:15 1:120 2:0.1" }, { "Underwater", "0:15 1:500 2:0.35" }, { "Vowel Formant", "0:9 1:1000 2:0.6" },
        { "Riser - LP Resonant (automate Cutoff)", "0:1 1:400 2:0.75" } };
    // (cada banda = 6 parametros: On, Type, Freq, Gain, Q, Mode -> B2 empieza en 6, B4 en 18, B7 en 36, B8 en 42; antes estos presets usaban indices viejos y no hacian nada o apagaban el audio)
    static const std::vector<PresetDef> eq { { "Air Shelf", "44:10000 45:3" }, { "Kick Mid Scoop", "20:400 21:-5 22:1.2" }, { "Kick Sub Boost", "8:55 9:3 10:0.8 20:350 21:-3" },
        { "Low Cut 30", "1:3 2:30" }, { "Telephone", "1:3 2:500 43:4 44:3500" }, { "Tilt Bright", "3:-2 45:2" }, { "Top Click Boost", "38:5000 39:4 45:2" } };
    static const std::vector<PresetDef> util { { "-6 dB", "0:-6" }, { "Mono", "9:1" }, { "Mono Bass", "5:120" }, { "Wide", "2:1.4 5:120" } };
    static const std::vector<PresetDef> conv { { "Big Hall", "2:0 0:0.3" }, { "Kick Tail - Euphoric", "2:5 0:0.35" }, { "Kick Tail - Harmonic", "2:7 0:0.35" }, { "Kick Tail - Old School", "2:8 0:0.35" },
        { "Kick Tail - Raw", "2:6 0:0.35" }, { "Kick Tail - Reverse Swell", "2:9 0:0.4" } };
    static const std::vector<PresetDef> shp { { "Click Boost", "0:9 2:0.8" }, { "Long Boom", "1:6" }, { "More Punch", "0:6 1:-2" }, { "Tight", "1:-8" } };
    static const std::vector<PresetDef> dec { { "8-bit Grit", "0:16000 1:8" }, { "Gameboy", "0:8000 1:4" }, { "Light Air Bite", "0:32000 1:12 3:0.5" }, { "Crunchy 12k", "0:12000 1:10" } };
    static const std::vector<PresetDef> gat { { "Soft Gate", "3:300 4:-20" }, { "Tail Chop", "0:-25 2:10 3:15" }, { "Tight Gate", "0:-35 2:20 3:60" } };
    static const std::vector<PresetDef> lim { { "Brick", "0:10 1:-0.5 2:40" }, { "Loud", "0:6" }, { "Transparent", "0:2 2:150" } };
    static const std::vector<PresetDef> trm { { "Auto-Pan Slow", "0:0.5 5:1" }, { "Fast Tremolo", "0:9 3:0.7" }, { "Square Chop", "0:8 3:1 4:2" } };
    static const std::vector<PresetDef> ms { { "Mono Low End", "4:150" }, { "Narrow", "2:0.6" }, { "Wide Highs", "2:1.4 4:200" } };
    static const std::vector<PresetDef> rng { { "Bell", "0:1400 2:0.4" }, { "Metallic Clang", "0:800 2:0.5" }, { "Robot", "0:120 1:1 2:0.6" } };
    static const std::vector<PresetDef> hyp { { "Hyper Wide", "3:0.7 5:1" }, { "Subtle Dimension", "3:0.2 4:0.6" }, { "Supersaw-ish", "2:8 1:0.7 3:0.6" } };
    static const std::vector<PresetDef> mb { { "Clean Sub + Dirty Mids", "2:0 3:18 4:8" }, { "Mid Only Fold", "3:20 4:0 8:2" }, { "Raw Kick Body", "2:4 3:20 4:10 8:1" }, { "Screech Highs", "2:0 3:6 4:24 8:2" }, { "Warm Tube", "2:8 3:8 4:8 8:3" } };
    static const std::vector<PresetDef> pit { { "Detune Thick", "1:15 5:0.5" }, { "Dive Down (screech start)", "2:12 3:80" }, { "Fifth Up Layer", "0:7 5:0.5" }, { "Octave Down", "0:-12" }, { "Octave Up", "0:12" }, { "Rise Intro", "2:-12 3:150" } };
    static const std::vector<PresetDef> frm { { "Growl", "0:3 2:8 3:0.6" }, { "Screech Morph", "0:2 1:5" }, { "Vowel - A", "0:0" }, { "Vowel - E", "0:1" }, { "Vowel - I", "0:2" }, { "Vowel - O", "0:3" }, { "Vowel - U", "0:4" } };
    static const std::vector<PresetDef> sat { { "Diode Fuzz", "0:3 1:18" }, { "Subtle Glue", "1:3" }, { "Tape Soft", "0:1 1:8" }, { "Transistor Edge", "0:2 1:14" }, { "Warm Tube", "0:0 1:9" } };
    static const std::vector<PresetDef> cru { { "8-bit Console", "0:8 1:4" }, { "Destroyed", "0:4 1:16 4:6000" }, { "Digital Dirt", "0:10 1:1 3:6 5:0.5" }, { "Light Crush", "0:12 1:2" } };
    static const std::vector<PresetDef> duc { { "Classic Sidechain", "0:0.8 2:5 3:20 4:250 5:0.3" }, { "Fast Tight", "0:0.9 2:2 3:5 4:100" }, { "Gentle Duck", "0:0.4 4:200" }, { "Long Swell", "0:1 4:800 5:-0.4" }, { "Pumping", "0:1 4:400 5:0.6" } };
    static const std::vector<PresetDef> tai {   // 0 Start 1 Length 2 Round 3 Fundamental Dip 4 Mid Tone 5 Mid Tone Freq 6 Brightness 7 Grain 8 Mix
        { "Edge Grain Only", "2:0 3:0 4:0 6:0 7:0.7" }, { "Gentle Round", "2:0.35 3:0 4:0 6:0 7:0" }, { "Mid Tone Swell 450", "2:0 3:0 4:9 5:450 6:0 7:0.1" },
        { "Reference Style Tail", "0:0.3 1:0.35 2:0.6 3:12 4:9 5:450 6:5 7:0.35" }, { "Round + Duck Fundamental", "2:0.7 3:16 4:4 6:2 7:0.15" }, { "Slow Bloom", "0:0.45 1:0.7 2:0.5 3:8 4:8 5:380 6:4 7:0.2" } };
    static const std::vector<PresetDef> lay {
        { "Logic Kick Classic", "0:0 3:1 4:0 5:0.45 6:0.2 7:20000 8:0 9:1 10:1 11:2 12:0.7 13:0.25 14:20000 15:-3 16:1 17:1 18:1 19:0.55 20:0.3 21:9000 22:-2 23:1 24:0" },
        { "Layered Crunch (parallel)", "0:1 3:1 4:0 5:0.5 6:0.3 7:20000 10:1 11:3 12:0.4 13:0.4 14:12000 15:-4 17:1 18:5 19:0.4 20:0.5 21:20000 22:-6 24:0" },
        { "Tube then Fold", "0:0 3:1 4:4 5:0.5 6:0.5 7:20000 10:1 11:7 12:0.45 13:0.2 14:16000 15:-3 17:0 24:0" },
        { "Gabber Stack", "0:0 3:1 4:2 5:0.8 6:0.2 7:20000 10:1 11:2 12:0.9 13:0.5 14:15000 15:-4 17:1 18:3 19:0.7 20:0.6 21:8000 22:-4 24:1 25:1 26:0.6 27:0.2 28:6000 29:-2 30:1" },
        { "Subtle Warmth", "0:0 1:0.7 3:1 4:4 5:0.25 6:0.3 7:20000 10:0 17:0 24:0" },
        { "Bit Layer on Top", "0:1 3:1 4:0 5:0.4 7:20000 10:1 11:5 12:0.55 13:0.4 14:20000 15:-8 17:0 24:0" } };
    static const std::vector<PresetDef> wid { { "Mono Bass, Wide Top", "1:0 2:1.3" }, { "Subtle", "2:1.15" }, { "Super Wide", "2:1.8" }, { "Wide Mids", "0:500 2:1.5" } };
    static const std::vector<PresetDef> chr { { "Bright Air", "0:13 9:0 2:0.3 3:0.5 4:0.7 5:0.3" }, { "Dark Warmth", "0:1 9:0 2:0.5 3:-0.3 4:0.7" }, { "Kick Colour - Orange", "0:29 9:0 2:0.6 4:0.7 6:0.2" },
        { "Kick Colour - Violet", "0:31 9:0 2:0.6 4:0.7 6:0.35 5:0.3" }, { "Rawstyle Edge", "0:26 9:0 2:0.9 4:0.8 6:0.3" }, { "Resonant Ring", "0:25 9:0 6:0.8 4:0.8" }, { "Chord - Minor Colour", "0:17 6:0.7 9:5 4:0.8" }, { "Chord - Follow Note Power", "0:29 6:0.7 9:3 12:1 11:2 4:0.8" }, { "Soft Glow", "0:22 9:0 2:0.3 4:0.5 5:0.3" },
        { "Subtle Presence", "0:10 9:0 2:0.25 4:0.4" }, { "Wide Space", "0:9 9:0 5:0.8 4:0.7" },
        { "Resonator - Root F", "9:1 10:5 11:1 13:0.8 6:0.4 4:0.8" }, { "Resonator - F Major", "9:4 10:5 11:1 13:1.2 6:0.4 4:0.8" }, { "Resonator - F# Major Low", "9:4 10:6 11:0 13:1.5 6:0.35 4:0.8" }, { "Color Kick - High Sus4 (E)", "9:7 10:4 11:4 13:0.6 6:0.6 4:0.8" } };
    switch (type)
    {
        case FX_Chroma: return chr;
        case FX_Dist: return dist; case FX_Clip: return clip; case FX_Comp: case FX_OTT: return compAll; case FX_Reverb: case FX_Punch: return rev;
        case FX_Delay: return del; case FX_Chorus: return cho; case FX_Flanger: return fla; case FX_Phaser: return pha; case FX_Filter: return fil; case FX_EQ: return eq;
        case FX_Util: return util; case FX_Conv: return conv; case FX_Shaper: return shp; case FX_Decim: return dec; case FX_Gate: return gat; case FX_Limiter: return lim;
        case FX_Trem: return trm; case FX_MS: return ms; case FX_Ring: return rng; case FX_Hyper: return hyp; case FX_MbDist: return mb; case FX_Pitch: return pit;
        case FX_Formant: return frm; case FX_Sat: return sat; case FX_Crush: return cru; case FX_Duck: return duc; case FX_Widen: return wid; case FX_Layer: return lay; case FX_Disperser: return disp; case FX_Tail: return tai;
        default: return none;
    }
}
} // namespace

juce::StringArray fxPresetNames(int type)
{
    juce::StringArray a; for (auto& p : presetDefs(type)) a.add(p.name); return a;
}

void fxApplyPreset(FxUnit& u, int index)
{
    const auto& v = presetDefs(u.type);
    if (index < 0 || index >= (int) v.size()) return;
    u.setDefaults();
    const auto toks = juce::StringArray::fromTokens(v[(size_t) index].vals, " ", "");
    for (auto& t : toks) { const int i = t.upToFirstOccurrenceOf(":", false, false).getIntValue(); if (i >= 0 && i < kFxParams) u.set(i, t.fromFirstOccurrenceOf(":", false, false).getFloatValue()); }
    if (u.type == FX_Reverb && juce::StringArray::fromTokens(v[(size_t) index].vals, " ", "").contains("8:1")) { u.envOn.store(true); u.envTime.store(350.f); }
}

// ====================================================================== cadena
FxChain::FxChain() { publish(std::make_shared<Vec>()); }

void FxChain::publish(std::shared_ptr<Vec> v)
{
    std::shared_ptr<const Vec> nv = v;
    {
        const juce::SpinLock::ScopedLockType l(lock);
        graveyard.push_back(current);
        current = nv;
    }
    ++revision;
    ensureShadows();
}

void FxChain::prepare(double s, int mb)
{
    sr = s; maxBlock = mb;
    for (auto& d : envDry) d.assign((size_t) mb, 0.f);
    for (auto& d : mixDry) d.assign((size_t) mb, 0.f);
    for (auto& u : snapshot()) u->prepare(s, mb);
    { const juce::SpinLock::ScopedLockType l(lock); cached = current; shCur = nullptr; shCached = nullptr; }
    ensureShadows();   // las copias se vuelven a crear con la nueva frecuencia de muestreo
}

void FxChain::reset()
{
    for (auto& u : snapshot()) { u->reset(); u->quietRun = 0; }
    std::shared_ptr<const ShadowTable> t; { const juce::SpinLock::ScopedLockType l(lock); t = shCur; }
    if (t != nullptr) for (auto& en : t->e) for (auto& sh : en.inst) { sh->reset(); sh->quietRun = 0; }
}

uint64_t FxChain::quickSig(const Vec& v)
{
    uint64_t h = 1469598103934665603ull;
    for (auto& u : v) { h ^= (uint64_t) (uintptr_t) u.get() * 0x9E3779B97F4A7C15ull + (uint64_t) (u->bypass.load(std::memory_order_relaxed) ? 1 : 0) + ((uint64_t) (u->srcMask.load(std::memory_order_relaxed) & 63) << 1); h *= 1099511628211ull; h ^= h >> 29; }
    return h;
}

uint64_t FxChain::fullSig(const Vec& v) const
{
    uint64_t h = quickSig(v);
    for (auto& u : v) { h ^= (uint64_t) u->extra.hashCode64() + 0x9E3779B97F4A7C15ull + (h << 6) + (h >> 2); }
    return h;
}

// Plan de ruteo: para cada efecto activo, los flujos (0 = "resto", 1..6 = Osc1, Osc2, Osc3, Noise, Transient, Sub) que procesa se reparten en copias.
// Dos flujos comparten copia solo si TODOS los efectos posteriores los tratan igual (los dos dentro o los dos fuera de sus fuentes): asi fusionarlos es exacto.
void FxChain::ensureShadows()
{
    const juce::ScopedLock sl(shBuild);
    const auto v = snapshot();
    const uint64_t full = fullSig(v), quick = quickSig(v);
    std::shared_ptr<const ShadowTable> old;
    { const juce::SpinLock::ScopedLockType l(lock); old = shCur; }
    if (old != nullptr && old->full == full) return;

    const int N = (int) v.size();
    std::vector<int> act; std::vector<int> mask((size_t) N);
    for (int i = 0; i < N; ++i) { mask[(size_t) i] = v[(size_t) i]->srcMask.load() & 63; if (!v[(size_t) i]->bypass.load()) act.push_back(i); }
    auto mem = [&](int s, int i) { return s == 0 || ((mask[(size_t) i] >> (s - 1)) & 1); };

    auto t = std::make_shared<ShadowTable>(); t->quick = quick; t->full = full; t->e.resize((size_t) N);
    for (size_t a = 0; a < act.size(); ++a)
    {
        const int i = act[a];
        std::vector<std::pair<std::string, uint8_t>> classes;
        for (int s = 0; s < 7; ++s)
        {
            if (!mem(s, i)) continue;
            std::string key; key.reserve(act.size() - a);
            for (size_t b = a + 1; b < act.size(); ++b) key.push_back(mem(s, act[b]) ? '1' : '0');
            bool found = false;
            for (auto& c : classes) if (c.first == key) { c.second = (uint8_t) (c.second | (1 << s)); found = true; break; }
            if (!found) classes.push_back({ key, (uint8_t) (1 << s) });
        }
        auto& en = t->e[(size_t) i];
        for (auto& c : classes) en.cls.push_back(c.second);
        // copias sombra: se reutilizan las que ya existian (conservan su estado) y se crean las que falten
        const FxUnit* owner = v[(size_t) i].get();
        en.owner = owner; en.extraHash = (uint64_t) owner->extra.hashCode64();
        const ShadowEntry* prev = nullptr;
        if (old != nullptr) for (auto& oe : old->e) if (oe.owner == owner && oe.extraHash == en.extraHash) { prev = &oe; break; }
        for (size_t c = 1; c < en.cls.size(); ++c)
        {
            if (prev != nullptr && c - 1 < prev->inst.size()) { en.inst.push_back(prev->inst[c - 1]); continue; }
            auto sh = FxUnit::create(owner->type);
            sh->extra = owner->extra; sh->restoreExtra(); sh->prepare(sr, maxBlock);
            en.inst.push_back(sh);
        }
    }
    {
        const juce::SpinLock::ScopedLockType l(lock);
        shGrave.push_back(shCur); shCur = t;
    }
    while (shGrave.size() > 4) shGrave.erase(shGrave.begin());
}

int FxChain::splitMask()
{
    {
        const juce::SpinLock::ScopedTryLockType l(lock);
        if (l.isLocked()) { cached = current; shCached = shCur; }
    }
    int m = 0;
    if (cached != nullptr)
        for (auto& u : *cached) if (!u->bypass.load(std::memory_order_relaxed)) m |= ~u->srcMask.load(std::memory_order_relaxed) & 63;
    return m;
}

void FxChain::applyAutomation(FxUnit* u)
{
    const auto& info = fxParams(u->type);
    for (size_t i = 0; i < info.size(); ++i)
    {
        const int a = u->assign[i].load(std::memory_order_relaxed);
        if (a < 1 || a > 8 || autoSrc[a - 1] == nullptr) continue;
        const float v = juce::jlimit(0.f, 1.f, autoSrc[a - 1]->load(std::memory_order_relaxed));
        const auto& pi = info[i];
        float out;
        if (pi.kind == 1) out = std::round(v * (float) std::max(1, pi.choices.size() - 1));
        else if (pi.kind == 2) out = v > 0.5f ? 1.f : 0.f;
        else
        {
            float x = v;
            if (pi.centre > pi.mn && pi.centre < pi.mx)
            { const float sk = std::log(0.5f) / std::log((pi.centre - pi.mn) / (pi.mx - pi.mn)); x = std::pow(v, 1.f / sk); }
            out = pi.mn + (pi.mx - pi.mn) * x;
        }
        u->set((int) i, out);
    }
}

void FxChain::runUnit(FxUnit* inst, FxUnit* u, float* L, float* R, int c, int offset, const FxContext& cx)
{
    // ahorro de CPU: si la entrada lleva 10 s en silencio absoluto y el efecto ya no emite nada, no se procesa hasta que vuelva la señal
    float pin = 0.f; for (int i = 0; i < c; ++i) pin = std::max(pin, std::max(std::abs(L[i]), std::abs(R[i])));
    const bool silentIn = pin < 1.0e-7f;
    if (silentIn && inst->quietRun > (int) (10.0 * sr)) return;
    // Mix generico (EQ y Utility no tienen un mix propio en su DSP): mezcla seco/efecto aqui
    const int mi = u->type == FX_EQ ? kEqMixIdx : u->type == FX_Util ? kUtilMixIdx : -1;
    const float mx = mi >= 0 ? juce::jlimit(0.f, 1.f, u->get(mi)) : 1.f;
    if (mx < 0.9995f && (int) mixDry[0].size() >= c)
    {
        std::copy(L, L + c, mixDry[0].begin()); std::copy(R, R + c, mixDry[1].begin());
        runUnitInner(inst, u, L, R, c, offset, cx);
        for (int i = 0; i < c; ++i) { L[i] = mixDry[0][(size_t) i] + (L[i] - mixDry[0][(size_t) i]) * mx; R[i] = mixDry[1][(size_t) i] + (R[i] - mixDry[1][(size_t) i]) * mx; }
    }
    else runUnitInner(inst, u, L, R, c, offset, cx);
    if (silentIn) { float po = 0.f; for (int i = 0; i < c; ++i) po = std::max(po, std::max(std::abs(L[i]), std::abs(R[i]))); inst->quietRun = po < 1.0e-7f ? inst->quietRun + c : 0; }
    else inst->quietRun = 0;
}

void FxChain::runUnitInner(FxUnit* inst, FxUnit* u, float* L, float* R, int c, int offset, const FxContext& cx)
{
    if (inst != u) for (int i = 0; i < kFxParams; ++i) inst->p[i].store(u->p[i].load(std::memory_order_relaxed), std::memory_order_relaxed);   // la copia usa los mismos parametros
    if (u->envOn.load(std::memory_order_relaxed) && (int) envDry[0].size() >= c)
    {
        std::copy(L, L + c, envDry[0].begin()); std::copy(R, R + c, envDry[1].begin());
        inst->process(L, R, c, cx);
        const double spanS = std::max(0.01, (double) u->envTime.load() * 0.001);
        for (int i = 0; i < c; ++i)
        {
            const float m = u->envCurve.lookup((float) ((cx.noteTime + (double) (offset + i) / sr) / spanS));
            L[i] = envDry[0][(size_t) i] + (L[i] - envDry[0][(size_t) i]) * m;
            R[i] = envDry[1][(size_t) i] + (R[i] - envDry[1][(size_t) i]) * m;
        }
    }
    else inst->process(L, R, c, cx);
}

// stems (opcional): flujo 0 = resto, 1..6 = fuente separada. Cada efecto procesa solo los flujos de su mascara "Sources";
// los flujos que procesa se fusionan en uno (asi el efecto conserva un unico estado).
void FxChain::process(float* L, float* R, int n, const FxContext& cx, float* const* stL, float* const* stR)
{
    {
        const juce::SpinLock::ScopedTryLockType l(lock);
        if (l.isLocked()) { cached = current; shCached = shCur; }
    }
    if (cached == nullptr) return;
    int done = 0;
    while (done < n)
    {
        const int c = std::min(maxBlock, n - done);
        if (stL == nullptr)
        {
            for (auto& u : *cached)
            {
                if (u->bypass.load(std::memory_order_relaxed)) continue;
                applyAutomation(u.get());
                runUnit(u.get(), u.get(), L + done, R + done, c, done, cx);
            }
        }
        else
        {
            int grp[7]; for (int k = 0; k < 7; ++k) grp[k] = k;
            const ShadowTable* tb = (!legacyRouting.load(std::memory_order_relaxed) && shCached != nullptr && shCached->quick == quickSig(*cached) && shCached->e.size() == cached->size()) ? shCached.get() : nullptr;
            size_t ui = 0;
            for (auto& u : *cached)
            {
                const ShadowEntry* se = tb != nullptr ? &tb->e[ui] : nullptr; ++ui;
                if (u->bypass.load(std::memory_order_relaxed)) continue;
                applyAutomation(u.get());
                const int m = u->srcMask.load(std::memory_order_relaxed);
                const size_t nCls = se != nullptr && !se->cls.empty() ? se->cls.size() : 1;
                for (size_t k = 0; k < nCls; ++k)
                {
                    const bool planned = se != nullptr && !se->cls.empty();
                    const int cm = planned ? (int) se->cls[k] : (1 | ((m & 63) << 1));   // sin plan valido (cambio reciente): una sola copia con todas las fuentes marcadas
                    int target = -1;
                    for (int s = 0; s < 7; ++s)
                    {
                        if (!((cm >> s) & 1)) continue;
                        const int g = grp[s];
                        if (target < 0) { target = g; continue; }
                        if (g == target) continue;
                        const int keep = std::min(g, target), gone = std::max(g, target);
                        for (int i = 0; i < c; ++i) { stL[keep][done + i] += stL[gone][done + i]; stR[keep][done + i] += stR[gone][done + i]; stL[gone][done + i] = 0.f; stR[gone][done + i] = 0.f; }
                        for (int q = 0; q < 7; ++q) if (grp[q] == gone) grp[q] = keep;
                        target = keep;
                    }
                    if (target < 0) continue;
                    FxUnit* inst = k == 0 ? u.get() : se->inst[k - 1].get();
                    runUnit(inst, u.get(), stL[target] + done, stR[target] + done, c, done, cx);
                }
            }
            for (int i = 0; i < c; ++i) { L[done + i] = 0.f; R[done + i] = 0.f; }
            bool used[7] {};
            for (int k = 0; k < 7; ++k)
            {
                const int g = grp[k]; if (used[g]) continue; used[g] = true;
                for (int i = 0; i < c; ++i) { L[done + i] += stL[g][done + i]; R[done + i] += stR[g][done + i]; }
            }
        }
        done += c;
    }
}

FxChain::Vec FxChain::snapshot() const
{
    const juce::SpinLock::ScopedLockType l(lock);
    return current != nullptr ? Vec(*current) : Vec();
}

std::shared_ptr<FxUnit> FxChain::add(int type, int index)
{
    auto u = FxUnit::create(type);
    u->prepare(sr, maxBlock);
    auto v = std::make_shared<Vec>(snapshot());
    if (index < 0 || index > (int) v->size()) index = (int) v->size();
    v->insert(v->begin() + index, u);
    publish(v);
    return u;
}

void FxChain::remove(int index)
{
    auto v = std::make_shared<Vec>(snapshot());
    if (index < 0 || index >= (int) v->size()) return;
    v->erase(v->begin() + index);
    publish(v);
}

void FxChain::move(int from, int to)
{
    auto v = std::make_shared<Vec>(snapshot());
    const int n = (int) v->size();
    if (from < 0 || from >= n || to < 0 || to >= n || from == to) return;
    auto u = (*v)[(size_t) from];
    v->erase(v->begin() + from);
    v->insert(v->begin() + to, u);
    publish(v);
}

void FxChain::clear() { publish(std::make_shared<Vec>()); }

juce::ValueTree FxChain::toValueTree() const
{
    juce::ValueTree t("FXCHAIN");
    for (auto& u : snapshot())
    {
        juce::ValueTree n("FX");
        n.setProperty("type", u->type, nullptr);
        n.setProperty("bypass", u->bypass.load(), nullptr);
        juce::String s;
        const int cnt = (int) fxParams(u->type).size();
        for (int i = 0; i < cnt; ++i) s << juce::String(u->get(i), 5) << " ";
        n.setProperty("params", s, nullptr);
        { juce::String as; bool any = false; for (int i = 0; i < cnt; ++i) { const int a = u->assign[i].load(); as << a << " "; any |= a != 0; } if (any) n.setProperty("assign", as, nullptr); }
        if (u->extra.isNotEmpty()) n.setProperty("extra", u->extra, nullptr);
        n.setProperty("srcMask", u->srcMask.load(), nullptr);
        if (u->envOn.load()) { n.setProperty("envOn", true, nullptr); n.setProperty("envTime", u->envTime.load(), nullptr); n.setProperty("envCurve", u->envCurve.toString(), nullptr); }
        t.appendChild(n, nullptr);
    }
    return t;
}

void FxChain::fromValueTree(const juce::ValueTree& t)
{
    auto v = std::make_shared<Vec>();
    for (auto n : t)
    {
        if (!n.hasType("FX")) continue;
        const int type = juce::jlimit(0, (int) FX_Count - 1, (int) n.getProperty("type"));
        auto u = FxUnit::create(type);
        u->prepare(sr, maxBlock);
        u->bypass.store((bool) n.getProperty("bypass"));
        const auto toks = juce::StringArray::fromTokens(n.getProperty("params").toString(), " ", "");
        const bool oldOtt = type == FX_OTT;
        const bool oldPunch = type == FX_Punch;   // presets antiguos: Reverb Punch -> Reverb en modo Punch
        for (int i = 0; i < toks.size() && i < kFxParams; ++i) { if (oldPunch) { if (i < 11) u->set(fxPunchToReverbIndex(i), toks[i].getFloatValue()); } else if (oldOtt) { if (i < 13) u->set(fxOttToCompIndex(i), toks[i].getFloatValue()); } else u->set(i, toks[i].getFloatValue()); }
        if (oldOtt) u->set(10, 1.f);
        { const auto at = juce::StringArray::fromTokens(n.getProperty("assign").toString(), " ", ""); for (int i = 0; i < at.size() && i < kFxParams; ++i) u->assign[oldPunch ? fxPunchToReverbIndex(i) : oldOtt ? fxOttToCompIndex(i) : i].store(at[i].getIntValue()); }
        u->extra = n.getProperty("extra").toString(); u->restoreExtra();
        u->srcMask.store(n.hasProperty("srcMask") ? ((int) n.getProperty("srcMask") & 63) : 63);   // proyectos antiguos sin la propiedad: todo enlazado, como antes
        if ((bool) n.getProperty("envOn")) { u->envOn.store(true); u->envTime.store((float) n.getProperty("envTime")); u->envCurve.fromString(n.getProperty("envCurve").toString()); }
        v->push_back(u);
    }
    publish(v);
}

// ====================================================================== respuesta EQ (UI)
double eqBandResponseDb(const FxUnit& eq, int b, double f, double sr)
{
    const int o = b * 6;
    if (eq.get(o) < 0.5f) return 0.0;
    return 20.0 * std::log10(std::max(1.0e-9, eqMagnitude((int) std::lround(eq.get(o + 1)), sr, eq.get(o + 2), eq.get(o + 3), eq.get(o + 4), f)));
}

double eqResponseDb(const FxUnit& eq, double f, double sr)
{
    double db = eq.get(kEqOutIdx);
    for (int b = 0; b < kEqBands; ++b) db += eqBandResponseDb(eq, b, f, sr);
    return db;
}
} // namespace hk
