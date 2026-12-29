// SPDX-License-Identifier: AGPL-3.0-only
/*  VST3 hosting and automation in Tracktion itself, with our patches. */
#include "TestUtils.h"

using namespace test;

namespace
{
    /** Outputs its parameter as a constant signal, which makes automation directly visible. */
    struct LevelPlugin : te::Plugin
    {
        explicit LevelPlugin (te::PluginCreationInfo info) : Plugin (info)
        {
            value.referTo (state, "value", nullptr, 0.0f);
            level = addParam ("value", "Value", { 0.0f, 1.0f });
            level->attachToCurrentValue (value);
        }

        ~LevelPlugin() override
        {
            notifyListenersOfDeletion();
            level->detachFromCurrentValue();
        }

        static constexpr const char* xmlTypeName = "levelTest";
        static const char* getPluginName()                          { return "Level"; }

        juce::String getName() const override                       { return getPluginName(); }
        juce::String getPluginType() override                       { return xmlTypeName; }
        juce::String getSelectableDescription() override            { return getPluginName(); }
        bool isSynth() override                                     { return true; }
        bool producesAudioWhenNoAudioInput() override               { return true; }
        int getNumOutputChannelsGivenInputs (int) override          { return 2; }
        BusLayout getBusses() const override                        { return BusLayout::singleStereoInOut(); }
        void initialise (const te::PluginInitialisationInfo&) override {}
        void deinitialise() override                                {}

        void applyToBuffer (const te::PluginRenderContext& fc) override
        {
            if (fc.destBuffer != nullptr)
                for (int c = fc.destBuffer->getNumChannels(); --c >= 0;)
                    juce::FloatVectorOperations::fill (fc.destBuffer->getWritePointer (c, fc.bufferStartSample),
                                                       level->getCurrentValue(), fc.bufferNumSamples);
        }

        juce::CachedValue<float> value;
        te::AutomatableParameter::Ptr level;
    };

    tracktion::TimePosition seconds (double s)      { return tracktion::TimePosition::fromSeconds (s); }

    std::unique_ptr<te::Edit> createEdit (te::Engine& engine, te::Edit::EditRole role, int numTracks)
    {
        auto edit = te::Edit::createSingleTrackEdit (engine, role);
        edit->ensureNumberOfAudioTracks (numTracks);
        edit->tempoSequence.getTempo (0)->setBpm (60.0);
        edit->getMasterVolumePlugin()->setVolumeDb (0.0f);
        return edit;
    }

    /** One impulse from the track at the given time. */
    void addImpulse (te::Edit& edit, te::AudioTrack& track, double time, float level)
    {
        auto plugin = createPlugin (edit, ImpulsePlugin::xmlTypeName);
        dynamic_cast<ImpulsePlugin&> (*plugin).level = level;
        track.pluginList.insertPlugin (plugin, 0, nullptr);

        auto clip = track.insertMIDIClip ({ seconds (0.0), seconds (time + 1.0) }, nullptr);
        clip->getSequence().addNote (60, tracktion::BeatPosition::fromBeats (time),
                                     tracktion::BeatDuration::fromBeats (0.1), 100, 0, nullptr);
    }

    int findFirst (const juce::AudioBuffer<float>& b, float value, float tolerance = 1.0e-4f)
    {
        for (int i = 0; i < b.getNumSamples(); ++i)
            if (std::abs (b.getSample (0, i) - value) < tolerance)
                return i;

        return -1;
    }

