// SPDX-License-Identifier: AGPL-3.0-only
/*  Phase 0, test 1: can multi-channel patterns run on top of Tracktion Engine?

    Every channel plays an "instrument" that writes one single sample per note.
    Channel k on insert i writes 2^-(1 + 8i + k), so each output sample decodes to
    exactly which channels fired and which insert they went through.
*/
#include "song/SongCompiler.h"

#include <cmath>
#include <iostream>

namespace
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

    struct Behaviour : te::EngineBehaviour
    {
        bool autoInitialiseDeviceManager() override                 { return false; }
        int getNumberOfCPUsToUseForAudio() override                 { return numThreads; }
        static inline int numThreads = 1;
    };

    te::Plugin::Ptr createPlugin (te::Edit& edit, const char* type)
    {
        return edit.getPluginCache().createNewPlugin (type, {});
    }

    juce::AudioBuffer<float> render (te::Edit& edit, int blockSize, double seconds)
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

    using Hits = std::vector<std::pair<int, float>>;   // sample position, value

    Hits findHits (const juce::AudioBuffer<float>& b)
    {
        Hits hits;

        if (b.getNumChannels() > 0)
            for (int i = 0; i < b.getNumSamples(); ++i)
                if (auto v = b.getSample (0, i); v != 0.0f)
                    hits.emplace_back (i, v);

        return hits;
    }

    /** What the song should sound like, worked out without the engine. */
    Hits expectedHits (const song::Song& s)
    {
        std::map<int, float> sum;

        for (const auto& placement : s.playlist)
            for (const auto& [channel, notes] : s.patterns[(size_t) placement.pattern].notesByChannel)
                for (const auto& n : notes)
                {
                    const auto seconds = (placement.startBeat + n.startBeat) * 60.0 / s.bpm;
                    const auto insert = s.channels[(size_t) channel].insert;
                    sum[(int) std::lround (seconds * sampleRate)] += std::ldexp (1.0f, -(1 + 8 * insert + channel));
                }

        return { sum.begin(), sum.end() };
    }

    int failures = 0;

    void check (const juce::String& name, bool ok, const juce::String& detail = {})
    {
        std::cout << (ok ? "PASS  " : "FAIL  ") << name
                  << (detail.isEmpty() ? juce::String() : "  (" + detail + ")") << std::endl;
        failures += ok ? 0 : 1;
    }

    void compare (const juce::String& name, const Hits& expected, const Hits& actual)
    {
        int wrongValue = 0, maxOffset = 0;

        for (size_t i = 0; i < std::min (expected.size(), actual.size()); ++i)
        {
            wrongValue += expected[i].second != actual[i].second ? 1 : 0;
            maxOffset = std::max (maxOffset, std::abs (expected[i].first - actual[i].first));
        }

        check (name, expected.size() == actual.size() && wrongValue == 0 && maxOffset == 0,
               juce::String (actual.size()) + "/" + juce::String (expected.size()) + " hits, "
                 + juce::String (wrongValue) + " wrong channel/insert, max timing error "
                 + juce::String (maxOffset) + " samples");
    }

    bool identical (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
    {
        if (a.getNumSamples() == 0 || a.getNumSamples() != b.getNumSamples() || a.getNumChannels() != b.getNumChannels())
            return false;

        for (int c = 0; c < a.getNumChannels(); ++c)
            if (std::memcmp (a.getReadPointer (c), b.getReadPointer (c), sizeof (float) * (size_t) a.getNumSamples()) != 0)
                return false;

        return true;
    }

    song::Song createSong()
    {
        song::Song s;
        s.bpm = 140.0;   // a 1/16 step is 5142.857... samples, so rounding is really tested
        s.inserts = { { "Drums" }, { "Hats" }, { "Bass" } };

        for (int i = 0; i < 8; ++i)
            s.channels.push_back ({ "Channel " + std::to_string (i + 1), i % 3 });

        song::Pattern a { "Pattern 1", 4.0, {} };

        for (int channel = 0; channel < 8; ++channel)
            for (int step = 0; step < 16; ++step)
                if ((step * (channel + 3)) % (channel + 4) < 2)
                    a.notesByChannel[channel].push_back ({ step * 0.25, 0.125, 36 + channel, 100 });

        song::Pattern b { "Pattern 2", 4.0, {} };
        b.notesByChannel[0] = { { 0.1, 0.05, 48, 100 }, { 2.6, 0.05, 48, 100 } };
        b.notesByChannel[5] = { { 1.35, 0.05, 48, 100 } };

        s.patterns = { a, b };
        s.playlist = { { 1, 0, 0.0 }, { 2, 0, 8.0 }, { 3, 0, 13.0 } };
        return s;
    }
}

