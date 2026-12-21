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
- **A patch is Surge's patch.** `sfm_patch_t` holds every parameter Surge stores, by Surge's own name, in Surge's own
  units, with its flags (extended, absolute, deactivated, deform type, tempo sync), the modulation routings, step
  sequences and macros. The loader applies Surge's revision fixes (`SurgePatch::load_xml`), so a patch from any Surge
  version loads. What SurgeFM can't play yet is kept, not dropped, and flagged (`LIM_*`): a future version plays it.
- Use Surge's **32-sample block** (`BLK`, Surge's `BLOCK_SIZE`) for envelopes, LFOs, modulation and filter coefficients.
  Audio runs per sample inside it. Voices are processed one at a time instead of four at once in SIMD.
- `app/dsp/*.c` are fm1-base `o2` units (-O2, outside the unity build). The main loop talks to the render through a
  lock-free ring, single-float writes into the patch, and a staged whole patch the render copies between blocks.
- Measure each port on the host before it goes on the device: `host/engine_test.c` plays every factory patch.

## 3. What Surge has, and where SurgeFM is

| Surge part | Source | SurgeFM |
| --- | --- | --- |
| Patches: `.fxp` XML, every revision, modulation, step sequences, macros | `SurgePatch.cpp` | **S1, done**: a streaming loader (`sfm_fxp.c`), all 627 factory patches load, a packed form (mean 489 B) |
| Two scenes: single, split, dual, channel split | `SurgeSynthesizer.cpp` | **S1, done** |
| Voice: 3 oscillators, FM routings, mixer, ring mod, noise, pre-filter gain, pan, width | `SurgeVoice.cpp` | **S1, done** |
| Filter block: serial 1-3, dual 1-2, stereo, ring, wide; feedback; scene low cut | `QuadFilterChain.cpp` | **S1, done** |
| Classic oscillator | `ClassicOscillator.cpp` | **S1**: the same shapes, sub, sync and unison, drawn with polyBLEP steps instead of Surge's windowed-sinc BLIT |
| Modern, Sine (shapes 0-8), FM2, FM3, S&H noise | their `*Oscillator.cpp` | **S1, done**; Sine's shapes 9-27, its low and high cut, and Modern's sub-octave are not |
| LP/HP/BP 12 and 24 (all subtypes), notch, allpass, legacy ladder, comb ±, S&H | sst-filters | **S1, done**; the other filter types play as the nearest of these (flagged) |
| Waveshapers: soft, hard, asymmetric, sine, digital | sst-waveshapers | **S1, done**; the XT shapes play as soft (flagged) |
| ADSR, digital and analog, with shapes | `ADSRModulationSource.h` | **S1, done** |
| LFOs: 7 shapes, deform, envelope, step sequencer, 6 per voice and 6 per scene | `LFOModulationSource.cpp` | **S1, done**; MSEG and Formula play as sines (flagged); tempo sync at TEMPO or the MIDI clock (no song position) |
| Modulation routing: voice and scene sources, macros, pitch bend, wheel, aftertouch | `SurgeSynthesizer` | **S1, done**; MPE and note expressions are not |
| Unison | `UnisonSetup` | **S1**: up to 4 voices an oscillator (Surge: 16), flagged above that |
| Wavetable | `WavetableOscillator.cpp`, `Wavetable.cpp` | `sfm_osc.c` `run_wavetable`, `sfm_wt.c`: a step per table sample, morphed, skewed and saturated as Surge's, with polyBLEP steps at 1x (Surge: windowed sinc at 2x: about -27 dB of aliasing at the top octave), the mipmap from pitch and formant, a step a sample at most. Tables int16, shrunk to 1024 samples (`sfm_wt_fit`), mipmaps built in the arena while the render waits (`sfm_poll`). The morph's lag takes its modulation too |
| Alias | `AliasOscillator.cpp` | `sfm_osc.c` `run_alias`: its 32-bit phase, mask, threshold, wrap, bit crush, FM and every wave; the TX waves' tables from `app/tools/alias_tables.py` (`sfm_alias.h`); the additive wave's partials stored in the patch (`alias_amp`, record 11) and built at load (`sfm.c` `alias_build`, the pool). At 1x (Surge: 2x, then a half-band filter): the aliasing folds elsewhere (sine 4-6 dB of log-mel apart); 2x would cost about 4 % a voice. Memory waves read SurgeFM's memory. The pulse's wrap past 2^32 is held at the top, as Surge on ARM. 2.3-3.3 % a voice on the FM-1 |
| Window | `WindowOscillator.cpp` | `sfm_osc.c` `run_window`: the 16.16 grain phase, Surge's int16 8-tap sinc (`sfm_window.h` from `app/tools/window_table.c`: `sinctableI16` and windows.wt with its mipmaps, in flash), BigMULr16 from 16-bit halves, morph lagged, sample tables played frame by frame, unison pans as megapan, the low and high cuts (coeff_HP, coeff_LP2B). Its table is the patch's wavetable (`SFM_OSC_TABLE`). At 1x (Surge: 2x): window x wave products above Nyquist fold back, so the sawtooth window is brighter on low notes (5.5 dB log-mel); the others within about 1.5 dB. About 6 % of a block per unison voice on the FM-1 (a 3-voice unison 17-20 %); the window read linearly was cheaper but clearly further from Surge. Factory pads Hmm..., Eyan, Choir Pad Thing and Primes still differ (their filters and modulation, not Window) |
| String | `StringOscillator.cpp` | `sfm_osc.c` `run_string`: two strings in int16 lines of 2,048 samples (1/16384, down to 21.6 Hz; Surge 16,384 floats at 2x), a voice's in the arena (`sfm.c` `arena_layout`: before the comb lines and effects; as many voices' as fit, Classic for the rest), excited on the note's first block (`str_excite`: the lines filled, without FM a little over two periods, the exciter's phase moved on for the rest of Surge's ten). At 1x: the lines' lengths and the exciter in 44.1 kHz samples, the loop filters at Surge's frequencies in Hz (Surge's own are set at 4x their nominal: calc_omega x 2 at 2x), the read through Surge's 12-tap sinc at 2x resampled to 1x (`sfm_string.h` from `app/tools/string_table.c`: its response at each pass is the strings' damping of their top partials; at os_twox, Window's flat sinc), the noise exciters at 1/sqrt 2 (Surge's noise spreads over 44.1 kHz at 2x), the lines rounded at random (truncation left harmonics at -40 dB, rounding a ringing tail). Its lags, its exciter waves and the lines' lengths with FM are worked out a block at a time in flash. 8 test presets (`osc_string_*`) within 1-2 dB of level and log-mel of Surge's own spread; Harp, Clavichord and Koto within 1-3 dB of log-mel (the rest of their difference their filters, LFOs and effects). 2.0 KB of RAM code; about 10 % of a block per oscillator a voice on the FM-1. Heard by the owner |
| Twist | `TwistOscillator.cpp`, Plaits (`libs/eurorack`, MIT) | `sfm_tw_osc.c` (Plaits' oscillators), `sfm_tw_eng.c` (15 engines), `sfm_tw_speech.c` (its three speech synths), `sfm_tw_voice.c` (Plaits' voice: decay and LPG envelopes, low pass gate, limiter, int16 output; Surge's wrapper: lags, blocks of 1 with the LPG or FM and 4 without, its Lanczos resampler from 48 kHz with a 64-row kernel table, FM to 48 kHz linearly), tables from `app/tools/plaits_tables.py` (`sfm_twist_tab.c`, 37 KB). All flash code (`sfm_osc.c` `run_twist` through SFM_FAR); a voice's Plaits (19.5 KB, one engine's state at a time) in the arena with String's strings (`sfm.c` `arena_layout`, Classic for voices that get none). Every engine sample for sample as Plaits' C++ (`host/twist`: bit-exact, or 1 LSB). Not kept: Plaits' 192 waves (100 KB), so the wavetable engine plays the first (LIMITED). The note's start renders at most 192 samples of Surge's 1-2 thrown-away cycles; the envelopes alone run the rest. 19 test presets (`osc_twist_*`) within about 1 dB of level of Surge's (the LPG ones 1-2 dB, the random engines within Surge's own spread). Not yet tried on the FM-1 |
| Effects | sst-effects | `sfm_fx.c`: delay, reverb 1 and 2, phaser, rotary, distortion, EQ, graphic EQ, frequency shifter, conditioner, chorus, flanger, ring modulator, waveshaper, MS tool, in a 256,000-byte pool arena (int16 delay lines; the reverbs share what the rest leave). Vocoder and Audio In need an input the FM-1 lacks (refused, `sfm_needs_input`); the rest of XT's kept, not played. Not oversampled; ring modulator unison 4 (Surge 16); reverb 2's pre-delay 93 ms (Surge 2 s); both reverbs' decay 64 s at most, as Surge's (their lines round toward zero in their last two steps, `q16z`: a limit cycle otherwise); reverb 1 runs at half the rate (a 31-tap half-band filter each way: half the CPU and the memory, the tail's top octave lost) and a block at a time, tap by tap; its lines written all the way round and read behind (a size change fades each tap across, a shape change fades out, clears and fades in: Surge's lines jump); flanger lines 8192 samples (Surge 32768) |
| The GUI | JUCE | Our own pages in Surge's colours (`app/ui.c`) |

## 4. Phases

- **S0, done: the proof.** One scene, 8 voices, Modern oscillator, SVF, two ADSRs.
- **S1, written: Surge patches.** Everything marked S1 above, plus: a factory bank of 256 patches in the image (121 KB:
  every category's share, all of them played as Surge plays them, effects aside); 60 user slots, two patches a store
  object, pooled in 32 sectors at 0x97000 (fm1-base's backup takes 32 at most), which leaves 0xB7000..0xDBFFF (148 KB; since the wavetables, 116 KB for a sent bank and 32 KB for user tables)
  free; settings; SysEx loading (`app/app.c`, `web/loader.html`, `host/fxp2syx.py`); a CPU meter in the top bar, and
  a voice let go when the render runs late. Device build: image 287,644 B of the 568 KB slot, RAM 87,816 B of 98,304,
  pool 200,504 B of 344,064, RAM code 3,408 B. On the FM-1 the first S1 build showed "NO FACTORY BANK": its bank was
  in the resource region, which the install did not write; the image now carries it. **Not otherwise tried.**
- **S2: the CPU on the device.** Measure it with the meter on heavy patches. If it is too slow: the voice loop in RAM
  (`PLAT_RAM_CODE`), the second core (fm1-base `cpu2`: one scene or half the voices each), fewer voices.
  **Measured on the FM-1 (2026-12-17, `host/compare/fm1_cpu.py`, both cores, RAM code 25.5 KB):** 8 notes held 4 s;
  % of a 5.8 ms block, peaks read twice a second; "render" is the first core's whole block, the wait for the second's
  included; "shed": voices let go meanwhile.

  | Patch | What | Idle | Render | Core 2 | Voices | Shed |
  | --- | --- | ---: | ---: | ---: | ---: | ---: |
  | 81 Soft Suitcase | heaviest on the Mac | 36 | 117 | 59 | 7 | 4 |
  | 140 Well | heavy pad | 14 | 107 | 78 | 8 | 3 |
  | 64 Unsettler | Classic, 4 unison | 32 | 90 | 45 | 8 | 1 |
  | 165 Diamonds | Classic, 11 unison, wavetable | 14 | 90 | 61 | 8 | 1 |
  | 27 Stone | Classic, 9 unison, wavetable | 2 | 92 | 79 | 8 | 1 |
  | 131 Pad 1 | wavetable | 46 | 127 | 81 | 8 | 6 |
  | 116 Bells and Sweep | dual scene, 4 unison, wavetable | 16 | 108 | 50 | 8 | 2 |
  | 77 House Organ | dual scene | 35 | 127 | 74 | 8 | 5 |
  | Bass 2 + reverb 2 (one voice) | reverb 2's cost | 34 | 55 | - | 1 | 0 |
  | 2 Bass 2 (one voice) | the same without it | 14 | 34 | - | 1 | 0 |

  (Measured with web/debug.html closed: its own reads reset the peaks; `fm1_cpu.py` now refuses to run beside it.)
  What it says: every heavy patch runs past 90 % with 8 notes and sheds 1 to 6 voices; the effects cost much with no
  note (Pad 1 46 %, Soft Suitcase 36 %, reverb 2 about 20 % of a block); the second core stays under the first (it
  takes half the voices; the first does the other half, the scenes, the effects and waits). Voices are shed at **any one block** over 90 % (`app_overload`), where
  FractalScope sheds only when the load stays high (its average over 95 %, or 8 blocks running): one late block now
  costs a note.
  **Phase 2 so far (docs/NEXT.md):** the factory bank's tables shrunk to 512 samples (216 KB, was 294; 78 KB of flash
  free), every table named by its 1,024-sample CRC; RAM code 21.6 KB (was 25.5: the oscillators' and voice's
  once-a-block maths moved to flash), the CPU the same within a point or two, the host renders bit for bit the same.
  **EP 2 (2026-12-17):** 49 % of a block with no note; its effects, timed in the firmware (% of a 32-sample block):
  reverb 1 32, conditioner 10, rotary 8, EQ 6. Reverb 1's 16 taps cost some 130 cycles a tap a sample; neither RAM
  code nor four running sums made it faster (37 %: put back). A voice costs some 8 %: 4 notes reach 85 %, 5 or more
  run out. Voices are now shed only when the load stays high (they were at any one block over 90 %: a click).
  **Reverb 1 rewritten (2026-12-17):** at half the rate, tap by tap a block at a time, its biquads designed only when
  their settings change: 32 % to 19 % of a block on EP 2 (network 9, the output's resampling and filters 6, setup 2,
  the input 2). Its rooms: 48 of the bank's 64 now play at their full size (were 17), the smallest at 54 % (was
  28 %). EP 2 idle 49 to 35 %, 6 notes with none shed; Soft Suitcase 36 to 21 %, Pad 1 46 to 31 %. Tried and dropped:
  its loop in RAM code (slower on the FM-1), four running sums (slower).
  **Clicks on chords (2026-12-17): underruns**, not voices cut (those fade): EP 2 with 8 notes ran blocks at 102 %
  and the audio ran dry. Now new notes get only the voices the CPU allows (`vc_learn`: base and a pair's cost, 85 %):
  EP 2 plays 6 of 10 keys at 90 % with no underrun. A key played again reuses its voice (Surge's "one voice per key",
  SurgeFM's default). The audio block stays 256 samples (5.8 ms; 5.8 to 11.6 ms out): 512 would add as much latency
  and not help a load that stays over 100 %.
- **S3: more of Surge's sounds**: wavetables (done: in the bank's flash, built in the arena), Window, String, the
  remaining filters, MSEG.
- **S4: effects**: done but for XT's newest (ensemble, combulator, nimbus, tape, treemonster, spring reverb, bonsai,
  floaty delay, airwindows, neuron, resonator, chow, exciter, convolution); then a web editor.
  **Where a voice's time goes (2026-12-17, the FM-1, the debug log's "voice mod/osc/mix", "voice fset/gain/fblk",
  "osc type"; % of a block, one voice, averages):** an oscillator 2.6 to 3.6 % (Classic, Wavetable; Sine with 4
  unison 5.7 %), and the rest of the voice 9 to 16 %: modulation 1.6 to 3.7, mixer 1.0 to 2.3, filter coefficients
  0.3 to 2.4, gains 0.2, the per-sample filter block 3.4 to 6.9 (with no filter at all: 3.4). The FPU takes about 5.5
  cycles an operation and memory is not the limit (the voices' scratch in main RAM: no change). So the voice around the
  oscillators, not the oscillators, sets how many voices play: the next CPU work (NEXT.md phase 2, step 7).
  The filter block now runs a loop per configuration, ramping only what it uses, and each filter type ramps only the
  coefficients it reads (13 to 17 % off the filter block; renders bit for bit the same).
  **The voice limit's first guess** comes from the patch (`sfm_voice_guess`: 3 % the voice, 8 % an oscillator,
  Wavetable 10, Classic and Modern 8, others 6, 3.5 % each further unison voice, 2 % a filter, the ladder 6), so a
  chord just after a load no longer runs dry before the cost is measured (Pad 1: 2 voices at 72 %; House Organ, two
  scenes of three oscillators, 2 voices: one note).
  **The voice's CPU, step 7 (2026-12-17):** a voice copies the scene's values only after an edit or a load
  (`sfm_edited`, `par_gen`; 1.2 % to 0-0.2 % a voice), the mixer runs a loop for each oscillator's route (1.1-2.4 %
  to 0.6-1.5 %), and serial routing without feedback runs each stage over the block, the filters through
  `filt_block` (the filter block 4.5 to 2.7 %, Attacky; 6.9 to 3.3-4.2 %, Pad 1). Renders bit for bit the same.
  8-note chords on the FM-1: Attacky 52 to 33 %, EP 2 89 to 81 %, Pad 1 72 to 63 %. What is left is mostly the
  oscillators (EP 2's Wavetable costs more than the rest of its voice).
  **Test presets (2026-12-17, `host/compare/test_presets.sh`):** Surge's Init Saw with one feature changed each
  (50 presets, made by Surge itself: `make_test_presets.py`), SurgeFM's engine against Surge's. Within about 1 dB and
  1 dB of log-mel distance: the envelopes, every filter type, the routings, noise, ring modulation, Classic, Modern,
  unison, and the delay, EQs, phaser, reverb 2, frequency shifter. Fixed: the Conditioner played 6 dB loud (an extra
  x2), the Waveshaper effect with no shape and the Ring modulator effect 6 dB loud (Surge's 2x upsampler halves their
  input; only the shaper's own path restores it). Still apart:
  - Distortion +4 to 5 dB: Surge's feedback loop runs four times a sample (4x, the input held) and feeds back after
    the post high cut; SurgeFM's once, before it.
  - Flanger +5.5 dB (its gain heuristics are Surge's: not found yet).
  - Chorus: fixed (it read its line at one place a block: 17.8 to 4.2 dB on soft notes); still duller on top (a
    linear read where Surge's is a sinc). Reverb 1: soft notes +3 dB. Rotary +1.5 dB.
  The FM-1 itself (recorded at full level, SysEx 0D) matches the host render within 0.3 dB on the seven tried.
  - S&H noise oscillator +3 to 5 dB (fixed in December 2026: `docs/REVIEW-2026-12.md`); Sine with feedback +4 dB (the feedback amount read differently?).
  - Sine, FM2, FM3: everything but the fundamental 60 dB above Surge's (fmath's sine is less exact than Surge's).
  - The scene low cut was skipped below 9 Hz: it now runs (it takes away DC, as Surge's: Alias's waves carry DC).
  - Wavetable and Classic: aliasing (no 2x oversampling, polyBLEP: the known trade); the Sine waveshaper and the Ring
    modulator's soft high notes too.
  **Free space after phase 2 (2026-12-17):** RAM 5.0 KB (93,288 of 98,304; the oscillators' own state is now a union,
  1.3 KB saved; moving the 9 KB default patch to the pool would cost the reverbs as much, the pool keeping 8 KB free:
  left). Pool 104 B above its 8 KB margin (arena 256,000). RAM code 22.8 of 32 KB. Flash: the image 477,852 B, about
  140 KB below the data area (0x97000).

- **Plans (not built):** [docs/OSCILLATORS.md](docs/OSCILLATORS.md): Window, String, Twist and Alias, how each works,
  its cost on the FM-1, and what could be given up to make room. [docs/TESTING.md](docs/TESTING.md): comparing the
  sound to Surge's automatically (surgepy, the host engine, the FM-1's USB audio), installing with fm1-base's
  `fm1_install.py`, a log channel and a debug page for the web tools.

**Phase 6, step 1: where the CPU goes (measured on the FM-1, 2026-12-18, `host/compare/fm1_profile.py`, both cores).**
% of a 32-sample block (5.8 ms). Render: the first core's average (its peak the same within 1 %); core 2: the second
core's. A voice's parts are one voice's average on the first core. Digibass and Fundament are mono patches (one voice
at any keys). No overload or xrun in any run. Twist not yet measured (no Twist patch in the built-in bank).

| Patch (oscillators) | keys → voices | render | core 2 | scenes | voices (core 1) | effects | output |
| --- | --- | --- | --- | --- | --- | --- | --- |
| Pad 6 (3 × FM3) | 0 | 10.0 | 0 | 0.1 | 0 | 8.7 (delay) | 1.1 |
| | 1 → 1 | 36.0 | 0 | 1.5 | 23.5 | 9.8 | 1.1 |
| | 4 → 4 | 59.4 | 41.0 | 1.6 | 46.9 | 9.8 | 1.1 |
| | 8 → 6 (cap) | 82.4 | 62.0 | 1.6 | 69.9 | 9.8 | 1.1 |
| Digibass (wavetable, mono) | 0 / 1 / 8 | 13.0 / 26.2 / 28.1 | 3.6 / 0 / 0 | 0.1 / 1.5 / 1.5 | 0 / 10.8 / 12.4 | 11.7 / 13.1 / 13.1 (EQ, conditioner) | 1.1 |
| Fundament (wavetable, mono) | 0 / 1 / 8 | 1.1 / 14.7 / 16.3 | 0 | 0.1 / 1.5 / 1.5 | 0 / 11.1 / 12.6 | 0.1 / 1.0 / 1.0 | 1.4 |
| Quantization Choice (Window, FM2, Window) | 0 | 10.0 | 0 | 0.1 | 0 | 8.7 (delay) | 1.1 |
| | 1 → 1 | 45.4 | 0 | 1.9 | 32.3 | 9.9 | 1.1 |
| | 4 → 4 (cap) | 78.0 | 58.0 | 1.9 | 64.7 | 10.0 | 1.1 |

One voice, by part (% of a block): 

| Patch | copy, routes | pitch | envelopes | LFOs | oscillators | mixer | filter set | gains | filter block | total |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| Pad 6 | 0.2 | 0 | 0.2 | 0.3 | **18.1** (FM3 6.0 each) | 1.6 | 0.1 | 0.2 | 2.1 | 22.8 |
| Digibass | 0.2 | 0 | 0.2 | 0 | 3.2-4.7 | 0.6 | 0.9 | 0.2 | **4.7** | 10.8-12.4 |
| Fundament | 0.1 | 0 | 0.1 | 0.1 | 3.1-4.7 | 0.9 | 0.3 | 0.2 | **5.4** | 11.1-12.6 |
| Quantization Choice | 0.2 | 0 | 0.2 | 0.1 | **19.1** (Window 15.7, FM2 5.6) | 2.2 | 0.6 | 0.2 | **8.9** | 32.3 |

**What it says.** (1) The oscillators are 60-80 % of a voice, the filter block most of the rest (2-9 %); modulation,
envelopes, LFOs, routes and gains together are under 1 %: a smaller modulation matrix or block-rate modulation wins
almost nothing. (2) The scenes cost 1.5-1.9 % a block and the output 1.1 %: dropping scene B wins RAM and code, not
CPU. (3) The effects are 1-13 % a block, all on the first core, which also renders the scenes and its share of the
voices: with 6 voices the first core is at 82 % and the second at 62 %, so moving the effects (or one more voice) to
the second core would balance them (about 10 % of a block, one more voice of Pad 6). (4) Window (15.7 % an oscillator)
and FM3 (6 %) are where a leaner oscillator pays most; a filter block at 9 % (Quantization Choice: two filters) is
next.

**Phase 6, step 2: the options, costed against that table (2026-12-19).** The voice limit is 85 % of a block on
each core; Pad 6 plays 6 voices (a voice 23 %, the first core's own work 12.5 %: scenes 1.6, effects 9.8, output 1.1).
Surge's 3,563 patches: 2,963 single scene, 555 Dual, 45 Split (600, 17 %, play scene B); 3,223 have effects (2,014
a delay, 1,472 an EQ, 1,427 reverb 1, 767 reverb 2; 498 use six or more slots). Sizes: a scene's state 4.0 KB, a
voice's 3.0 KB (8), the patch 9.2 KB (two copies). Estimates are marked ~; the rest is measured.

| Option | CPU won | RAM / flash | Patches that change | Work | Verdict |
| --- | --- | --- | --- | --- | --- |
| **A. Effects on the second core** (it runs the last block's effects while the first renders voices: one block, 0.7 ms, later out) | the first core's 1-13 % (10 for Pad 6) moves across: the cores even out, ~+1 voice on a patch with effects, ~+2 with reverb 2 and a delay | none | none (0.7 ms more latency) | medium: a second job, double-buffered scene outputs | **first**: no sound changes |
| **B. Leaner oscillators** (Window 15.7 % each, FM3 6 %, wavetable 3-5 %: blocks of 4, a sine table instead of `f_sin`, fewer calls) | oscillators are 60-80 % of a voice: ~30 % faster ones give ~20 % a voice, ~+1-2 voices of 6 | RAM code is full (684 B): only flash code, or tables in flash | none if the output matches Surge (`compare_preset.sh`) | medium-large, one type at a time, each measured | **second**: the biggest win; start with Window and FM3 |
| **C. Leaner filter block** (2-9 % a voice; two filters 9) | ~1-3 % a voice | small | none | medium | third |
| **D. Effects at half rate** (delay, chorus, flanger, phaser; the reverbs are already) | ~half of each: a delay 10 % → ~5 % | none | wet sound loses above 11 kHz | small each | with A, only if A is not enough |
| **E. One scene only** | ~0: scene B costs nothing unless it plays (Dual: a second filter block a voice) | ~4 KB RAM (its state) + ~9 KB (B's half of both patch copies); some flash | 600 Dual/Split patches lose scene B | medium | not for CPU; only if RAM is needed (more effects) |
| **F. Smaller modulation matrix / block-rate modulation** | <1 % a voice (all of it, measured) | some RAM | none | medium | **no**: nothing to win |
| **G. Mono (or fewer voices) per patch** | a voice's whole cost for unison or effects | none | none | none: POLY LIMIT (Global) and Surge's mono modes do it now | already there |
| **H. Silent voices ended earlier** (below a floor) | only in long release tails: ~0-1 voice there | none | tails cut at the floor | small | maybe, measure tails first |
| **I. A 22 kHz mode** (pads) | ~45 % of each voice: ~+4 voices | lines halve | loses the top octave; filters and oscillators re-tuned | large | radical; only if A-C are not enough |
| **J. A "Lite" image** (one scene, no Twist or String, fewer effects) | ~0 | flash ~100 KB+, RAM ~13 KB | many | large: two images to keep | only for room, not speed |

**Recommended order:** A (no sound change, about a voice), then B on Window and FM3 (measured each), then C; D only
if a heavy effects chain still limits voices; E or J only if phase 5's effects need the RAM. F is not worth doing.

**Phase 6, option A built (2026-12-19): the effects on the second core.** The effects run a block behind, beside the
voices (`sfm.c` `fx_job`, `fx_in`, `fxo`, `dry`: the sound comes out one block, 0.7 ms, later, effects or none); the
voice limit learns each core's base apart and a voice's cost from the first core's own time (`app.c` `vc_learn`,
`sfm_cpu1_wait`). Measured on the FM-1 (8 keys; render = the first core with its wait):

| Patch (effects) | before: voices, render, core 2 | after: voices, render, core 2 |
| --- | --- | --- |
| FiltMod (delay, EQ, reverb: 27 %) | 4, 58.5 %, 22 % | **7**, 64.2 %, 58.8 % |
| Sawteeth (delay, reverb: 24 %) | 4, 66.3 %, 33 % | **5**, 64.2 %, 59.1 % |
| Pad 6 (delay: 10 %) | 6, 82.4 %, 62 % | 6, 74.3 %, 69 % |
| Quantization Choice (delay) | 4, 78.0 %, 58 % | 4, 72.2 %, 67 % |
| Digibass (mono; EQ, conditioner) | 1, 28.1 % | 1, 16.2 % |

A patch with heavy effects gains voices; a light one gains headroom only (a Pad 6 voice is 23 %, a fourth on one core
does not fit 85 %). `click_test`: the same 6 of 641 click as before (its windows now start a block after each event).

**Phase 6, options B and C built (2026-12-19).** What the FM-1 costs, measured with a benchmark run on it (cycles at
360 MHz, net of the loop; since removed): a float multiply-add 11-14, an int-float conversion 11, `f_exp2` 60-65, a
float divide 15-17, an 8-tap int16 dot product 45-60 (27 in RAM code, but the same oscillator in RAM or flash timed the
same), at random over a 36 KB flash table 67-150, a clock read 45-50, an empty loop's turn about 20. Memory is not the
cost: each test, branch and float operation in a sample's loop is. Window's loop, its taps left out one at a time:
each dot product 2.7 % of a block (3 unison voices, stereo), the rest 5.7 %, its tests and branches.

- **B, Window** (`sfm_osc.c` `win_grains`): one loop for each of stereo, morph and FM, their tests out of the sample
  loop; flash code (as fast, 2.6 KB of RAM code freed). Its grains 1,225 to 938 hundredths of a % (-23 %); the render
  the same, bit for bit (`osc_window_*`, Quantization Choice).
- **B, FM2 and FM3** (`run_fm`, `fm_loop`): a 1,024-point sine table with each point's step (`sfm_sin.h` from
  `app/tools/sin_table.py`, 8 KB of flash; |err| < 5e-6) for the polynomial `f_sin_turn`; a loop for each of FM3, FM
  in, stereo and the feedback's mode, the state in locals; flash code. FM2 5.5-7.2 % to 4.7 % of a block. Not bit for
  bit: an FM patch differs from before by -59 dB, and from an exact sine as much as before (-58.6 dB against -58.7: its
  feedback magnifies any float error).
- **C, the filter block** (`sfm.c`): dual, ring, stereo, wide and serial 3 without feedback run each filter over the
  block (`filt_block`), as serial 1 and 2 did; with feedback, a sample at a time as before. The render the same, bit
  for bit (96 patches: the `route_*` presets and every eighth factory patch). Quantization Choice's 8.9 % a voice to
  6.4 %, Pad 6's 2.1 to 1.2.

Measured on the FM-1 (8 keys; render = the first core with its wait; `build/compare/profile_c.tsv`):

| Patch | after A: voices, render | after B and C: voices, render, core 2 |
| --- | --- | --- |
| Pad 6 | 6, 74.3 % | **8**, 67.4 %, 62 % |
| Quantization Choice | 4, 72.2 % | **5**, 80.3 %, 55 % |
| FiltMod | 7, 64.2 % | **8**, 77.2 %, 71 % |
| Digibass (mono) | 1, 16.2 % | 1, 16.3 % |

`click_test`: the same 6 of 641. Flash: the image 517,584 B (64 KB left in the slot). RAM code 29.4 of 32 KB.
Not done: wavetable (3-5 %) and Classic (8.7 % on FiltMod) have no such loops yet; the effects at half rate, one
scene and a 22 kHz mode stay untried (their sound changes).

**Phase 7, step 1: the effects SurgeFM doesn't play, costed (2026-12-19).** Patches of Surge's 3,563 that use each
(Airwindows by algorithm, its stored id read as Surge's registry: 1,025 uses of 60 algorithms); RAM from Surge's
buffers (Airwindows' are doubles, kept as float or int16 here); CPU estimated from phase 6's costs (some 11 cycles a
float operation, 1 % of a block about 80 cycles a sample), not measured. What is free: the effects run on the second
core, beside half the voices; the arena's 254 KB less a patch's wavetables (up to 128 KB).

| Effect | Patches | RAM | CPU (estimate) | Fits? |
| --- | ---: | --- | --- | --- |
| Airwindows, the small ones: Logical4 115, Capacitor 75, ToTape6 54, Mojo 34, NCSeventeen 29, Drive 28, DeRez2 25, IronOxide5 20, Air 18, DrumSlam 17, BitGlitter 16, Point 15, Pressure4 14, ButterComp2 14, Density 14, ToVinyl4 13, GrooveWear 10, BussColors4 9, Focus 8 | 528 uses | under 1 KB each (Logical4 24 KB) | 2-8 % each | **as it is**, in float (each checked against Surge: Airwindows is written in double) |
| Resonator | 114 | small | 3 filters x 2 channels at 2x: ~8-12 % | **as it is** (SurgeFM's own filters) |
| Treemonster | 24 | small | ~3-5 % | **as it is** |
| Combulator | 105 | 3 combs x 2 channels, ~100 KB as int16 | ~15-20 % at 2x | **cut down**: int16 lines, in the arena |
| Airwindows reverbs: Galactic 205, PocketVerbs 51, Chamber 19, MatrixVerb 19, BrightAmbience2 27, Verbity 7, Melt 13, Compresaturator 22, Pop 20, ADClip7 10, StarChild 10 | 403 uses | Galactic 132 K values (264 KB as int16), PocketVerbs 946 K | 5-15 % | the small ones (Compresaturator, Pop, ADClip7: 40-90 KB as float, less as int16) **as they are**; the reverbs only **cut down** (shorter lines: they sound smaller) |
| Nimbus (Clouds) | 134 | 118 KB + 64 KB | heavy: ~40-80 % | **perhaps, cut down** (fewer grains); last |
| Tape | 55 | small | its hysteresis oversampled: ~30 %+ | **cut down** (1x, RK2) |
| Ensemble (BBD) | 50 | small | its BBD filters: ~30 %+ | **cut down** (a simpler BBD: it sounds different) |
| Spring reverb | 31 | ~30 KB | ~15-20 % | **as it is**, probably |
| Neuron | 20 | ~20 KB | ~5-8 % | **as it is** |
| Bonsai | 8 | small | ~10 % | **as it is** |
| Exciter, CHOW | 9, 3 | small | ~2-5 % | **as they are** |
| Floaty delay | 0 | ~100 KB | ~5 % | as it is, but no patch uses it |
| Convolution | 3 | its impulse files | heavy | **no** |

Proposed order (by patches won for the work): 1. the small Airwindows (half of all Airwindows uses; one shared
framework, each algorithm a few hundred lines), 2. Resonator and Treemonster, 3. Combulator, 4. the small Airwindows
with buffers, 5. Neuron, Spring, Bonsai, Exciter, CHOW, 6. the Airwindows reverbs cut down, 7. Tape and Ensemble cut
down, 8. Nimbus. Each is measured on the FM-1 as it lands.

**Phase 7, step 3: the small Airwindows built (2026-12-19).** 18 algorithms (BussColors4 left out: its convolutions
are 20 KB of code, for 9 patches), 509 of Surge's patch uses: `app/tools/airwin_port.py` translates Surge's
`libs/airwindows` sources to float C (`app/dsp/sfm_aw.c`, `sfm_aw.h`): each one's state as a struct (double as
float), its constructor, setParameter and processReplacing, the maths through `fmath.h`; its quantisers that step one
step at a time (BitGlitter, DeRez2: up to 600 a sample) as one division. The slot (`sfm_fx.c` `airwin_run`): Surge's
`AirWindowsEffect.cpp`: blocks of 4, each parameter eased from 0 (Surge's lag, 0.016 a sub-block), a whole one as
is. The FX page names the algorithm and its parameters (Surge's names; another algorithm takes its own start
values, `ui.c` `aw_defaults`); a patch naming one not ported is LIMITED and the slot passes its sound through.
Against Surge (`fx_aw_*` test presets: each algorithm with its parameters at 0.7): within 0.6 dB of level, log-mel
within 1.5 dB beyond Surge's own spread, but for the soft passage of DrumSlam (3.2) and Density (3.0), both
saturators. `fx_test`: no NaN in 50 random settings each. On the FM-1 (3 keys, the second core's load less a patch
without it, about): Point, Capacitor, Drive, ButterComp2, Mojo, Pressure4 0-2 %; BitGlitter, Focus, DrumSlam, Air,
DeRez2 5-6 %; Density, NC-17, IronOxide5 11-14 %; Logical4, ToVinyl4, ToTape6, GrooveWear 21-24 %. No overloads.
Flash: the image 575,108 B, 6.4 KB left; then FM2/FM3's loops cut from 16 to 4 (FM from another oscillator and the
stereo copy always run: a multiply-add a sample; 5.9 KB) and the bank to 50 patches: 566,708 B, **14.9 KB left**.
Distortion (5.6 dB louder than Surge with feedback) now runs four times a sample as Surge's does: within 0.7 dB;
about 10 % of a block on the FM-1 (its soft and hard shapes computed in place).

**Phase 7, step 4: Resonator and Treemonster (2026-12-19).** Resonator (`reson_run`): three of the voices' 12 dB
filters a channel at 44.1 kHz (Surge: 88.2 kHz); its input halved (Surge's upsampler, `process_block_U2`, halves the
level); the band pass is Surge's Legacy Driven: BP24's coefficients on the 12 dB unit (`filt_set` now does this for
any bp12 subtype 3, 4, and the loader gives patches before revision 27 those subtypes, as SurgePatch.cpp: Fake Ethno
3.0 -> 2.7 dB log-mel, Snap 5.5 -> 4.8, Labcoat 8.3 -> 8.6). Against Surge: level -2.4 dB, log-mel 2.4 dB. FM-1:
about 12 % of a block. Treemonster (`tree_run`, sst-effects TreemonsterCore.h): within 0.5 dB of Surge, about 1 %.
Flash: 571,380 B, 10.2 KB left.

**Phase 7, step 5: Combulator (2026-12-19).** `comb_run`: Surge's three extended combs a channel (feedback the
square root of FEEDBACK's), input halved as Surge's upsampler does, noise scaled by the input's envelope, bands 2 and 3
by Surge's pan law, the sum soft-clipped, the tone filters two octaves under their settings (as Surge). At 44.1 kHz
with linear reads of 16-bit lines of 8192 samples (Surge: 88.2 kHz, 12-tap sinc, lines to 1.5 s): 48 KB of the arena,
less if it is short. Against Surge: level within 0.1 dB, log-mel 2.3 dB. FM-1: about 9 % of a block. Flash: 575,476 B,
**6.1 KB left**: the next effects need room (the built-in bank, Window's table, fx_run1's inlining).

## 5. Open questions

- **CPU.** On a Mac, a factory patch's three-note chord takes 0.4 % of real time on average and 2.2 % at most. The
  FM-1's pi32v2 at 360 MHz, running from flash, is far slower; how much slower is the first thing to learn.
- **RAM.** 88 KB of 96 KB is used: two copies of the patch (the engine's and the stage's in the pool), 8 voices with
  their own copies of the scene's values. More voices would need the per-voice copies made smaller.
- **No 2× oversampling, and polyBLEP for Classic.** The host test puts Init Saw's off-harmonic energy at -45 dB at
  110 Hz and -27 dB at 2.6 kHz: 13 to 17 dB below a naive saw, but more aliasing than Surge's BLIT at 2×.
- **The sound against Surge's.** Nothing has been compared by ear or by null test against Surge itself yet. The
  filter coefficients target the base rate (Surge's are at 2×), with three caps moved to stay inside the band
  (`sfm_filter.c`); resonant patches near the top may differ most.
- **Voice stealing** fades the stolen voice over 2.9 ms and then starts the new note in it (Surge plays the new one
  at once beside the old one's 11 ms fade). A new voice's gain rises from 0 over its first block, as Surge's.
  `host/click_test.c -j`: steps at note events in 3 of 627 factory patches (before: 24), all on a nine-note chord.
- **Sync in float.** Modern's sync takes a second difference divided by dp²: about -56 dB of noise at 55 Hz.

**Engine fixes found while porting Window (2026-12-17):** the output's soft clip shaped every level (a tanh), so chords intermodulated (third-order products at -30 dB): now linear to 0.8 and a soft knee above (`out_knee`). The host phrase renderer (`engine_test --phrase`) lost the rest of a 32-sample block at each note event, a click in every comparison's run and the note-off clicks seen in Piano Bass; it now renders whole blocks. With both, Sine matches Surge exactly.

**Phase 7, step 5 (2026-12-19).** Exciter (9 patches; its 2x as each sample twice, within 0.1 dB of Surge, 5 % of a
block on the FM-1), Neuron (20; 4x as Surge, as its GRU is a one-pole filter a step: at 1x it was 9 dB dull above
1.6 kHz; within 0.2 dB, 23 %), CHOW (3; Surge's 4x with the input a quarter and the output 4x is a threshold 4x
higher at 1x; within 0.1 dB, 1 %). Spring reverb (31) is **left out**: 16 nested allpass pairs on 4 lanes, each a
Thiran-interpolated line (128 a sample), plus 4 reflection lines of up to 12,800 samples a channel: far past the
FM-1's CPU and the arena. Bonsai (8 patches, about 1,000 lines of one-pole filters) is not done yet. Step 4's
Airwindows with buffers: Compresaturator (22; 10 %), Pop (20; 17 %), ADClip7 (10; 37 %), their buffers float in the
arena (88, 80, 178 KB); ADClip7's quiet passage is 4 dB of log-mel from Surge's (its 40 Hz +12 dB), the rest within
1.7 dB. Flash: the cold units (`sfm_fxp.c`, `sfm_fxw.c`, `sfm_patch.c`) made minsize by an IR pass
(`app/tools/size_fns.py`) freed 26 KB; the Airwindows minsize but Logical4's and ToTape6's sample loops, 9.7 KB.
27.5 KB left.

**Phase 7, step 6: Galactic (2026-12-19).** 205 patches. Cut down in `airwin_port.py` (`HALF`): its reverb runs at
22.05 kHz between the slot's 2x half-band filters (`airwin_run`), the dry mixed there at the full rate by MIX
(Galactic's 1 - (1 - E)^3); its lines' lengths and the vibrato's in samples halved, its one-pole lowpasses' coefficient
for the same time constant, the vibrato's rate doubled; the lines int16 at 1/2048 (132 KB, from 528 KB of float).
Within 0.2 dB of Surge, log-mel 2.4-2.9 dB (the wet loses its top octave); 16 % of a block on the FM-1. Not done:
PocketVerbs (51; 946 K values), BrightAmbience2 (27), Chamber (19), MatrixVerb (19), Melt (13), StarChild (10),
Verbity (7): each needs its own edits as Galactic's.

**Phase 7, step 6: Chamber, Verbity, Melt.** Chamber (19 patches) and Verbity (7) as Galactic: at 22.05 kHz between the
slot's half-band filters, their lines halved and int16 (110 and 126 KB), their per-sample poles squared (the pre-filters,
the feedback's interpolation, Verbity's thunder), their dry taken out and mixed by the slot as Surge's (wet 2W, dry 2 - 2W,
each at most 1). Melt (13) at the full rate, its lines int16 (129 KB). Against Surge: Chamber -1.2..0 dB (tone 2.5-4.4 dB,
all below 80 Hz, where Surge's own two renders differ by 18 dB), Verbity -3.9..+0.2 dB (its quiet passage the most), Melt
within 0.2 dB (tone 0.7-1.5). On the FM-1 about 14-15 % of a block each. Left: MatrixVerb (19: 16 sines and 8 vibrato
reads a sample), BrightAmbience2 (27: up to 480 taps a sample), StarChild (10: up to 171 taps), PocketVerbs (51: 3.7 MB).
