// SPDX-License-Identifier: AGPL-3.0-only
/*  Phase 0, test 1: can multi-channel patterns run on top of Tracktion Engine?

    Every channel plays an "instrument" that writes one single sample per note.
    Channel k on insert i writes 2^-(1 + 8i + k), so each output sample decodes to
    exactly which channels fired and which insert they went through.
*/
#include "TestUtils.h"
#include "song/SongEdits.h"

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
            for (const auto& [channel, notes] : s.patterns[(size_t) placement.item].notesByChannel)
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

namespace
{
    /** A song with its own edit, where every sound and every plugin has a level of its own. */
    struct Player
    {
        explicit Player (te::Engine& engine, const song::Song& s) : song (s), edit (te::Edit::createSingleTrackEdit (engine, te::Edit::EditRole::forRendering)),
            compiler (*edit, [this] (te::Edit& e, int c) { return createImpulse (e, std::ldexp (1.0f, -1 - (int) (song.channels[(size_t) c].sound[0] - 'a'))); },
                      { [] (te::Edit& e, const song::Plugin& p) { return p.name == "effect" ? createTag (e, p.id) : createImpulse (e, std::ldexp (1.0f, -5 - p.id % 7)); }, {}, [] (const std::string& sound) { return juce::File (sound); }, {} })
        {
            compiler.sync (song);
        }

        static te::Plugin::Ptr createImpulse (te::Edit& e, float level)
        {
            auto p = createPlugin (e, ImpulsePlugin::xmlTypeName);
            dynamic_cast<ImpulsePlugin&> (*p).level = level;
            return p;
        }

        static te::Plugin::Ptr createTag (te::Edit& e, int id)
        {
            auto p = createPlugin (e, TagPlugin::xmlTypeName);
            dynamic_cast<TagPlugin&> (*p).gain = id % 3 == 0 ? 0.5f : id % 3 == 1 ? 2.0f : 0.25f;
            return p;
        }

        void use (const song::Song& s)
        {
            song = s;
            compiler.sync (song);
        }

        song::Song song;
        std::unique_ptr<te::Edit> edit;
        SongCompiler compiler;
    };

    /** Noise, so that a sound in the wrong place is never mistaken for the right one. */
    juce::AudioBuffer<float> writeNoise (const juce::File& file, double rate, double seconds)
    {
        juce::Random random (3);
        juce::AudioBuffer<float> sound (2, (int) (rate * seconds));

        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < sound.getNumSamples(); ++i)
                sound.setSample (c, i, random.nextFloat() - 0.5f);

