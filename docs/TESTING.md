# Testing SurgeFM against Surge, automatically

Built (phase 1 of [NEXT.md](NEXT.md)); not yet tried with an FM-1 connected. This covers:
- comparing one preset with Surge's, on request;
- installing a build;
- reading what went wrong;
- a debug page with a "Compare preset with original" button.

## What is already there

**fm1-base's tools, which talk to the FM-1 over USB-MIDI**

| Tool | What it does |
| --- | --- |
| `../FractalScope/base/tools/fm1_install.py PACKAGE.fwsc --yes` | Installs a build over USB-MIDI. It is the same update as M-Flasher and fm1-base's web installer; only the changed 4 KB sectors are written, and it checks the installed build afterwards. Exit code 0 means done. |
| `fm1_remote.py tap SAVE turn PRESET 1 key 0 down wait 500 screen` | Presses buttons, turns encoders and plays keys. `screen` prints what is on the screen, as words, through the screen reader, which is built into SurgeFM. |
| `fm1_remote.py log --elf app/build/surgefm.elf` | The last crash, its registers and the stacks' room. `crashes` lists the history, with function names when given the ELF. `stats` reads the debug stats. |
| `fm1_mirror.py` | Mirrors the screen. It is not built into SurgeFM now. |

**SurgeFM's own pieces**
- `host/fxp2syx.py` turns a `.fxp` into SysEx, and the FM-1 answers each transfer with a status (7: needs an audio input).
- The FM-1 is a USB audio device (`USB audio out` is built in), so the Mac can record its output directly, without
  a cable or Ableton.
- The host engine (`host/engine_test.c`) is the FM-1's own DSP code, run on the Mac.

**Surge's pieces**
- `surgepy`: Surge's Python bindings (`src/surge-python`) have `createSurge(44100)`, `loadPatch(path)`, `playNote`,
  `releaseNote`, `process` and `getOutput`. They render Surge offline, deterministically, and faster than real time.
- Surge XT's OSC input: `/patch/load <path>` loads a patch in a running Surge XT (standalone or plugin).

## 1. Comparing one preset with Surge's, on request

There is no automatic run through every preset. When asked ("compare Pianobass"), Claude compares that one preset
and says, part by part, whether it sounds like Surge's: the filter's sweep and resonance, the brightness, the
envelope, the level and the pitch.

