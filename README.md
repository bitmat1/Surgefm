# SurgeFM

**[Surge XT](https://github.com/surge-synthesizer/surge)'s synth engine, ported to C for the M-VAVE FM-1, playing
Surge patches.** Two scenes, three oscillators a voice, Surge's filters, waveshapers, envelopes, LFOs and modulation
routing, 8 voices. Surge's delay, reverb 1, phaser, distortion, EQ, conditioner and chorus effects. It carries 176 of Surge's factory
patches, keeps 60 of your own, loads any Surge `.fxp` sent from a computer, and takes a factory bank of your choosing
from the web librarian.

**The effects, the modulation editing and the sent bank are not tried on an FM-1 yet.** Back up first, and install `app/build/surgefm.fwsc` with M-Flasher at your own risk.

## The panel

[`MANUAL.md`](MANUAL.md) is a short guide to using it.

| Button | Page | Press again |
| --- | --- | --- |
| HOME | PATCH browser: one category of the 176 factory patches, or the 60 user slots | factory or user patches |
| SEL | OSC: type, octave, pitch, and the type's own controls | the next oscillator (1, 2, 3) |
| EDIT | MIXER: levels, mutes, routes, ring modulation, noise, pre-filter gain | |
| FX | FILTER 1 or 2, and the filter block: configuration, feedback, balance, low cut, waveshaper | the other filter |
| ENV | AMP EG, FILTER EG | the other envelope |
| LFO | LFO 1-6 (per voice), S-LFO 1-6 (per scene) | the next LFO |
| GLO | SCENE / GLOBAL: play mode, portamento, volume, pan, width, FM routing, bend, scene mode, split, poly limit | |
| ARP | ARPEGGIATOR: on, mode, rate, octaves, gate, latch, tempo, clock (internal, external MIDI clock or auto) | FX: Surge's 16 effect slots as its grid (A and B inserts, sends, globals); the slot's type, send and return, then its 12 parameters (ARP again: back) |
| SEQ | MOD ROUTINGS: every modulation of the scene, K1 its depth, K2 mute, K4 right removes it | |
| REC | Modulation editing on or off (below) | |
| SAVE | Save to a user slot: PRESET picks it, SAVE saves, any other button leaves | |
| PLAY | Scene A (green) or B (red): the scene edited, and the one that plays in Single mode | |

- **PRESET** turns to the next patch of the category on any page (on the FX grid it moves up and down). On the browser, **ALGO** picks the category (the
  user bank: ALL slots, or one category of what you saved), and **HOME** switches between factory and user patches.
- **SELECT** turns the page: each page holds four parameters, which **K1-K4** edit, and the title bar says PAGE n/m.
  The footer shows them as Surge's sliders, in Surge's units; a modulated one has a green bar for its depth.
- **ALGO** on the OSC, ENV, LFO and FX pages picks the oscillator, envelope, LFO or effect slot.
- **Modulation:** go to an LFO (or envelope) page, press **REC** (it lights) and go to the page of the parameter to
  modulate: K1-K4 now set how far that LFO moves each parameter, shown in green; ALGO picks another source. REC again
  leaves. SEQ lists the routings.
- **OCT− / OCT+** move the keys. MIDI comes in on any channel: notes, pitch bend, mod wheel, breath, expression,
  sustain, aftertouch.
- The top bar shows the patch, its category, the voices playing and the CPU load. **LTD** means the FM-1 plays something
  in the patch differently from Surge (GLO lists what); a dim **FX** means the patch's effects are not played.

## Loading Surge patches, and the librarian

[`web/librarian.html`](web/librarian.html) lists every patch in Surge's repository (the factory patches and about 2,900
third-party ones, 3,563 in all), plus `.fxp` files of your own: search them, filter by category or author, sort by a
column, and hear them. **♪ A 440 Hz** and **♫ Chord** play the chosen patch in the browser with SurgeFM's own engine, so no
FM-1 is needed; a MIDI keyboard chosen at **MIDI in** plays it too. With an FM-1 connected, a double click plays the
patch there. (Keys: up and down, Space the note, C the chord, Esc stop, Enter adds to the bank.)

On the right is a bank for the FM-1: select library patches and **Add to bank**, or select bank slots too and **Replace
selected slots**, reorder, remove, and **Send bank to FM-1** (up to 320 patches, or as many as fit in 116 KB). The FM-1
lists them after its built-in ones; **Remove imported patches** takes them away again. User slots are not touched.

Open it in Chrome or Edge with the FM-1 on USB: from a web host (https), or served from the `web` folder
(`python3 -m http.server --directory web`). On an iPhone, a Web MIDI browser app; Safari can only play the previews.

[`web/editor.html`](web/editor.html) is the editor: the FM-1's current sound on a panel laid out as Surge XT's. Each edit
is heard on the FM-1 at once, a knob turned there shows on the page, and **Save to user slot** keeps the sound in one of
the 60 user slots. Without an FM-1 it opens a `.fxp`, plays it in the browser and exports it. The FM-1 needs a SurgeFM
as new as the page.

[`web/loader.html`](web/loader.html) sends one `.fxp`, and can keep it in a user slot. For any SysEx tool:
`host/fxp2syx.py PATCH.fxp OUT.syx --slot 3`, or `host/fxp2syx.py --bank OUT.syx A.fxp B.fxp ...` for a bank.

