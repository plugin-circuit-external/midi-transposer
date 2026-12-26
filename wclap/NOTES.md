# Midi Transposer

A WCLAP port of [Midi Transposer](https://github.com/stfufane/Midi-Transposer) by Stéphane Albanese (MIT, commit a6f56c0 of
May 2024, version 0.6; there are no releases). It is not an official build.

Build: `scripts/build-port.sh ../midi-transposer` in `circuit-forge`. No submodules are needed.

## What works

`check-port.sh` passes. Tried by script in the kit's test page, in Chromium and WebKit: choosing a note and changing its
intervals, the light on the key that plays, saving, choosing and deleting presets, states, resizing and reopening the editor.

The notes were compared with the original's, both built natively with the same JUCE: seven settings in 14 scenes (without
transport, stopped, playing, tempo changes, loops, jumps, states) at 44.1 to 192 kHz with blocks of 1 to 1000 samples. They are
the same but for the changes below.

## What was changed

In the engine (`src/processor`):

- Notes that sound are ended after a reset or a restart by the host, when the arpeggiator is switched on while a chord is held,
  when the input channel changes, and by "all notes off". They kept sounding.
- The synced arpeggiator goes on at once when the song jumps back, as in a loop. It waited for the old position.
- It plays a step that lies exactly where the song starts or jumps to, so a loop has its downbeat.
- Positions below 0 (count-in) work. A step exactly at 0 stopped the audio for good.
- The same key pressed again without a release ends the first chord if the mapping or the channel is another by then.
- Notes outside 0 to 127 are rests in the arpeggiator, as in chords. They wrapped around, and some never ended.
- After a jump ahead it leaves out the steps in between. It sent them all at once, at times before the block.
- Without a usable position or tempo from the host it runs freely.
- The mapping of the notes is a bit set instead of a `std::set` that two threads used, and the audio thread doesn't allocate.

In the editor: preset names lose characters a file name can't have, "Copy" never replaces another preset, and sizes from a
damaged state are limited. A state that loads while a preset is being named closes the dialog.

`createEditor()` returns nothing with `MIDITRANSPOSER_HEADLESS`: `module.wasm` plays and has no editor, `ui.wasm` holds a second
processor that is only edited and shown. The mono audio input is left out, the original never reads it.

## What doesn't work

Presets are files in the plugin's memory. They are lost with the plugin's instance; the state keeps the sound and the name.

## Licences in the source tree

The icons are from the "Scarlab Solid Oval Interface Icons" on SVG Repo, which gives MIT as their licence, as does their source
(https://github.com/la-moore/scarlab-icons). gin is not used, a small header stands in for its file watcher.