    //==============================================================================
    void testAutomation (te::Engine& engine)
    {
        std::cout << "\nAutomation" << std::endl;
        auto edit = createEdit (engine, te::Edit::EditRole::forRendering, 1);
        auto plugin = createPlugin (*edit, LevelPlugin::xmlTypeName);
        te::getAudioTracks (*edit)[0]->pluginList.insertPlugin (plugin, 0, nullptr);

        auto& level = *dynamic_cast<LevelPlugin&> (*plugin).level;
        auto& curve = level.getCurve();
        const double steps[] { 0.1003, 0.25, 0.50017, 0.7771 };

        auto position = [&] (double s) -> te::EditPosition
        {
            if (curve.timeBase == te::AutomationCurve::TimeBase::beats)
                return edit->tempoSequence.toBeats (seconds (s));

            return seconds (s);
        };

        // Square wave: jumps between 0 and 1 at each step.
        curve.addPoint (position (0.0), 0.0f, 0.0f, nullptr);

        for (int i = 0; i < 4; ++i)
        {
            curve.addPoint (position (steps[i]), i % 2 == 0 ? 0.0f : 1.0f, 0.0f, nullptr);
            curve.addPoint (position (steps[i]), i % 2 == 0 ? 1.0f : 0.0f, 0.0f, nullptr);
        }

        level.updateStream();
        edit->dispatchPendingUpdatesSynchronously();
        juce::AudioBuffer<float> reference;

        for (int block : { 512, 64, 100, 1024 })
        {
            const auto output = render (*edit, block, 1.0);
            int maxError = 0, found = 0;

            for (int i = 1; i < output.getNumSamples(); ++i)
                if (std::abs (output.getSample (0, i) - output.getSample (0, i - 1)) > 0.5f && found < 4)
                    maxError = std::max (maxError, std::abs (i - (int) std::ceil (steps[found++] * sampleRate)));

            check ("Steps land on the right sample, buffer " + juce::String (block), found == 4 && maxError <= 1,
                   juce::String (found) + "/4 steps, max error " + juce::String (maxError) + " samples");

            if (reference.getNumSamples() == 0)
                reference = output;
            else
                check ("Same output as buffer 512", identical (reference, output));
        }
    }

    /** A ramp is updated in steps of at most 128 samples, so it may lag by one step but no more. */
    void testRamp (te::Engine& engine)
    {
        auto edit = createEdit (engine, te::Edit::EditRole::forRendering, 1);
        auto plugin = createPlugin (*edit, LevelPlugin::xmlTypeName);
        te::getAudioTracks (*edit)[0]->pluginList.insertPlugin (plugin, 0, nullptr);

        auto& level = *dynamic_cast<LevelPlugin&> (*plugin).level;
        level.getCurve().addPoint (seconds (0.0), 0.0f, 0.0f, nullptr);
        level.getCurve().addPoint (seconds (1.0), 1.0f, 0.0f, nullptr);
        level.updateStream();
        edit->dispatchPendingUpdatesSynchronously();

        for (int block : { 512, 100, 480 })
        {
            const auto output = render (*edit, block, 1.0);
            double maxError = 0.0;

            for (int i = 0; i < output.getNumSamples(); ++i)
                maxError = std::max (maxError, std::abs (output.getSample (0, i) - i / sampleRate));

            check ("Ramp stays within one 128-sample step, buffer " + juce::String (block),
                   output.getNumSamples() > 0 && maxError <= 128.0 / sampleRate + 1.0e-5, "max error " + juce::String (maxError, 5));
        }
    }

    /** An automated plugin in front of an instrument must not move the notes. */
    void testMidiThroughAutomation (te::Engine& engine)
    {
        auto edit = createEdit (engine, te::Edit::EditRole::forRendering, 1);
        auto* track = te::getAudioTracks (*edit)[0];
        addImpulse (*edit, *track, 0.5037, 0.5f);

        auto plugin = createPlugin (*edit, LevelPlugin::xmlTypeName);
        track->pluginList.insertPlugin (plugin, 0, nullptr);
        auto& level = *dynamic_cast<LevelPlugin&> (*plugin).level;

        // Always silent, but automated, so its blocks are split.
        for (double t : { 0.0, 0.3, 0.6 })
            level.getCurve().addPoint (seconds (t), 0.0f, 0.0f, nullptr);

        level.updateStream();
        edit->dispatchPendingUpdatesSynchronously();
        const auto expected = juce::roundToInt (0.5037 * sampleRate);

        for (int block : { 512, 100, 480, 1024 })
        {
            const auto position = findFirst (render (*edit, block, 1.0), 0.5f);
            check ("Notes keep their place after an automated plugin, buffer " + juce::String (block), position == expected,
                   position < 0 ? juce::String ("not found") : "error " + juce::String (position - expected) + " samples");
        }
    }

