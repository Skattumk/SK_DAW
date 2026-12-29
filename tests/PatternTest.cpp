// SPDX-License-Identifier: AGPL-3.0-only
/*  Phase 0, test 1: can multi-channel patterns run on top of Tracktion Engine?

    Every channel plays an "instrument" that writes one single sample per note.
    Channel k on insert i writes 2^-(1 + 8i + k), so each output sample decodes to
    exactly which channels fired and which insert they went through.
*/
#include "TestUtils.h"

using namespace test;

namespace
{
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

    std::unique_ptr<SongCompiler> makeCompiler (te::Edit& edit)
    {
        return std::make_unique<SongCompiler> (edit, [] (te::Edit& e, int channel)
        {
            auto plugin = createPlugin (e, ImpulsePlugin::xmlTypeName);
            dynamic_cast<ImpulsePlugin&> (*plugin).level = std::ldexp (1.0f, -(1 + channel));
            return plugin;
        });
    }

    void addTags (te::Edit& edit, SongCompiler& compiler)
    {
        for (int i = 0; i < 3; ++i)
        {
            auto tag = createPlugin (edit, TagPlugin::xmlTypeName);
            dynamic_cast<TagPlugin&> (*tag).gain = std::ldexp (1.0f, -8 * i);
            compiler.getInsertTrack (i)->pluginList.insertPlugin (tag, 0, nullptr);
        }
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
    auto compilerOwner = makeCompiler (*edit);
    auto& compiler = *compilerOwner;

    compiler.sync (s);
    addTags (*edit, compiler);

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

    s.channels[3].mute = true;
    compiler.sync (s);
    auto withoutChannel3 = s;

    for (auto& pattern : withoutChannel3.patterns)
        pattern.notesByChannel.erase (3);

    compare ("A muted channel is silent, and nothing else changes", expectedHits (withoutChannel3), findHits (run (512)));
    s.channels[3].mute = false;

    const auto onlyInsert = [&s] (int insert)
    {
        auto copy = s;

        for (auto& pattern : copy.patterns)
            std::erase_if (pattern.notesByChannel, [&] (auto& n) { return s.channels[(size_t) n.first].insert != insert; });

        return copy;
    };

    s.inserts[1].solo = true;
    compiler.sync (s);
    compare ("Solo on an insert silences the others", expectedHits (onlyInsert (1)), findHits (run (512)));

    s.inserts[2].solo = s.inserts[2].mute = true;
    compiler.sync (s);
    compare ("Mute wins over solo", expectedHits (onlyInsert (1)), findHits (run (512)));

    for (auto& insert : s.inserts)
        insert.solo = insert.mute = false;

    s.bpm = 131.0;   // still ends inside the rendered 9 seconds
    compiler.sync (s);
    compare ("Changing the tempo moves the clips that are already there", expectedHits (s), findHits (run (512)));

    s.bpm = 140.0;
    compiler.sync (s);
    compare ("Back to the first tempo, with nothing left over", expectedHits (s), findHits (run (512)));

    s.tracks = { { "A" }, { "B" } };
    s.playlist.back().track = 1;
    s.tracks[0].solo = true;
    compiler.sync (song::forPlayback (s));
    auto withoutLane = s;
    withoutLane.playlist.pop_back();
    compare ("Only the soloed playlist lane is played", expectedHits (withoutLane), findHits (run (512)));

    compiler.sync (song::forPlayback (s, 1));
    auto patternAlone = s;
    patternAlone.playlist = { { 1, 1, 0.0 } };
    compare ("Pattern mode plays one pattern alone", expectedHits (patternAlone), findHits (run (512)));

    s.tracks.clear();
    compiler.sync (s);
    compare ("Song mode comes back unchanged", expectedHits (s), findHits (run (512)));

    {
        int created = 0;
        auto counting = std::make_unique<SongCompiler> (*edit, [&created] (te::Edit& e, int) { ++created; return createPlugin (e, ImpulsePlugin::xmlTypeName); });
        auto two = s;
        two.channels.resize (2);
        two.patterns.clear();
        two.playlist.clear();
        counting->sync (two);
        two.channels[1].sound = "other";
        counting->sync (two);
        counting->sync (two);
        check ("A new sound replaces only that channel's instrument", created == 3, juce::String (created) + " created");
    }

    {
        // One note through one insert, where the sound decides how loud it is.
        auto strips = te::Edit::createSingleTrackEdit (engine, te::Edit::EditRole::forRendering);
        song::Song one;
        auto factory = [&one] (te::Edit& e, int channel)
        {
            auto plugin = createPlugin (e, ImpulsePlugin::xmlTypeName);
            dynamic_cast<ImpulsePlugin&> (*plugin).level = one.channels[(size_t) channel].sound == "soft" ? 0.125f : 0.5f;
            return plugin;
        };
        SongCompiler small (*strips, factory);
        one.inserts = { { "Insert" } };
        one.channels = { { "Channel", 0, "loud" } };
        one.patterns = { { "Pattern", 4.0, { { 0, { { 0.5, 0.1, 60, 100 } } } }, 0 } };
        one.playlist = { { 1, 0, 0.0 } };

        const auto measure = [&]
        {
            small.sync (one);
            const auto b = render (*strips, 512, 1.0);
            return std::pair { b.getMagnitude (0, 0, b.getNumSamples()), b.getMagnitude (1, 0, b.getNumSamples()) };
        };
        const auto isAbout = [] (float value, float wanted) { return std::abs (value - wanted) < 0.01f * juce::jmax (0.1f, wanted); };
        const auto describe = [] (std::pair<float, float> p) { return juce::String (p.first, 3) + " and " + juce::String (p.second, 3); };
        const auto normal = measure();
        check ("The note is heard on both sides", normal.first > 0.1f && isAbout (normal.first, normal.second), describe (normal));

        // The master is not part of a render like this. SessionTest listens to it.
        const auto halves = [&] (const juce::String& name, double& volume)
        {
            volume = -6.0206;
            const auto now = measure();
            check (name + " at -6 dB gives half the level", isAbout (now.first, normal.first * 0.5f) && isAbout (now.second, normal.second * 0.5f), describe (now));
            volume = 0.0;
        };
        halves ("A channel", one.channels[0].volumeDb);
        halves ("An insert", one.inserts[0].volumeDb);

        one.channels[0].pan = -1.0;
        auto now = measure();
        check ("A channel panned left is silent on the right", now.first > 0.1f && now.second < 1.0e-4f, describe (now));
        one.channels[0].pan = 0.0;
        one.inserts[0].pan = 1.0;
        now = measure();
        check ("An insert panned right is silent on the left", now.first < 1.0e-4f && now.second > 0.1f, describe (now));
        one.inserts[0].pan = 0.0;

        one.channels[0].sound = "soft";
        now = measure();
        check ("A new sound is heard instead of the old one", isAbout (now.first, normal.first * 0.25f), describe (now));
        one.channels[0].sound = "loud";
        now = measure();
        check ("Everything back to normal gives the same level as at first", isAbout (now.first, normal.first) && isAbout (now.second, normal.second), describe (now));
    }

    // The test above cleared the edit, so build it again for the rest.
    compilerOwner = nullptr;
    compilerOwner = makeCompiler (*edit);
    compilerOwner->sync (s);
    addTags (*edit, *compilerOwner);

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

    compilerOwner = nullptr;
    edit = nullptr;
    return finish();
}