**The skill:** `.claude/skills/compare-preset/SKILL.md`, a project skill that tells the assistant:
1. find the preset's `.fxp` by name: the factory folder, the third-party folders, or a file given;
2. render it in Surge (`host/compare/render_surge.py PATCH.fxp`, with `surgepy`);
3. render it with the FM-1's own code on the Mac (`engine_test --wav OUT --phrase PATCH.fxp`);
4. when the FM-1 is connected, also record it there (`host/compare/fm1_capture.py PATCH.fxp`: SysEx, the phrase over
   USB-MIDI, the FM-1's USB audio);
5. run `host/compare/compare.py A.wav B.wav [C.wav]`, which prints the measures below as text and writes one picture
   with the spectrograms side by side;
6. read the numbers and the picture, and report in a few lines: what matches, what differs, where in the phrase, and
   the likely cause (a LIMITED flag, a filter type standing in, a missing oscillator).

**The test phrase:**
- C3 held 2 s, then a 2 s release;
- a C-E-G chord held 2 s;
- C5 at velocity 40, held 1 s;
- a run of eight notes.

**The measures, for each part of the phrase:**
- level difference in dB;
- loudness envelope correlation;
- log-mel spectrogram distance;
- spectral centroid, for brightness;
- **filter response**: the ratio of the two spectra, smoothed, which shows a cutoff or resonance that sits in a
  different place;
- pitch in cents;
- energy above 16 kHz, for aliasing;
- clicks.

The preset is rendered twice in Surge, so random parts (noise, random LFOs, drift) are not mistaken for differences.

**Running it:** `host/compare/compare_preset.sh NAME` does every step (the FM-1's only when it is connected) and puts
Surge's render in `web/renders/` for the debug page. Its Python is `build/cmpenv`:
`python3 -m venv build/cmpenv && build/cmpenv/bin/pip install numpy matplotlib mido python-rtmidi sounddevice`.

**Building `surgepy`:** a clone of Surge in `build/surge` with its submodules but JUCE's, then
`cmake -S build/surge -B build/surge-build -DCMAKE_BUILD_TYPE=Release -DSURGE_BUILD_PYTHON_BINDINGS=ON
-DSURGE_SKIP_JUCE_FOR_RACK=ON -DSURGE_BUILD_TESTRUNNER=OFF -DSURGE_BUILD_XT=OFF -DSURGE_BUILD_FX=OFF
-DSURGE_BUILD_CLAP=OFF && cmake --build build/surge-build --target surgepy` (about 10 minutes); `render_surge.py` finds
it there. It must match build/cmpenv's Python (3.12 here). If that fails, the Surge XT plugin in Ableton (AbletonMCP: load the
patch, record the track) or the standalone with `/patch/load` over OSC takes its place.

**Many presets at once, as numbers:** `host/compare/compare_all.py` renders every factory patch and test preset with a
build of `host/engine_test.c` and scores it against Surge (about a minute and a half, once Surge's renders are kept in
`build/compare/bank`). Before changing the engine, build `engine_test`; build it again after, then:

```sh
build/cmpenv/bin/python host/compare/compare_all.py run build/engine_test_old old.tsv
build/cmpenv/bin/python host/compare/compare_all.py run build/engine_test new.tsv
build/cmpenv/bin/python host/compare/compare_all.py diff old.tsv new.tsv
```

A score is |level dB| + the log-mel distance beyond Surge's own spread, averaged over the phrase's parts. December 2026: median
2.53, mean 4.18 ([REVIEW-2026-12.md](REVIEW-2026-12.md)).

## 2. Installing a build automatically

`fm1_install.py app/build/surgefm.fwsc --yes` replaces M-Flasher.
- A `make deploy` (or `./build.sh --install`) would run it after a device build.
- When it ends, it waits for the FM-1 to answer HELLO, so a test run can follow straight after.
- An install that is cut off resumes where it stopped.
- If the FM-1 falls into safe mode after two failed starts, the same tool still installs.

## 3. Debugging

**Builds for development** (in `app/fm1.toml`):
- `crash_history = true` keeps the last 8 crashes in flash across power-offs, each with its address and the
  stacks' room.
- `debug_stats = true` writes a snapshot every 5 minutes: render time, late blocks, the longest interrupt, the second
  core's state, and 7 bytes of the app's own.

The 7 bytes of the app's own (`APP_STATS`) could hold: CPU % on each core, voices, voices shed, patch number and
LIMITED flags.

**A log channel** (`APP_LOG`, `F0 7D 4C 47 F7`: lines of up to 40 characters, read on request; SurgeFM's own SysEx
`0A` gives the lines after a sequence number without clearing the platform's maxima, `0B` the live CPU and voices, `0C
"CRASH"` a deliberate crash: app.c "debugging"). SurgeFM writes:
- each patch load: the patch, its LIMITED flags, its tables and arena use, how long the load took, and whether the
  render parked;
- each overload: the render's time, voices, and voices shed;
- the second core: running, given up and why (`plat_cpu2_gave_up`), and its deepest stack;
- each SysEx transfer and its status;
- the user wavetable store: writes, deletes, full.

**Crash addresses as names.** The build writes `web/symbols.json`, the function addresses from `nm` (as done by hand
for 01C05648, which was `osc_run`). The web page and `fm1_remote.py --elf` then show `osc_run +0x281e` instead of a
number.

## 4. A debug page in the web tools

The page is `web/debug.html`, linked from the librarian and the loader. It shares their Web MIDI connection, with
SysEx on.

**Live**
- It reads the log every 500 ms and prints the lines with times; the list can be filtered and saved as text.
- A CPU and voices chart, from `stats`.
- The screen as text (the screen reader's `screen`), refreshed after every action.

**Crashes**
- It reads the crash history (`F0 7D 4C 48 F7`) and names each address from `symbols.json`.
- It offers "Copy report" with the build's id.

**Control**
- Buttons, encoders and keys as on-screen controls, sending fm1-base's remote frames, so a fault can be shown and
  repeated from the computer.

**Compare preset with original** (a button)
- For the preset playing: it plays the test phrase over Web MIDI, records the FM-1's USB audio (`getUserMedia`, the
  FM-1 chosen as the input), and saves a WAV.
- It loads Surge's render of the same preset, made by `render_surge.py` and kept beside the page's files, and plays
  the two one after the other.
- It shows both spectrograms and the measures from section 1.

## Order of work

See [NEXT.md](NEXT.md), phase 1.
