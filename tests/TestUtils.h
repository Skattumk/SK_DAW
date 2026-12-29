// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "song/SongCompiler.h"

#include <cmath>
#include <iostream>

namespace test
{
    constexpr double sampleRate = 48000.0;

    struct ImpulsePlugin : te::Plugin
    {
        explicit ImpulsePlugin (te::PluginCreationInfo info) : Plugin (info) {}
        ~ImpulsePlugin() override                                   { notifyListenersOfDeletion(); }

        static constexpr const char* xmlTypeName = "impulseTest";
        static const char* getPluginName()                          { return "Impulse"; }

        juce::String getName() const override                       { return getPluginName(); }
        juce::String getPluginType() override                       { return xmlTypeName; }
        juce::String getSelectableDescription() override            { return getPluginName(); }
        bool isSynth() override                                     { return true; }
        bool takesMidiInput() override                              { return true; }
        bool producesAudioWhenNoAudioInput() override               { return true; }
        int getNumOutputChannelsGivenInputs (int) override          { return 2; }
        BusLayout getBusses() const override                    { return BusLayout::singleStereoInOut(); }
        void initialise (const te::PluginInitialisationInfo&) override {}
        void deinitialise() override                                {}

        void applyToBuffer (const te::PluginRenderContext& fc) override
        {
            if (fc.destBuffer == nullptr)
                return;

            fc.destBuffer->clear (fc.bufferStartSample, fc.bufferNumSamples);

            if (fc.bufferForMidiMessages == nullptr)
                return;

            for (auto& m : *fc.bufferForMidiMessages)
                if (m.isNoteOn())
                    for (int c = fc.destBuffer->getNumChannels(); --c >= 0;)
                        fc.destBuffer->addSample (c, fc.bufferStartSample
                                                       + juce::jlimit (0, fc.bufferNumSamples - 1,
                                                                       juce::roundToInt (m.getTimeStamp() * sampleRate)),
                                                  level);
        }

        float level = 0.5f;
    };

    /** Multiplies by a fixed value, to mark which insert a signal passed through. */
    struct TagPlugin : te::Plugin
    {
        explicit TagPlugin (te::PluginCreationInfo info) : Plugin (info) {}
        ~TagPlugin() override                                       { notifyListenersOfDeletion(); }

        static constexpr const char* xmlTypeName = "tagTest";
        static const char* getPluginName()                          { return "Tag"; }

        juce::String getName() const override                       { return getPluginName(); }
        juce::String getPluginType() override                       { return xmlTypeName; }
        juce::String getSelectableDescription() override            { return getPluginName(); }
        BusLayout getBusses() const override                    { return BusLayout::singleStereoInOut(); }
        void initialise (const te::PluginInitialisationInfo&) override {}
        void deinitialise() override                                {}

        void applyToBuffer (const te::PluginRenderContext& fc) override
        {
            if (fc.destBuffer != nullptr)
                fc.destBuffer->applyGain (fc.bufferStartSample, fc.bufferNumSamples, gain);
        }

        float gain = 1.0f;
    };

    struct Behaviour : SongEngineBehaviour
    {
        bool autoInitialiseDeviceManager() override                 { return false; }
        int getNumberOfCPUsToUseForAudio() override                 { return numThreads; }
        static inline int numThreads = 1;
    };

    inline te::Plugin::Ptr createPlugin (te::Edit& edit, const char* type)
    {
        return edit.getPluginCache().createNewPlugin (type, {});
    }

    inline juce::AudioBuffer<float> render (te::Edit& edit, int blockSize, double seconds, bool withMaster = false)
    {
        juce::TemporaryFile temp (".wav");
        const te::Edit::ScopedRenderStatus status (edit, true);

        te::Renderer::Parameters p (edit);
        p.destFile = temp.getFile();
        p.audioFormat = edit.engine.getAudioFileFormatManager().getWavFormat();
        p.bitDepth = 32;
        p.sampleRateForAudio = sampleRate;
        p.blockSizeForAudio = blockSize;
        p.tracksToDo = te::toBitSet (te::getAllTracks (edit));
        p.time = { tracktion::TimePosition(), tracktion::TimePosition::fromSeconds (seconds) };
        p.canRenderInMono = false;
        p.useMasterPlugins = withMaster;
        p.checkNodesForAudio = false;

        if (auto task = te::render_utils::createRenderTask (p, "test", nullptr, nullptr))
            while (task->runJob() == juce::ThreadPoolJob::jobNeedsRunningAgain) {}

        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (temp.getFile()));

        if (reader == nullptr)
            return {};

        juce::AudioBuffer<float> result ((int) reader->numChannels, (int) reader->lengthInSamples);
        reader->read (&result, 0, result.getNumSamples(), 0, true, true);
        return result;
    }

    inline int failures = 0;

    inline void check (const juce::String& name, bool ok, const juce::String& detail = {})
    {
        std::cout << (ok ? "PASS  " : "FAIL  ") << name
                  << (detail.isEmpty() ? juce::String() : "  (" + detail + ")") << std::endl;
        failures += ok ? 0 : 1;
    }

    inline bool identical (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
    {
        if (a.getNumSamples() == 0 || a.getNumSamples() != b.getNumSamples() || a.getNumChannels() != b.getNumChannels())
            return false;

        for (int c = 0; c < a.getNumChannels(); ++c)
            if (std::memcmp (a.getReadPointer (c), b.getReadPointer (c), sizeof (float) * (size_t) a.getNumSamples()) != 0)
                return false;

        return true;
    }

    inline int finish()
    {
        std::cout << (failures == 0 ? "\nALL PASSED" : "\nFAILED: " + std::to_string (failures)) << std::endl;
        return failures == 0 ? 0 : 1;
    }
}
