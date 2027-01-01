# SK_DAW

A free, open source DAW for Windows, built around patterns. It is at an early stage, so keep copies of anything you care about.

## Features

- **Projects:** New, open, recent, save, save new version and backups. After a crash, the app offers a copy of what you had not saved.
- **Channels:** Steps, velocity, volume, pan, mute, solo and mixer routing. Add built-in sounds, your own audio files or VST3 instruments. Everything you add gets a mixer track of its own.
- **Piano roll:** Draw, paint, slice, glue, mute, copy and move notes. Click the piano to hear a note.
- **Playlist:** Place patterns on tracks, and drag in audio files from the browser or from Explorer. Clips can be trimmed, sliced, copied and muted. Double-click a clip to edit it, or a track name to rename it.
- **Playing and recording notes:** Use a MIDI keyboard, or the computer keyboard with **Ctrl+T**. In pattern mode, each round adds to the last. Pitch bend and the mod wheel are recorded too, and replace only the part of an old curve that you play over. You can also draw them below the notes: click **Velocity** to switch. Audio files on a channel do not respond to the wheels.
- **Automation:** Right-click a knob or fader and choose **Create automation clip**. The clip goes in the playlist, and its curve is edited in a panel of its own. Where two clips for the same control overlap, the one that started last applies. For VST3 plugins, use the plugin's menu, where the control you touched last is at the top. Knobs and faders move while the song plays.
- **Audio recording:** From a microphone or audio device straight into the playlist. Press **R**, choose **Audio**, and start.
- **Audio that follows the tempo:** A loop with its tempo in the file or the name (such as `Drums 128 BPM.wav`) fits at once, at the same pitch. Drum hits are copied as they are, so they stay sharp. For other sounds, use **Tempo and length** in the clip menu, where you can also fit a clip to a number of bars. While a clip is being stretched it has the wrong pitch, and says **stretching…** if it is wide enough.
- **SURR:** Our own synth, a toy keyboard repaired with tape. 64 presets, FM, ring modulation, and everything under the lid. It is part of the app, and also a VST3 for other programs.
- **Mixer:** Volume, pan, meters and an effect chain for each track and the master.
- **Effects:** EQ, compressor, reverb, delay, low-pass, high-pass, chorus and phaser, and your own VST3 effects.
- **Export:** 16, 24 or 32-bit WAV of the song or one pattern, also as a seamless loop.
- **Flexible windows:** Drag a tab to dock, stack or detach a panel. Layouts can be saved by name.

## Not there yet

- Chorus, phaser and delay time cannot be automated. Neither can the tempo, mute, effect on/off, or the volume and pan of an audio clip. Knob movements cannot be recorded.
- The app does not detect tempo by listening. You cannot hear yourself through the mixer while recording, or measure the latency of the audio device. If a recording is slightly off, drag it with Alt.
- The three simple synths (Bass, Keys and Lead) have fixed sounds, and samples cannot be trimmed or tuned.
- Limiter, sends and sidechain. Delay time is set in milliseconds, not in steps.
- Swing, tempo changes, time signatures other than 4/4, MIDI import and stem export.
- VST2 plugins (`.dll`) are not supported.

Middle C is C5, as in FL Studio.

## VST3 plugins

1. Install the plugin as usual. Most end up in `C:\Program Files\Common Files\VST3`.
2. Choose **Options > Scan for VST3 plugins**. If yours are elsewhere, add the folder under **Options > Plugin folders** first.
3. Add instruments with **Add channel**, and effects with **Add effect** in the mixer.

The scan tests each plugin in a separate process, so a faulty one cannot crash the app. Once a plugin is in use it runs in the same process as SK_DAW, and then a crash can close everything.

## Keyboard shortcuts

They follow FL Studio where the same thing exists here. **F1** shows the full list.

| Key | Action |
|---|---|
| Ctrl+O, Ctrl+S, Ctrl+N, Ctrl+R | Open, save, save new version, export |
| Space, Ctrl+Space, L | Play / stop, play / pause, switch between pattern and song mode |
| F5, F6, F7, F9, Alt+F8 | Playlist, Channels, Piano roll, Mixer, Browser |
| 1 to 9, + and -, F4 | Select pattern, next and previous, next empty |
| P, B, D, T, E, C | Draw, paint, delete, mute, select, slice |
| R, Ctrl+M, Ctrl+T | Record, metronome, typing keyboard to piano |
| Ctrl+drag, Shift+drag, right-click | Select, drag a copy, delete |
| Ctrl+B, Ctrl+U | Duplicate selection, make clips unique |
| Shift+Q, Ctrl+G | Quantize, glue notes |

## Recording audio

- Use headphones, or the microphone also records the song and the metronome.
- A new take from the same place mutes the last one, so you only hear the newest. Record stays armed until you press **R** again.
- Files are saved in `Recordings` beside the project. If the project has not been saved yet, they go in `Documents\SK_DAW\Recordings`.
- Right-click the Record button to choose input, channel, mixer track and count-in.
- What was recorded during the count-in is hidden in front of the clip. Drag its left edge to reveal it. If the clip starts at bar 1, move it to the right first.

## Download

GitHub Actions builds `SK_DAW.exe` on every push. Open **Actions**, choose the newest build with a green check mark, and download **SK_DAW-windows** at the bottom of the page. **SURR-windows-vst3** is in the same place. Unpack the `SURR.vst3` folder into `C:\Program Files\Common Files\VST3` to use the synth in other programs. Windows warns about an unknown publisher, because the file is not signed.

## Build it yourself

You need Visual Studio Community with **Desktop development with C++**, and Git. Open **Developer PowerShell for VS** in the project folder and run:

```powershell
cmake --preset windows
cmake --build --preset windows-release --parallel
.\build\SkDaw_artefacts\Release\SK_DAW.exe
```

The first build downloads JUCE and Tracktion Engine and takes a while. All tests: `ctest --test-dir build -C Release --output-on-failure`

## Structure

| File | Contents |
|---|---|
| `src/song/Song.h` | Our own model: channels, patterns, playlist, mixer. Knows nothing about JUCE or Tracktion |
| `src/song/SongEdits.*`, `SongFile.*` | Changes to a song, and the file format. Also without JUCE |
| `src/song/SongCompiler.*` | The only place that translates the model to Tracktion, so that the engine can be replaced |
| `src/dock/` | The model of the window layout, also without JUCE |
| `src/ui/` | The app: windows, panels, projects, plugins and looks |
| `synth/` | SURR, the synth, with its own tests and README |
| `tests/` | The tests. `CLAUDE.md` says what each one checks |
| `assets/` | The typeface, with source and license |
| `patches/` | Our fixes to JUCE and Tracktion Engine |
| `docs/DESIGN.md` | The rules for looks and windows |

## License

AGPL-3.0-only, see [LICENSE](LICENSE). Uses [JUCE](https://github.com/juce-framework/JUCE) under AGPLv3 and [Tracktion Engine](https://github.com/Tracktion/tracktion_engine) under GPLv3. All built-in sounds are made in code, so no samples are included. Audio is stretched with [Signalsmith Stretch](https://github.com/Signalsmith-Audio/signalsmith-stretch) (MIT), which comes with Tracktion Engine. The typeface is [Geist](https://github.com/vercel/geist-font), under the [SIL Open Font License 1.1](assets/fonts/OFL.txt). SURR uses [Caveat Brush](https://github.com/google/fonts/tree/main/ofl/caveatbrush) under [the same license](synth/assets/fonts/CaveatBrush-OFL.txt), and its pictures are made with CC0 textures, see [synth/assets/README.md](synth/assets/README.md).
