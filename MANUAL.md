# SurgeFM: a quick guide

SurgeFM turns the M-VAVE FM-1 into a Surge XT synth. It plays Surge patches: 256 factory patches built in, and 60
slots for your own.

## Playing

- Play the FM-1's keys, or plug in a MIDI keyboard (any channel).
- Over MIDI it takes the mod wheel (CC 1), breath (CC 2), expression (CC 11), sustain (CC 64), pitch bend, channel
  pressure and all notes off (CC 120, 123). **Program change** picks a patch: program 0..127 in bank 0 (bank select
  CC 0 or CC 32) are factory patches 1..128, bank 1 the next 128, and the user slots follow the factory bank (bank 2,
  program 0 is user slot 1 with the 256-patch built-in bank).
- Over USB it shows as **SurgeFM1**, for MIDI and audio.
- **OCT−** and **OCT+** move the keys down or up an octave.
- **MASTER** sets the volume.
- The top bar shows the patch name, its category, how many voices are sounding and the CPU load. **2C** means both of
  the FM-1's processor cores are making sound. If the CPU load nears 100 %, play fewer notes or pick a lighter patch.

## Choosing a patch

1. Press **HOME** to open the patch browser.
2. Turn **PRESET** or **SELECT** to step through the patches. Each one plays as soon as you land on it.
3. Turn **ALGO** to pick a category (Basses, Leads, Pads and so on). Only that category is shown.
4. Press **HOME** again to switch between the factory patches and your own (user) patches.

PRESET changes patch from any page, not just the browser (but on the effects grid it moves up and down).

## Editing a sound

Each button opens a page:

| Button | Page |
| --- | --- |
| **SEL** | Oscillators (press again for oscillator 1, 2, 3) |
| **EDIT** | Mixer: oscillator levels, noise, ring modulation |
| **FX** | Filters (press again for filter 1 or 2) |
| **ENV** | Envelopes: amp and filter (press again to switch) |
| **LFO** | LFOs (press again for the next one) |
| **GLO** | Scene and global settings: play mode, glide, volume, tempo and clock |
| **ARP** | The arpeggiator (press again for the effects, and again to come back) |
| **SEQ** | The list of modulations in the patch |

On every page:

- **K1–K4** change the four controls shown at the bottom of the screen.
- **SELECT** turns to the next page of four controls. The title bar says which page you are on (PAGE 1/4).
- **ALGO** picks which oscillator, filter, envelope, LFO or effect slot you are editing.

**PLAY** switches between scene A (green) and scene B (red). A Surge patch has two scenes; you edit one at a time.

## Choosing a wavetable

When an oscillator's type is **WAVETABLE**, its OSC page has a fourth page of controls (SELECT): **TABLE**. Turn
**K1** to step through every wavetable the FM-1 has: the bank's, then the ones kept with your saved patches. The top of
the page shows the table's number, its size (samples x frames) and a patch that uses it. When you stop turning, the
sound mutes for a moment while the table is prepared, then plays. Switching an oscillator to WAVETABLE picks the first
table. **SAVE** keeps the choice in your patch. (A patch just sent from a computer must be saved before you change its
tables: the FM-1 says "SAVE IT FIRST".)

## Arpeggiator (ARP)

Press **ARP**. Turn **K1** to switch it on, then hold some notes: it plays them one at a time.

- Page 1: **ARP** on/off, **MODE** (up, down, up-down, down-up, as played, random, chord), **RATE** (1/1 to 1/32,
  T = triplets), **OCTAVES** (1 to 4).
