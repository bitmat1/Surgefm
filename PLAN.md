# SurgeFM: Surge XT's sound on the M-VAVE FM-1

## 1. Can Surge run on the FM-1?

**Not as it is.** You can't recompile Surge XT for the FM-1. Its DSP can be ported to C piece by piece, and SurgeFM
does that.

| Surge XT needs | The FM-1 has |
| --- | --- |
| C++17 with the standard library, exceptions and RTTI, plus JUCE, LuaJIT, fmt, zstd, pffft | fm1-base builds the device code as C (gnu99) with JieLi's clang 4.0.1 for pi32v2. There is no libm, no malloc and no stdio. |
| SSE2 SIMD everywhere: four voices filtered at once (`QuadFilterUnit`), `SIMD_M128`, simde | One pi32v2 core at 360 MHz with a single-precision FPU, and no SIMD |
| `double` in many oscillators (Modern, Sine, String) | No double: it is soft-float, slow, and the build refuses it. No 64-bit integer multiplies either (a CPU erratum). |
| Tens of MB of RAM: wavetables, the patch, 64 voices × 3 oscillators × 2 scenes | 96 KB `.data+.bss`, a 336 KB pool and a 32 KB RAM-code window |
| Oscillators at 2× oversampling, at any sample rate | 44.1 kHz, blocks of 256 frames (5.8 ms) |
| Wavetables and patches as files (.wt, .wav, .fxp XML) | A 568 KB app slot in flash, a key/value store (3,840 B an object), an optional resource region |

**Licence.** Surge XT is GPL-3.0-or-later, so SurgeFM is too (`LICENSE`). fm1-base and felucca-bsp are MPL-2.0, and
apps on them may use any licence. `app/dsp/fmath.h` comes from FractalScope (MPL-2.0, compatible with GPL-3).

## 2. The approach

- Port Surge's algorithms to **float C**, one module at a time, and keep Surge's names and units: cutoff in semitones
  from A440, envelope times in log2 seconds, oscillator mixes from -1 to 1. Each port names its Surge source file.
- Use Surge's **32-sample sub-block** (`SFM_SUB`, Surge's `BLOCK_SIZE`) for envelopes, LFOs and filter coefficients.
  Audio runs per sample inside it.
- Follow the same layout as FractalScope: `app/dsp/*.c` are fm1-base `o2` units (-O2, outside the unity build), and
  the main loop talks to the render through a lock-free ring and single-float parameters.
- Measure each port on the host before it goes on the device (`host/engine_test.c`: pitch and aliasing), the way
  FractalScope's `audio_check.py` does.

## 3. What Surge has, and what it would cost

