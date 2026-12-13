# SurgeFM: a guide for AI assistants and new contributors

SurgeFM is replacement firmware for the **M-VAVE FM-1**. It ports parts of [Surge XT](https://github.com/surge-synthesizer/surge)'s DSP
to C, on [fm1-base](https://github.com/charlesvestal/fm1-base) (which runs on
[felucca-bsp](https://github.com/hugelton/felucca-bsp)). It is **GPL-3.0-or-later**, because it is derived from Surge.

Read [`PLAN.md`](PLAN.md) first. It says why Surge can't simply be recompiled, which Surge part maps to which phase,
and what is still open.

FractalScope (`../FractalScope`, the same owner's FM-1 firmware) is the reference for how an fm1-base app is built:
its `CLAUDE.md` holds the hardware notes and the hard constraints, learned on the device. Borrow its patterns:
presets, banks, the CPU meter, `PLAT_RAM_CODE`, SysEx, the web editor.

## Current state

- **S0 is done.** One scene, 8 voices: Surge's Modern oscillator (DPW saw, pulse, triangle, sync), a Cytomic SVF, amp
  and filter ADSRs, drive. Five pages; keys, octave and MIDI notes in. It builds for the device with every check
  `ok`, and the host tests pass. **It has not been tried on an FM-1 yet.**

## Layout

| Path | What |
| --- | --- |
| `app/app.c`, `app/app.h` | The app: parameters (`PAR`, by enum, ranges in Surge's units), pages, input, drawing. Part of fm1-base's unity build. |
| `app/dsp/sfm.[ch]` | The engine (an `o2` unit): the note ring, voices, the Modern oscillator, the SVF, envelopes, `sfm_render`. Runs in the audio interrupt. |
| `app/dsp/fmath.h` | Freestanding float maths, from FractalScope (MPL-2.0) |
| `app/fm1.toml`, `app/words.tsv` | fm1-base build settings, screen-reader words |
| `host/tests/*.txt` | Scripts for fm1-base's host simulator (screenshots, WAVs) |
| `host/engine_test.c` | The engine alone: pitch and aliasing per note, DPW against a naive saw |

## Build and test

```sh
./build.sh --host && app/build/host/surgefm_host host/tests/1_smoke.txt build/host   # simulator: PNGs + WAVs
cc -O2 -std=c99 -I app/dsp host/engine_test.c app/dsp/sfm.c -lm -o build/engine_test && build/engine_test
./build.sh                       # device: app/build/surgefm.fwsc (Docker must run on macOS)
```

- With no `base/` here, `build.sh` uses `../FractalScope/base` and its toolchain. `FM1_BASE=...` overrides that.
- Every device check must say `ok`. The owner installs `app/build/surgefm.fwsc` with M-Flasher. You can't test on
  hardware: give the owner a short list of what to try, and **never say something works on the FM-1 until they
  confirm it.**

## Hard constraints (from FractalScope's CLAUDE.md, learned on the device)

1. **No 64-bit integer multiplies, no `double`.** Write float literals with `f`. The build checks both.
2. **No libm, malloc or stdio** in device code. Use `fmath.h` and static buffers, with big ones `PLAT_POOL`.
3. **The audio interrupt** (`app_render` → `sfm_render`) must never block, touch flash or draw. The main loop writes
   single floats in `sfm_p`, and notes go through the ring.
4. **Budgets:** RAM 96 KB, pool 336 KB, RAM code 32 KB, one block is 5.8 ms. Measure the CPU on the device (add
   FractalScope's meter) before adding voices or oscillators.
5. **Store objects are numbered in flash:** never renumber them (`app.h`).
6. Keep the device build free of warnings in our code. Every file starts with `/* SPDX-License-Identifier: GPL-3.0-or-later */`.

## Porting from Surge

- Name the Surge source file in the port's comment, and keep Surge's parameter units.
- Turn `double` into `float`. Where float loses precision (DPW differences divided by dp²), note it in `PLAN.md`
  and measure it in `host/engine_test.c`.
- Replace SSE quad-voice code with a per-voice scalar loop.
- Surge's clone is not in this repo. Fetch it read-only into a scratch folder when you need it.
