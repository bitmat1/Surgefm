# SurgeFM

**Parts of [Surge XT](https://github.com/surge-synthesizer/surge)'s sound engine, ported to C for the M-VAVE FM-1.**
An early proof (S0): 8 voices of Surge's Modern oscillator, a state-variable filter and two envelopes.

| Button | Page | K1 · K2 · K3 · K4 |
| --- | --- | --- |
| SEL | OSC MODERN | SAW · PULSE · TRI · WIDTH |
| FX | FILTER | CUTOFF · RESO · TYPE (LP/BP/HP/NOTCH) · F.ENV |
| ENV | AMP ENV, press again: FILTER ENV | ATTACK · DECAY · SUSTAIN · RELEASE |
| GLO | GLOBAL | SYNC · DRIVE · KEYTRK · VEL |

SELECT steps through the pages. OCT− and OCT+ move the keys by an octave, and HOME stops every note. MIDI notes come in on any channel.

**Not tried on an FM-1 yet.** Back up first, and install `app/build/surgefm.fwsc` with M-Flasher at your own risk.

Build: see [CLAUDE.md](CLAUDE.md). For the plan, and why Surge can't simply be recompiled for the FM-1, see [PLAN.md](PLAN.md).

## Licence

GPL-3.0-or-later (see `LICENSE`), because the DSP is derived from Surge XT (© the Surge Synth Team; © 2004-2018
Claes Johanson, Vember Audio). It builds on fm1-base (Charles Vestal) and felucca-bsp (Hügelton Instruments), both
MPL-2.0. M-VAVE and FM-1 are trademarks of their owners, and this project is not affiliated with M-VAVE or the Surge
Synth Team.
