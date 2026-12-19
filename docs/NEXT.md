# The next three phases

Written for the next assistant session. Read [CLAUDE.md](../CLAUDE.md) and [PLAN.md](../PLAN.md) first, then
[TESTING.md](TESTING.md) and [OSCILLATORS.md](OSCILLATORS.md).

## Start here: where the last session stopped (2026-12-18)

- **Phase 3 is written.** Alias, Window and String are heard on the FM-1 and sound great (the owner). Twist (commit
  0c671e4) is built and checked on the Mac only; the owner tries it on the FM-1 next. Do not install or play the FM-1
  without asking (it is loud).
- **Twist's first FM-1 test, what to ask for:** the OSC page, each engine (labels change with the engine); the LPG
  on the drum and string engines (11-15); chords, reading the debug log's "twist avg N max M" (tenths of a %) and
  "osc type 10", and any "xrun"; a third-party Twist patch sent from the librarian.
- **Likely work after that test:**
  - Set Twist's cost in `sfm_voice_guess` (`sfm.c`, now 6144, a guess) from the measured "osc type 10".
  - If a note's start overloads (as String's first did: "twist max" well above "avg"), spread `tw_start`'s throwaway
    (`TW_CAP` 192 samples now, `sfm_tw_voice.c`) over blocks, or lower it.
  - If the engines are too heavy: the hot loops are flash code; RAM code has only 684 B left, so speed comes from the
    C (fewer calls, blocks of 4 where Surge allows) rather than from moving code to RAM.
- **Flash is the tight resource:** 7.3 KB free. Twist was paid for by a 176-patch built-in bank, tables at 256 samples
  (`CLAUDE.md`, the mkbank line; the host tests expect 176 and 82 tables). The other way out, a bigger app slot
  (fm1-base `app_end` in `fm1.toml`, README "A bigger app slot"), is untried with M-Flasher: ask the owner before using
  it. Twist's wavetable engine (engine 5) needs Plaits' 100 KB of waves and stays LIMITED.
- **Also not yet tried on the FM-1 from the librarian page itself:** sending a full bank (it stops when full and
  keeps what fits), "Get bank list from FM-1" and "Receive presets" (the SysEx under them was tried from a script).
- **Phase 4's first build** (2026-12-18, host simulator only, not yet on the FM-1): the owner's six picks
  (`docs/UI_RESEARCH.md`, its end): the Perform page at power-on, HOME's categories (ALL, FAVOURITES, the factory's,
  USER), the value overlay, help cards (a button held, then OCT- or OCT+), knob speed, favourites; FX the effects, EDIT the mixer then the filters. To try on the FM-1: the macros on
  a patch with named ones (Bell Pad, Ooh, Eyan, Flute 2), SELECT for 5-8, the knob speed on cutoff, holding buttons,
  SAVE twice.
- **Phase 4's second build** (2026-12-18, host simulator only): FX the effects then filters 1, 2; GLO the mixer then
  global; EDIT the routings page (K1/SELECT row, K2 target, K3 source, K4 depth; EDIT held adds or removes); SEQ the
  step sequencer page (ALGO the LFO; SEQ held makes it one). The librarian's bank starts empty and takes only what fits
  the sent bank (`web/patch_sizes.js`), exports .fxp files, and double-click plays again; `web/index.html` is new.
  **Flash: 672 B free** — the next UI feature needs room first (a bigger app slot, or fewer built-in patches).
- **Phase 4's third build** (2026-12-18, host simulator only): SEQ a note sequencer (keys enter notes; K2 REST,
  ACCENT, SUSTAIN, NOTE; K3 length, K4 rate; PLAY starts and stops it); SEL held switches scene A/B; Surge's LFO step
  editor is the LFO page's fifth row; Perform shows the name and targets in orange, the creator and the voices;
  Global's PITCH is POLY LIMIT in poly mode. The creator is stored (record 12), so the built-in bank is 168 patches
  (2.5 KB flash free).
