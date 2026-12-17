---
name: compare-preset
description: Compare one SurgeFM preset with Surge XT's own sound. Use when asked to "compare PRESET", or whether a preset sounds like Surge's. One preset only, never the whole bank.
---

# Compare one preset with Surge's

1. Run, from the repository's root (a name is matched loosely: "pianobass" finds `Piano Bass.fxp`; a path works too):

   ```sh
   host/compare/compare_preset.sh "PRESET"
   ```

   It renders Surge XT (surgepy, twice: the random parts), the FM-1's own code on the Mac (`engine_test --phrase`),
   and the FM-1 itself when it is connected over USB (`fm1_capture.py`), then prints `compare.py`'s measures for each
   part of the test phrase and writes `build/compare/NAME/compare.png`.
   - No `build/cmpenv` or no surgepy: see the script's head and docs/TESTING.md ("Building surgepy").
   - Want the FM-1 for certain: add `--fm1` (it fails if the FM-1 is not there).

2. Read the text, then look at the picture (Read the PNG). The picture's top row is the spectrograms; its bottom row
   is each part's spectrum against Surge's, in 1/3 octaves (0 dB: the same).

3. Report in a few lines, no more:
   - what matches (level within 1 dB, envelope r over 0.95, log-mel near "Surge vs itself", pitch within 3 cents);
   - what differs and where in the phrase. **The filter above all**: a bump or a dip in "spectrum vs reference" is a
     cutoff or a resonance in another place; a slope above some frequency is the cutoff;
   - aliasing: "above 16 kHz" much higher than Surge's; clicks: more than Surge's;
   - the likely cause: the patch's LIMITED flags (printed by engine_test: `limited` in hex, `sfm_patch.h` LIM_*), a
     filter type standing in for another, a missing oscillator, a level offset. Name the code (`app/dsp/...`) when
     it is clear.
   - If the FM-1 was recorded: whether it matches the Mac's render of its code (it should, but for its USB audio's
     level); a difference there is the device (CPU, voices shed: see web/debug.html's log).

4. Never say it sounds right on the FM-1 from the Mac's render alone: the FM-1's own recording, or the owner's ears,
   decide that.