- Page 2 (SELECT): **GATE** (how long each note lasts), **LATCH** (keeps playing after you let go; a new chord
  replaces the old one), **TEMPO** (BPM), **CLOCK**: INTERNAL (TEMPO), EXTERNAL (follow a computer's or drum
  machine's MIDI clock) or AUTO (follow the clock while it comes, TEMPO when it stops for half a second).

The arpeggiator belongs to the FM-1, not to a patch: it stays as you set it when you change patch.

**Tempo** is one for the whole FM-1: the arpeggiator, the note sequencer, and a patch's tempo-synced LFOs, envelopes,
glide and effects (delay times, chorus, phaser and flanger rates, as in Surge) all follow it. TEMPO and CLOCK are on
the GLO page's sixth row too. While the MIDI clock sets the tempo, TEMPO shows EXT and the clock's tempo, and the ARP
page shows "MIDI" beside it. A tempo-synced delay has room for tempos down to 60 BPM; slower, it stops at that length.

**LFO SYNC** (the LFO page's second row, K4) ties an LFO's RATE to the tempo, as Surge's Tempo Sync does. On, RATE
shows a note value (1/4, 1/8 DOT for dotted, 1/16 TRIP for triplet, 1/1 a bar of 4/4, 2/1 two) and steps from one to
the next; the rate snaps to the nearest when you switch it on. Off, RATE is in Hz again. The LFO's TRIGGER (FREERUN,
KEYTRIG, RANDOM) is separate: a synced FREERUN LFO keeps the tempo but is not lined up with the beat. Any other time a
patch has synced in Surge (an envelope stage, glide, a delay time) shows as a note value too.

## Effects (ARP, then ARP again)

Press **ARP** twice for Surge's effect slots, shown as a grid: inserts for scene A and B, sends, and global effects.
Turn **ALGO** to move across the grid and **PRESET** to move up and down (the slot chosen turns orange), then use K1
on the first page to pick its effect type: delay, reverb 1 or 2, phaser, rotary, distortion, EQ, graphic EQ,
frequency shifter, conditioner, chorus, flanger, ring modulator, waveshaper or MS tool. SELECT shows the effect's
controls. Effects marked * (from some Surge patches) are kept in the patch but not played by the FM-1. The reverbs'
decay goes up to 8 seconds (Surge's 64); changing reverb 1's shape fades it out and back in, empty.

## Modulation (making an LFO move a control)

1. Press **LFO** and choose the LFO you want (or press **ENV** for an envelope).
2. Press **REC**. It lights, and the screen says MOD.
3. Go to the page with the control you want to move, for example **FX** for the filter cutoff.
4. Turn **K1–K4**: instead of the value, you now set how far the LFO moves that control. A green bar shows the amount.
   Turn **ALGO** to choose a different LFO or envelope.
5. Press **REC** again to go back to normal editing.

To check or remove modulations, press **SEQ**: SELECT picks a line, K1 changes the amount, K2 mutes it, and turning K4
to the right removes it.

## Saving

1. Press **SAVE**.
2. Turn **PRESET** to choose one of the 60 user slots.
3. Press **SAVE** again to save. Any other button leaves without saving.

Your saved patches are under HOME, then HOME again (the user patches).

## Getting more patches from a computer

Use Chrome or Edge with the FM-1 plugged in over USB.

- **One patch:** open `web/loader.html`, pick a Surge `.fxp` file, and send it. Choose a user slot to keep it.
- **The librarian:** serve the `web` folder (for example `python3 -m http.server --directory web`) and open
  `librarian.html`. It lists every patch in Surge's online library, sorted by category.
  - Double-click a patch to hear it on the FM-1.
  - Build your own factory bank on the right: select patches and slots, then **Replace selected slots** or **Add to
    bank**.
  - **Send bank to FM-1** makes it the FM-1's factory bank. **Restore built-in bank** brings the original back.
    Your user slots are never touched.

## Editing a sound on the computer

Open `editor.html` from the same folder, in Chrome or Edge, with the FM-1 plugged in over USB. It shows the sound the FM-1
plays now, laid out as in Surge XT.

- **Change a value:** drag its slider (Shift: finer), turn the mouse wheel over it, or right-click it to type a value.
  A double click resets it. You hear each change on the FM-1 at once.
- **Modulation:** click a source (a macro, an LFO, an envelope) once to choose it and once more to arm it (green). The
  sliders you drag then set how far it moves them. Click it again when you are done.
- **Undo** and **Redo** are under the patch's name.
- **Save to user slot:** choose a name, a category and one of the 60 slots, then **Save**. Until then the FM-1 loses the
  edits when it changes to another patch.
- **Open .fxp** puts a file from your computer on the page; **Send to FM-1** plays it there. **Export .fxp** writes a file
  for Surge XT.

## If something sounds wrong

- **LTD** in the top bar means the FM-1 plays part of the patch differently from Surge (the GLO page lists what).
- Some Surge features are not on the FM-1: Window, String, Twist and Alias oscillators play as a classic oscillator,
  and some newer filters and effects are simplified or not played. Wavetables play, from smaller tables than Surge's.
- A patch sent from a computer with a wavetable, then saved to a user slot, keeps its wavetable in a store of 8. When
  the store is full, the FM-1 shows its wavetables and which of your patches use each: turn PRESET to choose one,
  press SAVE to delete it and keep the new one, or any other button to leave (the new patch then plays a saw in
  place of its wavetable, and so do patches whose wavetable you delete).
- Changing to a patch with a wavetable mutes the sound for a moment while its table is prepared. The FM-1 has no audio input, so patches that need one (vocoder patches,
  for example) are refused with "NEEDS AN INPUT".
- If a patch is silent or crackles, note its name and the CPU load shown in the top bar.