int main()
{
    juce::ScopedJuceInitialiser_GUI init;
    te::Engine engine ("DawPrototypePatternTest", nullptr, std::make_unique<Behaviour>());
    engine.getPluginManager().createBuiltInType<ImpulsePlugin>();
    engine.getPluginManager().createBuiltInType<TagPlugin>();

    auto edit = te::Edit::createSingleTrackEdit (engine, te::Edit::EditRole::forRendering);
    auto s = createSong();

    // The compiler holds clips that belong to the edit, so it must be destroyed first.
    auto compilerOwner = std::make_unique<SongCompiler> (*edit, [] (te::Edit& e, int channel)
    {
        auto plugin = createPlugin (e, ImpulsePlugin::xmlTypeName);
        dynamic_cast<ImpulsePlugin&> (*plugin).level = std::ldexp (1.0f, -(1 + channel));
        return plugin;
    });
    auto& compiler = *compilerOwner;

    compiler.sync (s);

    for (int i = 0; i < 3; ++i)
    {
        auto tag = createPlugin (*edit, TagPlugin::xmlTypeName);
        dynamic_cast<TagPlugin&> (*tag).gain = std::ldexp (1.0f, -8 * i);
        compiler.getInsertTrack (i)->pluginList.insertPlugin (tag, 0, nullptr);
    }

    constexpr double seconds = 9.0;
    auto run = [&] (int block) { return render (*edit, block, seconds); };

    compare ("8 channels, 3 inserts, 1 pattern placed 3 times", expectedHits (s), findHits (run (512)));

    s.patterns[0].notesByChannel[2].push_back ({ 3.6, 0.1, 38, 100 });
    compiler.sync (s);
    check ("Editing the pattern touches one clip per placement", compiler.getNumClipsTouched() == 3,
           juce::String (compiler.getNumClipsTouched()) + " clips");
    compare ("The edit is heard in all 3 placements", expectedHits (s), findHits (run (512)));

    s.playlist.push_back ({ 4, 1, 0.0 });
    s.playlist.push_back ({ 5, 1, 13.0 });
    compiler.sync (s);
    compare ("Two patterns overlap on the same channels", expectedHits (s), findHits (run (512)));

    s.playlist[1].startBeat = 7.25;
    s.playlist.erase (s.playlist.begin());
    compiler.sync (s);
    compare ("Moving and deleting placements", expectedHits (s), findHits (run (512)));

    s.channels[4].insert = 2;
    compiler.sync (s);
    compare ("Re-routing a channel to another insert", expectedHits (s), findHits (run (512)));

    const auto reference = run (512);

    for (int block : { 64, 333, 1024 })
        check ("Same output with a buffer of " + juce::String (block), identical (reference, run (block)));

    for (int threads : { 2, 4, 8 })
    {
        Behaviour::numThreads = threads;
        bool ok = true;

        for (int i = 0; i < 5; ++i)
            ok = ok && identical (reference, run (128));

        check ("Same output with " + juce::String (threads) + " threads, 5 renders", ok);
    }

    std::cout << (failures == 0 ? "\nALL PASSED" : "\nFAILED: " + std::to_string (failures)) << std::endl;
    compilerOwner = nullptr;
    edit = nullptr;
    return failures == 0 ? 0 : 1;
}
