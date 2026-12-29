// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "song/SongCompiler.h"

#include <span>

/** Our own effects: which ones there are, and what can be turned in each. They run in the engine. */
namespace effects
{
    enum class Unit { percent, decibel, hertz, milliseconds, ratio, plain, threshold };

    struct Control
    {
        const char* id;             ///< the name of the setting, in the song and in the engine
        const char* name;           ///< in UTF-8
        double low, high, normal;
        double centre;              ///< the value in the middle of the knob
        Unit unit;
    };

    struct Effect
    {
        const char* type;           ///< in the song
        const char* name;           ///< in UTF-8
        const char* engineType;
        std::vector<Control> controls;
    };

    std::span<const Effect> getAll();
    const Effect* find (const std::string& type);

    double getValue (const song::Plugin&, const Control&);
    juce::String describe (const Control&, double value);

    te::Plugin::Ptr create (te::Edit&, const Effect&);

    /** Gives the running effect all settings from the song, and normal values for the rest. */
    void apply (te::Plugin&, const song::Plugin&);
}
