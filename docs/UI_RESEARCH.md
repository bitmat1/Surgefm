<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# What other FM-1 firmwares do with the screen, keys and knobs

Phase 4, step 1-2 (`docs/NEXT.md`). Read 2026-12-18 from each project's GitHub README (and the manual it links where
the README is short). The 23 most-starred FM-1 firmwares on GitHub (tools, emulators and switchers left out), plus
FractalScope. Stars as of that day. "–" means the README says nothing on that point.

## The firmwares

| Firmware (stars) | Kind | Page layout | Moving around | Editing a value | Presets | LEDs, keys as feedback |
| --- | --- | --- | --- | --- | --- | --- |
| [SLOOP](https://github.com/isod89/sloop-fm1) (1036) | groovebox | four knob columns at the foot | each button a page; held, a layer (SEQ, EDIT, ARP, GLO) | KNOB ACCEL (faster when turned fast); glide on LEVEL / PAN | PRESETS list, **favourites at its top** (KNOB 4) | 27 punch-in effects on the black keys while FX is held |
| [Felucca](https://github.com/hugelton/Felucca) (850) | multitimbral synth | the base most others grew from | wiki manual | – | – | – |
| [X0X](https://github.com/charlesvestal/fm1-x0x) (282) | groovebox | top bar and a knob row that CTL, AMB, DUB copy | – | records knob moves | – | – |
| [Skiff](https://github.com/illuminus5/skiff) (256) | groovebox | **every page draws what its knobs do**; envelopes drawn as they play | a SHIFT map; **hold HOME: what every button, knob and key does, on screen** | 6-level undo | patterns, songs | SCALE LEDS |
| [Melodee](https://github.com/keremimo/melodee) (245) | groovebox | **larger fonts (Rubik, a pixel font), coloured rows, palettes, a persistent knob strip** | assignable HOME / GLO SELECT | whole-take undo | favourites, synced with the editor | – |
| [AMB-1](https://github.com/charlesvestal/fm1-amb) (174) | generative | one page a button, four knobs a page | SELECT: previous / next page | – | SAVE held: back to the recipe | **hold any button 1 s: a card says what it does** |
| [Clipper](https://github.com/isod89/clipper-fm1) (102) | synth (closest to SurgeFM) | four knob columns | held buttons show a layer only after 0.35 s (a tap opens the page cleanly) | **UNDO and COMPARE on the FM-1**, MORPH, a randomizer by section; a knob changes only its own value | **favourites**, user presets, projects; **four macros** in the matrix | – |
| [FoMni](https://github.com/charlesvestal/fm1-fomni) (91) | chord harp | **one screen, four knobs a page**, "meant to be simple" | HOME: Play page; EDIT steps pages | value shown as it turns | – | held ENV / LFO change the chord buttons |
| [fm1-dock](https://github.com/joakimeriksson/fm1-dock) (87) | many synths | each module its own; a PERFORM page (OberVave) | **hold HOME: pick a synth** | every knob click counts at any speed | – | BIG SCREEN on a computer |
| [Hortator](https://github.com/DeadActive/hortator) (85) | drum machine | knob names change with a type (DRIVE / TONE / LEVEL) | hold GLO: MUTE screen | MOTION, MIDI LEARN | – | **PERFORM: hold FX, black keys play effects, knobs become FILTER / CRUSH / THROW / DEPTH** |
| [GR!MM](https://github.com/GRiMMBIENT/grimm) (75) | drone machine | HOME screen with **battery**, a LEVELS page with live meters | ALGORITHM picks a track, PRESETS a sound | – | **44 sounds in 8 categories, 64 named user slots** | performance layer (freeze, throws, tape stop) |
| [h1](https://github.com/jakehandy/h1) (68) | synth + looper | **home screen: four live knobs**; settings: four columns | SELECT: next page | CC 20-23 turn the knobs | eight algorithms, each **keeps its four knobs** | a HUD while turning |
| [DUB-1](https://github.com/sbegueria/fm1-dub) (53) | generative dub | a rule with FORM 1/3, meters on the Arrangement page | **the pages "as the buttons sit"**; a button again: its next page | – | – | **every long press says what it did, on a card** |
| [Optimist](https://github.com/w0ts/optimist) (45) | modular | – | – | – | – | Flowstate's **performance macros** and CPU guard |
| [CoralFlower](https://github.com/FicusFicusov/CoralFlower) (44) | chords | HOME: the chord name **large**, above a picture | – | – | – | Departure Mono font |
| [CTL-1](https://github.com/charlesvestal/fm1-ctl) (33) | MIDI controller | X0X's bar and knob row | each button a page; **FX held: KNOB 1-4 set its numbers** | a knob's value and **its name ("CC 74 cutoff")** as it turns | four banks | – |
| [CHOPPAH](https://github.com/profikid/fm1-break-choppah) (32) | breaks | PERFORM / CAPTURE / EDIT modes | – | – | packs | performance pads |
| [Amenity](https://github.com/ejtb76/amenity) (27) | breaks | – | **HOME: back to the plain state** | SELECT 1 a detent, 2 when fast; **hold SEL: fine (0.1)** | everything kept over power-off | held black keys: instant effects |
| [Tono](https://github.com/pietrobolcato/tono) (24) | generative | themes (Studio Dark, Light, Dial); performance views | **hold HOME + turn**; HOME + ARP: Zen | – | factory arrangements | – |
| [fm1-d50](https://github.com/mwedmark/fm1-d50) (24) | D-50 | **HOME steps through three views**; hold 3 s: LCD colour | PRESET / SELECT: the patch through all banks | K1 moves a cursor where a page has 5 values | SAVE held 2 s: WRITE | – |
| [JAZZY](https://github.com/jazzyrhythmer/jazzy) (12) | synth / drums | GIF screens on its site | – | – | **1,200 sounds, one a track, browsed by engine** | – |
| [PIGEON](https://github.com/TheShrimpBlimp/pigeon) (10) | sampler | HOME: waveform; again: Settings | **SEL held + key: audition** | trim, confirm before saving | – | input meter |
| [fm1-chord](https://github.com/math0ne/fm1-chord) (16) | chords | a key legend at rest | ENV / LFO open their lists | **KNOB 1-4 fixed: filter, resonance, attack, release, value shown as you turn** | PRESETS / ALGORITHM pick from a list | **button colour per mode (yellow FX, red EDIT)** |
| FractalScope (ours) | synth | – | – | – | presets, banks, CPU meter | – |

## What the closest synths do (Clipper, SLOOP, h1, fm1-chord, FoMni)

They all keep **one "play" page whose four knobs move the sound at once** (h1's live knobs, fm1-chord's
filter / resonance / attack / release, Clipper's macros, FoMni's Play page) and put deep editing behind other buttons.
SurgeFM opens on the preset list and has no play page: every knob turn is a deep edit.

## The methods worth taking, ranked for SurgeFM

Cost: flash (7.3 KB free), RAM (3.1 KB), CPU (UI only, main loop), screen time.

| # | Method | Seen in | Helps SurgeFM | Cost |
| --- | --- | --- | --- | --- |
| 1 | **Performance page: the four knobs play the macros**, each named, its targets listed, the preset name large | h1, Clipper, Hortator, CoralFlower; the owner's note | Every Surge patch has macros set up by its author: the patch's intended moves on 4 knobs | ~1.5 KB flash, a large font (~1-2 KB if not already in the image) |
| 2 | **HOME: the preset list, user presets a category; HOME again: performance** | DUB-1 ("a button again"), PIGEON, fm1-d50; the owner's note | One place to choose a sound; one press to play it | small |
| 3 | **Value overlay while turning**: the parameter's full name and value large in the middle, gone 1 s after | CTL-1, h1's HUD, fm1-chord | Surge's values are long (Hz, dB, %, semitones); the knob row cuts them | ~0.5 KB |
| 4 | **Hold a button 1 s: a card says what it does** | AMB-1, DUB-1, Skiff (hold HOME: the map) | SurgeFM's buttons are many and not labelled for Surge (ARP twice = FX) | ~1 KB of text |
| 5 | **Fine and fast knobs**: turned fast, bigger steps; SEL held while turning, fine | SLOOP's KNOB ACCEL, Amenity, fm1-dock | Cutoff over 10 octaves, times over seconds | small |
| 6 | **Favourites** at the top of the list (or a FAVOURITES category) | SLOOP, Clipper, Melodee | 176 factory + 60 user patches | 30 B in the settings, small code |
| 7 | **COMPARE / undo one step** (the patch as loaded against the edit) | Clipper, Skiff | Safe editing | a second `sfm_patch_t` won't fit RAM; the packed form in the pool or flash journal: to measure |
| 8 | **Tap opens a page, hold shows a layer after 0.35 s** | Clipper | Lets one button do two things without misfires | small |
| 9 | Larger / clearer font, coloured rows, themes | Melodee, Tono, fm1-d50 | Readability | fonts cost flash |
| 10 | Performance effects on held keys (hold FX, black keys) | SLOOP, Hortator, Amenity | Live use | needs effect changes: phase 5 |

## Picked by the owner (2026-12-18), built the same day (host simulator only; not yet tried on the FM-1)

1. **Perform page**, shown at power-on: the preset's name large, its category and number; KNOB 1-4 play macros 1-4,
   each with its name, a bar and its first target under it; **SELECT flips the knobs to macros 5-8** and back.
2. **HOME: the preset list.** Categories: **ALL** (every patch), **FAVOURITES**, the factory categories, **USER**.
   ALGORITHM picks the category, PRESET / SELECT / KNOB 1 the patch. HOME again: Perform. (HOME's old factory / user
   flip goes: USER is a category.)
3. **Value overlay**: while a knob turns, the parameter's full name and value large in the middle; gone 1 s after.
4. **Hold a button 3 s: a card says what it does** (a tap still opens its page).
5. **Knob speed sets the step**: a short time between detents gives a large step, a long time a small one (the
   finest step when turned slowly). No SEL-held fine mode.
6. **Favourites**: SAVE, then SAVE again right after saving marks the patch a favourite.

How it was built (`ui.c`, `app.c`): `PG_PERF` (`draw_perf`, the name by `big_text`: FONT_S doubled in place, as
FONT_M and FONT_L cost 12-20 KB of flash), `macro_edit` / `macro_targets`; the categories `CAT_ALL`, `CAT_FAV`,
`CAT_USER` (`view_build`, `bank_cats`); `draw_overlay` (`ui.ov_*`, 1 s; one canvas, and the page under it waits: drawn then
covered, it showed through on the FM-1); buttons act when pressed; a button held, then OCT- or OCT+, shows its card
(`HELP`, `draw_help`); after the owner's first FM-1 test also FX the effects, ARP the arpeggiator alone, EDIT the
mixer, again filter 1, again filter 2; `knob_speed` (1x a detent 100 ms or more apart up to 32x under 15 ms, 1/400 of a range at
1x; whole-number parameters 1 a detent unless wide); favourites a bitmap of user slots in the settings ("SFS3",
`ui.fav`, 4 s after a save, `FAV_MS`; SAVE again then takes it away). The cost: 4.1 KB of flash (3.2 KB left), 128 B of
RAM. Host test `14_perform`; `1_smoke` checks the categories and a favourite across a reboot.
