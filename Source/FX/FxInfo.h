#pragma once
#include <juce_core/juce_core.h>
#include "FxChain.h"

namespace hk
{
// Explicaciones tecnicas de cada efecto (modo LEARN de la pagina FX). Generado a partir de los textos de ayuda.
inline juce::String fxInfo(int t)
{
    switch (t)
    {
        case FX_Dist: return juce::String(juce::CharPointer_UTF8(R"HKINFO(DISTORTION - waveshaper with oversampling.
Every sample goes through a non-linear transfer curve y = f(drive*x + bias). The curve decides which harmonics appear: symmetric curves (Soft/tanh, Hard Clip, Arctan) create ODD harmonics (3rd, 5th: hollow, square-like); asymmetric ones (Diode, Asym Clip, Tube, Bias different from 0) add EVEN harmonics (2nd, 4th: warm, octave-up). Wavefold / Sine Fold / Foldback reflect the signal when it passes the limit, creating dense metallic overtones that move with the level (the classic 'screech').

Drive: gain before the curve (more drive = more harmonics and more compression).
Bias: shifts the signal off-centre so the curve is hit asymmetrically (even harmonics).
Tone: low-pass after the curve to tame fizz.
Output: level compensation.
Mix: parallel distortion (keeps the punch of the dry kick).
Oversample: runs the curve at 2x-8x rate so harmonics above Nyquist do not fold back as aliasing (use 4x or more for a clean top end).
Asymmetry: different gain for the positive and negative half-wave.

Tip: Mix 30-50% with high drive keeps the sub clean and adds bite.)HKINFO"));
        case FX_Clip: return juce::String(juce::CharPointer_UTF8(R"HKINFO(CLIPPER - peak clipper (hard or soft).
Everything above the Ceiling is flattened (hard) or rounded (Softness). Clipping adds odd harmonics and removes peaks, so the kick gets louder at the same peak level - the core of the hardstyle loudness trick.

Drive: pushes the signal into the ceiling.
Ceiling: maximum level.
Softness: blends a tanh knee so the clip is less harsh.
Oversample: avoids aliasing from the sharp corners.
Hard Ceiling: guarantees the output never exceeds the ceiling even with soft knee.

Tip: put it last in the chain with 2-8 dB of drive.)HKINFO"));
        case FX_Comp: return juce::String(juce::CharPointer_UTF8(R"HKINFO(COMPRESSOR - feed-forward dynamics processor.
When the detected level crosses the Threshold the gain is reduced by the Ratio (4:1 = every 4 dB above the threshold becomes 1 dB).

Attack: how fast it clamps (slow attack lets the click through = more punch).
Release: how fast it lets go.
Knee: softens the transition.
Makeup: restores the level.
Detect: Peak reacts to transients, RMS to average energy.
Type: character of the detector/gain (Clean, Punch, Opto-like, Vari-Mu style).
SC High-pass: filters the detector (side-chain) so the sub does not make it pump.
Mix: parallel compression.

Mode: switch to OTT multiband (see below).

Tip: 5-20 ms attack and 80-150 ms release for punch.

OTT MULTIBAND MODE (parameters starting with "OTT"): upward + downward compression in 3 bands.
The signal is split at Xover Lo / Xover Hi (Linkwitz-Riley 4th order, phase-coherent). In each band loud parts are pushed down and quiet parts are lifted, giving a dense, bright, loud result. Depth = amount, Time = speed, Low/Mid/High = band gains, Upward/Downward = amount of each side.
Stereo = Mid / Side: the compressor works on the mid (centre) and side (width) signals separately. Then Low/Mid/High gain the MID, and Side Low/Mid/High gain only the SIDE. Example: Xover Lo 200 Hz, Xover Hi 1000 Hz and Side Mid +5 dB widens only the 200-1000 Hz area.
Tip: Depth 30-50% on a kick tail brings out the ring without destroying the transient.)HKINFO"));
        case FX_OTT: return juce::String(juce::CharPointer_UTF8(R"HKINFO(OTT MULTIBAND - upward + downward compression in 3 bands.
The signal is split at Xover Lo / Xover Hi (Linkwitz-Riley 4th order, phase-coherent). In each band, loud parts are compressed down and quiet parts are lifted up towards the same level. Result: dense, bright, aggressive sound where tails and details come forward.

Depth: overall amount. Time: envelope speed.
In / Out: input and output gain.
Low / Mid / High: band gains.
Upward / Downward: amount of each type of compression.
Mix: parallel blend.

Tip: Depth 30-50% on a kick tail brings out the ring without destroying the transient.)HKINFO"));
        case FX_Reverb: return juce::String(juce::CharPointer_UTF8(R"HKINFO(REVERB - algorithmic reverb with two modes.
CLASSIC: a network of comb and all-pass filters simulates many reflections that decay over time.
Size: decay length / room size. Damp: high-frequency absorption (dark tails). Width: stereo spread. Pre-delay: gap before the reverb starts (keeps the attack clear). Low / High Cut: filter the reverb signal so it does not cloud the sub or hiss. Type: room model - Hall, Room, Plate, Cathedral, Bright, Freeze, Spring (short and bright), Chamber, Ambience (very short reflections), Dark Hall, Shimmer (an octave-up copy is added to the tail) and Infinite (very long tail). Mode: Classic or Punch (gated).

PUNCH (gated): the same reverb, but its tail is closed by a gate that opens on every kick.
Gate Len: how long the tail stays open. Gate Rel: how fast it closes (short = tight 80s gate, long = euphoric tail). Duck: lowers the reverb while the kick hits so the transient stays clean. Trigger: level that opens the gate.

Tip: filter the reverb below ~150 Hz (Low Cut) to keep the low end tight.)HKINFO"));
        case FX_Delay: return juce::String(juce::CharPointer_UTF8(R"HKINFO(DELAY - feedback delay line.
The signal is stored and played back after Time (or a musical Division when Sync is on, locked to the host BPM).

Feedback: sends the output back to the input making repeats.
Low / High Cut: filter every repeat so it gets darker.
Ping-Pong: alternates repeats between left and right.
Type: Digital (clean), Tape (saturated and wobbly), Dark, Dual (different L/R times), Multi-tap, Analog (BBD: dark and soft, light wobble), Lo-Fi (band-limited and bit-reduced), Reverse (each repeat plays backwards), Diffuse (all-pass smear on every repeat, like a blurred echo), Triplet taps (taps at 2/3 and 1/3 of the time).
Wobble: modulates the delay time (tape flutter).

Tip: 20-80 ms thickens, 1/8 triplets give rhythmic tails.)HKINFO"));
        case FX_Chorus: return juce::String(juce::CharPointer_UTF8(R"HKINFO(CHORUS - modulated short delay.
A copy of the signal is delayed by a few milliseconds (Delay) and the delay time is swept by an LFO (Rate, Depth). Because the pitch changes while the delay moves, the copy is slightly detuned; mixed with the dry signal it sounds thicker and wider.

Stereo: offsets the LFO phase between L and R. Feedback: makes it more resonant.
Tip: low Mix on the high end gives width without phasing the sub.)HKINFO"));
        case FX_Flanger: return juce::String(juce::CharPointer_UTF8(R"HKINFO(FLANGER - very short modulated delay with feedback.
Same idea as a chorus but with delays of 0.1-10 ms and feedback. Mixing the dry signal with a delayed copy creates a COMB FILTER (notches at regular frequencies); the LFO sweeps the notches up and down (the 'jet' sound). Feedback sharpens the notches (metallic ringing).

Depth: sweep range. Delay: starting position of the comb. Rate: LFO speed.)HKINFO"));
        case FX_Phaser: return juce::String(juce::CharPointer_UTF8(R"HKINFO(PHASER - cascade of all-pass filters.
All-pass filters do not change the level but rotate the phase around their frequency. Mixing the result with the dry signal cancels frequencies where the phase is opposite = moving notches.

Centre: middle frequency of the sweep. Depth: sweep range. Rate: LFO speed. Feedback: resonance of the notches. Smoother and less metallic than the flanger.)HKINFO"));
        case FX_Filter: return juce::String(juce::CharPointer_UTF8(R"HKINFO(FILTER - resonant multimode filter.
LP removes highs above Cutoff, HP removes lows, Band keeps a band, Notch removes a band, Peak boosts one, Comb creates harmonic notches (metallic), Formant gives vowel-like peaks, Ladder Drive is a saturating 4-pole low-pass (analog style). 12/24 = slope in dB per octave (24 is steeper).

Res: boosts the area around the cutoff (self-oscillation near max). Drive: saturates before filtering.
Tip: HP 24 at 25-35 Hz removes inaudible rumble that wastes headroom.)HKINFO"));
        case FX_EQ: return juce::String(juce::CharPointer_UTF8(R"HKINFO(EQ - 8-band parametric equaliser (biquad filters).
Bell boosts/cuts around a frequency (Q = width: high Q is narrow). Low/High Shelf tilt everything below/above. High/Low Pass remove one side. Notch removes a narrow band. Mode: Stereo processes L/R; Mid / Side processes only the centre or only the sides (e.g. cut the low Side to keep the bass mono).

Drag the points in the graph; the wheel changes Q; double-click adds/removes a band. The grey curve behind is the live spectrum (Analyzer).
Kick tips: 40-60 Hz boost = sub weight, 250-400 Hz cut = remove boxiness, 3-6 kHz boost = click.)HKINFO"));
        case FX_Util: return juce::String(juce::CharPointer_UTF8(R"HKINFO(UTILITY - gain, pan and stereo tools.
Gain: level. Pan: balance. Width: scales the Side signal (0 = mono, 1 = original, 2 = extra wide). Mid / Side: separate gain for centre and sides. Mono Below: sums everything under that frequency to mono (bass must be mono for club systems). Invert L / R: flips polarity (fixes phase problems). Swap: exchanges channels. Mono: sums everything.)HKINFO"));
        case FX_Conv: return juce::String(juce::CharPointer_UTF8(R"HKINFO(CONVOLVER - convolution reverb.
The signal is convolved with an impulse response (IR): a recording of a real space or a designed tail. Every input sample is replaced by a scaled copy of the IR, so the result is the sound as if played in that space. Includes Hall / Plate / Cathedral IRs and designed 'Kick Tail' IRs (Euphoric, Raw, Harmonic, Old School, Reverse Swell) plus Custom file.

Length: trims the IR. Damp: darkens it. Pre-delay: delays it. Low / High Cut: filter the tail. Width: stereo spread.)HKINFO"));
        case FX_Shaper: return juce::String(juce::CharPointer_UTF8(R"HKINFO(TRANSIENT SHAPER - level-independent dynamics.
Two envelope followers (fast and slow) are compared: when the fast one is above the slow one we are in the ATTACK part; when it is below, we are in the SUSTAIN part. Attack and Sustain raise or lower those parts in dB regardless of the input level (unlike a compressor there is no threshold).

Speed: detector time constants. Output / Mix as usual.
Use +Attack for click, -Sustain for tighter kicks, +Sustain for a longer boom.)HKINFO"));
        case FX_Decim: return juce::String(juce::CharPointer_UTF8(R"HKINFO(DECIMATOR - sample-rate and bit-depth reducer.
Rate: the signal is sampled and held at a lower rate, which folds high frequencies back as inharmonic aliasing (digital, metallic).
Bits: quantises the amplitude to fewer steps; the quantisation error is a harsh noise that follows the signal.
Jitter: randomises the hold time for a rougher, less periodic texture.)HKINFO"));
        case FX_Gate: return juce::String(juce::CharPointer_UTF8(R"HKINFO(GATE - downward expander.
Reduces the level (down to Range) when the signal is under the Threshold. Attack / Hold / Release shape how quickly it opens, stays open and closes. Use it to chop tails, tighten reverbs or remove noise between hits.)HKINFO"));
        case FX_Limiter: return juce::String(juce::CharPointer_UTF8(R"HKINFO(LIMITER - peak limiter.
Gain pushes the signal into the Ceiling; any peak above the ceiling is reduced by a fast gain-reduction envelope (Release = recovery time). Safer than the Clipper for the final stage, but heavy limiting causes pumping.)HKINFO"));
        case FX_Trem: return juce::String(juce::CharPointer_UTF8(R"HKINFO(TREMOLO / AUTO-PAN - amplitude modulation.
An LFO (Sine, Triangle, Square, Saw) modulates the volume (Tremolo) or the left/right balance (Auto-Pan). Rate can be free (Hz) or synced to the tempo (Sync + Division). Depth = amount.)HKINFO"));
        case FX_MS: return juce::String(juce::CharPointer_UTF8(R"HKINFO(MID/SIDE - matrix stereo processor.
Splits the stereo signal into Mid (L+R, the centre) and Side (L-R, the width), processes them separately and recombines them. Mid / Side Gain, Low Cuts (remove low frequencies from the side to keep the bass mono), Side High Cut, Width, and Solo to listen to each part. Mix = parallel.)HKINFO"));
        case FX_Ring: return juce::String(juce::CharPointer_UTF8(R"HKINFO(RING MODULATOR - multiplies the signal by an oscillator.
Output = input x carrier. It creates the sum and difference frequencies (f1+f2, f1-f2) and removes the originals, giving bell-like, metallic, inharmonic sounds.
Freq: carrier frequency. Shape: carrier waveform. Drive: saturates the product.)HKINFO"));
        case FX_Hyper: return juce::String(juce::CharPointer_UTF8(R"HKINFO(HYPER / DIMENSION - unison chorus + dimension effect.
Hyper: several (Unison) detuned, modulated copies are summed to thicken the sound (like a supersaw unison applied to any audio). Detune: spread of the copies. Rate: modulation speed.
Dimension: tiny stereo delays that widen the sound without obvious modulation (like a Roland Dimension D). Stereo: width of the result.)HKINFO"));
        case FX_MbDist: return juce::String(juce::CharPointer_UTF8(R"HKINFO(MULTIBAND DISTORTION - 3-band split with individual drive.
The signal is split at Xover Lo and Xover Hi with Linkwitz-Riley 4th-order crossovers (they sum back flat and phase-coherent). Each band has its own Drive, and Level; the Type (Soft, Hard clip, Fold, Tube) is shared. Distorting only mids/highs keeps the sub clean and focused while the top end gets aggressive.
Typical kick: Low 0 dB drive, Mid +15-20 dB, High +8 dB.)HKINFO"));
        case FX_Pitch: return juce::String(juce::CharPointer_UTF8(R"HKINFO(PITCH SHIFTER - dual delay-line shifter.
Two delay taps read the signal with a moving delay (the faster the delay changes, the bigger the pitch change) and are crossfaded with a sine-squared window so the jumps are inaudible.
Semitones / Fine: static shift. Dive: extra shift at the start of every note that decays back to 0 over Dive Time (instant pitch drop/rise). Window: grain size - small = tight and low latency, large = smoother on low sounds.
The algorithm has about Window/2 of latency and slightly smears transients.)HKINFO"));
        case FX_Formant: return juce::String(juce::CharPointer_UTF8(R"HKINFO(FORMANT FILTER - vowel filter.
Vowels are defined by 3 resonant peaks (formants) of the vocal tract: A (800, 1150, 2900 Hz), E (400, 1600, 2700), I (350, 1700, 2700), O (450, 800, 2830), U (325, 700, 2530). The effect runs three band-pass filters in parallel at those frequencies and morphs between vowels (Vowel).
Shift: moves all formants up/down. Resonance: narrows them. Drive: saturates before the filters. Gives the 'talking' growl of rawstyle kicks.)HKINFO"));
        case FX_Sat: return juce::String(juce::CharPointer_UTF8(R"HKINFO(SATURATOR - gentle harmonic saturation.
Like Distortion but with smoother curves modelled on hardware: Tube (tanh + some 2nd harmonic), Tape (soft knee, even harmonics), Transistor (x / sqrt(1 + x^2)), Diode (asymmetric exponential). A DC blocker removes the offset created by Bias.
Drive: amount. Bias: asymmetry. Tone: low-pass on the result.)HKINFO"));
        case FX_Crush: return juce::String(juce::CharPointer_UTF8(R"HKINFO(BITCRUSHER - quantisation + downsample.
Bits reduces the amplitude resolution (each bit = 6 dB of dynamic range; 8 bits = grainy, 4 = very noisy). Downsample holds each sample for N samples (aliasing). Dither adds noise before quantising so low-level detail turns into noise instead of harsh steps. Drive pushes the level into the quantiser, Post LP tames the result.)HKINFO"));
        case FX_Duck: return juce::String(juce::CharPointer_UTF8(R"HKINFO(DUCKER - internal sidechain.
Lowers the volume on every note start with an envelope: Delay (wait), Attack (how fast it goes down), Hold, Release (how long it takes to come back, shaped by Curve). Depth: how far it ducks. No external sidechain is needed: it is triggered by the note itself.
Combine it with the SOURCES row to duck only the sub, the tail or the reverb.)HKINFO"));
        case FX_Disperser: return juce::String(juce::CharPointer_UTF8(R"HKINFO(DISPERSER (phase smear).
A chain of all-pass filters: it does not change the tone, it delays some frequencies more than others. On a kick this
turns the sharp click into a short "pew / zap" chirp and makes the transient softer and more fat.
Frequency: where the smear is centred. Pinch: how far apart the stages are (0 = all at the same frequency = strongest zap).
Stages: how many all-pass filters (more = longer chirp). Feedback: adds a ringing, metallic resonance.
Tip: Mix 100%, Stages 20-40, Frequency 300-1500 Hz, then put a Clipper after it to catch the new peaks.)HKINFO"));
        case FX_Layer: return juce::String(juce::CharPointer_UTF8(R"HKINFO(LAYERED DISTORTION ("Logic Dist").
Up to 4 distortion stages (layers) in one effect, the classic way old kick tutorials stacked several distortions: a soft overdrive for body, a clip for level and a fuzz or fold for the edge.

Routing: Serial = each layer feeds the next one (the sound gets more and more saturated). Parallel = every layer distorts the clean input and they are summed (keeps the low end clean and adds colour).
Each layer has: On, Type, Drive (how hard it is pushed), Color (a second control whose meaning depends on the type), Tone (low-pass after the distortion, tames fizz), Level (output of the layer) and Mix (how much of the layer replaces the incoming signal).
Types: Overdrive (smooth tanh), Distortion (arctan, Color = asymmetry), Clip (hard clip, Color softens the knee), Fuzz (octave-ish fuzz), Tube (asymmetric, even harmonics), Bitcrusher (Drive = fewer bits, Color = lower sample rate), Ring Mod (Color = carrier frequency), Wavefold (folds the wave back on itself).
Tip: a soft Overdrive first, then a Clip, then a gentle Tone low-pass makes a loud but controlled hardstyle kick. Keep Level of the last layer lower so you do not clip the output.)HKINFO"));
        case FX_Widen: return juce::String(juce::CharPointer_UTF8(R"HKINFO(STEREO WIDENER (per band).
A 4th-order crossover splits the signal at Split. Each band is converted to Mid/Side and its Side level is scaled: Low Width (usually 0 = mono bass) and High Width (above 1 = wider top). Keeps the kick centred and solid while the highs become wide.)HKINFO"));
        case FX_Chroma: return juce::String(juce::CharPointer_UTF8(R"HKINFO(CHROMA - colour exciter.
Each Palette entry (32: Dark, Light, Soft, Vivid) is a preset 'tone': a low shelf, a high shelf and a bell at the focus frequency, plus how much harmonic saturation it adds (even vs odd harmonics).

Hue: moves the focus frequency around the colour wheel (120 Hz to ~7.7 kHz).
Saturation: amount of generated harmonics (high-passed, so only NEW harmonics are added).
Luminance: brightness (high shelf).
Depth: scales the whole colour.
Space: early reflections (3-26 ms taps) filtered by the colour.
Resonate: ringing band-pass resonances.
Chord / Key / Octave: instead of following the Hue, the resonators are tuned to the notes of a chord (Root, Octaves, Power, Major, Minor, Sus, 7ths...).
Follow Note: uses the MIDI note you play as the root, so the colour of the kick is always in key with the track.)HKINFO"));
        case FX_Punch: return juce::String(juce::CharPointer_UTF8(R"HKINFO(REVERB - algorithmic reverb with two modes.
CLASSIC: a network of comb and all-pass filters simulates many reflections that decay over time.
Size: decay length / room size. Damp: high-frequency absorption (dark tails). Width: stereo spread. Pre-delay: gap before the reverb starts (keeps the attack clear). Low / High Cut: filter the reverb signal so it does not cloud the sub or hiss. Type: room model - Hall, Room, Plate, Cathedral, Bright, Freeze, Spring (short and bright), Chamber, Ambience (very short reflections), Dark Hall, Shimmer (an octave-up copy is added to the tail) and Infinite (very long tail). Mode: Classic or Punch (gated).

PUNCH (gated): the same reverb, but its tail is closed by a gate that opens on every kick.
Gate Len: how long the tail stays open. Gate Rel: how fast it closes (short = tight 80s gate, long = euphoric tail). Duck: lowers the reverb while the kick hits so the transient stays clean. Trigger: level that opens the gate.

Tip: filter the reverb below ~150 Hz (Low Cut) to keep the low end tight.)HKINFO"));
        case FX_Tail: return juce::String(juce::CharPointer_UTF8(R"HKINFO(TAIL SHAPER - makes the tail of the kick evolve over time.
A real kick that was clipped and processed does not keep the same shape: the tail starts square and punchy, then rounds off, the low note ducks for a moment while a mid note swells in, and the edges of the wave get dirty. This effect does that for you. Everything is measured from the moment the note starts.

Start: when the change begins (seconds after the note). Length: how long the change takes. You can drag both markers in the graph.
Round: the wave is blended with its smoothed fundamental, so a square tail turns into a rounder one without losing level.
Fundamental Dip: the low note (the key you play) ducks for a moment, which lets the mid tone speak. Start with 6-12 dB: high values leave the tail without low end.
Mid Tone / Mid Tone Freq: a mid note (about 450 Hz) swells in and stays.
Brightness: opens the highs. Grain: noise only on the edges of the wave (dirty flanks).
Mix: dry / wet.

Tip: put it AFTER the distortion / clipper. It also works with FX Auto (assign any knob to an LFO), and with the Sources routing you can apply it only to the body.)HKINFO"));
        default: return "No description available.";
    }
}
}
