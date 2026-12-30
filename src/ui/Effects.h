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
        const char* parameter = nullptr;        ///< what the engine calls it, if it can be automated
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

    /** The number that a user types, which is the one that describe() shows. */
    double toTyped (const Control&, double value);
    double fromTyped (const Control&, double typed);

    double getValue (const song::Plugin&, const Control&);
    juce::String describe (const Control&, double value);

    /** From one end of the knob to the other. */
    juce::NormalisableRange<double> getRange (const Control&);

    /** The control with this id, or nullptr. */
    const Control* findControl (const song::Plugin&, const std::string& id);

    te::Plugin::Ptr create (te::Edit&, const Effect&);

    /** Something that can be automated in a VST3. `parameter` must not live longer than the plugin. */
    struct Parameter
    {
        std::string id;                 ///< what the plugin itself calls it
        juce::String name;
        int index = 0;                  ///< in juce::AudioProcessor::getParameters()
        te::AutomatableParameter::Ptr parameter;
    };

    std::vector<Parameter> getParameters (te::Plugin&);

    /** From 0 to 1, where the user has put a knob of a VST3 or SURR, whatever automation does with it. */
    double getUserValue (te::Plugin&, te::AutomatableParameter&);

    /** Where the knobs of a VST3 are that automation turns. What it remembers itself is where the automation had them. */
    void storeKnobs (te::ExternalPlugin&, song::Plugin&, const song::Song&);
    void restoreKnobs (te::ExternalPlugin&, const song::Plugin&);

    /** For automation of one of our own effects, or of a VST3. */
    SongCompiler::PluginFactory::Knob getKnob (te::Plugin&, const song::Plugin&, const std::string& parameter);

    /** Gives the running effect all settings from the song, and normal values for the rest. */
    void apply (te::Plugin&, const song::Plugin&);
}
