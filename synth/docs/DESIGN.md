# SURR

A toy keyboard that somebody opened, rebuilt into a serious synth, and closed with tape. Serious in sound, home-made on purpose in looks.

## Two levels

1. **Lokket på (the front).** Pick a sound, turn six knobs, play. The knobs do the same thing in every preset, so you learn them once: SKARP (brightness), RAR (modulation and a tube), FEIT (width and bottom), HALE (length), ROM (space), BATTERI (full is clean, flat is a toy with no power left).
2. **Under lokket.** Three trays: KLOSSER (operators, partials and matrix), FORM (filter, envelopes, LFOs and voices), LEDNINGER (modulation and effects).

## Sound

    4 klosser (operators), each: waveform from partials, brightness, stretch, envelope
      -> matrix: every kloss can bend (FM) or multiply (ring) every kloss, also itself
      -> up to 8 copies (unison) -> filter -> volume envelope                      per note, 16 notes
      -> drive -> half rate -> flat battery -> chorus -> echo -> room -> low cut -> volume -> safety

- **Partials.** Bars for the first 15 harmonics and one for the rest, times slope, odd/even, comb and formant. `Partials` turns that into tables: 14 shades of brightness and 10 pitch ranges. A voice glides between shades, so an envelope can open and close the overtones like a filter that follows the key.
- **Stretch and skew** move partials away from whole numbers. A table cannot do that, so such a kloss plays up to 48 sines.
- **The four operators are the four lanes of one SSE register.** That is why a full matrix costs the same as one connection. The matrix reads the average of the last two samples, so all connections, also loops, are treated alike.
- **Twice the sample rate** up to 48 kHz (four times below 44.1). `Voice::calculate` holds back modulation and brightness when tones would pass what fits.
- **Control steps** of about 0.7 ms on a fixed grid. Everything moves in straight lines between them, so nothing clicks, and the block size does not change the sound.
- **Tables are made on another thread**, and handed over with three sets per operator (`TableSwap`). The audio thread fades from the old set to the new one in 8 ms. When the host renders offline they are made at once, so that an export is right. Before `prepareToPlay()` none are made, because a program may create a synth only to ask it for a state.
- **Echo** has memory for 8 seconds. A longer time in the list (four bars below 120 beats per minute) is halved until it fits, so it stays in time, and the hint on the control says so.
- **An LFO that is both Felles and in time** goes by the place in the song while the host plays: the same bar always sounds the same, also the random shapes. When nothing plays it runs by itself.
- **The same key again** lets go of the note it already had, also when the pedal holds that one.
- **Reset and bypass** forget everything, also echo and room. The first bypassed block fades out.
- Nothing after the volume can pass 0 dBFS. Below 0.8 of full scale the signal is untouched.

## Nothing somebody has made may be lost

- Everything the window does is a step that can be undone and redone (`Processor::undo`): a drag, a turn of the mouse wheel, a menu, the dice, a pasted kloss, another sound, a state from the host. That is why nothing asks "are you sure" when somebody looks through the sounds.
- A step holds only the settings it changed, so undoing it leaves alone what automation has done to others in the meantime. A step to another sound also holds which sound it was, and whether it was changed.
- There are 50 steps. When they are used up, sounds that were only listened to on the way become one step first. So looking through the whole list does not push out the sound somebody was working on.
- Controls change settings only through `beginEdit`, `turn`, `endEdit`, `turnOnce` and `change`. A control that calls the parameter itself cannot be undone.
- The window uses Ctrl+Z, Ctrl+Y and Ctrl+Shift+Z itself, also when there is nothing to undo, so that they never undo something in the song. A text field has its own undo. The steps are not saved in the song.
- **ENDRET** means that somebody changed the sound in SURR, not that automation from the host is moving it. SURR cannot tell a knob in the host's own window from automation, so that does not show either. The state has a line for it, `edited 0` or `edited 1`. States from before that line are compared with the factory preset they name; the user's own sounds open as unchanged.

## State and presets

- One text format for both: a version, a name, and the settings that differ from the defaults (`Preset`). A file is read with a maximum size, unknown lines are ignored, and every number is put within its range.
- **Never change a parameter id, the order of the choices in a list, or the default of a parameter.** All three are in saved songs. New parameters go last in their group in the table, with a default that sounds like before.
- A new `formatVersion` only when an older SURR would misread the file. Then it must be refused by the old one and converted by the new one.
- The first preset, Tomt bord, is one sine with every other setting at its default. A new SURR still starts with Det funker jo.
- In factory presets SKARP, FEIT, HALE and ROM stand in the middle and RAR at nothing. Only the battery may be part of a sound.

## Looks

- One light, one camera, one table: everything comes from the scripts in `assets/source`. The camera leans 18 degrees and has no perspective, so a knob looks the same wherever it stands.
- What can be moved is a part you would grab: knob, button, key, slider. What cannot be moved is screwed, glued or taped, and never looks like a control.
- Four klosser, four colours, everywhere: 1 red, 2 yellow, 3 blue, 4 pink. The number is always there too.
- Handwriting (Caveat Brush) for names, the display (our own dot matrix) for values. Text is at least 12 px at 100 %.
- Text on tape is drawn by the program and multiplied into the picture, so that the paper shows through the ink.
- The toy is our own. No brand, no studs, no mascots, and nothing from Sytrus or Harmor.

## Measured

On one core of an Intel Xeon at 2.3 GHz, Linux, 48 kHz, December 2026. `SurrSoundTest cpu` and `choosing` measure it again.

| What | Cost |
|---|---|
| 8 notes, the average preset | 3 to 3.5 % of the core |
| 8 notes, the heaviest presets | 10 to 13 %: Klaver uten garanti and Kjøleskapet om natta first, then Nordlys på budsjett |
| 8 notes, the preset it starts with | 3 % |
| 16 notes with everything turned up: 8 copies, four stretched and modulated klosser | about 120 to 180 %, so it will not play |
| `createSynth()`, `loadPreset()` and `getStateInformation()` | 2 ms, and the state is about 1 kB |
| Memory | 19 MB for a synth, 66 MB more while its window is open at 100 % |
| The pictures in the program | 9.0 MB |

The heaviest are the ones that stretch their partials while something modulates them, because every partial is then a sine of its own. The numbers go up by half when the machine has something else to do. Nobody has listened to any of this yet, and it has not been measured on Windows.

## Next

Not started. In this order:

1. **Arpeggiator.** In time with the song, with its own tray or a place in STEMMER. It must sit before `noteOn()` and work on the control grid, so that the block size does not change it.
2. **Longer envelopes.** More than four points, and loops, for sounds that move by themselves. The four settings of today must stay as they are, because they are in saved songs.
