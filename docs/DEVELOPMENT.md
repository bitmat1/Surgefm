# Development notes: problems met, and how they were solved

This is a record of what went wrong while SurgeFM was built, and what fixed it. Read it before changing the engine,
the store or the interface, so you don't repeat these mistakes. [`CLAUDE.md`](../CLAUDE.md) has the hard constraints, and
[`PLAN.md`](../PLAN.md) the design.

## Ways of working

- **The host can't prove the FM-1 works.** The simulator runs the interface and the audio one after the other, never at
  the same time, and its CPU is many times faster. Every crash and every click the owner found on the FM-1 had passed
  every host test. Say "passes on the host", and give the owner a short list of things to try; never say it works on
  the FM-1 until the owner says so.
- **Measure the CPU on the FM-1 before deciding anything about speed.** Guesses from reading Surge's code were often
  wrong by 2x. Use `host/compare/fm1_cpu.py`, `fm1_trace.py` and the debug log's per-part timings ("fx slot", "osc
  type", "voice mod/osc/mix"). `fm1_cpu.py` refuses to run while `web/debug.html` is open, because both use the same
  MIDI port.
- **Keep a copy of the ELF of every build you hand over.** A crash code such as `01C05648` is just an address. Without
  that build's symbols (`web/symbols.json`, or `build/surgefm-*.elf`) it can't be named.
- **After a refactor for speed, check the renders are the same bit for bit** (`engine_test --phrase`, before and
  after). Most of phase 2's speed-ups were made this way, and none changed the sound.
- **Compare one preset at a time, when asked** (`host/compare/compare_preset.sh`, the `compare-preset` skill). Running
  all 627 patches costs hours and tokens and doesn't tell you more than the presets that use the feature you changed.
- **Long sessions lose detail.** Put plans and findings in files (`docs/NEXT.md`, `PLAN.md`, this file), commit, and
  start a fresh session for each phase.
- **Test a speed idea cheaply before rebuilding around it.** Window's cost looked like slow flash reads of its tables;
  copying the sinc table to RAM for one build changed nothing (19.9 % against 20 %), so the real cost was the
  arithmetic. Moving Reverb 1's loop to RAM, and splitting its sums four ways, each made it slower. Try the change in
  one build, measure it on the FM-1, and keep it only if the number moves.
- **Recordings from the FM-1 follow the MASTER knob** (its square: half-way is -12 dB). `fm1_capture.py` asks for full
  level over SysEx `0D 1` while it records, and switches back after.
- **Read the whole build log, warnings included.** A trial build with `#pragma clang attribute push(minsize)` on
  Twist's files gave the same flash overflow to the byte: the FM-1's compiler ignores that pragma, with only an
  "unknown pragma" warning. An unchanged number after a change means the change didn't apply; look before trying more.
- **Linker messages can name the wrong part.** "section `.ram_text' will not fit in region `XIP'" meant the whole
  image was too big for flash, not that RAM code grew. The build's own check ("image N B exceeds the app slot") is the
  one to trust.
- **Make scripted edits fail loudly.** Edits made by script should check that the text they replace occurs exactly
  once, and stop if not. Several edits in this project hit text that an earlier change had already moved; an assert
  caught each one, where a silent replace would have left half a change.
- **Ask about the interface before building it, and show the plan.** The owner's answers changed most designs: what a
  step sequencer is (a note sequencer of its own, not Surge's LFO steps), which button switches macro banks, where
  the filters go. Where Surge has no such feature, say so, and offer choices.

## Crashes

- **Interface code reading the live patch while a new one loads (crash 01C05648).** The OSC page drew its waveform by
  running the oscillator on `sfm_patch` and the live wavetable. A preset change during the drawing freed the table and
  gave its memory to the effects, so the drawing read freed memory. It only happened with the OSC page open, a
  wavetable showing and a note playing. **Rule:** main-loop code that reads `sfm_patch` or `sfm_wt` copies what it
  needs, then checks that `sfm_gen()` hasn't moved (and the render isn't parked). If it moved, it skips that redraw.
