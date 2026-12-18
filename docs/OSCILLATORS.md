# The oscillators SurgeFM does not play yet

Planning, written before the ports: Alias, Window, String and Twist are now built (PLAN.md S2's table says how). Four of Surge XT's twelve oscillator types are not ported: **Window, String,
Twist and Alias**. A patch that uses one plays a Classic saw in its place and is flagged LIMITED. The twelfth unported
type, **Audio In**, is left out on purpose, because the FM-1 has no audio input.

Sources read: Surge XT `src/common/dsp/oscillators/{Window,String,Twist,Alias}Oscillator.{h,cpp}` (3,404 lines),
`SSESincDelayLine.h`, and Mutable Instruments Plaits (`libs/eurorack/eurorack/plaits`, which Twist wraps).

## What is left on the FM-1 (device build of 2026-12-16)

| Budget | Used | Free | What uses it |
| --- | --- | --- | --- |
| RAM code (`.c1_text`, the hot path) | 23,956 B | **8.8 KB** of 32 KB | the voice loop: oscillators, filters, waveshapers |
| RAM (`.data` + `.bss`) | 94,036 B | **4.2 KB** of 96 KB | voices, scenes, UI state |
| Pool | 333,304 B | **10.5 KB** of 336 KB | the 256,000-byte arena (wavetables up to 128 KB, then the effects and comb lines), voice scratch |
| Image (flash) | 536,296 B | **~45 KB** of the 568 KB slot | code, fonts, and the factory bank (294 KB, of which 162 KB is wavetables) |
| CPU | not yet measured on the FM-1 | | 2 cores at 360 MHz; a 32-sample block every 0.73 ms |

## How many patches use them

These are patches with at least one oscillator of that type. A muted or silent oscillator is counted too.

| Type | Surge factory (641) | Third-party (2,922) |
| --- | --- | --- |
| Window | 18 | 121 |
| String | 1 | 131 |
| Twist | 3 | 272 |
| Alias | 1 | 124 |

Most of the factory bank needs none of them, but the third-party patches the librarian can send use them often.
Twist is the most used.

## Each oscillator, how it works and what it would cost

The costs below are estimates from the code's structure, not measurements, and are relative to one Classic voice
with one unison voice. The FM-1's real numbers must come from its CPU meter.

### Alias (`AliasOscillator.cpp`): cheap, small

**How it works.** Alias aliases on purpose: nothing is band-limited.
1. Each unison voice (Surge: up to 16) has a 32-bit phase.
2. The phase's top 8 bits are XORed with **Mask** and folded by **Wrap**.
3. They index a 256-entry 8-bit wave. The wave is a ramp, triangle, pulse (whose width is **Threshold**), sine or
   noise; or an additive wave of 16 harmonics, rebuilt every few blocks; or one of the "memory" waves, which read
   raw bytes of Surge's own state (its oscillator data, scene data or step sequencer) as a waveform.
4. **Bit depth** crushes the result.
5. Each voice also has unison detune and a drift LFO.

**Cost.**
- **CPU:** a few integer operations and one byte lookup a sample for each unison voice, about **0.3 to 0.5× Classic**.
  At 4 unison voices it is still cheaper than Classic with 4.
- **RAM code:** about 1.5 to 2 KB.
- **RAM:** about 300 B of state a voice (the 256-byte table and the phases). This would go in the pool; the 4.2 KB of
  `.bss` left is too little for 8 voices of it.
- **Flash:** about 2 KB.

**On the FM-1.** It is easy to port. The memory waves would read SurgeFM's own patch bytes instead, which sound
different from Surge's, so a patch built on them would not match. This is the cheapest of the four to add.

### Window (`WindowOscillator.cpp`): moderate, reuses the wavetable work

**How it works.** It is a form of formant or granular synthesis, a relative of FOF.
1. For each unison voice, a grain of a wavetable frame starts at every cycle of the note.
2. The frame is played at a rate set by **Formant**, so the formant stays put while the pitch moves.
3. Each grain is multiplied by one of 9 window shapes from Surge's `windows.wt` (18 KB).
4. **Morph** picks the frame. **Low cut** and **High cut** biquads follow, then unison detune and voices.
5. The phases are 16.16 fixed point. Both the frame and the window are read through Surge's 12-tap windowed-sinc
   interpolator (`sinctable`: 256 phases × 12 taps).

**Cost.**
- **CPU:** two 12-tap dot products a sample for each unison voice (24 multiply-adds), plus the grain bookkeeping and
  2 biquads: about **3 to 4× Classic** with one unison voice, **12 to 16×** with 4.
- **RAM code:** about 2.5 to 3 KB.
- **Pool:** the window table in the arena (9 KB as int16, built when a patch needs it, the same way the wavetables
  are) and a sinc table (12 KB as int16, or 24 KB as float).
- **Flash:** about 3 KB of code, plus the window table (about 9 KB as int16).

**On the FM-1.** It reuses the wavetables already in place: tables in the arena, the CRC lookup, the picker. 18 factory
patches use it. Cheaper versions:
- interpolate with 4 taps (cubic) instead of 12, about 2× Classic;
- cap unison at 2 voices for Window.

### String (`StringOscillator.cpp`): moderate CPU, heavy memory

**How it works.** Two plucked strings in the Karplus–Strong style.
1. Each string is a delay line as long as one period of the note. String 2 is detuned by **String 2 detune**.
2. Each line is read at its fractional length through a sinc interpolator (`SSESincDelayLine<16384>`, float).
3. The read is filtered by **Stiffness**: a lowpass one way, a highpass or allpass the other, which bends the tuning
   of the partials. It is then scaled by the string's **Decay** and written back.
4. An exciter feeds the lines, chosen by **Exciter mode**: a burst (noise, pink noise, sine, ramp, triangle, square or
   chirp) or a constant excitation. The audio-in mode is out on the FM-1.
5. **Balance** mixes the two strings. High notes run at 2× oversampling.
6. It has no unison.

**Cost.**
- **CPU:** two sinc reads, two loop filters and the exciter a sample, at 2× for high notes: about **3 to 5× Classic**,
  up to 8 to 10× oversampled.
- **Memory:** this is the real cost. Surge gives each voice two 16,384-float lines, 128 KB a voice, or 1 MB for 8
  voices. The FM-1 cannot do that. A port would keep int16 lines of 2,048 samples, which reach down to about 21.5 Hz
  without oversampling: 8 KB a voice, 64 KB for 8 voices. That would come from the arena, beside the wavetables and
  the effects.
- **RAM code:** about 3 to 4 KB. It shares the sinc interpolator with Window.

**On the FM-1.** It is feasible with shorter int16 lines and no oversampling, or oversampling only above a pitch.
When a patch uses String, the effects get less of the arena: the reverbs already take whatever is left.

### Twist (`TwistOscillator.cpp`, Mutable Instruments Plaits): heavy in every way

**How it works.** Twist wraps Plaits, Mutable Instruments' macro-oscillator. Its 16 engines are:
- virtual analog, waveshaping, 2-operator FM, granular formant, harmonic (additive) and wavetable;
- chords, vowel and speech (three speech synthesizers), granular cloud, filtered noise and particle noise;
- inharmonic string and modal resonator;
- analog bass drum, snare and hi-hat.

**Harmonics**, **Timbre**, **Morph** and **Aux mix** map onto Plaits' macro controls, and **LPG response** and
**LPG decay** onto its low-pass gate. Plaits runs at 48 kHz in 12-sample blocks; Surge resamples it to its own rate
with a Lanczos resampler (`sst::basic_blocks::dsp::LanczosResampler`). Each voice owns a `plaits::Voice` and a
16 KB shared buffer that the engines take their delay lines and state from.

**Cost.** Measured on a Mac: Plaits compiled at `-Os` is **46 KB of code and 130 KB of tables**.
- **Tables:** 100 KB of them are `wav_integrated_waves`, which only the wavetable engine reads. Without that engine,
  the tables come to about 15 KB, plus the speech data.
- **RAM:** 16 KB of shared buffer and about 2 KB of state a voice: 144 KB for 8 voices, which is the arena's whole
  free share. Surge's Lanczos resampler keeps a 64 KB buffer an instance; a small polyphase or linear 48 to 44.1 kHz
  converter of a few hundred bytes would replace it.
- **RAM code:** far more than the 8.8 KB left. It would run from flash through the cache, which is slower,
  perhaps 1.5 to 3×.
- **CPU:** Plaits was written for one voice on a 72 MHz Cortex-M4, where its heavier engines (chords, modal, string,
  speech) take a large part of that chip. On the FM-1, about **20 to 60× Classic** a voice, depending on the engine.
  2 to 4 Twist voices are realistic; 8 are not.
- **Flash:** about 75 to 90 KB without the wavetable engine, 175 KB or more with it. Either is more than the 45 KB left.

**On the FM-1.** It is possible only with sacrifices (see below) and limited polyphony. Plaits is MIT-licensed, which
is compatible with GPL-3.0.

### Summary

| Type | CPU (× Classic, 1 unison voice) | RAM code | Memory | Flash | Difficulty |
| --- | --- | --- | --- | --- | --- |
| Alias | 0.3 to 0.5 | ~2 KB | ~300 B a voice | ~2 KB | low |
| Window | 3 to 4 (×unison) | ~3 KB | 9 KB window + 12 KB sinc | ~12 KB | medium |
| String | 3 to 5 (×2 oversampled) | ~3.5 KB | 8 KB a voice (int16, 2,048) | ~4 KB | medium |
| Twist | 20 to 60 | won't fit (runs from flash) | ~18 KB a voice | 75 to 175 KB | high |

A suggested order: Alias, then Window, then String, then Twist (only after the CPU has been measured on the FM-1).

## Making room: refactors and sacrifices

**RAM code (8.8 KB free)**
- Keep only the inner loops in `.c1_text`. Move the per-block setup of every oscillator (unison setup, the
  wavetable's legacy paths, FM3's ratio maths, S&H noise) to flash behind `SFM_FAR`. That could free 3 to 5 KB.
- Turn off `F_ALL_INLINE` for helpers called once a block. Inlining copies their code into every caller.
- Share one sinc or cubic interpolator between Window and String.
- Run Twist wholly from flash. Only a patch that uses it pays for the slower code.

**RAM (4.2 KB free)**
- Put the new oscillators' per-voice state in a union inside `sfm_osc_t`, the way the wavetable already reuses the
  unison fields. The pool takes anything bigger.
- Move UI-only buffers (the pictures, the browser's lists) to the pool.

**Pool and arena (10.5 KB pool free; a 256 KB arena shared by wavetables and effects)**
- Give the arena out per patch: what the patch's oscillators need first (tables, String lines, Twist buffers), then
  the effects. The reverbs already shrink to what is left.
- Cap the voices of the heavy types: for example 4 voices when a scene plays String, 2 to 4 when it plays Twist.
- Lower `SFM_WT_RAM` (128 KB) when a patch has no wavetables. The arena already goes to the effects in that case.

**Flash (about 45 KB free)**
- The factory bank's wavetables are the biggest item (162 KB). Shrinking them to 512 samples (`mkbank --wt-max 512`)
  takes them to 84 KB, freeing **78 KB** while keeping all 145 wavetable patches. Capping them at 100 KB instead
  frees 59 KB and loses 39 patches, so 512 samples is the better trade, if it still sounds good (coarser morphs,
  fewer top harmonics on low notes).
- Twist's wavetable engine plays SurgeFM's own wavetables in place of Plaits' `wav_integrated_waves` (100 KB). The
  speech engines could go too if needed.
- A bigger app slot (`app_end`, `FM1B_APP_END` in fm1-base) takes flash from the data area, which is already full (the
  user patches, the sent bank and the user wavetables). It would mean a smaller sent bank.

**CPU**
- Nothing should be added until the meter has been read on the FM-1 with heavy patches. Fewer unison voices for
  Window, or 1× instead of 2× for String, are the knobs to turn.

## Before starting

1. Read the CPU meter on the FM-1: Classic with 4 unison voices, a wavetable patch, 8 voices held.
2. Port Alias, then compare it to Surge (see [TESTING.md](TESTING.md)).
3. Then Window, which reuses the wavetable arena, and String with int16 lines.
4. Twist last, from flash, with a voice cap, after deciding which sacrifice pays for its flash.
