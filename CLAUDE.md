# SurgeFM: a guide for AI assistants and new contributors

SurgeFM is replacement firmware for the **M-VAVE FM-1**. It ports parts of [Surge XT](https://github.com/surge-synthesizer/surge)'s DSP
to C, on [fm1-base](https://github.com/charlesvestal/fm1-base) (which runs on
[felucca-bsp](https://github.com/hugelton/felucca-bsp)). It is **GPL-3.0-or-later**, because it is derived from Surge.

Read [`PLAN.md`](PLAN.md) first. It says why Surge can't simply be recompiled, which Surge part maps to which phase,
and what is still open. Then read [`docs/DEVELOPMENT.md`](docs/DEVELOPMENT.md): the mistakes made so far and how they were fixed.

FractalScope (`../FractalScope`, the same owner's FM-1 firmware) is the reference for how an fm1-base app is built:
its `CLAUDE.md` holds the hardware notes and the hard constraints, learned on the device. Borrow its patterns:
presets, banks, the CPU meter, `PLAT_RAM_CODE`, SysEx, the web editor.

## Current state

- **S1 works on the FM-1** (the owner's word). Since then, not yet tried there: the effects (`sfm_fx.c`), modulation
  editing (REC, SEQ), four-parameter pages, the FX page (ARP), the sent factory bank and `web/librarian.html`.
  Filters whose cutoff is far below 20 Hz were unstable in float (cos near 0): use `cos_turn_lo`, not `f_cos_turn`, for
  a filter's cosine. Old patches store some float parameters as an int holding the float's bits (Surge reads them
  back so, `sfm_fxp.c`), and each effect has Surge's revision fixes (`sfm_patch.c`): without them an old phaser ran
  with a billion stages. A filter type edited under a sounding voice fades it out and in (`xf`, 1.5 ms each way);
  `click_test` checks that (ftype). New notes get only the voices the CPU allows (`app.c` `vc_learn`, `sfm_voice_cap`: the patch's load with no voice and a pair's cost, measured as it plays; 85 % of a block), the oldest taken over with a fade past that. On overload the render still sheds voices, never the last one held (`app_overload`: a block at 100 %, the average over 95 % or 8 slow blocks running, 8 blocks apart). A key played again reuses its voice (`sfm_piano`, Surge's "one voice per key", on by default; Surge's default is a new voice each time); the FM-1's keys hold a release 25 ms (`KEY_HOLD`, a bounce plays on). The debug log shows "xrun" when the audio ran dry. Both reverbs run at half the rate (`rev_run`, `rev2_run`, `hb_down`/`hb_up`; reverb 2 went from 27 % of a block to 15 %); the frequency shifter runs its half-rate filters a block at a time (`hr_block`); the debug log names each effect's cost with no note sounding too; both reverbs decay up to 64 s, their lines rounded with `q16z`. Biquads are designed only when their settings change (`bq_same`). The debug log names each effect's longest block every 3 s while notes sound ("fx slot S type T N%", `sfm_fx_ticks`), each oscillator type's ("osc type", `sfm_osc_ticks`) and a voice's parts, averaged ("voice mod/osc/mix", "voice fset/gain/fblk", `sfm_voice_part`, tenths of a %); `host/compare/fm1_trace.py` plays a chord and prints the load every 50 ms. Phase 6: the log's "blk scn v w fx" and "blk out" (`sfm_block_part`: a block's scenes, first-core voices, wait for the second core, effects, output; tenths of a %), and `host/compare/fm1_profile.py` (patches × 0/1/4/8 keys → `build/compare/profile.tsv`). The voice limit's first guess for a patch: `sfm_voice_guess`. A patch change while
  something sounds fades the output out over 3 blocks before the load and back in (`ld_out`, `ld_in`); notes wait
  for the new patch; `click_test` checks it (load).
- **The Alias oscillator** (phase 3's first, `run_alias` in `sfm_osc.c`): measured on the FM-1, compared with Surge
  (`osc_alias_*` test presets), not yet heard by the owner. Its TX tables are generated (`app/tools/alias_tables.py` →
  `sfm_alias.h`); its additive partials are in the patch (`alias_amp`, stored record 11) and their waves built at load
  in the pool (`alias_build`). The scene low cut now always runs (it takes DC away, as Surge's).
- **The Window oscillator** (phase 3's second, `run_window` in `sfm_osc.c`; tables `app/tools/window_table.c` →
  `sfm_window.h`): measured on the FM-1 (about 6 % of a block per unison voice), compared with Surge (`osc_window_*`),
  not yet heard by the owner. It plays the patch's wavetable like the Wavetable type (`SFM_OSC_TABLE`). In the factory
  bank since 2026-12-17 (11 patches swapped in, 63 moved; every category kept 5 or more). The output is linear to 0.8 (`out_knee`); `engine_test --phrase`
  renders whole blocks.
- **The Twist oscillator** (phase 3's last; not yet tried on the FM-1): Plaits (MIT) in C, all flash code:
  `sfm_tw_osc.c`, `sfm_tw_eng.c`, `sfm_tw_speech.c`, `sfm_tw_voice.c` (Plaits' voice and Surge's wrapper, its resampler),
  tables `app/tools/plaits_tables.py` → `sfm_twist_tab.c` (`--waves` adds Plaits' 192 waves under `TW_WAVES`, which only
  `host/twist` uses: not in the image, so engine 5 plays engine 0, LIMITED). `host/tests/13_twist.txt` sends two test presets and plays them; `host/twist/build.sh` builds `build/twist_test`: every engine against
  Plaits' own C++ (Surge's copy in `build/surge/libs/eurorack`), sample for sample. A voice's Plaits (`tw_state_t`,
  19.5 KB) is in the arena where String's strings are (`str_mem`, either by the voice's scene's type, `osc_mem`); the
  first block starts it (`tw_start`: at most 192 samples of Surge's thrown-away cycles, the envelopes alone the rest).
  The debug log: "twist avg max". The OSC page draws no picture; a new Twist takes Surge's defaults (`ui.c`).
- **The String oscillator** (phase 3's third, `run_string` in `sfm_osc.c`; its interpolator `app/tools/string_table.c` →
  `sfm_string.h`): compared with Surge (`osc_string_*`), not yet tried on the FM-1. Each voice's strings
  (`sfm_str_t`, 8.8 KB an oscillator) are in the arena before the comb lines and the effects (`arena_layout`,
  `str_mem`; strings that move start again); the first block excites them (`str_excite`). Its OSC page draws no
  picture. A new String takes Surge's defaults (`ui.c` `edit`: its deform types pick the sinc and fixed filters).
- **Since the two cores, not yet tried on the FM-1:** eight more effects (rotary, frequency shifter, reverb 2,
  flanger, ring modulator, graphic EQ, waveshaper, MS tool: `sfm_fx.c`, checked on the host only by `host/fx_test.c`), the arpeggiator (`sfm.c` `arp_block`, run at each block's start; its settings `arp_v` in `par.h`, kept in
  the settings object, not the patch; MIDI clock through `sfm_clock`; `host/arp_test.c`) on the ARP button (ARP again: the effects),
  and audio input removed: `sfm_needs_input` refuses such a patch (SysEx status 7) and mkbank leaves it out; the edit
  skips Audio In and the effects not played (`hidden` in `ui.c`).
- **Wavetables (not yet tried on the FM-1):** `sfm_wt.c` (tables as int16 at 1/16384, shrinking, mipmaps, CRC),
  `run_wavetable` in `sfm_osc.c`. A patch names its tables (`sfm_patch_t` `wt`, packed record 10: CRC, size, frames,
  offset in its bank); the banks hold them after their patches with an index ("SFW1", `host/mkbank.c`, `app.c`
  `wt_resolve`); a user patch finds its table by CRC. A patch with tables parks the render (faded out, the arena let
  go) until `sfm_poll` (`app_loop`) has built them at the arena's start (128 KB at most, `SFM_WT_RAM`); the effects
  take the rest. A SysEx transfer with tables parks it too and receives them into the arena (`rx_tables`); a sent
  bank writes each table once. Every table is at most 512 samples (`SFM_WT_MAX0`), named by the CRC of its 1,024-sample form (`SFM_WT_ID0`, `sfm_fxp.c` `wt_end`), so patches saved before still find theirs; tables are found by that name alone (`wt_in`, `uwt_find`), and the user store writes "SFT2" (its samples' own CRC beside the name), still reading "SFT1"; the bank takes turns by category
  (a patch's folder), each category's wavetable patches first (`mkbank --wt-first`). The OSC page draws from a copy
  of the oscillator and its table checked against `sfm_gen` (reading them live while a patch loaded crashed the FM-1). The OSC page of a Wavetable oscillator has a fourth row, TABLE (`WTE`, `ID_WT`, `wt_step` in `ui.c`): it steps
  through `wt_walk`'s list (`app.c`: the playing bank's "SFW1" tables, the built-in bank's, the user store's, each
  once); 150 ms after the knob rests `wt_poll` loads a copy of the patch with that table (other tables found again in
  flash; one only in the arena: "SAVE IT FIRST"). Switching a type to Wavetable with no table picks the first.
  `host/tests/9_wavetable_pick.txt`. A user patch's table that no bank has goes to the user wavetable store (`uwt_*`,
  0xD4000, 8 sectors taken from the sent bank's, which is now 29); a full store opens `PG_WTS` (`keep_tables`). Host tests: `engine_test` (tables on), `host/tests/5_`..`9_`.
- **Two cores and RAM code** (not yet measured on the FM-1): `fm1.toml` turns on the second core (`cpu2`, with
  `cpu2_fallback`); each 32-sample block, `voices_block` hands every other sounding voice to it (`voices_job`) and
  renders the rest, each core with its own scratch (`vwork_t`, in the pool), then runs the note changes
  (`voice_end`) on the first core. The hot path (`voice_dsp`, `osc_run` and its helpers, `filt_tick`, `ws_tick`) is
  `SFM_HOT`: fm1-base's `.c1_text`, in RAM (29.4 of 32 KB; Window and FM2/FM3 are flash code, as fast there; once-a-block maths, such as `pitch_dp_far`, `uni_setup_far`, `db_far`, is flash code called through `SFM_FAR`). It reaches flash code only through `SFM_FAR` (env, LFO,
  `filt_set`), and flash reaches it so too (`PLAT_FAR` in `ui.c`); its helpers are always inline (`F_AI`,
  `F_ALL_INLINE`). A new call from hot code into a flash function fails the link: add `SFM_FAR` or `SFM_HOT`. The top
  bar shows `2C` while the second core runs. The effects run a block behind on the second core (phase 6 option A, `fx_job`; the output is one block later), and the voice limit learns each core's base apart (`vc_learn`). Phase 6 B and C: Window's loop and FM2/FM3's have one copy for each of their cases (`win_grains`, `fm_loop`: the FM-1 pays some 10-20 cycles for each test or float operation in a sample's loop, little for memory), FM's sines from `sfm_sin.h` (`app/tools/sin_table.py`); the filter block's routings without feedback filter whole blocks (`filt_block`). `PLAN.md` has the measured costs. RAM is short (3.6 KB left; the pool 472 B above its 8 KB margin; the arena 254,000 B).
- **S0 is done** (the proof), and **S1 is written**: Surge's voice architecture on `sfm_patch_t`, a model of a Surge
  patch in Surge's own units. Two scenes and their modes; Classic, Modern, Sine, FM2, FM3 and S&H noise oscillators;
  the mixer, ring modulation and noise; the SVF, biquad, ladder, comb and S&H filters in all eight configurations; the
  classic waveshapers; both ADSR modes; 12 LFOs with the step sequencer; modulation routing. A streaming `.fxp`
  loader, a 50-patch factory bank in the image (chosen by hand on 2026-12-19 from `bank_pick.py`'s 64 for a range of sounds: 3-6 a category, four Window patches; `build/compare/bank50.txt`), 60 user slots, SysEx loading and a Surge-styled UI.
  Every device check is `ok`, and the host tests pass on all 627 factory patches. **None of it has been tried on an
  FM-1 yet: the CPU load there is the first unknown.**

- **Debugging and comparing (phase 1 of `docs/NEXT.md`; not yet tried with an FM-1):** `./build.sh --install`
  installs and waits for HELLO; every device build writes `web/symbols.json`. `fm1.toml` has `crash_history` and
  `debug_stats` (`app_stats`: CPU % on each core, voices, shed, patch, LIMITED). `app.c` "debugging": a log ring
  (`dlog_put`: loads, overloads, the second core, SysEx, the user wavetable store) read by `APP_LOG` and SysEx `0A`;
  `0B` live CPU and voices; `0C "CRASH"` a test crash; `0D 1/0` USB audio at full level (recordings) or after MASTER. `web/debug.html` shows them. "compare PRESET": the
  `compare-preset` skill, `host/compare/compare_preset.sh`. `host/compare/fm1_debug.py` reads the log, the live CPU
  and the screen from the command line, and presses buttons. **Tried on the FM-1:** the install, the log, the stats.
- **Flash saves:** `FM1B_ERASE_SLICED` (app.h): one 8-17 ms erase window (the settings saved 3 s after a preset change)
  stopped the LEDs and clicked; a sliced one still stops the LED scan (20 us gaps, fm1-base's FLS_GAP, which the
  checks keep in the BSP). So the patch, octave and scene go to a journal at 0xDE000 (`pj_*`: 8-byte records, erased
  once in 512 changes, when quiet), not the settings; the settings (the arpeggiator) save when nothing sounds. A
  load's long block sheds no voice.
- **Patches back to the computer** (tried on the FM-1 with fm1_debug's port, not yet from the librarian): SysEx 0E
  (a patch's name and category: which 0 the bank playing, 1 the user slots), 0F (that patch as a Surge .fxp: its size),
  10 (its k-th 512 bytes, 7 in 8). The .fxp is written from the packed patch by `sfm_fxw.c` (Surge's save_xml, revision
  31; every flag written out, as Surge reads a missing one differently; integer parameters of oscillators and effects
  by type, `OSC_INTS`, `FX_INTS`, from Surge's own patches; floats in 9 exact digits). `host/fxw_test.c` round-trips
  every repository patch (3,563 pass) and writes `web/wt_index.js` (`--index`: a table's CRC to the patch that has
  it); `host/tests/12_receive.txt` and `.py` check the SysEx. The librarian: "Get bank list from FM-1" (names matched
  to the repository, the bank last sent from there first) and "Receive presets" (into the library and a .zip, the
  original wavetables put back where `WT_INDEX` knows them; SurgeFM keeps only a shrunk copy). Lost on the way: MSEGs,
  formulas, tuning, anything SurgeFM never loaded. The loader now drops an old patch's volume (revision < 17, as Surge)
  and reads `fx_disable` as a number, never a float's bits.
- **Phase 4's interface (not yet tried on the FM-1):** the Perform page at power-on (`PG_PERF`: the name large by
  `big_text`, K1-K4 macros 1-4, SELECT 5-8); HOME the preset list (categories ALL, FAVOURITES, the factory's, USER),
  HOME again Perform; the value overlay while a knob turns (over the top bar and the page title, the page drawing on under it); a button held, then
  OCT- or OCT+: its help card; buttons act when pressed; FX the effects then filters 1, 2 (the slot on PRESET and
  ALGO); GLO the mixer (SELECT a source in a white box; K1 level, K2 mute, clockwise off, K3 solo, K4 route; pre-filter gain and noise colour on GLO's last row) then global; EDIT the routings (`PG_MODS`: K1 or SELECT the row, K2 source, K3 target, K4
  depth; EDIT held 600 ms adds on "+ NEW" or removes the row, `mods_hold`); SEQ the note sequencer (`PG_STEP`,
  `sfm_nseq` and `seq_block` in `sfm.c`: 64 steps (16 shown, all in a strip above) of REST, ACCENT, SUSTAIN (a tie) or NOTE; a key enters the step's
  note; K1/SELECT the step, K2 its type, K3 the length, K4 the rate; the arpeggiator's tempo, clock and gate; kept in
  the settings "SFS5", not the patch; SEQ on its page enters a rest); PLAY starts and stops it; SEL held 600 ms: scene A/B (the page as it was); the
  LFO page's fifth row, when the LFO is a step sequencer: its steps (`lsteps`); ARP the arpeggiator; the knobs' step
  from their speed (`knob_speed`); SAVE again after a save: a favourite. The browser's K2 copies the patch shown (`ui.clip`, its number: copied when pasted), K3 pastes it over a user slot, K4 deletes one, K3 and K4 in USER only (the footer shows K1-K4: PRESET and COPY, in USER also PASTE and DELETE), each on a second turn after a 300 ms pause within 4 s (`list_edit` in `ui.c`; the EDIT page's knobs show the value overlay, `mods_overlay`; `user_put`, `user_paste` in `app.c`; `host/tests/16_user_edit.txt`). Perform: the name and the macros' targets in
  orange, the creator (packed record 12, `author`; a user pair too big for its object drops both,
  `sfm_patch_no_author`) and the voices (`app_voices`). Global: POLY LIMIT in PITCH's place in poly mode.
  `docs/UI_RESEARCH.md`, `host/tests/14_perform.txt`, `15_mods_step.txt`. Flash: 91.7 KB left in the 568 KB slot
  (the built-in bank is now 50 patches).
- **Airwindows (phase 7; not yet heard by the owner):** 18 of Surge's algorithms in float, generated by
  `app/tools/airwin_port.py` into `app/dsp/sfm_aw.c` and `sfm_aw.h` (do not edit those: change the tool and run it);
  the slot is `sfm_fx.c` `airwin_run` (blocks of 4, Surge's parameter lag); a patch naming another algorithm is
  LIMITED (`sfm_aw_known`). The FX page's ALGORITHM steps through the ported ones; another takes its start values
  (`ui.c` `aw_defaults`). Test presets `fx_aw_*` (`make_test_presets.py`), `fx_test`, `host/tests/18_airwindows.txt`.
  Flash: 14.9 KB left (FM's loops cut to 4, the bank to 50).
- **Resonator and Treemonster (phase 7; not yet heard by the owner):** `sfm_fx.c` `reson_run` (the voices' filters,
  `filt_set`, at 44.1 kHz; the input halved as Surge's upsampler does) and `tree_run`. Within 2.4 dB of Surge
  (Resonator; its tone 2.4 dB) and 0.5 dB (Treemonster); on the FM-1 about 12 % and 1 % of a block. bp12's Legacy
  subtypes (3, 4) now use BP24's coefficients on the 12 dB unit, and patches before revision 27 get them, as Surge.
- **Exciter, Neuron, CHOW; Airwindows Compresaturator, Pop, ADClip7 (phase 7; not yet heard by the owner):**
  `sfm_fx.c` `excite_run` (2x as Surge, each sample twice), `neuron_run` (4x as Surge: its recurrence is a one-pole a
  step), `chow_run` (its 4x as a threshold 4x higher). Within 0.1 dB, 0.2 dB, 0.1 dB of Surge. The three Airwindows
  keep their buffers in float in the arena (80-180 KB: with a wavetable patch they may not fit, the slot then off);
  ADClip7's quiet passage 4 dB from Surge's (log-mel, 40 Hz). On the FM-1: Exciter 5 %, Neuron 23 %, CHOW 1 %,
  Compresaturator 10 %, Pop 17 %, ADClip7 37 % of a block. Spring reverb left out (128 interpolated allpasses a sample
  and 200 KB of lines). The loader, the writer and the patch code are minsize (`app/tools/size_fns.py`, fm1.toml's
  `ir_pass`): 26 KB of flash. Galactic (205 patches) runs cut down: at 22.05 kHz between the slot's half-band filters,
  the dry mixed at the full rate, its lines halved and int16 (132 KB; `HALF` in `airwin_port.py`); within 0.2 dB of
  Surge (tone 2.4-2.9 dB: the wet's top octave), 16 % of a block on the FM-1. With a patch's wavetables over 120 KB it
  doesn't fit (the slot off). Chamber and Verbity run so too (110 and 126 KB; the slot mixes their dry as Surge's "both at
  full volume", `mix` 1), Melt at the full rate with int16 lines (129 KB); each about 14 % of a block on the FM-1, within
  1.2 dB of Surge. Flash: 12.6 KB left.
- **Combulator (phase 7; not yet heard by the owner):** `sfm_fx.c` `comb_run`: three combs a channel on 16-bit lines
  of 8192 samples (`comb_new`, fewer if the arena is short; down to 5.4 Hz), linear reads at 44.1 kHz. Within 0.1 dB of
  Surge (tone 2.3 dB); about 9 % of a block on the FM-1. (Flash then: 6.1 KB.)
- **Tempo** (not yet tried on the FM-1): one tempo, `sfm_tempo` (`sfm.c`, set each `sfm_render`): the MIDI clock's
  (24 ticks a beat, `a_tick_len`) when CLOCK is EXTERNAL (`ARP_MIDI`, stored as 1 as before) or AUTO (`ARP_AUTO`, a tick
  within half a second, `clk_ext`), else the arpeggiator's TEMPO. Surge's temposync (`PF_TSYNC`) scales by
  `sfm_tsr` = tempo / 120 (`ts_rate`, `ts_time` in `sfm_dsp.h`) wherever Surge does: LFO rate and envelope, ADSR
  a/d/r (analog mode multiplies the time's log2, as Surge), portamento, delay times and modulation rate, chorus,
  phaser, flanger, rotary, Neuron, the frequency shifter's delay, both reverbs' predelay (reverb 1 by the ratio, as
  Surge). Synced delay lines are sized for 60 BPM (`ts_room`). TEMPO and CLOCK are also on GLO's sixth row (`ui.c`);
  TEMPO reads "EXT n" while the clock sets it. `host/tempo_test.c`, `host/tests/20_tempo.txt`. The LFO page's SYNC
  (row 2, K4: `TSE`, `ID_TS` + the parameter, `ts_set`) sets the rate's `PF_TSYNC` (stored in the packed patch's
  flags); any synced rate or time shows as Surge's note values (`FM_TSR`, `FM_TST`, `ts_note`: tempoSyncNotationValue)
  and steps through Surge's snapped values (`ts_index`, `ts_value`: bound_value's octaves, dotted, triplets).
  `host/tests/21_lfo_sync.txt`.
- **Review of December 2026** (`docs/REVIEW-2026-12.md`; checked on the host only): the effects' memory (`fx_layout`: a synced
  delay no longer leaves a reverb without), effect parameters modulated (`fx_mod_*`, 8 slots at most; `P0(s)` as set, `P(s)` as
  played), bipolar macros -1..1 (as Surge stores them), S&H Noise as Surge's, LFO starts and step triggers, mono
  priorities, EQ bells. A modulated effect parameter goes past its slider's range: clamp what a filter or a divisor
  takes, and add the effect to `host/mod_test.c`. Code run once a load, an edit or a note is `SFM_COLD` (minsize).
  **Flash: 1.1 KB left** (with the web editor's SysEx).
- **Macro learn** (not yet tried on the FM-1): REC on the Perform page, then a macro's knob arms that macro (its value
  kept); on any page a knob then sets its depth to that target, as REC does with other sources (`ui.c` `input`;
  `host/tests/19_macro_learn.txt`). REC again: off.
- **The web editor** (`web/editor.html`, `editor.js`; not yet tried with an FM-1, tested in the browser against the simulator):
  the playing patch on a panel at Surge's skin's places. The page's patch is an engine of its own (`host/wasm/engine.c`,
  which includes `par.h`, `edit.h` and `pics.h`: names, ranges, texts, pictures and edits are the firmware's own code), so
  **a change to those three, or to `app/dsp`, needs `host/wasm/build.sh`**. SysEx (`app.c` `ed_sysex`): 11 the state (GEN, the
  load's number; patch, user slot, voices, CPU, scene, `ed_hash`), 12 one edit (`ed_set`, `edit.h`; GEN names the load it is
  for, 4 when another patch plays), 13 the playing patch to a user slot with a name and category, and 0F with which 2: the
  playing patch as a .fxp. The page reads the patch again when GEN changes, or when the hash moved without it (a knob on
  the FM-1). A patch that packs to more than the store's object (3,840 B; the largest of Surge's is 3,072) can't be read or
  saved. `python3 host/web_sim.py`, then http://localhost:8766/editor.html (or any page of `web/`): the pages against the
  simulated FM-1 (`--serve`, built with fm1-base's companion services). `host/tests/22_editor.txt`.
- **A new Alias** takes Surge's defaults (`par_set` in `app/edit.h`; its BITS were left at 1, silent): `host/tests/22_alias_new.txt`.
- **Releases, the hub, the site:** `fmhub.json` (The Firmware Hub's card: only the fields its fmhub.md allows) and `app/fm1.toml`'s
  release fields. `.github/workflows/release.yml`: a tag `vX.Y` builds, signs and publishes the package on GitHub (the hub's
  shared workflow, `@v1`: the only version it trusts); run by hand it builds 0.0 and releases nothing. Tag only when the owner
  says so. `pages.yml`: each push to master publishes `web/` and the player (`./build.sh --web`, in `play/`) at
  https://bitmat1.github.io/Surgefm/. Both get fm1-base with `app/tools/get_base.sh` (its commit is fixed there: move it when
  `../FractalScope/base` moves). `host/run_tests.sh` runs every simulator test. `docs/img`: the README's and the card's pictures.
  Licence notices: `THIRD-PARTY.md`.
- **Distortion** runs its feedback, high cuts and shaper four times a sample as Surge does (`dist_run`), the four
  averaged; it was 5.6 dB louder than Surge with feedback, now within 0.7 dB.
- **Play mode Latch** (Global): Surge's monophonic latch: each note a new attack, held after its key is let go until
  the next; changing the play mode lets it go (`sfm_all_off`). The browser's categories: ALL, FACTORY, IMPORTED (with
  an imported bank), USER, FAVOURITES, then the sounds' (built-in, imported and user patches together).
- **MIDI:** program change with bank select (CC 0 or 32, their sum) picks patch bank * 128 + program (ui.c). USB name
  "SurgeFM1" with a serial (`usb_serial`); macOS's MIDI setup keeps a name it knows by serial (it showed "h1 FM-1").

## Layout

| Path | What |
| --- | --- |
| `app/app.c`, `app/app.h` | The app: the factory bank, user slots, settings, the SysEx protocol, the store layout. Part of fm1-base's unity build. |
| `app/ui.c`, `app/par.h` | Pages, input and drawing (Surge's colours); every parameter's name, range and units (included by `app.c`) |
| `app/edit.h`, `app/pics.h` | The edits the pages and the web editor share (values as text, defaults, choices not played, routings, `ed_set`, `ed_hash`); the pictures (oscillator, filter, envelope, LFO). In the image (`ui.c`, `app.c`) and in the web engine |
| `app/dsp/sfm_patch.[ch]` | The patch model (`sfm_patch_t`), Surge's parameter names, revision migrations, LIMITED flags, the packed stored form |
| `app/dsp/sfm_fxp.[ch]` | The streaming `.fxp` / XML loader (no malloc; fed 640 bytes at a time from SysEx) |
| `app/dsp/sfm_fxw.[ch]` | The `.fxp` writer: a packed patch back to Surge's file, a few bytes at a time (SysEx 0F, 10) |
| `app/dsp/sfm.[ch]` | The engine core: the note ring, voices (half on the second core), scenes, the filter block, modulation, `sfm_render` (audio interrupt) |
| `app/dsp/sfm_osc.c`, `sfm_filter.c`, `sfm_mod.c`, `sfm_dsp.h` | Oscillators; filters and waveshapers; envelopes and LFOs |
| `app/dsp/sfm_wt.c` | Wavetables: Surge's mipmaps (half-band filter), shrinking a table to fit, its CRC |
| `app/dsp/fmath.h` | Freestanding float maths, from FractalScope (MPL-2.0) |
| `app/res/factory.bin`, `app/tools/bank2h.py` | The factory bank (`host/mkbank.c`), compiled into the image by the build's `gen` step |
| `app/dsp/sfm_fx.c` | Surge's effects: delay, reverb 1 and 2, phaser, rotary, distortion, EQ, graphic EQ, frequency shifter, conditioner, chorus, flanger, ring modulator, waveshaper, MS tool, Airwindows; the 16 slots and their routing |
| `app/dsp/sfm_aw.[ch]`, `app/tools/airwin_port.py` | Airwindows' algorithms in float, generated from Surge's `libs/airwindows` (MIT) |
| `web/index.html`, `web/img/` | The web start page: the tools, a map of the buttons, the simulator's screens |
| `web/librarian.html`, `web/factory_bank.js`, `web/wt_index.js`, `web/patch_sizes.js` | Surge's repository's patches (GitHub API), by category; builds a bank (it starts empty and takes only what fits: `patch_sizes.js` from `host/sizes.c`, the firmware's own packer) and sends it (SysEx 05/07/08); exports .fxp files for Surge; reads the FM-1's bank list and its patches back as .fxp (0E/0F/10) |
| `web/engine.js`, `web/engine_wasm.js`, `host/wasm/` | The librarian's previews: `app/dsp` as WebAssembly (`engine.c`, `build.sh`; base64 in a script, 570 KB), in an AudioWorklet, or a ScriptProcessor where there is none (no https). **After a change to `app/dsp` run `host/wasm/build.sh`**, or the previews play the old engine; `test.sh` compares it with the native engine on every patch, sample for sample |
| `web/editor.html`, `web/editor.js` | The editor, laid out as Surge XT: the FM-1's sound edited live and saved to a user slot, or a .fxp edited and played in the browser |
| `host/web_sim.py` | The web pages against the simulated FM-1, over a stand-in for Web MIDI |
| `web/loader.html` | Sends one `.fxp` to the FM-1 over Web MIDI |
| `web/debug.html` | The live log, CPU and voices, the screen as text, crashes named from `symbols.json`, controls, "Compare preset with original" |
| `host/compare/` | `compare_preset.sh` (all steps), `render_surge.py` (surgepy), `fm1_capture.py` (the FM-1 over USB), `compare.py` (the measures and a picture), `phrase.py` (the test phrase, as in `engine_test.c`) |
| `host/compare/make_test_presets.py`, `test_presets.sh`, `test_table.py` | Test presets (Surge's Init Saw with one feature changed each, made by surgepy) and a table of how SurgeFM's engine differs from Surge on each (`build/compare/test_presets.txt`) |
| `host/compare/compare_all.py` | Every factory patch and test preset against Surge, as numbers; `diff` shows what a change moved |
| `host/mod_test.c` | The December 2026 review's regressions; random effect layouts; effects modulated past their ranges |
| `host/tests/*.txt` | Scripts for fm1-base's host simulator (screenshots, WAVs, SysEx) |
| `host/twist/` | `twist_test.c` against `twist_ref.cc` (Plaits' own voice): every Twist engine, sample for sample (`build.sh`) |
| `host/engine_test.c`, `fxp_test.c`, `click_test.c`, `fx_test.c`, `arp_test.c`, `tempo_test.c`, `mkbank.c`, `fxp2syx.py` | The engine alone; the loader round trip; clicks at note events and patch changes; the newer effects (sound, NaN, level under random settings); the arpeggiator; tempo sync at TEMPO and MIDI clock; the bank builder; `.fxp` to SysEx |

## Build and test

```sh
./build.sh --host && for t in host/tests/*.txt; do app/build/host/surgefm_host $t build/host; done
cc -O2 -std=c99 -I app/dsp host/engine_test.c app/dsp/sfm*.c -lm -o build/engine_test && build/engine_test [PATCHES.fxp]
cc -O2 -std=c99 -I app/dsp host/fxp_test.c app/dsp/sfm_fxp.c app/dsp/sfm_patch.c app/dsp/sfm_wt.c -o build/fxp_test && build/fxp_test PATCHES.fxp
cc -O2 -std=c99 -I app/dsp host/click_test.c app/dsp/sfm*.c -lm -o build/click_test && build/click_test -j PATCHES.fxp
cc -O2 -std=c99 -I app/dsp host/fxw_test.c app/dsp/sfm_fxp.c app/dsp/sfm_fxw.c app/dsp/sfm_patch.c app/dsp/sfm_wt.c -o build/fxw_test && build/fxw_test PATCHES.fxp
cc -O2 -std=c99 -I app/dsp host/tempo_test.c app/dsp/sfm*.c -lm -o build/tempo_test && build/tempo_test   # "all ok"
cc -O1 -g -fsanitize=address,undefined -std=c99 -I app/dsp host/mod_test.c app/dsp/sfm*.c -lm -o build/mod_test && build/mod_test   # "all ok"
build/cmpenv/bin/python host/compare/compare_all.py run build/engine_test NEW.tsv   # every factory patch against Surge (docs/TESTING.md)
host/wasm/build.sh && NODE=/path/to/node24 host/wasm/test.sh   # the web engine; "0 differ" (zig: python3 -m venv build/wasmenv && build/wasmenv/bin/pip install ziglang)
host/twist/build.sh && build/twist_test   # Twist's engines against Plaits' C++ ("0 differ")
python3 host/tests/12_receive.py build/host/12_receive.syx   # after the host tests: the .fxp the simulator sent back
./build.sh                       # device: app/build/surgefm.fwsc (Docker must run on macOS)
./build.sh --install             # and install it over USB-MIDI, then wait for the FM-1 (uv: fm1-base's device group)
host/compare/compare_preset.sh "Piano Bass"   # one preset against Surge XT (docs/TESTING.md)
```

- With no `base/` here, `build.sh` uses `../FractalScope/base` and its toolchain. `FM1_BASE=...` overrides that.
- The factory bank: `cc -O2 -std=c99 -I app/dsp host/mkbank.c app/dsp/sfm_fxp.c app/dsp/sfm_patch.c app/dsp/sfm_wt.c -o build/mkbank`,
  then `host/compare/bank_scores.sh` (every factory patch against Surge), `build/cost_test` on the same patches
  `> build/compare/costs.tsv` (`host/cost_test.c`), `build/cmpenv/bin/python host/compare/bank_pick.py build/compare/costs.tsv 64
  --list build/compare/bank64.txt`, `tr '\n' '\0' < build/compare/bank50.txt | xargs -0 build/mkbank --wt-max 512 --list
  web/factory_bank.js app/res/factory.bin 50`, and the list's paths shortened to `patches_factory/...` (50 patches, 38 KB,
  tables at 512 samples; the host tests expect 50 and 16 tables).
  Changing the stored form (or what the loader makes of a patch) means rebuilding it. `web/wt_index.js`: from
  `build/surge/resources/data`, the factory patches then the third-party ones, sorted, to
  `../../../fxw_test --index ../../../../web/wt_index.js` (rebuild it with the bank). `web/patch_sizes.js`: `host/sizes.c`
  on the same patches (rebuild it when the packed form or the sent bank's room changes; `ROOM` in the librarian is
  `CB_ROOM`). A bank sent from the librarian lives at 0xB7000..0xD3FFF (`app.c`,
  "the sent bank"), its commit record written last; it is listed after the built-in 64 (`fb_n`, `ib_n`, `bank_of`;
  category IMPORTED; SysEx 09/0E/0F/10 name it when there is one, else the built-in). (Not the resource region: the FM-1 showed no bank from it, installed with M-Flasher.)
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
5. **Store objects are numbered in flash:** never renumber them (`app.h`). The packed patch's record keys
   (`sfm_pkey`) are stored too: append parameters, never reorder them.
6. Keep the device build free of warnings in our code. Every file starts with `/* SPDX-License-Identifier: GPL-3.0-or-later */`.

## Porting from Surge

- Name the Surge source file in the port's comment, and keep Surge's parameter units.
- Turn `double` into `float`. Where float loses precision (DPW differences divided by dp²), note it in `PLAN.md`
  and measure it in `host/engine_test.c`.
- Replace SSE quad-voice code with a per-voice scalar loop.
- Surge's clone is not in this repo. Fetch it read-only into a scratch folder when you need it.
