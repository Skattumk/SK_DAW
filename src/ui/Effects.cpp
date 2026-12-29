// SPDX-License-Identifier: AGPL-3.0-only
#include "Effects.h"

namespace effects
{
namespace
{
    const std::vector<Effect>& getTable()
    {
        // The ids are the property names of the engine's own effects. ProjectTest checks that each one is heard.
        static const std::vector<Effect> table {
            { "eq", "EQ", te::EqualiserPlugin::xmlTypeName,
              { { "loFreq", "Bass", 20.0, 2000.0, 80.0, 200.0, Unit::hertz }, { "loGain", "Bass", -20.0, 20.0, 0.0, 0.0, Unit::decibel },
                { "midFreq1", "Lav mellomtone", 40.0, 16000.0, 500.0, 800.0, Unit::hertz }, { "midGain1", "Lav mellomtone", -20.0, 20.0, 0.0, 0.0, Unit::decibel },
                { "midQ1", "Bredde", 0.1, 4.0, 0.5, 1.0, Unit::plain },
                { "midFreq2", "Høy mellomtone", 40.0, 16000.0, 3000.0, 800.0, Unit::hertz }, { "midGain2", "Høy mellomtone", -20.0, 20.0, 0.0, 0.0, Unit::decibel },
                { "midQ2", "Bredde", 0.1, 4.0, 0.5, 1.0, Unit::plain },
                { "hiFreq", "Diskant", 1000.0, 20000.0, 10000.0, 6000.0, Unit::hertz }, { "hiGain", "Diskant", -20.0, 20.0, 0.0, 0.0, Unit::decibel } } },
            { "compressor", "Kompressor", te::CompressorPlugin::xmlTypeName,
              { { "threshold", "Terskel", 0.01, 1.0, 0.5, 0.18, Unit::threshold }, { "ratio", "Styrke", 0.05, 0.95, 0.5, 0.4, Unit::ratio },
                { "attack", "Attack", 0.3, 200.0, 20.0, 20.0, Unit::milliseconds }, { "release", "Release", 10.0, 300.0, 100.0, 100.0, Unit::milliseconds },
                { "outputDb", "Ut", -10.0, 24.0, 0.0, 0.0, Unit::decibel } } },
            { "reverb", "Klang", te::ReverbPlugin::xmlTypeName,
              { { "roomSize", "Rom", 0.0, 1.0, 0.5, 0.5, Unit::percent }, { "damp", "Demping", 0.0, 1.0, 0.5, 0.5, Unit::percent },
                { "width", "Bredde", 0.0, 1.0, 1.0, 0.5, Unit::percent }, { "wet", "Klang", 0.0, 1.0, 0.25, 0.5, Unit::percent },
                { "dry", "Original", 0.0, 1.0, 0.5, 0.5, Unit::percent } } },
            { "delay", "Ekko", te::DelayPlugin::xmlTypeName,
              { { "length", "Tid", 10.0, 2000.0, 240.0, 350.0, Unit::milliseconds }, { "feedback", "Gjentakelser", -30.0, 0.0, -8.0, -8.0, Unit::decibel },
                { "mix", "Blanding", 0.0, 1.0, 0.3, 0.5, Unit::percent } } },
            { "lowpass", "Lavpass-filter", te::LowPassPlugin::xmlTypeName, { { "frequency", "Frekvens", 20.0, 20000.0, 4000.0, 1000.0, Unit::hertz } } },
            { "highpass", "Høypass-filter", te::LowPassPlugin::xmlTypeName, { { "frequency", "Frekvens", 20.0, 20000.0, 150.0, 1000.0, Unit::hertz } } },
            { "chorus", "Chorus", te::ChorusPlugin::xmlTypeName,
              { { "depthMs", "Dybde", 0.1, 20.0, 3.0, 5.0, Unit::milliseconds }, { "speedHz", "Fart", 0.1, 10.0, 1.0, 1.5, Unit::hertz },
                { "width", "Bredde", 0.0, 1.0, 0.5, 0.5, Unit::percent }, { "mixProportion", "Blanding", 0.0, 1.0, 0.5, 0.5, Unit::percent } } },
            { "phaser", "Phaser", te::PhaserPlugin::xmlTypeName,
              { { "depth", "Dybde", 0.0, 12.0, 5.0, 5.0, Unit::plain }, { "rate", "Fart", 0.0, 2.0, 0.4, 0.5, Unit::hertz },
                { "feedback", "Tilbakekobling", 0.0, 0.99, 0.2, 0.5, Unit::percent } } } };
        return table;
    }
}

std::span<const Effect> getAll()        { return getTable(); }

const Effect* find (const std::string& type)
{
    for (auto& e : getTable())
        if (type == e.type)
            return &e;

    return nullptr;
}

double getValue (const song::Plugin& p, const Control& c)
{
    const auto it = p.settings.find (c.id);
    return juce::jlimit (c.low, c.high, it != p.settings.end() ? it->second : c.normal);
}

juce::String describe (const Control& c, double v)
{
    const auto number = [] (double d, int decimals) { return juce::String (d, decimals).replaceCharacter ('.', ','); };

    switch (c.unit)
    {
        case Unit::percent:         return juce::String (juce::roundToInt (v * 100.0)) + " %";
        case Unit::decibel:         return (v > 0.0 ? "+" : "") + number (v, 1) + " dB";
        case Unit::hertz:           return v >= 1000.0 ? number (v / 1000.0, 1) + " kHz" : number (v, v < 20.0 ? 2 : 0) + " Hz";
        case Unit::milliseconds:    return number (v, v < 10.0 ? 1 : 0) + " ms";
        case Unit::threshold:       return number (juce::Decibels::gainToDecibels (v), 1) + " dB";
        case Unit::ratio:           return number (1.0 / v, 1) + " : 1";
        case Unit::plain:           break;
    }

    return number (v, 1);
}

te::Plugin::Ptr create (te::Edit& edit, const Effect& effect)
{
    return edit.getPluginCache().createNewPlugin (effect.engineType, {});
}

void apply (te::Plugin& plugin, const song::Plugin& settings)
{
    const auto* effect = find (settings.type);

    if (effect == nullptr)
        return;

    juce::ValueTree values (te::IDs::PLUGIN);

    for (auto& c : effect->controls)
        values.setProperty (c.id, getValue (settings, c), nullptr);

    // The only one of them that cannot restore itself.
    if (auto* filter = dynamic_cast<te::LowPassPlugin*> (&plugin))
    {
        filter->mode = effect->type;
        filter->frequencyValue = (float) getValue (settings, effect->controls.front());
        filter->frequency->updateFromAttachedValue();
        return;
    }

    plugin.restorePluginStateFromValueTree (values);
}
}