- **Sanitisers didn't find it.** ASan and UBSan builds of the host ran 300 preset changes on each page without fault.
  A race between the interface and the audio needs a different kind of test, or a careful read of who owns which
  memory.

## Stored data

- **A record read with the wrong length.** Packed patch record 10 (a wavetable) is written as 16 bytes but was read as
  17. Three patches failed to load, and others read wrong macro values with no error. `fxp_test` missed it because it
  didn't load wavetables. **Rule:** every round-trip test must cover every record type, and the writer and reader
  must share one length table (`sfm_patch_wt_crcs` keeps its own; keep them in step).
- **Never renumber store objects or packed record keys.** They are in users' flash. Append only.
- **Changing a table's size changed its name.** Tables are found by CRC. Shrinking them from 1,024 to 512 samples
  would have stopped saved user patches finding theirs, so a table is still named by the CRC of its 1,024-sample form
  (`SFM_WT_ID0`), and the store reads both "SFT1" and "SFT2".
- **Saved settings need a version.** Each format change got a new magic ("SFS3", "SFS4", "SFS5"), and the reader
  still accepts the older ones.
- **A test bank must not contain what the test sends.** Test 8 failed after the factory bank was rebuilt, because the
  bank now held a table the test expected to be missing. Tests that depend on the bank's contents need updating when
  it is rebuilt.
- **Host tests count the built-in bank.** Shrinking the bank broke seven simulator tests that expected its patch and
  table counts (`expect nfactory`, `expect patch`, `expect wt_count`). Update them together with the bank, and say so
  in CLAUDE.md's bank line.
- **Write every flag when making a Surge file.** Surge reads a missing flag differently from an explicit 0, and
  integer parameters of oscillators and effects must be written as integers by type (`OSC_INTS`, `FX_INTS`). The
  .fxp writer is checked by round-tripping every repository patch (`fxw_test`), not a handful.
- **A new record can overflow a store object that holds two patches.** Adding the creator's name (record 12) pushed
  two large user patches to 3,846 bytes, over the 3,840-byte object, and the save failed. Repacking only the new
  patch wasn't enough. Fix: when a pair doesn't fit, both are saved without their creator (`sfm_patch_no_author`).
  Test the largest patches together after adding to the packed form.
- **Extend a saved struct by appending.** Growing the sequencer from 16 to 64 steps kept the 16-step arrays where they
  were and added steps 17-64 after them ("SFS5"), so a saved "SFS4" still reads by its size. Resizing the arrays in
  place would have moved every field after them.

## Flash writes

- **Erasing a flash sector stops the FM-1 for 8-17 ms.** Saving the settings 3 s after a preset change stopped the key
  and LED scan and clicked the audio. Fix: the patch, octave and scene go to a journal (8-byte records at 0xDE000,
  erased once in 512 changes, when quiet). The rest saves only when nothing sounds, with sliced erases.
- **Waiting until nothing sounds only moves the glitch.** Deferring the settings save until the notes stopped put the
  LED blink on the first key release instead. Only not erasing (the journal) removed it.
- **A full sent bank must still close.** The bank failed (status 6 at patch 93) because no room was kept for its
  tables index. Keep room for the index and commit record from the start.

## Clicks and crackle

- **Most clicks on the FM-1 were the audio running dry, not DSP bugs.** Chords started more voices than the CPU could
  play. Fix: a voice limit learned from the CPU as the patch plays (`vc_learn`, 85 % of a block), with a first guess
  from the patch (`sfm_voice_guess`) so the first chord after a load doesn't overrun. The debug log shows "xrun" when
  it happens.
