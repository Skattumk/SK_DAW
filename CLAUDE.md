# SK_DAW

A free, open source, pattern-based DAW for Windows: C++20, JUCE 9 and Tracktion Engine. Version 1 needs patterns, piano roll, playlist, mixer, built-in effects, VST3 hosting, recording and automation. Budget: 0 NOK.

**Status: phase 1.** Everything version 1 needs is there for the first time. Now it has to be tried on real hardware, and get better. Update this line when the phase changes.

## Working with Kevin

- Reply in Norwegian, short and direct. Everything in the project is English: code, comments, commit messages, documents and UI text. UI text is short and professional, in sentence case, with American spelling, and uses the usual words of music software.
- He knows IT well, but not C++ or audio programming. Explain those terms briefly.
- Say plainly what has not been tested. CI cannot check sound, latency, dropouts or drawing speed; only Kevin can, on real hardware.

## Build and test

```
cmake --preset windows
cmake --build --preset windows-release --parallel
ctest --test-dir build -C Release --output-on-failure
```

On Linux, use the `linux` and `linux-release` presets, without `-C Release`.

- All tests must pass before every push:
  - `SongTest` checks edits to the song and the file format, with thousands of damaged files. It needs neither JUCE nor a screen.
  - `PatternTest` checks every note, sample by sample, and what stretching does to hits and tones.
  - `EngineTest` checks automation and VST3 hosting in Tracktion, with our patches.
  - `SessionTest` checks playback, undo, selection and recording the way the panels use them, with simulated sound cards.
  - `ProjectTest` checks project files, backups, recovery, export, every knob of every effect, SURR as an instrument, and VST3 plugins, one of which crashes. Give it a name to run one part, for example `ProjectTest effects`.
  - `DockTest` checks the window layout, with random moves and damaged files.
  - `UiTest` drags tabs and moves real windows with simulated mouse events.
  - After changes to `synth/`: `SurrSoundTest` and `SurrEditorTest`, built on their own with `cmake -S synth -B synth-build`. See `synth/README.md`.
- `cmake -DSKDAW_SANITIZE=ON` on Linux finds memory errors in our own code. Use it after changes to `src/dock` or `src/ui`.
- `SK_DAW --snapshot=file.png --layout=Mix` draws the main window to a file and quits. Look at the picture after every visual change.
- Kevin wants every change reviewed by a separate agent: run `reviewer` (`.claude/agents/reviewer.md`) on the diff before each push. Fix the real findings, and tell him about any that you leave.
- After a push, check that the Windows build in GitHub Actions is green.
- A bug in timing, routing or saving gets a test that fails before the fix.

## Architecture

