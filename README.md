# SurgeFM

**[Surge XT](https://github.com/surge-synthesizer/surge)'s synth engine, ported to C for the M-VAVE FM-1, playing
Surge patches.** Two scenes, three oscillators a voice, Surge's filters, waveshapers, envelopes, LFOs and modulation
routing, 8 voices. Surge's delay, reverb 1, phaser, distortion, EQ, conditioner and chorus effects. It carries 256 of Surge's factory
patches, keeps 60 of your own, loads any Surge `.fxp` sent from a computer, and takes a factory bank of your choosing
from the web librarian.

**The effects, the modulation editing and the sent bank are not tried on an FM-1 yet.** Back up first, and install `app/build/surgefm.fwsc` with M-Flasher at your own risk.

## The panel

[`MANUAL.md`](MANUAL.md) is a short guide to using it.

| Button | Page | Press again |
| --- | --- | --- |
| HOME | PATCH browser: one category of the 256 factory patches, or the 60 user slots | factory or user patches |
| SEL | OSC: type, octave, pitch, and the type's own controls | the next oscillator (1, 2, 3) |
| EDIT | MIXER: levels, mutes, routes, ring modulation, noise, pre-filter gain | |
| FX | FILTER 1 or 2, and the filter block: configuration, feedback, balance, low cut, waveshaper | the other filter |
| ENV | AMP EG, FILTER EG | the other envelope |
| LFO | LFO 1-6 (per voice), S-LFO 1-6 (per scene) | the next LFO |
| GLO | SCENE / GLOBAL: play mode, portamento, volume, pan, width, FM routing, bend, scene mode, split, poly limit | |
| ARP | ARPEGGIATOR: on, mode, rate, octaves, gate, latch, tempo, clock (internal or MIDI) | FX: Surge's 16 effect slots as its grid (A and B inserts, sends, globals); the slot's type, send and return, then its 12 parameters (ARP again: back) |
| SEQ | MOD ROUTINGS: every modulation of the scene, K1 its depth, K2 mute, K4 right removes it | |
| REC | Modulation editing on or off (below) | |
| SAVE | Save to a user slot: PRESET picks it, SAVE saves, any other button leaves | |
| PLAY | Scene A (green) or B (red): the scene edited, and the one that plays in Single mode | |

- **PRESET** turns to the next patch of the category on any page. On the browser, **ALGO** picks the category (the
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
column, and double-click one to hear it on the FM-1. On the right is the FM-1's factory bank: select library patches
and bank slots and **Replace selected slots**, or **Add to bank**, reorder, remove, and **Send bank to FM-1**. The FM-1
keeps the sent bank in place of the built-in one (up to 320 patches, or as many as fit in 116 KB); **Restore built-in
bank** brings that one back. User slots are not touched. Serve the `web` folder (for example
`python3 -m http.server --directory web`) and open it in Chrome or Edge, with the FM-1 on USB.

[`web/loader.html`](web/loader.html) sends one `.fxp`, and can keep it in a user slot. For any SysEx tool:
`host/fxp2syx.py PATCH.fxp OUT.syx --slot 3`, or `host/fxp2syx.py --bank OUT.syx A.fxp B.fxp ...` for a bank.

## What the FM-1 plays differently

- **Effects:** delay, reverb 1 and 2, phaser, rotary, distortion, EQ, graphic EQ, frequency shifter, conditioner,
  chorus, flanger, ring modulator, waveshaper and MS tool play (without Surge's oversampling, delay lines at 16 bits,
  ring modulator unison up to 4); Surge XT's other newer effects are kept in a patch, not played (marked * on the FX
  page, and skipped when choosing a type).
- **Wavetables** play, with their morph, skews, saturation, formant and unison (4 voices at most). Every table is
  shrunk to 1024 samples at most (frames to 256 samples, then to 8 frames, then 128 samples, then fewer frames):
  152 of the built-in bank's 256 patches have one. A patch saved to a user slot with a table no bank has keeps it in
  the user wavetable store (8 tables in flash); when that is full, a page lists them with the user patches that play
  each, and SAVE deletes the one chosen to keep the new one. The store is not in the USB backup.
- **Window, String, Twist and Alias** oscillators play as Classic.
- **No audio input:** the FM-1 has none, so a patch that needs one (an Audio In oscillator that is heard, a vocoder, the
  ring modulator on the input) is refused when it is sent, left out of the factory bank, and Audio In is not offered.
- **The arpeggiator** is SurgeFM's own (Surge has none): it is kept with the FM-1's settings, not in a patch.
- Unison is capped at 4 voices an oscillator; Surge's newer filters (ladders, OB-Xd, K35, warps, cascades) play as the
  nearest classic one; MSEG and Formula LFOs play as sines; tempo sync assumes 120 BPM.
- The oscillators run at 44.1 kHz without Surge's 2× oversampling, so the top octaves alias a little more.

## Build

See [CLAUDE.md](CLAUDE.md). For the plan, and why Surge can't simply be recompiled for the FM-1, see [PLAN.md](PLAN.md).

## Licence

GPL-3.0-or-later (see `LICENSE`), because the DSP is derived from Surge XT (© the Surge Synth Team; © 2004-2018
Claes Johanson, Vember Audio). The factory bank (`app/res/factory.bin`) is converted from Surge XT's factory patches,
by their authors, distributed with Surge XT under the same licence. SurgeFM builds on fm1-base (Charles Vestal) and
felucca-bsp (Hügelton Instruments), both MPL-2.0. M-VAVE and FM-1 are trademarks of their owners, and this project is
not affiliated with M-VAVE or the Surge Synth Team.