| Surge part | Source | On the FM-1 | Plan |
| --- | --- | --- | --- |
| **Modern** oscillator (DPW saw, pulse, triangle; sync) | `oscillators/ModernOscillator.cpp` | Cheap: analytic away from the corners | **S0, done** (1 unison voice; tri only, not its sine/square variants or sub-octave yet) |
| Cytomic SVF (LP, BP, HP, notch) | sst-filters / sst-basic-blocks `CytomicSVF` | Cheap | **S0, done** |
| ADSR (digital) | `ADSRModulationSource.h` | Cheap | **S0, done**, simplified (linear attack, exponential decay and release; no shapes or analog mode) |
| Sine oscillator (quadrant shapes, feedback, unison) | `SineOscillator.cpp` | Cheap | S2 |
| FM2 / FM3 | `FM2Oscillator.cpp`, `FM3Oscillator.cpp` | Cheap: sine operators | S2 |
| Alias, S&H noise | `AliasOscillator.cpp`, `SampleAndHoldOscillator.cpp` | Cheap | S2 |
| Classic (BLIT with windowed-sinc convolution) | `ClassicOscillator.cpp` | Heavy: a 16-tap kernel per edge, tables in RAM | S3, if the CPU allows (Modern covers the same shapes more cheaply) |
| String (two Karplus-Strong lines) | `StringOscillator.cpp` | Delay lines in the pool, a few KB a voice | S3 |
| Wavetable / Window | `WavetableOscillator.cpp`, `WindowOscillator.cpp` | Tables in flash (the resource region); Window convolves, so it is heavy | S3: a handful of factory tables |
| Twist (Mutable Instruments Plaits) | `TwistOscillator.cpp` + eurorack | Plaits runs on a 168 MHz Cortex-M4, but in C++ and with much code | Later: as a separate C port of chosen Plaits engines |
| Surge's other filters (ladders, OB-Xd, K35, diode, Tripole, comb, nonlinear feedback) | sst-filters | 1-4 per voice; some use tanh per sample | S2: the vintage ladder and the comb; others one by one |
| Waveshapers | sst-waveshapers | Cheap (tables or polynomials) | S1 |
| LFOs (7 shapes, envelope, deform) and MSEG | `LFOModulationSource.cpp`, `MSEGModulationHelper.cpp` | Cheap; MSEG has more UI than DSP | S1 (LFOs), later (MSEG) |
| The modulation matrix | `SurgeSynthesizer` routing | Cheap as a fixed-size table | S1 |
| Effects: delay, chorus, phaser, flanger, rotary, reverb 1 and 2, EQ, distortion, Airwindows... | sst-effects | Memory: a reverb's lines go in the pool (FractalScope's needed 16-bit lines) | S4: delay, chorus, reverb 1 first |
| Two scenes, 3 oscillators a scene, ring mod, noise, filter configurations | `SurgeVoice.cpp` | 3 oscillators × 8 voices is the CPU question | S1: one scene, 3 oscillators |
| Surge patches (.fxp) and the factory library | XML + zstd | Not on the device | Possible later: a computer-side converter for the parts SurgeFM has |
| The GUI | JUCE | 240×240 screen, 4 knobs | Our own pages, like FractalScope's |

## 4. Phases

- **S0, done: the proof.** One scene, 8 voices, Modern oscillator, SVF, amp and filter ADSRs, drive, five pages,
  keys, octave and MIDI in. It builds for the device: image 87,652 B, RAM 25,916 B of 98,304, pool 39,364 B of
  344,064, RAM code 3,408 B of 32,768. The host tests pass. **It has not been tried on an FM-1. Its CPU load and
  sound there are unknown.**
- **S1: a real instrument.** Presets in the store (banks like FractalScope's), velocity from the keys (`APP_TOUCH`),
  unison (Surge's `UnisonSetup`), three oscillators a voice with mixer, ring mod and noise, Surge's filter
  configurations (serial, parallel, stereo...), a waveshaper, two LFOs, a modulation matrix, glide. Add a CPU meter
  (FractalScope's Appendix W) before adding voices.
- **S2: more of Surge's oscillators and filters**: Sine, FM2, FM3, Alias, S&H, the vintage ladder, the comb.
- **S3: the heavy ones**: String, Classic, a few wavetables in flash, Window.
- **S4: effects** (delay, chorus, reverb 1), then a web editor and SysEx, as FractalScope has.

## 5. Open questions

- **CPU.** The render runs XIP from flash at -O2. If the meter shows it is too slow, move `voice_run` into RAM with
  `PLAT_RAM_CODE` (FractalScope did this for its five render functions).
- **No 2× oversampling.** Surge runs its oscillators at 2× and decimates. SurgeFM runs at 1×. The host test shows the
  DPW saw's off-harmonic energy at -31 dB at 2.6 kHz. That is fine for most of the keyboard; the top octaves of a bright
  sound will alias more than Surge does.
- **Sync in float.** Under sync, Modern takes the numerical second difference on every sample. Divided by dp², float
  loses precision at low notes: about -56 dB of noise at 55 Hz, against about -68 dB at 110 Hz. If it can be heard,
  compute the difference in a centred form.
- **Sync resets every other master cycle.** The port follows Surge here (`sReset` toggles), and this is not yet
  checked by ear against Surge.
