// SPDX-License-Identifier: AGPL-3.0-only
#include "Effects.h"
#include "BuiltIn.h"

namespace effects
{
namespace
{
    const std::vector<Effect>& getTable()
    {
        // The ids are the property names of the engine's own effects. ProjectTest checks that each one is heard.
        static const std::vector<Effect> table {
            { "eq", "EQ", te::EqualiserPlugin::xmlTypeName,
              { { "loFreq", "Bass", 20.0, 2000.0, 80.0, 200.0, Unit::hertz, "Low-pass freq" }, { "loGain", "Bass", -20.0, 20.0, 0.0, 0.0, Unit::decibel, "Low-pass gain" },
                { "midFreq1", "Lav mellomtone", 40.0, 16000.0, 500.0, 800.0, Unit::hertz, "Mid freq 1" }, { "midGain1", "Lav mellomtone", -20.0, 20.0, 0.0, 0.0, Unit::decibel, "Mid gain 1" },
                { "midQ1", "Bredde", 0.1, 4.0, 0.5, 1.0, Unit::plain, "Mid Q 1" },
                { "midFreq2", "Høy mellomtone", 40.0, 16000.0, 3000.0, 800.0, Unit::hertz, "Mid freq 2" }, { "midGain2", "Høy mellomtone", -20.0, 20.0, 0.0, 0.0, Unit::decibel, "Mid gain 2" },
                { "midQ2", "Bredde", 0.1, 4.0, 0.5, 1.0, Unit::plain, "Mid Q 2" },
                { "hiFreq", "Diskant", 1000.0, 20000.0, 10000.0, 6000.0, Unit::hertz, "High-pass freq" }, { "hiGain", "Diskant", -20.0, 20.0, 0.0, 0.0, Unit::decibel, "High-pass gain" } } },
            { "compressor", "Kompressor", te::CompressorPlugin::xmlTypeName,
              { { "threshold", "Terskel", 0.01, 1.0, 0.5, 0.18, Unit::threshold, "threshold" }, { "ratio", "Styrke", 0.05, 0.95, 0.5, 0.4, Unit::ratio, "ratio" },
                { "attack", "Attack", 0.3, 200.0, 20.0, 20.0, Unit::milliseconds, "attack" }, { "release", "Release", 10.0, 300.0, 100.0, 100.0, Unit::milliseconds, "release" },
                { "outputDb", "Ut", -10.0, 24.0, 0.0, 0.0, Unit::decibel, "output gain" } } },
            { "reverb", "Klang", te::ReverbPlugin::xmlTypeName,
              { { "roomSize", "Rom", 0.0, 1.0, 0.5, 0.5, Unit::percent, "room size" }, { "damp", "Demping", 0.0, 1.0, 0.5, 0.5, Unit::percent, "damping" },
                { "width", "Bredde", 0.0, 1.0, 1.0, 0.5, Unit::percent, "width" }, { "wet", "Klang", 0.0, 1.0, 0.25, 0.5, Unit::percent, "wet level" },
                { "dry", "Original", 0.0, 1.0, 0.5, 0.5, Unit::percent, "dry level" } } },
            { "delay", "Ekko", te::DelayPlugin::xmlTypeName,
              { { "length", "Tid", 10.0, 2000.0, 240.0, 350.0, Unit::milliseconds }, { "feedback", "Gjentakelser", -30.0, 0.0, -8.0, -8.0, Unit::decibel, "feedback" },
                { "mix", "Blanding", 0.0, 1.0, 0.3, 0.5, Unit::percent, "mix proportion" } } },
            { "lowpass", "Lavpass-filter", te::LowPassPlugin::xmlTypeName, { { "frequency", "Frekvens", 20.0, 20000.0, 4000.0, 1000.0, Unit::hertz, "frequency" } } },
            { "highpass", "Høypass-filter", te::LowPassPlugin::xmlTypeName, { { "frequency", "Frekvens", 20.0, 20000.0, 150.0, 1000.0, Unit::hertz, "frequency" } } },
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

juce::NormalisableRange<double> getRange (const Control& c)
{
    juce::NormalisableRange<double> range (c.low, c.high);
    range.setSkewForCentre (juce::jlimit (c.low + (c.high - c.low) * 0.001, c.high * 0.999, c.centre));
    return range;
}

const Control* findControl (const song::Plugin& p, const std::string& id)
{
    if (const auto* effect = find (p.type))
        for (auto& c : effect->controls)
            if (id == c.id)
                return &c;

    return nullptr;
}

std::vector<Parameter> getParameters (te::Plugin& plugin)
{
    std::vector<Parameter> result;
    auto* external = dynamic_cast<te::ExternalPlugin*> (&plugin);
    auto* instance = external != nullptr ? external->getAudioPluginInstance() : nullptr;

    if (instance == nullptr)
        return result;

    // The engine numbers them. The plugin's own names for them stay the same when a new version has more.
    // There can be thousands, so each list is gone through once.
    std::map<int, te::AutomatableParameter::Ptr> running;

    for (auto* p : external->getAutomatableParameters())
        if (p->paramID.containsOnly ("0123456789"))
            running.emplace (p->paramID.getIntValue(), p);

    for (int i = 0; i < instance->getParameters().size(); ++i)
        if (auto* p = instance->getParameters()[i]; p->isAutomatable())
            if (auto* hosted = dynamic_cast<juce::HostedAudioProcessorParameter*> (p))
                if (const auto found = running.find (i); found != running.end())
                    result.push_back ({ hosted->getParameterID().toStdString(), hosted->getName (60), i, found->second });

    return result;
}

static te::AutomatableParameter::Ptr findParameter (te::ExternalPlugin& plugin, const std::string& name)
{
    const auto id = juce::String::fromUTF8 (name.c_str());

    if (auto* instance = plugin.getAudioPluginInstance())
        for (int i = 0; i < instance->getParameters().size(); ++i)
            if (auto* p = instance->getParameters()[i]; p->isAutomatable())
                if (auto* hosted = dynamic_cast<juce::HostedAudioProcessorParameter*> (p); hosted != nullptr && hosted->getParameterID() == id)
                    return plugin.getAutomatableParameterByID (juce::String (i));

    return {};
}

double getUserValue (te::Plugin& plugin, te::AutomatableParameter& p)
{
    const auto toValue = [&] { return p.valueRange.convertTo0to1 (p.getCurrentExplicitValue()); };

    // SURR knows this itself. It has an undo and sounds of its own, and the engine only hears what comes out of them.
    if (auto* external = dynamic_cast<te::ExternalPlugin*> (&plugin); external != nullptr && p.paramID.containsOnly ("0123456789"))
        if (const auto chosen = ui::builtin::getChosen (*external, p.paramID.getIntValue()); chosen && std::abs (*chosen - toValue()) > 1.0e-6f)
            p.setParameter (p.valueRange.convertFrom0to1 (*chosen), juce::dontSendNotification);

    const auto value = (double) toValue();
    return std::isfinite (value) ? juce::jlimit (0.0, 1.0, value) : 0.0;
}

void storeKnobs (te::ExternalPlugin& plugin, song::Plugin& p, const song::Song& s)
{
    p.settings.clear();

    for (auto& a : s.automation)
        if (a.target.kind == song::Target::Kind::plugin && a.target.index == p.id)
            if (const auto parameter = findParameter (plugin, a.target.parameter))
                p.settings[a.target.parameter] = getUserValue (plugin, *parameter);
}

void restoreKnobs (te::ExternalPlugin& plugin, const song::Plugin& p)
{
    for (auto& [id, value] : p.settings)
        if (const auto parameter = findParameter (plugin, id))
        {
            const auto position = juce::jlimit (0.0f, 1.0f, (float) value);
            ui::builtin::setChosen (plugin, parameter->paramID.getIntValue(), position);
            parameter->setParameter (parameter->valueRange.convertFrom0to1 (position), juce::dontSendNotification);
        }
}

SongCompiler::PluginFactory::Knob getKnob (te::Plugin& plugin, const song::Plugin& p, const std::string& id)
{
    if (p.keepsState())
    {
        auto* external = dynamic_cast<te::ExternalPlugin*> (&plugin);

        if (const auto parameter = external != nullptr ? findParameter (*external, id) : nullptr)
            return { parameter, [range = parameter->valueRange] (double v) { return range.convertFrom0to1 ((float) v); }, true, getUserValue (plugin, *parameter) };

        return {};
    }

    const auto* control = findControl (p, id);

    if (control == nullptr || control->parameter == nullptr)
        return {};

    const auto range = getRange (*control);
    return { plugin.getAutomatableParameterByID (control->parameter), [range] (double v) { return (float) range.convertFrom0to1 (v); }, range.skew == 1.0, range.convertTo0to1 (getValue (p, *control)) };
}

double toTyped (const Control& c, double v)
{
    switch (c.unit)
    {
        case Unit::percent:     return v * 100.0;
        case Unit::threshold:   return juce::Decibels::gainToDecibels (v);
        case Unit::ratio:       return 1.0 / v;
        default:                return v;
    }
}

double fromTyped (const Control& c, double typed)
{
    switch (c.unit)
    {
        case Unit::percent:     return typed / 100.0;
        case Unit::threshold:   return juce::Decibels::decibelsToGain (typed);
        case Unit::ratio:       return typed > 0.0 ? 1.0 / typed : c.high;
        default:                return typed;
    }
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
