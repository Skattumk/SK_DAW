// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "song/SongCompiler.h"

/** Our own synth SURR, which the engine runs as if it was a plugin that is installed. So it gets a window, a state in the
    project and automation in the same way as a VST3, but it is always there. */
namespace ui::builtin
{
    /** Teaches the engine to make it. Once for each engine, before a song is opened. */
    void install (te::Engine&);

    juce::PluginDescription describeSurr();

    /** A sound from the library: "surr:" and the id of a preset. */
    bool isSurr (const std::string& sound);

    /** Where the user has put a setting of SURR, from 0 to 1. Nothing if the plugin is something else. */
    std::optional<float> getChosen (const te::ExternalPlugin&, int parameterIndex);
    void setChosen (te::ExternalPlugin&, int parameterIndex, float position);

    /** The note that a sound is listened to with, and that its steps play. A bass is made for low notes. */
    int getStepPitch (const std::string& sound);

    /** An instrument that begins with this sound. The caller gives it an id. */
    song::Plugin createSurr (const std::string& sound);

    /** A file in this folder with one note of it. It is made the first time. */
    juce::File getSurrPreview (const std::string& sound, const juce::File& folder);

    struct Group
    {
        juce::String name;
        std::vector<std::pair<std::string, juce::String>> sounds;       ///< what isSurr() knows, and the name
    };

    /** All presets, in the order they are shown in SURR itself. */
    const std::vector<Group>& getSurrSounds();
}