## What the FM-1 plays differently

- **Effects:** delay, reverb 1 and 2, phaser, rotary, distortion, EQ, graphic EQ, frequency shifter, conditioner,
  chorus, flanger, ring modulator, waveshaper and MS tool play (without Surge's oversampling, delay lines at 16 bits,
  ring modulator unison up to 4); Surge XT's other newer effects are kept in a patch, not played (marked * on the FX
  page, and skipped when choosing a type).
- **Wavetables** play, with their morph, skews, saturation, formant and unison (4 voices at most). Every table is
  shrunk to 1024 samples at most (frames to 256 samples, then to 8 frames, then 128 samples, then fewer frames):
  118 of the built-in bank's 176 patches have one (its tables at 256 samples). A patch saved to a user slot with a table no bank has keeps it in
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
- Oscillators: Classic (polyBLEP in place of Surge's BLIT), Modern, Sine (shapes 0 to 8), FM2, FM3, S&H noise and
  Wavetable.
- The filter block in all eight configurations with feedback. Filters: LP and HP 12 and 24 (every subtype), BP,
  notch, allpass, the legacy ladder, comb + and −, and S&H.
- Waveshapers: soft, hard, asymmetric, sine and digital.
- Both ADSR modes with their shapes; 12 LFOs (7 shapes, deform, envelope, step sequencer).
- Modulation routing from voice and scene sources, macros, pitch bend, the wheel and aftertouch.
- Effects: delay, reverb 1 and 2, phaser, rotary, distortion, EQ, graphic EQ, frequency shifter, conditioner, chorus,
  flanger, ring modulator, waveshaper and MS tool, in 16 slots with their routing.
- Surge's patch format: the `.fxp` and XML loader with its revision migrations, SysEx loading, a 176-patch factory bank.

**Missing so far** (a patch that uses one of these is flagged LIMITED, and the nearest ported thing stands in)
- Oscillators: Twist's wavetable engine (Plaits' waves are not kept: its first engine stands in); String excited by
  scene A (played silent). Alias's "memory" waves read SurgeFM's own
  memory, so they sound different from Surge's. Sine's shapes 9 to 27 and its low and high
  cut; Modern's sub-octave. [docs/OSCILLATORS.md](docs/OSCILLATORS.md) plans them.
- Filters: Surge XT's newer types (the ladders, OB-Xd, K35, Diode, Cutoff Warp, Resonance Warp, Tri-pole and the
  others) play as the nearest classic filter. The newer waveshapers play as soft.
- LFOs: MSEG and Formula play as sines. Tempo-synced LFOs follow the tempo but are not locked to a song position.
- Effects: XT's newest (ensemble, combulator, nimbus, tape, treemonster, spring reverb, bonsai, floaty delay,
  airwindows, neuron, resonator, chow, exciter, convolution) are kept in the patch but not played.
- Modulation: MPE and note expressions. Unison above 4 voices plays as 4.
- Tuning files (`.scl`, `.kbm`) and MTS-ESP.

**What the FM-1 cannot do** (its hardware, not porting work)
- **Audio input:** it has none. Audio In oscillators, the vocoder, and a ring modulator on the input are refused.
- **CPU:** two 360 MHz cores, where Surge runs on a desktop CPU. So the oscillators and effects run at 44.1 kHz
  without Surge's 2× oversampling, which aliases a little more at the top. There are 8 voices (Surge: 64), and
  unison stops at 4 (Surge: 16). Twist's Plaits engines are heavier: fewer voices when a patch plays them.
- **Memory:** 96 KB of RAM and 336 KB of pool, against Surge's gigabytes. Wavetables are shrunk to 1,024 samples, and
  a patch's tables share 128 KB of RAM. Delay lines are 16-bit; the flanger's lines are 8,192 samples (Surge 32,768);
  reverb 2's pre-delay stops at 93 ms (Surge 2 s); the reverbs' decay stops at 8 s (Surge 64 s). String's lines
  are 16-bit and 2,048 samples (Surge: 16,384 floats), down to 21.6 Hz.
- **Flash:** a 568 KB firmware slot holds the code and the 176-patch factory bank, not Surge's 600-plus patches and
  its full wavetable library. 60 user slots, 8 user wavetables, and one sent bank of up to 116 KB.
- **The screen and controls:** a 240×240 display and 7 encoders, so there is no MSEG or Formula editor and no
  wavetable editor.

## Build

See [CLAUDE.md](CLAUDE.md). For the plan, and why Surge can't simply be recompiled for the FM-1, see [PLAN.md](PLAN.md).

## Licence

GPL-3.0-or-later (see `LICENSE`), because the DSP is derived from Surge XT (© the Surge Synth Team; © 2004-2018
Claes Johanson, Vember Audio). The factory bank (`app/res/factory.bin`) is converted from Surge XT's factory patches,
by their authors, distributed with Surge XT under the same licence. SurgeFM builds on fm1-base (Charles Vestal) and
felucca-bsp (Hügelton Instruments), both MPL-2.0. M-VAVE and FM-1 are trademarks of their owners, and this project is
not affiliated with M-VAVE or the Surge Synth Team.