    //==============================================================================
    te::ExternalPlugin* getExternal (te::Edit& edit)
    {
        for (auto* p : te::getAllPlugins (edit, false))
            if (auto* external = dynamic_cast<te::ExternalPlugin*> (p))
                return external;

        return nullptr;
    }

    void testVst3 (te::Engine& engine)
    {
        std::cout << "\nVST3" << std::endl;
        auto& manager = engine.getPluginManager();
        juce::OwnedArray<juce::PluginDescription> found;

        for (auto* format : manager.pluginFormatManager.getFormats())
            if (format->getName() == "VST3")
                manager.knownPluginList.scanAndAddFile (TEST_EFFECT_PATH, true, found, *format);

        check ("Finds the plugin", found.size() == 1);

        if (found.isEmpty())
            return;

        auto edit = createEdit (engine, te::Edit::EditRole::forRendering, 2);
        const auto tracks = te::getAudioTracks (*edit);
        addImpulse (*edit, *tracks[0], 0.5, 0.5f);
        addImpulse (*edit, *tracks[1], 0.5, 0.25f);
        tracks[1]->pluginList.insertPlugin (te::ExternalPlugin::create (engine, *found[0]), 1);

        auto* external = getExternal (*edit);
        check ("Loads the plugin", external != nullptr && external->getAudioPluginInstance() != nullptr,
               external != nullptr ? external->getLoadError() : juce::String());

        if (external == nullptr || external->getAudioPluginInstance() == nullptr)
            return;

        // Track 2 is delayed 333 samples by the plugin. With compensation both impulses land together.
        const auto expected = (int) (0.5 * sampleRate);
        auto describe = [&] (const juce::AudioBuffer<float>& b, float value)
        {
            const auto position = findFirst (b, value);
            check ("Impulses line up through 333 samples of plugin latency", position == expected,
                   position < 0 ? juce::String ("not found") : "error " + juce::String (position - expected) + " samples");
        };

        describe (render (*edit, 512, 1.0), 0.75f);

        auto setGain = [] (te::ExternalPlugin& p, float value)
        {
            for (auto* parameter : p.getAutomatableParameters())
                if (parameter->getParameterName() == "Gain")
                    parameter->setParameter (value, juce::sendNotificationSync);
        };

        setGain (*external, 0.5f);
        const auto before = render (*edit, 512, 1.0);
        check ("Parameter changes reach the plugin", findFirst (before, 0.625f) == expected);

        // Save, close, reopen.
        edit->flushState();
        const auto xml = edit->state.toXmlString();
        edit = nullptr;
        edit = te::Edit::createEdit ({ engine, juce::ValueTree::fromXml (xml), te::ProjectItemRef(), te::Edit::EditRole::forRendering });

        // The test instruments do not save their level, so set those again.
        int index = 0;
        for (auto* p : te::getAllPlugins (*edit, false))
            if (auto* impulse = dynamic_cast<ImpulsePlugin*> (p))
                impulse->level = index++ == 0 ? 0.5f : 0.25f;

        check ("Same sound after saving and reopening", identical (before, render (*edit, 512, 1.0)));
    }
}

int main()
{
    juce::ScopedJuceInitialiser_GUI init;
    te::Engine engine ("SkDawEngineTest", nullptr, std::make_unique<Behaviour>());
    engine.getPluginManager().createBuiltInType<ImpulsePlugin>();
    engine.getPluginManager().createBuiltInType<LevelPlugin>();

    testAutomation (engine);
    testRamp (engine);
    testMidiThroughAutomation (engine);
    testVst3 (engine);
    return finish();
}