- **Cutting a voice is itself a click.** The overload guard cut a voice whenever one block passed 90 %, which a block
  can do and still play on time. Cut only when a block reaches 100 %, the average passes 95 %, or 8 slow blocks run
  together, and at most every 8 blocks (FractalScope's rule).
- **A new oscillator type needs its own cost in the voice limit's first guess.** Window counted as a Wavetable, so the
  first chord on Pad 7 or Bass 3 ran dry before the limit learned. Measure the type on the FM-1 and give it a weight in
  `sfm_voice_guess`; a guess too high starts a patch at one voice.
- **A key pressed again started a new voice each time** (Surge's default). Reusing the key's voice (Surge's "one voice
  per key", `sfm_piano`) and holding a release 25 ms against key bounce kept repeated notes to one voice.
- **A note's start can cost more than its steady sound.** String excited its strings in one block (148 % of a block).
  Spreading the work over several blocks brought 8 voices to 60 %.
- **Changing a reverb's size crackled.** Each delay line was exactly as long as its delay, so a longer delay read audio
  never written. Fix: fixed-length lines, read behind the write point, crossfading from the old delay to the new one
  over about 6 ms. A gliding delay made it worse; measure crackle (a 4th-difference count), don't guess. A shape
  change moves every delay at once, so the reverb fades out, clears and fades in.
- **Long reverb tails hummed at -74 dB.** Rounding in int16 lines held a limit cycle. Lines now round toward zero
  (`q16z`).
- **The output's soft clip shaped every level**, so chords intermodulated. It is now linear up to 0.8.
- **A test tool can make its own clicks.** `engine_test --phrase` lost samples at each note event, which showed as
  clicks in every comparison. It now renders whole blocks.
- **Products like a + b - c mean a nonlinearity after the voices are summed.** A Sine chord had tones at 230 and 99 Hz
  (196 + 165 - 131, 131 + 165 - 196) at -30 dB: third-order intermodulation, so the cause had to be in the scene or the
  output, not a voice. It was the output's tanh. A single note can't show this; test a chord of pure tones.
- **A cap on start-up work can change the level.** Twist renders Surge's thrown-away cycles at a note's start; capping
  them at 192 samples to save CPU left the low pass gate's envelopes early in their decay, so LPG presets played
  2-3 dB loud. Render at most the cap, but run the envelopes alone for the full time.

## Matching Surge

- **Old patches store numbers in old ways.** Some float parameters hold the float's bits in an int, and each effect
  has revision fixes. Without them an old phaser ran a billion stages. Follow Surge's own loader (`sfm_fxp.c`,
  `sfm_patch.c`).
- **Gain errors hide in upsamplers.** The Conditioner, Waveshaper and Ring modulator effects were each 6 dB too loud,
  because Surge's 2x upsampler halves the level and the port didn't.
- **Read Surge's per-sample code as per-sample.** The chorus read its line at one place for a whole block, 17.8 dB
  from Surge on soft notes; reading at each sample brought it to 4.2 dB.
- **Low cutoffs were unstable in float** (cos near 1). Use `cos_turn_lo` for a filter's cosine.
- **Check a port sample for sample where you can.** Twist (Plaits) is checked engine by engine against Plaits' own
  C++ (`host/twist`). That found errors the ear would not.
- **Know which way the CPU rounds where Surge relies on undefined behaviour.** Alias's pulse converts floats past 2^32
  to uint32: an x86 build wraps, an ARM Mac saturates. SurgeFM saturates, to match the owner's Surge.
- **"Inaudible" shortcuts can change the sound.** The scene low cut was skipped below 9 Hz, but it is also what
  takes DC away; Alias's waves carry DC, so TX and ramp waves measured several dB off until it always ran.
- **At 1x, multiplying two signals folds what Surge's 2x filters away.** Window multiplies a window by a wave; the
  products above Nyquist alias, so the sawtooth window is brighter on low notes. Coarser mipmaps fixed low notes and
  dulled high ones; reading the window linearly was cheaper but further from Surge. Surge's own level choice and 8-tap
  sinc stayed. Compare each idea across all the test presets, not one.
- **Interface copies must carry every new field.** The OSC page draws from a copy of the oscillator's view; Alias read
  its tables through two new pointers the copy didn't set, and drew noise.
- **In a resonator, the interpolator is part of the sound.** String's damping of its top partials comes from Surge's
  sinc read at 2x. Reusing Window's flatter reader made notes ring far too long; String got its own table with
  Surge's response (`app/tools/string_table.c`).
- **Rounding into int16 lines needs care in feedback loops.** Truncating String's lines added harmonics at -40 dB;
  plain rounding left quiet strings ringing. Random rounding (dither) fixed both.
- **Noise loses power at 1x.** Surge's noise spreads over twice the band at 2x, so a direct port of a noise exciter is
  3 dB louder; scale it by 1/sqrt 2.
- **Recurrences run per step, not per sample.** Neuron's gated unit is a one-pole filter a step; at 1x it was 9 dB dull
  above 1.6 kHz. Running it 4 times a sample, as Surge's 4x does, matched within 0.2 dB. Distortion's feedback likewise
  needed its 4 steps (5.6 dB loud at 1x). Where Surge oversamples a nonlinearity cheaply, a threshold scaled instead
  (CHOW) can be enough: try the cheap way, measure, then decide.
- **Halving a reverb's rate means more than halving its lines.** Every per-sample coefficient must change too: a
  one-pole's pole p becomes p squared (the lowpass, the feedback's interpolation, Verbity's 0.99 thunder), vibrato
  depth and speed move, and the algorithm's own dry mix is taken out so the slot mixes the dry at the full rate (else
  the dry loses its top octave too).
- **Compare a reverb's low end with Surge's spread, not Surge alone.** Chamber looked 23 dB too loud at 40 Hz; Surge's
  own two renders differed by 18 dB there, 40 dB under the sound. A band where Surge disagrees with itself says nothing.
- **Generated code needs its translator tested on every new source.** The int16 rewrite matched `x[...]` with a
  bracket-free pattern and broke on Melt's `dL[gcount+position[29]]`; ADClip7's integral parameter was written
  `index == 3`, not `kParamD`; Melt wrote two lines in one chained assignment. Each needed the tool changed, never the
  output.
- **Know your reference's own bugs.** Plaits' FM engine never initialises two filters' state, so its first samples
  depend on leftover memory; the port test skips the first 4 samples. Surge's swarm engine renders silence the first
  time. For random engines (swarm, noise, particles) compare against two Surge renders of the same preset: a
  difference within Surge's own spread is not a bug.

- **Check that the test plays the patch.** `engine_test` read 128 KB of a patch; one with large wavetables was cut off
  and a stand-in saw was compared with Surge. A test must say so when a load fails.
- **An effect without memory is silent, not an error.** Reverbs were off in built-in patches because a synced delay
  took their room. `sfm_fx_ticks` tells which effects run.
- **A NaN converted to an integer is 0 on ARM Macs:** silence, which a check for bad samples misses.
  `mod_test` plays a note afterwards and expects to hear it.

## Budgets

- **RAM code is nearly full** (32 KB; under 1 KB left). A new call from hot code to a flash function fails the link.
  Move once-a-block maths to flash (`SFM_FAR`); keep only the per-sample loop in RAM.
- **The link fails both ways.** Flash code calling an `SFM_HOT` helper that the compiler didn't inline
  (`drift_next` from Window's once-a-block setup) also fails ("relocation truncated"). Compute such values in the RAM
  function and pass them in.
- **Plaits' 100 KB of waves don't fit.** Twist's wavetable engine plays engine 0 instead (LIMITED).
- **Flash pays for the bank.** Room for new code came from the factory bank: tables at 512 samples (78 KB), then fewer
  patches (256 → 176 → 64). Shrinking the tables kept every wavetable patch, where capping their total would have
  lost 39.
- **Effects can cost more than voices.** Reverb 2 (27 % of a block) and the frequency shifter (28 %) left one voice for
  String patches. Running them at half the rate, or a block at a time, brought reverb 2 to 15 %.
- **A bigger app slot is not free to try.** fm1-base can end the app area later (`app_end`), but an install moves what
  lies above it and nobody has installed such a slot with M-Flasher. Ask the owner before using it; until then, room
  comes from the bank.
- **Fonts are expensive.** Larger fonts for the Perform page would have cost 12-20 KB of flash. Drawing the existing
  16 px font at double size cost almost nothing.
- **Cold code can be built for size without touching the source.** JieLi's clang ignores `#pragma GCC optimize` and
  `#pragma clang attribute`, but honours the `minsize` attribute; an IR pass (`app/tools/size_fns.py`, fm1.toml's
  `ir_pass`) adds it to every function of the loader, writer and patch code: 26 KB of flash. Keep it off hot code:
  minsize made ToTape6 23 % to 30 % of a block (`FAST` in `airwin_port.py` exempts the heavy ones).
- **Arena-sized effects compete with wavetables.** Effects of 80-180 KB fit only when a patch's wavetables leave room;
  `ar_take` returns 0 and the slot is off. Store long lines as int16 (half the memory) and say in `CLAUDE.md` which
  effects may not fit.
- **Only one app may hold the FM-1's MIDI port during an install.** With M-Flasher or the librarian open,
  `./build.sh --install` stopped after 3 reads; with them closed it installs.
- **Choose a built-in bank by measurement.** The 64 patches were picked by rendering every factory patch in SurgeFM
  and in Surge (`bank_scores.sh`) and timing each (`cost_test`). Three things went wrong on the way: timing while the
  comparisons ran in parallel skewed the costs (time alone); a mono patch's cost divided by 8 voices looked cheap
  (divide by the voices actually sounding); and Vocoder and split patches scored badly for reasons that don't show
  on the FM-1 (leave out what it can't play, and anything LIMITED).

## Interface

- **Test the buttons on the FM-1.** Acting on release, and a 3 s hold for help, felt wrong in the owner's hands. Buttons
  now act when pressed, and help is a held button with OCT- or OCT+.
- **macOS keeps a MIDI device's old name.** After the USB name became "SurgeFM1" the Mac still showed "h1 FM-1",
  remembered by serial number. Delete the device once in Audio MIDI Setup's MIDI Studio, with the FM-1 unplugged.
- **Draw an overlay in one blit.** Drawing the page and then the overlay over it showed the page through.
- **One button shouldn't do two jobs on one page.** ARP toggled between the arpeggiator and the effects, so the FX grid
  had no way to move. Give each page its own movement controls (ALGO across, PRESET up and down).
- **A hold on a button that acts on press must not fight the press.** SEL held for scene A/B would first have stepped
  the oscillator; the hold now undoes what the press did. HOME stayed press-only, and SELECT switches macro banks.
- **Live marks need their own redraw.** The sequencer's playing-step mark moved only when a knob turned, so on the
  FM-1 it seemed to jump at random. Anything that changes while you watch (the playing step, the arpeggiator's
  notes) must be polled in the main loop and redrawn when it changes. The simulator didn't show it, because its
  screenshots happened after a knob turn.
- **A mode that does nothing looks broken.** Global's Latch played as Poly, so the owner found it didn't latch. Check
  that every value of a choice is implemented, or hide it.
- **Say plainly what a sent bank does.** The owner expected librarian patches to add to the built-in ones; they
  replaced them. Now they are listed after the built-in 64, in their own category (IMPORTED), and "Restore built-in
  bank" became "Remove imported patches".
- **Check text fits with a screenshot.** Help cards and page lines have fixed widths; a longer line is cut off without
  any warning. Screenshot each changed screen in the simulator.
- **Compare values, not their bits, after a trip through text.** The web editor's checksum counted a float's bits; a value
  read back from a `.fxp` can differ in the last one, so editing it looked like a knob turned on the FM-1. It counts
  thousandths now.