        juce::WavAudioFormat format;
        std::unique_ptr<juce::OutputStream> stream (file.createOutputStream());
        auto writer = format.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (32));
        writer->writeFromAudioSampleBuffer (sound, 0, sound.getNumSamples());
        return sound;
    }

    /** The largest difference between a part of what was played and a part of the file. */
    float compareAudio (const juce::AudioBuffer<float>& played, int at, const juce::AudioBuffer<float>& file, int from, int length, float gain = 1.0f)
    {
        float result = 0.0f;

        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < length; ++i)
                result = std::max (result, std::abs (played.getSample (c, at + i) - gain * file.getSample (c, from + i)));

        return result;
    }

    void testAudioClips (te::Engine& engine)
    {
        const juce::TemporaryFile temp (".wav");
        const auto noise = writeNoise (temp.getFile(), sampleRate, 2.0);
        constexpr auto audio = song::Placement::Kind::audio;

        song::Song s;
        s.bpm = 120.0;          // a beat is 24000 samples
        s.inserts = { { "1" }, { "2" } };
        s.tracks = { { "1" } };
        s.channels = { { "a", 0, "a" } };
        s.patterns = { { "1", 4.0 } };
        s.audio = { { "noise", temp.getFile().getFullPathName().toStdString(), 2.0, 1 } };
        s.playlist = { { 1, 0, 1.0, 0, false, audio } };
        Player live (engine, s);
        const auto play = [&] { live.use (s); return render (*live.edit, 512, 5.0); };
        const auto describe = [] (float x) { return "off by " + juce::String (x, 7); };

        const auto whole = play();
        const auto error = compareAudio (whole, 24000, noise, 0, 96000);
        check ("An audio clip plays its file, sample by sample", error < 1.0e-5f, describe (error));
        check ("... and nothing before or after", whole.getMagnitude (0, 24000) == 0.0f && whole.getMagnitude (120000, 120000) == 0.0f);

        song::sliceClip (s, 1, 2.3);
        song::sliceClip (s, 2, 3.7);
        const auto sliced = play();
        const auto difference = compareAudio (sliced, 0, whole, 0, whole.getNumSamples());
        check ("Slicing it changes nothing that is heard", s.playlist.size() == 3 && difference < 1.0e-5f, describe (difference));

        // The middle part goes somewhere else, on its own.
        s.playlist.erase (s.playlist.begin());
        s.playlist.pop_back();
        s.playlist[0].startBeat = 6.0;
        const auto part = play();
        const auto partError = compareAudio (part, 144000 + 200, noise, 31200 + 200, 33600 - 400);
        check ("A part of it plays from the right place in the file", partError < 1.0e-5f && part.getMagnitude (0, 144000) == 0.0f && part.getMagnitude (144000 + 33600 + 1, 40000) == 0.0f, describe (partError));
        check ("... and starts and ends softly", std::abs (part.getSample (0, 144000)) < 0.02f && std::abs (part.getSample (0, 144000 + 33599)) < 0.02f);

        s.bpm = 90.0;           // a beat is 32000 samples
        const auto slower = play();
        const auto slowError = compareAudio (slower, 192000 + 200, noise, 31200 + 200, 33600 - 400);
        check ("Another tempo moves it, but plays it at the same speed", slowError < 1.0e-5f && slower.getMagnitude (0, 192000) == 0.0f, describe (slowError));

        s.bpm = 120.0;
        s.playlist = { { 1, 0, 0.0, 0, false, audio } };
        s.audio[0].volumeDb = -6.0;
        song::Plugin tag;
        tag.id = 1;             // doubles
        tag.type = "vst3";
        tag.name = "effect";
        s.inserts[1].effects = { tag };
        const auto gain = 2.0f * juce::Decibels::decibelsToGain (-6.0f);
        const auto louder = play();
        const auto loudError = compareAudio (louder, 0, noise, 0, 96000, gain);
        check ("Its volume and the effects on its mixer track are heard", loudError < 1.0e-4f, describe (loudError));

        s.audio[0].insert = 0;
        const auto other = play();
        const auto otherError = compareAudio (other, 0, noise, 0, 96000, gain / 2.0f);
        check ("... and it can go to another mixer track", otherError < 1.0e-4f, describe (otherError));

        s.audio[0].pan = -1.0;
        const auto left = play();
        check ("It can be panned", left.getMagnitude (1, 0, 96000) < 1.0e-4f && left.getMagnitude (0, 0, 96000) > 0.2f);

        s.audio[0].sound = "/gone.wav";
        check ("A file that is missing is silent", play().getMagnitude (0, 96000) == 0.0f);

        // Another sample rate: the same length in time.
        const juce::TemporaryFile temp44 (".wav");
        writeNoise (temp44.getFile(), 44100.0, 1.0);
        s.audio[0] = { "44", temp44.getFile().getFullPathName().toStdString(), 1.0 };
        const auto converted = play();
        check ("A file with another sample rate is as long as it should be", converted.getRMSLevel (0, 47000, 900) > 0.1f && converted.getMagnitude (48100, 40000) < 1.0e-4f);
    }

    /** After any row of edits, a song must sound like the same song in an edit that was made from nothing. */
    void testRandomEdits (te::Engine& engine)
    {
        juce::Random random (5);
        song::Song s;
        s.inserts = { { "1" }, { "2" } };
        s.tracks = { { "1" } };
        s.patterns = { { "1", 4.0 } };

        for (int c = 0; c < 4; ++c)
        {
            s.channels.push_back ({ "c" + std::to_string (c), c % 2, std::string (1, (char) ('a' + c)) });
            s.patterns[0].notesByChannel[c] = { { c * 0.5, 0.25, 60, 100 } };
        }

        const juce::TemporaryFile temp (".wav");
        writeNoise (temp.getFile(), sampleRate, 1.0);
        s.audio = { { "noise", temp.getFile().getFullPathName().toStdString(), 1.0, 1, -20.0 } };
        s.playlist = { { 1, 0, 0.0, 0 } };
        Player live (engine, s);
        std::vector<song::Song> history { s };
        int lastId = 0, numSteps = 0, numAudible = 0;
        juce::String wrong;

        const auto plugin = [&] (const char* name) { song::Plugin p; p.id = ++lastId; p.type = "vst3"; p.name = name; return p; };

        for (int i = 0; i < 60 && wrong.isEmpty(); ++i)
        {
            const auto channel = random.nextInt ((int) s.channels.size()), insert = random.nextInt ((int) s.inserts.size() + 1);
            auto& effects = song::getEffects (s, insert);
            const auto what = random.nextInt (14);

            switch (what)
            {
                case 0:     s.channels[(size_t) channel].instrument = plugin ("instrument"); break;
                case 1:     s.channels[(size_t) channel].instrument.reset(); break;
                case 2:
                case 3:     song::moveChannel (s, channel, random.nextInt ((int) s.channels.size())); break;
                case 4:     song::removeChannel (s, channel); break;
                case 5:     if (s.channels.size() < 7) song::cloneChannel (s, channel, ++lastId); break;
                case 6:     if (effects.size() < 6) effects.push_back (plugin ("effect")); break;
                case 7:     if (! effects.empty()) std::rotate (effects.begin(), effects.begin() + 1, effects.end()); break;
                case 8:
                    if (random.nextBool() && s.inserts.size() < 5)
                        s.inserts.push_back ({ "new" });
                    else
                        song::removeInsert (s, insert);
                    break;
                case 9:     s.playlist.push_back ({ song::getFreeId (s.playlist), 0, random.nextInt (8) * 0.25, 0, false, song::Placement::Kind::audio }); break;
                case 10:    song::sliceClip (s, s.playlist[(size_t) random.nextInt ((int) s.playlist.size())].id, random.nextInt (16) * 0.2); break;
                case 11:    song::trimClips (s, { 1, 2, 4 }, random.nextInt (5) * 0.1, random.nextInt (5) * -0.1); break;
                case 12:    s.bpm = 90.0 + random.nextInt (60); break;
                default:    s = history[(size_t) random.nextInt ((int) history.size())]; break;         // undo
            }

            // One plugin can be on its way to another place while the rest stay.
            if (random.nextInt (4) == 0)
                s.channels[(size_t) random.nextInt ((int) s.channels.size())].insert = random.nextInt ((int) s.inserts.size());

            history.push_back (s);
            live.use (s);
            Player fresh (engine, s);
            const auto wanted = render (*fresh.edit, 512, 1.2), actual = render (*live.edit, 512, 1.2);
            numAudible += wanted.getMagnitude (0, wanted.getNumSamples()) > 0.0f ? 1 : 0;
            ++numSteps;

            if (! identical (wanted, actual))
                wrong = "step " + juce::String (i) + ", kind " + juce::String (what);
        }

        check ("After 60 random edits the song sounds as if it was made from nothing", wrong.isEmpty() && numAudible > numSteps / 2, wrong + " " + juce::String (numAudible) + " with sound");
    }

    /** Tracktion leaves out what is above its own limits, and does not say so. */
    void testLimits (te::Engine& engine)
    {
        song::Song s;
        s.inserts = { { "1" } };
        s.tracks = { { "1" } };
        s.patterns = { { "1", 1.0 } };
        s.channels = { { "a", 0, "a" } };
        s.patterns[0].notesByChannel[0] = { { 0.0, 0.25, 60, 100 } };
        s.playlist = { { 1, 0, 0.0, 0 } };
        const auto getPeak = [&] { Player p (engine, s); const auto audio = render (*p.edit, 512, 0.5); return audio.getMagnitude (0, audio.getNumSamples()); };
        const auto before = getPeak();

        // Pairs that double and halve, and one more that halves at the end.
        for (int i = 0; i < 21; ++i)
        {
            song::Plugin p;
            p.id = i % 2 == 0 ? 3 * (i + 1) : 3 * (i + 1) + 1;
            p.type = "vst3";
            p.name = "effect";
            s.inserts[0].effects.push_back (p);
        }

        check ("Every one of 21 effects on a track is heard", std::abs (getPeak() / before - 0.5f) < 0.001f, juce::String (getPeak() / before));

        for (int i = 0; i < 600; ++i)
            s.channels.push_back ({ "x", 0, "b" });

        for (int i = 0; i < 2500; ++i)
            s.playlist.push_back ({ i + 2, 0, (double) i, 0 });

        Player large (engine, s);
        int numClips = 0;

        for (auto* t : te::getAudioTracks (*large.edit))
            numClips += t->getClips().size();

        check ("A song may have many channels and clips", song::isValid (s) && numClips == 2501, juce::String (numClips) + " clips");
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
    testAudioClips (engine);
    testRandomEdits (engine);
    testLimits (engine);
    return finish();
}