- **The 64-patch built-in bank** (2026-12-18): every factory patch rendered by SurgeFM and by Surge
  (`host/compare/bank_scores.sh`, 616), timed (`host/cost_test.c`), and 64 picked (`bank_pick.py`: the 3 closest
  of each category, 8 cheap 8-voice ones, the closest of the rest; none LIMITED). 41 KB with tables at 512 samples:
  **91.7 KB of flash free**. Not yet heard on the FM-1: ask the owner how they sound and how many voices they get.

- **Phase 6, step 1 measured** (2026-12-18, `fm1_profile.py`): the table is in `PLAN.md` ("where the CPU goes").
  Oscillators are 60-80 % of a voice, the filter block most of the rest, modulation under 1 %; the effects run on the
  first core only. Not yet: a Twist patch. Step 2 is costed in `PLAN.md` (order: A effects on core 2, B leaner Window and FM3, C filters); step 3, the owner picks. (`./build.sh --install`
  stopped after 3 reads while M-Flasher and the librarian had the MIDI port open; with both closed it installs.)
- **Phase 6 built** (2026-12-19; not yet heard by the owner): A the effects on the second core, B Window's and FM2/FM3's
  loops (a sine table for FM), C the filter block's other routings over whole blocks. Pad 6 6 voices to 8, FiltMod 4
  to 8, Quantization Choice 4 to 5 (`PLAN.md`). Window and the filters render the same, bit for bit; FM2/FM3 differ by
  -59 dB. Ask the owner whether FM patches sound the same and how many notes the heavy pads now hold.
- **2026-12-19, installed, not yet tried by the owner:** macro learn (REC on Perform, a macro's knob, then a target's
  knob), the 50-patch bank, Distortion run four times a sample, FM2/FM3 with 4 loops (should sound the same).
- **Phase 7: the small Airwindows** (2026-12-19; installed, not yet heard by the owner): 18 algorithms (`sfm_aw.c`
  from `app/tools/airwin_port.py`), measured on the FM-1 (`PLAN.md`). Ask the owner to try a patch with Airwindows
  (the FX page: ALGORITHM and its parameters). Flash is nearly full (6.4 KB): Resonator and Treemonster need room.
- **User presets on the browser** (not yet tried on the FM-1): K2 copy, K3 paste, K4 delete, a second turn confirms.

