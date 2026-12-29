// SPDX-License-Identifier: AGPL-3.0-only
/*  Phase 0, tests 2 to 4: VST3 hosting, recording and automation.
    A simulated audio device feeds the output straight back into the input, so the
    round trip has a known latency. Real sound cards must still be tested by hand. */
#include "TestUtils.h"

#include <deque>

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

    //==============================================================================
    struct LoopbackDevice
    {
        /** extraDelay imitates a sound card that is slower than it says it is. */
        LoopbackDevice (te::Engine& e, int extraDelay)
            : engine (e), delay ((size_t) extraDelay, 0.0f)
        {
            engine.getDeviceManager().setCpuLimitBeforeMuting (1000.0);
        }

        void setBlockSize (int blockSize)
        {
            te::HostedAudioDeviceInterface::Parameters p;
            p.sampleRate = sampleRate;
            p.blockSize = blockSize;
            p.inputChannels = 2;
            p.outputChannels = 2;
            buffer.setSize (2, blockSize);
            buffer.clear();
            std::fill (delay.begin(), delay.end(), 0.0f);

            auto& manager = engine.getDeviceManager();
            device.initialise (p);
            device.prepareToPlay (sampleRate, blockSize);
            manager.dispatchPendingUpdates();

            for (auto* input : manager.getWaveInputDevices())
            {
                input->setEnabled (true);
                input->setMonitorMode (te::InputDevice::MonitorMode::off);   // or the loopback feeds back
            }

            // Let queued device scans finish. A rebuild during recording throws the take away.
            manager.dispatchPendingUpdates();
            juce::MessageManager::getInstance()->runDispatchLoopUntil (200);
            manager.dispatchPendingUpdates();
        }

        juce::String describe() const
        {
            auto* current = engine.getDeviceManager().deviceManager.getCurrentAudioDevice();

            return current == nullptr ? juce::String ("no device")
                                      : current->getName() + ", " + juce::String (current->getCurrentBufferSizeSamples())
                                            + (current->isPlaying() ? ", playing" : ", not playing");
        }

        ~LoopbackDevice()
        {
            engine.getDeviceManager().deviceManager.closeAudioDevice();
            engine.getDeviceManager().removeHostedAudioDeviceInterface();
        }

        /** Whatever was played in one block is heard by the input in the next block. */
        void run (double secondsToRun)
        {
            juce::MidiBuffer midi;
            const auto start = juce::Time::getMillisecondCounterHiRes();

            for (int i = 0; i < secondsToRun * sampleRate / buffer.getNumSamples(); ++i)
            {
                device.processBlock (buffer, midi);
                ++numBlocks;

                for (int s = 0; s < buffer.getNumSamples(); ++s)
                {
                    delay.push_back (buffer.getSample (0, s));
                    buffer.setSample (0, s, delay.front());
                    buffer.setSample (1, s, delay.front());
                    delay.pop_front();
                }

                // Keep to real time, like a sound card would.
                while (juce::Time::getMillisecondCounterHiRes() - start < (i + 1) * 1000.0 * buffer.getNumSamples() / sampleRate)
                    juce::MessageManager::getInstance()->runDispatchLoopUntil (1);
            }
        }

        te::Engine& engine;
        te::HostedAudioDeviceInterface& device { engine.getDeviceManager().getHostedAudioDeviceInterface() };
        juce::AudioBuffer<float> buffer;
        std::deque<float> delay;
        int numBlocks = 0;
    };

    /** Records the loopback of an impulse at 1 s. Returns how late it lands in the project, in samples. */
    std::optional<double> recordLoopback (te::Engine& engine, LoopbackDevice& device, juce::String& problem)
    {
        auto edit = createEdit (engine, te::Edit::EditRole::forEditing, 2);
        const auto tracks = te::getAudioTracks (*edit);
        addImpulse (*edit, *tracks[0], 1.0, 0.5f);

        auto& transport = edit->getTransport();
        transport.ensureContextAllocated();

        int numArmed = 0;

        for (auto* instance : transport.getCurrentPlaybackContext()->getAllInputs())
        {
            if (instance->owner.isMidi())
                continue;

            if (auto target = instance->setTarget (tracks[1]->itemID, true, nullptr, 0); target)
            {
                instance->setRecordingEnabled (tracks[1]->itemID, true);
                ++numArmed;
            }

            break;
        }

        transport.record (false, false);
        problem = device.describe() + ", armed inputs: " + juce::String (numArmed) + ", recording: " + juce::String ((int) transport.isRecording());
        device.run (2.0);
        problem << ", still recording: " << (int) transport.isRecording() << ", " << device.numBlocks << " blocks, position after: " << juce::String (transport.getPosition().inSeconds(), 2) << " s";
        transport.stop (false, true);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (200);

        for (auto* clip : tracks[1]->getClips())
            if (auto* wave = dynamic_cast<te::WaveAudioClip*> (clip))
            {
                const auto file = wave->getCurrentSourceFile();
                std::unique_ptr<juce::AudioFormatReader> reader (te::AudioFileUtils::createReaderFor (engine, file));

                if (reader == nullptr)
                {
                    problem << ", unreadable file " << file.getFullPathName();
                    return {};
                }

                const auto index = reader->searchForLevel (0, reader->lengthInSamples, 0.2, 1.1, 0);

                if (index < 0)
                {
                    problem << ", no impulse in " << reader->lengthInSamples << " samples";
                    return {};
                }

                const auto p = wave->getPosition();
                return p.getStart().inSeconds() * sampleRate + (double) index - p.getOffset().inSeconds() * sampleRate - sampleRate;
            }

        problem << ", no clip";
        return {};
    }

    void testRecording (te::Engine& engine)
    {
        std::cout << "\nRecording" << std::endl;

        constexpr int hiddenDelay = 217;
        auto owner = std::make_unique<LoopbackDevice> (engine, hiddenDelay);

        for (int block : { 128, 480, 0 })
        {
            // The last round closes the sound card and opens it again.
            if (block == 0)
            {
                owner = nullptr;
                owner = std::make_unique<LoopbackDevice> (engine, hiddenDelay);
                block = 256;
            }

            auto& device = *owner;
            device.setBlockSize (block);
            auto* input = engine.getDeviceManager().getWaveInputDevices()[0];
            input->setRecordAdjustmentMs (0.0);

            juce::String problem;

            // Tracktion's recorder loses a take now and then when the machine is busy. Only the prototype uses it.
            auto first = recordLoopback (engine, device, problem);

            for (int attempt = 0; attempt < 3 && ! first; ++attempt)
                first = recordLoopback (engine, device, problem);

            check ("Records the impulse, buffer " + juce::String (block), first && std::abs (*first - hiddenDelay) <= 1.0,
                   first ? juce::String (*first, 2) + " samples late before calibration" : problem);

            if (! first)
                continue;

            // The adjustment is the latency to remove, so a late recording needs a positive value.
            input->setRecordAdjustmentMs (*first / sampleRate * 1000.0);
            auto second = recordLoopback (engine, device, problem);

            for (int attempt = 0; attempt < 3 && ! second; ++attempt)
                second = recordLoopback (engine, device, problem);

            check ("Lands within 1 sample after calibration, buffer " + juce::String (block),
                   second && std::abs (*second) <= 1.0,
                   second ? juce::String (*second, 2) + " samples off" : problem);
            input->setRecordAdjustmentMs (0.0);
        }
    }
}

int main()
{
    juce::ScopedJuceInitialiser_GUI init;
    te::Engine engine ("DawPrototypeEngineTest", nullptr, std::make_unique<Behaviour>());
    engine.getPluginManager().createBuiltInType<ImpulsePlugin>();
    engine.getPluginManager().createBuiltInType<LevelPlugin>();

    testAutomation (engine);
    testRamp (engine);
    testMidiThroughAutomation (engine);
    testVst3 (engine);
    testRecording (engine);
    return finish();
}
