# SURR

A toy keyboard that became a synth. Four operators built from partials, a full FM and ring matrix, 64 presets, and an empty one to start from. It is an instrument in SK_DAW, and a VST3 of its own.

## Build and test

```
cmake -S synth -B synth-build -DCMAKE_BUILD_TYPE=Release
cmake --build synth-build --config Release --parallel
ctest --test-dir synth-build -C Release --output-on-failure
```

- JUCE is downloaded, unless a parent project has it already. `-DFETCHCONTENT_SOURCE_DIR_JUCE=...` uses a local copy.
- `SURR_BUILD_PLUGIN` and `SURR_BUILD_TESTS` turn those parts off. `SURR_SANITIZE=ON` finds memory errors (Linux).
- `SurrSoundTest` needs no screen. `SurrEditorTest` needs one, also a simulated one (`xvfb-run`). Both take the name of one part, for example `SurrSoundTest clicks`.
- `SurrEditorTest shots <folder> 125` saves pictures of every page at 125 %. Look at them after every visual change.
- After changes to presets or sound: `python3 tests/analyse.py <SurrLab> presets/factory.txt <work folder>` measures every preset and draws spectrograms. It measures. It does not listen.

## Use it in another program

```cmake
add_subdirectory(synth)
target_link_libraries(my_app PRIVATE surr_synth)     # my_app must have JUCE compiled in
```

```cpp
#include <surr/Surr.h>

auto synth = surr::createSynth();                     // a juce::AudioProcessor with an editor
surr::loadPreset (*synth, "bass.kjellerbod");
for (const auto& p : surr::factoryPresets()) ...      // id, name, category, about
```

The state from `getStateInformation` holds everything, also the size of the window.

## Where things are

| Folder | What |
|---|---|
| `src/engine` | The sound, the parameters and the preset format. No JUCE |
| `src/Processor.*` | Parameters, MIDI, state and presets for the host |
| `src/ui` | The window |
| `presets/factory.txt` | The factory presets, as text |
| `assets` | Pictures and font. `assets/source` makes the pictures |
| `docs` | Research and design |

Read `docs/DESIGN.md` before changing anything. Parameter ids, the order of choices and the default values are in people's songs, and `tests/parameters.txt` keeps an eye on them.