**Where phase 7 stopped (2026-12-19, all committed and pushed; installed on the FM-1, none of it heard by the owner yet):**
- **Ported:** 18 small Airwindows; Resonator, Treemonster, Combulator; Exciter, Neuron, CHOW; Airwindows
  Compresaturator, Pop, ADClip7; the reverbs Galactic, Chamber, Verbity (half rate, int16 lines) and Melt (full rate,
  int16). Each compared with Surge and measured on the FM-1 (`PLAN.md`, phase 7's steps; the costs in `CLAUDE.md`).
- **Next, in order:** BrightAmbience2 (27 patches; up to 480 taps a sample, about 20 at its start values: count what
  Surge's patches use before deciding, perhaps cap the taps), MatrixVerb (19; 16 sines and 8 vibrato reads a sample: half
  rate, a sine table), StarChild (10; up to 171 taps), then Bonsai (8, about 1,000 lines of filters), Tape and Ensemble
  cut down, Nimbus last. Left out: Spring reverb (128 interpolated allpasses a sample, 200 KB), PocketVerbs (3.7 MB),
  BussColors4 (20 KB of code), Convolution.
- **How a cut-down Airwindows reverb is made** (`airwin_port.py` `HALF`): `half_from` (arrays this long or longer go
  int16 at 1/q, halved unless `full`), `edits` (text changes to processReplacing: delay lengths halved, each per-sample
  pole p squared, the algorithm's own dry mix taken out with `DRY`), `wet` (its mix parameter) and `mix` (how
  `airwin_run` mixes the dry: 0 Galactic's crossfade, 1 "both at full volume"). Check the arena: with a patch's
  wavetables (up to 128 KB) the 110-180 KB algorithms may not fit, and the slot is then off.
- **Flash: 12.6 KB left.** The next effects need room: more cold code minsize (`app/tools/size_fns.py`), or fewer
  built-in patches.
- **The owner's backlog to try on the FM-1:** every effect above on the FX page; macro learn; the user preset copy,
  paste and delete; FM patches after phase 6.

**Rules for every phase**
- Every device check must say `ok`, and the host tests must pass.
- Never say something works on the FM-1 until the owner says so.
- Commit only when asked.
- The owner has a limited token budget: keep messages short and work efficiently.

## Phase 1: debugging, installing, and comparing a preset

**Goal:** the assistant can install a build, read what went wrong, and say whether a preset sounds like Surge's.

**State (2026-12-17):** all of it is written; the device build's checks say `ok` and the host tests pass. "compare
Pianobass" gives its report from the Mac's renders. Not yet done with an FM-1 connected: the install from the command
line, the test crash's name on the debug page, the FM-1's own recording, and the owner trying the debug page.

1. **Install:** add `./build.sh --install`, which runs fm1-base's `../FractalScope/base/tools/fm1_install.py
   app/build/surgefm.fwsc --yes` after a device build and then waits for the FM-1 to answer HELLO.
2. **Crash and stats records:** in `app/fm1.toml`, set `crash_history = true` and `debug_stats = true`.
   - `APP_STATS` fills the app's 7 bytes: CPU % on each core, voices, voices shed, the patch, its LIMITED flags.
   - The build writes `web/symbols.json` (function addresses from `nm` on `app/build/surgefm.elf`), so a crash
     address is shown as `function +offset`.
3. **Log:** `APP_LOG` (fm1-base `F0 7D 4C 47 F7`). SurgeFM keeps a small ring of recent lines (40 characters each) and
   gives them on request:
   - patch loads (name, flags, tables, arena use, time, parked or not);
   - overloads (render time, voices shed);
   - the second core's state (`plat_cpu2_gave_up`, its deepest stack);
   - SysEx transfers and their status;
   - the user wavetable store's writes, deletes and full.
4. **Comparison tools:** `host/compare/`.
   - `render_surge.py PATCH.fxp`: Surge through `surgepy`. Build it from Surge's repo, with the Ableton plugin or the
     standalone over OSC as the fallback.
   - `engine_test --wav OUT --phrase PATCH.fxp`: the FM-1's own code on the Mac.
   - `fm1_capture.py PATCH.fxp`: sends the patch over SysEx, plays the phrase over USB-MIDI, and records the FM-1's
     USB audio.
   - `compare.py`: the measures in TESTING.md section 1, printed as text, and one picture of the spectrograms side by
     side.
5. **The skill:** `.claude/skills/compare-preset/SKILL.md`. On "compare PRESET", compare that one preset (never the
   whole bank) and report in a few lines what matches and what differs, the filter above all, and the likely cause.
6. **Debug page:** `web/debug.html`, linked from the librarian and the loader. It shows:
   - the live log;
   - the CPU and voices chart;
   - the screen as text;
   - crashes with function names;
   - on-screen controls;
   - a **"Compare preset with original"** button: it records the FM-1 playing the phrase, plays it after Surge's
     render, and shows both spectrograms and the measures.
7. **Done when:**
   - the FM-1 installs from the command line;
   - a deliberate test crash shows its function's name on the debug page;
   - "compare Pianobass" gives a short report;
   - the owner has tried the debug page.

## Phase 2: less memory and CPU, with the owner listening

**Goal:** make room for the new oscillators. Each step is a separate build that the owner can listen to, and each
step can be undone.

1. **Done (PLAN.md S2):** **Measure first:** read the CPU on the FM-1 with phase 1's stats, on a heavy patch with 8 voices held, Classic
   with 4 unison voices, a wavetable patch, and reverb 2. Write the numbers into PLAN.md.
2. **Done, heard by the owner:** **Factory wavetables at 512 samples** (everything, SysEx and sent banks too, each named by its 1,024-sample CRC):
   `build/mkbank --wt-first --skip Templates,MPE --wt-max 512 ...` frees 78 KB of flash and keeps all 145 wavetable
   patches. The owner compares a few wavetable presets with phase 1's tool. The user store and SysEx tables can stay
   at 1,024.
3. **Done (25.5 to 21.6 KB, CPU the same), heard by the owner:** **RAM code:** move each oscillator's per-block setup out of `.c1_text` (behind `SFM_FAR`), keeping only the
   sample loops, and stop inlining helpers called once a block. Aim to free 3 to 5 KB. Check the CPU again.
   **Also done (PLAN.md S2):** reverb 1 at half the rate (32 to 19 % of a block, its rooms at full size), both
   reverbs to 64 s, the voices the CPU allows (`vc_learn`: no more underruns on chords), one voice per key. The debug
   log names each effect's cost, the voice limit and any underrun.
4. **Done (PLAN.md S2):** **RAM:** ~~move UI-only buffers to the pool~~ (the pool has no room to spare: each byte there
   comes out of the reverbs' arena). The oscillators' own state is a union in `sfm_osc_t` (1.3 KB): the new
   oscillators' small state goes there, their lines and buffers in the arena.
5. **Done, already so:** **Arena:** the tables at its start (`sfm_poll`), then the voices' lines (`fx_layout`'s first
   take, the comb filters' today), then the effects. String's lines and Twist's buffers join the comb filters' take.
6. **Done when:** the free space is written down, the CPU is no higher than before, and the owner says the sound is
   still good.
7. **Next: the voice around its oscillators** (PLAN.md S2, "Where a voice's time goes"): 9 to 16 % of a block a
   voice, against 3 % an oscillator. Measure each part with the debug log's "voice ..." lines; candidates: the
   modulation (each voice copies the scene's whole parameter set every block), the mixer's per-sample level ramps, the
   filter block's gain and pan ramps. Each change bit for bit the same, or heard by the owner.

## Phase 3: the missing oscillators, one at a time

Each oscillator is a separate build and test, in this order. Port from Surge's source, naming the file in the code.
For each one:
- compare 3 to 5 presets that use it (phase 1's skill), and report;
- measure the CPU on the FM-1;
- remove its LIMITED flag and add it to the factory bank's choice.

1. **Alias:** done on the host and the FM-1 (2.3-3.3 % a voice): 8 test presets (`osc_alias_*`) within 0.5 dB of
   Surge, the waves within about 2 dB of log-mel but Sine's aliasing (1x). Its "memory" waves read SurgeFM's own
   state. Heard by the owner (2026-12-18): sounds great.
2. **Window:** done (2026-12-17): Surge's 8-tap sinc kept, its window table in flash; about 6 % of a block per unison
   voice on the FM-1. Its patches are in the rebuilt factory bank. Heard by the owner (2026-12-18): sounds great.
3. **String:** done on the host (2026-12-17): int16 lines of 2,048 samples from the arena at 1x, Surge's 12-tap sinc
   at 2x resampled to 1x as its interpolator (PLAN.md S2's table). 8 test presets (`osc_string_*`) within Surge's own
   spread; Harp, Clavichord, Koto close; host simulator test `11_string`. Its RAM code is 2.0 KB (31.9 of 32 KB
   used). On the FM-1: about 10 % of a block per String oscillator a voice (its note start spread over blocks: 8
   voices of the test preset at 60 %); heard by the owner (2026-12-18): sounds great.
   The factory bank is unchanged: Surge's factory patches have one String patch (07 The Prelude, LIMITED by its
   LFOs); the 131 others are third-party (the librarian can send them).
4. **Twist** (2026-12-18, not yet tried on the FM-1): Plaits in C, all from flash (PLAN.md S2's table). Every engine
   matches Plaits' C++ sample for sample (`host/twist/build.sh`, `build/twist_test`); 19 test presets
   (`osc_twist_*`) close to Surge's. Its wavetable engine is not played (Plaits' 100 KB of waves: no room), the
   first stands in, LIMITED. Its flash: 84 KB (code 46, tables 37), paid for by a smaller built-in bank (176
   patches, tables at 256 samples: the sent bank keeps 512). The debug log's "twist avg N max M" (tenths of a %):
   an oscillator's block, and its longest (a note's start). The voice limit's first guess: 6144 (about 20 %).

**Done when** each oscillator has passed its comparisons and the owner has heard it. Its row in PLAN.md and in the
README's "missing" list then moves to "ported".

## Phase 4: an easier interface, learned from other FM-1 firmwares

**Goal:** make SurgeFM easier to operate and to read on the FM-1's screen, keys and knobs, using what other FM-1
firmwares already do well.

1. **Research:** find the 20 most used FM-1 firmwares (GitHub, the M-VAVE community, fm1-base's and felucca-bsp's
   forks and links) and read each one's README and manual on its GitHub page. For each, note how it:
   - lays out a page: what is shown at once, text size, contrast and colour, meters and graphs;
   - moves between pages and parameters: buttons, shift layers, held keys, menus, the knobs' acceleration;
   - edits a value: fine and coarse steps, defaults, undo, showing the value while it changes;
   - picks and saves presets: browsing, favourites, categories, naming;
   - uses the LEDs and keys as feedback (what lights up, what blinks).
2. **Write it down** in `docs/UI_RESEARCH.md`: a table of the firmwares and what each does, then the methods worth
   taking, ranked by how much they would help SurgeFM and what they cost (flash, RAM, CPU, screen time).
3. **Propose** the changes to the owner before building any: each with a sketch of the screen (the host
   simulator's screenshots) and what it replaces.
4. **Build** the ones the owner picks, one build each, checked in the host simulator (`host/tests/*.txt`) and then
   on the FM-1 by the owner.

**Done when** the owner has the research, has picked the changes, and finds the new interface easier on the FM-1.

**State (2026-12-18):** research done, six changes picked and built, then the owner's button map (see "Start here");
not yet tried on the FM-1.

**Owner's notes for phase 4 (2026-12-17):**
- A performance page: the four knobs play the macros (Surge's eight; none is on a page yet), each
  knob showing its macro's name and where it goes (its targets). The current preset's name in a larger font.
- HOME: the preset selection page, with the user presets as one more category beside the factory ones; HOME again goes
  to the performance page.

**Owner's note on wavetable IDs (2026-12-17):** no user preset needs keeping, so drop the 1,024-sample CRC: name each
table by the CRC of its own 512-sample form (`SFM_WT_ID0`, `wt_end` in `sfm_fxp.c`, the bank's "SFW1" index, the
user store's "SFT2" record, `wt_in`/`uwt_find`), rebuild the factory bank, and erase the user store and user slots
once (their old IDs no longer match).

## Phase 5: room for the effects not yet played

Surge's effects SurgeFM doesn't play yet (`sfm_fx_played` lists those it does): find what each would cost before
porting any.
1. List them with how many factory and third-party patches use each (and whether the patch is LIMITED by it alone).
2. For each, from Surge's source: its state and buffers (RAM, pool or the arena, at 44.1 kHz and 16-bit lines where
   Surge's are float), its RAM code, and its work per sample (an estimate from its loops, checked on the FM-1 for the
   closest effect already played, e.g. the delay for a new delay-based one).
3. Against what is free (`PLAN.md`: RAM, pool, RAM code, the arena after reverbs, the CPU left with 8 voices on a
   typical patch), say which fit as they are, which fit cut down (fewer stages, half rate, 16-bit lines), and which
   don't.
4. Write the table into `PLAN.md` and propose an order to the owner; port only the ones the owner picks, each a
   separate build measured on the FM-1 as in phase 3.

## Phase 6: a leaner engine, for more voices and more effects at once

**Goal (the owner, 2026-12-18):** find how much more SurgeFM could play at once (voices, effects) by making the
engine leaner, including radical options, measure each, and let the owner pick. Nothing is cut before the owner has
the numbers.

1. **Measure where the time goes first,** on the FM-1, with what the debug log already names (`sfm_voice_part`,
   `sfm_osc_ticks`, `sfm_fx_ticks`, `host/compare/fm1_trace.py`): a typical patch of each kind (a pad, a bass, a
   wavetable lead, a Twist patch) at 1, 4 and 8 voices, both cores. Split a voice's cost into its parts (modulation,
   envelopes and LFOs, oscillators, filter block, mixer) and a block's into voices, scenes and effects. Write the
   table into `PLAN.md`; every option below is judged against it.
2. **Options to cost** (for each: CPU and RAM won, flash, what Surge patches would lose, how much work):
   - **One scene only (drop B).** Half the scene state, one filter block per voice in Dual/Split modes; no Split,
     Dual, Channel Split. Count the factory and third-party patches that use B (and whether they still sound right
     with A alone). Most patches don't use B, so the win is mostly RAM and code, not CPU: measure it.
   - **A monosynth (or a mono mode).** One voice, the arena and the CPU freed for heavier oscillators (more unison)
     and more effects; Surge's mono modes already exist (`sfm_voice_cap` would be 1). Could be a per-patch choice
     rather than the whole firmware.
   - **Leaner core code:** per-block instead of per-sample work where Surge allows (modulation, envelopes and LFOs at
     block rate, already partly), blocks of 4 samples in the filters and oscillators, fewer calls through `SFM_FAR`,
     fixed-point where float costs (the M33's FPU is single-precision: measure, don't assume), tables for the
     costlier maths (`f_cos_turn`, `pitch_dp_far`).
   - **Fewer modulation slots or a smaller modulation matrix:** only the routings a patch uses evaluated (a compiled
     list at load), not every source each block.
   - **Lower rates:** the effects at half rate as the reverbs already are (chorus, flanger, phaser, delay's
     feedback path), the second scene's or quiet voices at half rate, a 22 kHz mode for pads.
   - **Voice handling:** voices that are silent skipped earlier (envelope below a floor), unison voices sharing a
     filter, a voice's oscillators that are muted or at 0 not run (partly done: `sfm_osc_heard`).
   - **Both cores better used:** the effects on the second core while the first renders voices (they now run on
     the first after the voices), or scenes split between cores.
   - **Memory for effects:** shared delay lines between effects that cannot run together, 16-bit lines where float
     lines remain, the arena laid out per patch (already) with the user told what a patch leaves out.
   - **Radical:** a SurgeFM "Lite" image (one scene, no Twist or String, fewer effects) beside the full one, so the
     owner can pick per use; or dropping Surge's exact compatibility where a cheaper DSP sounds the same to the ear
     (judged with `compare_preset.sh`).
3. **Propose** to the owner: a table of the options, each with its measured or estimated win (voices, effects, CPU
   %) and cost (patches that change, work), and a recommended order.
4. **Build** only the ones picked, each a separate build measured on the FM-1 (voices held at 85 % of a block,
   effects running), with the host tests and `compare_preset.sh` showing what changed in the sound.

**Done when** the owner has the measured table, has picked, and hears more voices or effects on the FM-1.

## Phase 7: the effects not yet ported, those that fit

**Goal (the owner, 2026-12-19):** find which of Surge's effects SurgeFM doesn't play yet could fit and work on the
FM-1, and implement them. Builds on phase 5's costing (its table in `PLAN.md`) and phase 6's freed CPU (the effects on
the second core, `fx_job`).
1. Phase 5's table first, if not yet written: each unported effect (`sfm_fx_played`), how many patches use it
   (Airwindows 1,090, resonator 142, Nimbus 156, combulator 122, ensemble 51, tape 53, treemonster 19, spring
   reverb 31, bonsai 8, ...), its RAM, arena and CPU estimate, against what is free after phase 6.
2. Sort into: fits as it is, fits cut down (half rate, fewer stages, 16-bit lines, fewer Airwindows algorithms), does
   not fit. Propose an order to the owner.
3. Port the picked ones one at a time (Surge's source named, its units kept), each checked by `host/fx_test.c`
   (sound, NaN, level under random settings), `compare_preset.sh` on a patch that uses it, then built and measured on
   the FM-1 (the debug log's "fx slot S type T N%"), and added to `sfm_fx_played`.

**Done when** the owner has picked and hears the new effects on the FM-1.

