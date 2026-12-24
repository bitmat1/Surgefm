# SurgeFM

**[Surge XT](https://github.com/surge-synthesizer/surge)'s synth engine, ported to C for the M-VAVE FM-1, playing
Surge patches.** Two scenes, three oscillators a voice, Surge's filters, waveshapers, envelopes, LFOs, modulation routing
and effects, 8 voices. It carries 50 of Surge's factory patches, keeps 60 of your own, and loads Surge `.fxp` patches sent
from a computer.

| ![](docs/img/perform.png) | ![](docs/img/screen.png) | ![](docs/img/filter.png) | ![](docs/img/effects.png) |
| :-: | :-: | :-: | :-: |
| Perform: the patch's macros | An oscillator and its wave | A filter and its response | Surge's 16 effect slots |

**[Play it in your browser](https://bitmat1.github.io/Surgefm/play/)**, no FM-1 needed, or open the **[editor](https://bitmat1.github.io/Surgefm/editor.html)** and the
**[librarian](https://bitmat1.github.io/Surgefm/librarian.html)** with an FM-1 on USB (Chrome or Edge).

SurgeFM is an independent port. It is not made or endorsed by the Surge Synth Team or M-VAVE.

## Install

1. **Back up first.** SurgeFM can't read other firmwares' projects, patches or samples, and they can't read its data.
2. Download the newest `surgefm-X.Y.fwsc` from [Releases](https://github.com/bitmat1/Surgefm/releases).
3. Install it with **M-Flasher**, with the FM-1 plugged in over USB. Close any other page or app that uses its MIDI port.

It runs on both FM-1 flash chips (Puya P25Q80 and UC25HQ80).

**To leave again,** install another firmware the same way, or the official V15 from M-VAVE to go back to stock: the package
carries the update loader that makes this possible. You install custom firmware at your own risk.

## The panel

[`MANUAL.md`](MANUAL.md) is a short guide to using it.

| Button | Page | Press again |
| --- | --- | --- |
| HOME | PRESETS: the patches by category, your favourites, your own | PERFORM: the patch's name, its macros on K1-K4 |
| SEL | OSCILLATOR 1: type, octave, pitch, and the type's own controls | oscillator 2, 3 (held: scene A or B) |
| FX | EFFECTS: Surge's 16 slots as a grid | FILTER 1, FILTER 2 |
| ENV | AMP EG | FILTER EG |
| LFO | LFO 1-6 (per voice), S-LFO 1-6 (per scene) | the next LFO |
| EDIT | MOD ROUTINGS: each routing's source, target and depth | held: add or remove one |
| GLO | MIXER: levels, mutes, solos, routes | SCENE and GLOBAL: play mode, scene mode, volume, tempo and more |
| ARP | ARPEGGIATOR: on, mode, rate, octaves, gate, latch, tempo, clock | the effects |
| SEQ | NOTE SEQUENCER: up to 64 steps | enters a rest |
| PLAY | Starts and stops the note sequencer | |
| REC | Modulation: K1-K4 set how far a source moves each control | off |
| SAVE | Save to a user slot: PRESET picks it, SAVE saves | after saving: mark it a favourite |

- **PRESET** changes the patch, **ALGO** picks the category, or which oscillator, LFO or effect slot you edit, and **SELECT**
  turns to the next four controls, which **K1-K4** change.
- **Help:** hold a button and press OCT− or OCT+ for its card. On their own they move the keys an octave.
- **MIDI** comes in on any channel: notes, program change, pitch bend, mod wheel, breath, expression, sustain, aftertouch
  and clock. Over USB the FM-1 is also an audio device.
- **LTD** in the top bar means the FM-1 plays something in the patch differently from Surge (GLO lists what).

## Loading Surge patches, and the librarian

[`web/librarian.html`](web/librarian.html) lists every patch in Surge's repository (the factory patches and about 2,900
third-party ones, 3,563 in all), plus `.fxp` files of your own: search them, filter by category or author, sort by a
column, and hear them. **♪ A 440 Hz** and **♫ Chord** play the chosen patch in the browser with SurgeFM's own engine, so no
FM-1 is needed; a MIDI keyboard chosen at **MIDI in** plays it too. With an FM-1 connected, a double click plays the
patch there. (Keys: up and down, Space the note, C the chord, Esc stop, Enter adds to the bank.)

On the right is a bank for the FM-1: select library patches and **Add to bank**, or select bank slots too and **Replace
selected slots**, reorder, remove, and **Send bank to FM-1** (up to 320 patches, or as many as fit in 116 KB). The FM-1
lists them after its built-in ones; **Remove imported patches** takes them away again. User slots are not touched.

Open it in Chrome or Edge with the FM-1 on USB: [online](https://bitmat1.github.io/Surgefm/librarian.html), or served from the `web` folder
(`python3 -m http.server --directory web`). On an iPhone, a Web MIDI browser app; Safari can only play the previews.

[`web/editor.html`](web/editor.html) is the editor: the FM-1's current sound on a panel laid out as Surge XT's. Each edit
is heard on the FM-1 at once, a knob turned there shows on the page, and **Save to user slot** keeps the sound in one of
the 60 user slots. Without an FM-1 it opens a `.fxp`, plays it in the browser and exports it. The FM-1 needs a SurgeFM
as new as the page.

[`web/loader.html`](web/loader.html) sends one `.fxp`, and can keep it in a user slot. For any SysEx tool:
`host/fxp2syx.py PATCH.fxp OUT.syx --slot 3`, or `host/fxp2syx.py --bank OUT.syx A.fxp B.fxp ...` for a bank.

## What the FM-1 plays differently

- **Effects:** most of Surge XT's play (listed below), without its oversampling except where the sound depends on it, with
  delay lines at 16 bits. The others are kept in a patch, not played (marked * on the FX page, and skipped when choosing a
  type).
- **Wavetables** play, with their morph, skews, saturation, formant and unison (4 voices at most). Every table is
  shrunk to 512 samples at most, then further if a patch's tables do not fit together. A patch saved to a user slot with a table no bank has keeps it in
  the user wavetable store (8 tables in flash); when that is full, a page lists them with the user patches that play
  each, and SAVE deletes the one chosen to keep the new one. The store is not in the USB backup.
- **Window, String and Twist** play (String's strings in 16-bit lines, 2,048 samples each; Twist is Plaits, its
  16 engines but the wavetable one, which plays the first).
- **No audio input:** the FM-1 has none, so a patch that needs one (an Audio In oscillator that is heard, a vocoder, the
  ring modulator on the input) is refused when it is sent, left out of the factory bank, and Audio In is not offered.
- **The arpeggiator** is SurgeFM's own (Surge has none): it is kept with the FM-1's settings, not in a patch.
- Unison is capped at 4 voices an oscillator; Surge's newer filters (ladders, OB-Xd, K35, warps, cascades) play as the
  nearest classic one; MSEG and Formula LFOs play as sines; tempo sync follows TEMPO or the MIDI clock, without a song position.
- The oscillators run at 44.1 kHz without Surge's 2× oversampling, so the top octaves alias a little more.

## What is ported from Surge XT, what is missing, what the FM-1 cannot do

**Ported** (C, float, one voice at a time, in Surge's own parameter units: see [PLAN.md](PLAN.md))
- The voice: two scenes and their modes (single, split, dual, channel split), 3 oscillators, oscillator FM routings,
  the mixer with ring modulation and noise, pre-filter gain, pan, width, scene low cut. 8 voices, half of them on the
  second core.
- Oscillators: Classic (polyBLEP in place of Surge's BLIT), Modern, Sine (shapes 0 to 8), FM2, FM3, S&H noise, Wavetable,
  Window, String, Twist and Alias.
- The filter block in all eight configurations with feedback. Filters: LP and HP 12 and 24 (every subtype), BP,
  notch, allpass, the legacy ladder, comb + and −, and S&H.
- Waveshapers: soft, hard, asymmetric, sine and digital.
- Both ADSR modes with their shapes; 12 LFOs (7 shapes, deform, envelope, step sequencer).
- Modulation routing from voice and scene sources, macros, pitch bend, the wheel and aftertouch.
- Effects: delay, reverb 1 and 2, phaser, rotary, distortion, EQ, graphic EQ, frequency shifter, conditioner, chorus,
  flanger, ring modulator, waveshaper, MS tool, exciter, neuron, chow, resonator, treemonster, combulator and 25 of the
  Airwindows, in 16 slots with their routing.
- Surge's patch format: the `.fxp` and XML loader with its revision migrations, SysEx loading and export, a 50-patch factory bank.

**Missing so far** (a patch that uses one of these is flagged LIMITED, and the nearest ported thing stands in)
- Oscillators: Twist's wavetable engine (Plaits' waves are not kept: its first engine stands in); String excited by
  scene A (played silent). Alias's "memory" waves read SurgeFM's own
  memory, so they sound different from Surge's. Sine's shapes 9 to 27 and its low and high
  cut; Modern's sub-octave. [docs/OSCILLATORS.md](docs/OSCILLATORS.md) plans them.
- Filters: Surge XT's newer types (the ladders, OB-Xd, K35, Diode, Cutoff Warp, Resonance Warp, Tri-pole and the
  others) play as the nearest classic filter. The newer waveshapers play as soft.
- LFOs: MSEG and Formula play as sines. Tempo-synced LFOs follow the tempo but are not locked to a song position.
- Effects: ensemble, nimbus, tape, spring reverb, bonsai, floaty delay, convolution and the other Airwindows are kept in
  the patch but not played.
- Modulation: MPE and note expressions. Unison above 4 voices plays as 4.
- Tuning files (`.scl`, `.kbm`) and MTS-ESP.

**What the FM-1 cannot do** (its hardware, not porting work)
- **Audio input:** it has none. Audio In oscillators, the vocoder, and a ring modulator on the input are refused.
- **CPU:** two 360 MHz cores, where Surge runs on a desktop CPU. So the oscillators and effects run at 44.1 kHz
  without Surge's 2× oversampling, which aliases a little more at the top. There are 8 voices (Surge: 64), and
  unison stops at 4 (Surge: 16). Twist's Plaits engines are heavier: fewer voices when a patch plays them.
- **Memory:** 96 KB of RAM and 336 KB of pool, against Surge's gigabytes. Wavetables are shrunk to 512 samples, and
  a patch's tables share 128 KB of RAM. Delay lines are 16-bit; the flanger's lines are 8,192 samples (Surge 32,768);
  reverb 2's pre-delay stops at 93 ms (Surge 2 s). String's lines
  are 16-bit and 2,048 samples (Surge: 16,384 floats), down to 21.6 Hz.
- **Flash:** a 568 KB firmware slot holds the code and the 50-patch factory bank, not Surge's 600-plus patches and
  its full wavetable library. 60 user slots, 8 user wavetables, and one sent bank of up to 116 KB.
- **The screen and controls:** a 240×240 display and 7 encoders, so there is no MSEG or Formula editor and no
  wavetable editor.

## Build

`app/tools/get_base.sh` fetches fm1-base at the right commit, then `./build.sh`. GitHub builds and signs each release from its
tag (`.github/workflows/release.yml`). For the rest see [CLAUDE.md](CLAUDE.md). For the plan, and why Surge can't simply be recompiled for the FM-1, see [PLAN.md](PLAN.md).

## Licence

GPL-3.0-or-later (see `LICENSE`), because the DSP is derived from Surge XT (© the Surge Synth Team; © 2004-2018
Claes Johanson, Vember Audio). The factory bank (`app/res/factory.bin`) is converted from Surge XT's factory patches,
by their authors, distributed with Surge XT under the same licence. SurgeFM builds on fm1-base (Charles Vestal) and
felucca-bsp (Hügelton Instruments), both MPL-2.0. The MIT notices of Plaits and Airwindows, and the fonts' licence, are in
[THIRD-PARTY.md](THIRD-PARTY.md). M-VAVE and FM-1 are trademarks of their owners, and this project is
not affiliated with M-VAVE or the Surge Synth Team.
