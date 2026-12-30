// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

/** SURR as a part of another program, without a plugin file. Link the library surr_synth, and JUCE itself. */
namespace surr
{
/** Makes the instrument. It is an ordinary AudioProcessor with an editor: notes in, stereo or mono out. */
std::unique_ptr<juce::AudioProcessor> createSynth();

struct PresetInfo
{
    juce::String id;            // stable, for example "bass.kjellerbod". Save this one.
    juce::String name, category, about;
};

/** The presets that come with the synth, in the order they are shown. The categories come in groups. The first one,
    "start.tomtbord", is a plain sine to build from. A new synth starts with "keys.funker". */
const std::vector<PresetInfo>& factoryPresets();

/** Loads one of them. Message thread. False if the processor is not a SURR or the id is unknown. */
bool loadPreset (juce::AudioProcessor&, const juce::String& id);

/** Where the user has put a setting, from 0 to 1. The host's automation does not change it, so this is where the setting
    belongs when the automation is taken away. The index is the one in getParameters(). -1 if it is not a SURR. */
float getChosen (const juce::AudioProcessor&, int parameterIndex);

/** For a host that has kept it. A state only has what was heard when it was made. */
void setChosen (juce::AudioProcessor&, int parameterIndex, float position);

/** The id of the preset that was loaded last. Empty for the user's own sounds. */
juce::String currentPreset (const juce::AudioProcessor&);
}