- `src/song/Song.h` is our own model. It must not include JUCE or Tracktion.
- `src/song/SongEdits` holds the changes to a song that are more than one assignment, and `SongFile` the file format. Both without JUCE. Raise the version in `SongFile` when an older app would misread the file.
- `SongCompiler` is the only place that translates the model to Tracktion, so that the engine can be replaced.
- `ui::Session` owns the open song. Panels change it only through `Session::change()`, which makes it undoable and calls `sync()`. Panels never talk to the engine. Wrap a drag in `beginGesture()` and `endGesture()`, so that it is one step to undo.
- `ui::MainComponent` has the menus and the shortcuts. The panel that was used last gets a key first, in `Panel::handleKey()`. A new shortcut also goes in the list in `Dialogs.cpp`. The keys follow FL Studio's manual.
- `ui::HintBar` is the line at the bottom. It shows the tooltip or the value of what is under the mouse. Give other parts a text with `setHint()`.
- A mixer or playlist track without a name is shown as "Insert 3" or "Track 3". Use `song::getInsertName()` and `song::getTrackName()`, and get a mixer track for something new from `song::takeInsert()`.
- Names and values are typed in a small field on the spot, with `actions::askForName()`. No dialogs for that.
- `ui::actions` holds what menus, keys and dragging have in common. `ui::Project` is the file behind the song, and `ui::PluginLibrary` the VST3 plugins on the computer.
- A plugin id is never used twice in a session, so that undo cannot mix up two plugins. Get one from `Session::makePluginId()`.
- A plugin changes inside its own window, where the song does not see it. `Session::updatePluginStates()` copies its state into the song before saving, and `numPluginTouches` goes up when there is something new to save.
- `synth/` is SURR, our own synth. It knows nothing about the rest of the app. `ui::builtin` gives it to the engine as a plugin that is always there (`skdaw:surr`), so it has a window, a state and automation like a VST3. A song has it as a plugin of type `surr`, and the library has its presets as `surr:<id>`. Its parameter ids are in people's songs and never change. It knows itself what the user has chosen and what automation has set (`surr::getChosen()`), so `effects::getUserValue()` asks it, and not the engine.
- `ui::LiveInput` takes in what is played now, and gives it to the audio thread without a lock. `LiveClock` says which place in the song belongs to which moment.
- `Pattern::wheels` holds pitch bend and the mod wheel, as steps. `WheelPlayer` is a small plugin in front of each instrument, and the only one that sends it wheels. It decides between the song and the hand: outside clips with a wheel, the wheel is where it stands on the keyboard; inside them, the song decides until somebody turns it, and again at its first move that is `WheelPlayer::hold` after the last touch. `Recorder` and `SongCompiler::syncWheels()` follow the same rule, so that a recording sounds as it did when it was made. A new instrument always gets a new `WheelPlayer`. `SilentPlugin` is what it and the input from `LiveInput` have in common.
- `ui::Recorder` is the record button: it turns notes from `LiveInput` into a pattern, and files from `ui::AudioRecorder` into audio clips. We do not use Tracktion's own recording, because it throws the take away when a device comes or goes.
- A `song::Placement` plays a part of a pattern, of a `song::Audio` or of a `song::Automation`. Its offset and length are in beats, but in seconds of the file for audio.
- `song::Audio::bpm` is the tempo of what is in the file, and then it follows the tempo of the song. 0 means that it does not. `song::toBeats()` knows the difference, so use it and never `bpm` alone. `stretcher::render()` writes a copy at another tempo and the same pitch, and `ui::StretchCache` does it in the background. Until the copy is ready, or if `keepsPitch` is off, `SongCompiler` plays the file faster or slower. `Session::getCopyState()` says how it goes, and an export waits for the copies and fails if one does. Change the tempo of a sound with `song::setAudioTempo()`, which keeps its pieces together. The engine would also read tempos from files and stretch by itself, so that is turned off for every clip.
- A `song::Target` says what automation turns. A curve goes from 0 to 1, from one end of the knob to the other. `Session::change()` takes out automation whose target is gone. `SongCompiler::syncAutomation()` gives the engine straight lines only. `ui::Knob` shows where automation has it with `Session::getAutomatedValue()`, and `getValue()` is still what the user chose.
- `src/dock` is the window layout model, without JUCE. `ui::DockManager` shows it. `docs/DESIGN.md` has the rules for looks and windows; read it before changing the UI.
- A placement refers to a pattern and never copies its notes.
- Every engine that plays our songs needs `SongEngineBehaviour`. Tracktion's own limits are low (4 effects on the master), and what is above them is left out without a word.
- `Session::change()` ignores a change that breaks a rule of `song::isValid()`, so that every song can be saved and opened again.
- `SongCompiler` holds clips owned by the `Edit`. Destroy it before the `Edit`.
- Dependencies are pinned to exact commits in `cmake/Dependencies.cmake`. Do not move a pin as part of another change.
- `patches/` holds our fixes to JUCE and Tracktion. CMake applies them after download, so they must match the pinned commits. Do not edit the downloaded code directly.

## Known problems

- Tracktion stops playback when an audio or MIDI device appears or disappears. `Session` starts it again, and `Recorder` keeps what it has and goes on in a new clip. The input latency that a sound card reports can be wrong, and we do not measure it yet.
- `SongCompiler::sync()` trusts the indices in `Song`. `song::fromText()` validates a file, and `SongEdits` keeps them right when something is removed. Use those.
- A VST3 runs in our process, so a crash in one closes the app. The recovery copy is at most a minute old.
- A VST3 that rounds an automated value, for a knob with steps, can make the engine take it for the user's own. `patches/tracktion-keep-user-value.patch` only knows a value that comes back unchanged.
- Slicing a clip with a wheel under a newer one, more than `WheelPlayer::hold` after the last move in the newer one, makes the lower one count again from there.
- `song::setAudioTempo()` keeps clips together that lie right after each other. If a longer clip happens to reach the next one, the gap between them is forgotten, and the next one follows when the tempo is changed back. Undo keeps the gap.
- Very dense automation points split the audio into very small blocks. The CPU cost is not measured.

## Audio thread

Code that runs in the audio callback (`applyToBuffer`, `processBlock` and everything they call) must not:

- lock a mutex or wait for another thread
- allocate or free memory, including growing a `std::vector` or building a `juce::String`
- read or write files, log, or call the UI

Prepare memory in `initialise`. Pass data between threads with atomics or a lock-free FIFO. These mistakes compile and often sound fine until the machine is under load, so check for them in every review.

## Licences and copyright

- The app is AGPL-3.0-only. New source files start with `// SPDX-License-Identifier: AGPL-3.0-only`.
- Dependencies must be compatible with AGPLv3. Never add code that is GPLv2-only, non-commercial or without a licence. Ask Kevin before adding any dependency.
- Do not copy code, icons, graphics, skins, presets, samples or manual text from FL Studio or any other DAW, and do not decompile them. Workflow ideas are fine.
- Keep "FL", "Fruity" and "VST" out of the product name and logo.
- Sounds must be CC0 or made by us. Record the source and licence of every file when it is added.

## Security

- Treat project files, presets, samples and MIDI as untrusted input: validate lengths and never load a DLL path from a project file. A project names a plugin by its id, and only plugins from the user's own search are loaded. Sounds on a server are not opened, because that would send the user's Windows login to it.
- Never commit secrets. No telemetry.
