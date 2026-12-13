# SurgeFM

**[Surge XT](https://github.com/surge-synthesizer/surge)'s synth engine, ported to C for the M-VAVE FM-1, playing
Surge patches.** Two scenes, three oscillators a voice, Surge's filters, waveshapers, envelopes, LFOs and modulation
routing, 8 voices. It carries 424 of Surge's factory patches and loads any Surge `.fxp` sent from a computer.

**Not tried on an FM-1 yet.** Back up first, and install `app/build/surgefm.fwsc` with M-Flasher at your own risk.

## The panel

| Button | Page | Press again |
| --- | --- | --- |
| HOME | PATCH browser: the factory bank, then 16 user slots | |
| SEL | OSC: type, octave, pitch, and the type's own controls | the next oscillator (1, 2, 3) |
| EDIT | MIXER: levels, mutes, routes, ring modulation, noise, pre-filter gain | |
| FX | FILTER 1 or 2, and the filter block: configuration, feedback, balance, low cut, waveshaper | the other filter |
| ENV | AMP EG, FILTER EG | the other envelope |
| LFO | LFO 1-6 (per voice), S-LFO 1-6 (per scene) | the next LFO |
| GLO | SCENE / GLOBAL: play mode, portamento, volume, pan, width, FM routing, bend, scene mode, split, poly limit | |
| SAVE | Save to a user slot: PRESET picks it, SAVE saves, any other button leaves | |
| PLAY | Scene A (green) or B (red): the scene edited, and the one that plays in Single mode | |

- **PRESET** turns to the next patch on any page. On the browser, **ALGO** jumps to the next category.
- **SELECT** chooses which row of four parameters **K1-K4** edit. The footer shows that row as Surge's sliders: the
  value in Surge's units, and a green mark on a modulated parameter.
- **OCT− / OCT+** move the keys. MIDI comes in on any channel: notes, pitch bend, mod wheel, breath, expression,
  sustain, aftertouch.
- The top bar shows the patch, its category, the voices playing and the CPU load. **LTD** means the FM-1 plays something
  in the patch differently from Surge (GLO lists what); a dim **FX** means the patch's effects are not played.

## Loading Surge patches

Open [`web/loader.html`](web/loader.html) in Chrome or Edge with the FM-1 on USB, pick an `.fxp` and, if you want to
keep it, a user slot. Or make a `.syx` file for any SysEx tool: `host/fxp2syx.py PATCH.fxp OUT.syx --slot 3`.

## What the FM-1 plays differently

- **No effects yet** (Surge's FX slots are loaded and kept, not played).
- **Wavetable, Window, String, Twist and Alias** oscillators play as Classic; **Audio In** is silent.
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
