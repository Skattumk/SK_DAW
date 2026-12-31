// SPDX-License-Identifier: AGPL-3.0-only
/*  Phase 0, test 1: can multi-channel patterns run on top of Tracktion Engine?

    Every channel plays an "instrument" that writes one single sample per note.
    Channel k on insert i writes 2^-(1 + 8i + k), so each output sample decodes to
    exactly which channels fired and which insert they went through.
*/
#include "MidiProbe.h"
#include "song/SongEdits.h"

#include <thread>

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
                    if (n.startBeat < placement.offset || (placement.length > 0.0 && n.startBeat >= placement.offset + placement.length))
                        continue;

                    const auto seconds = (placement.startBeat + n.startBeat - placement.offset) * 60.0 / s.bpm;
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
        using Stretch = std::function<std::shared_ptr<const stretcher::Copy> (const juce::File&, double)>;

        explicit Player (te::Engine& engine, const song::Song& s, Stretch stretch = {}) : song (s), edit (te::Edit::createSingleTrackEdit (engine, te::Edit::EditRole::forRendering)),
            compiler (*edit, [this] (te::Edit& e, int c) { return createImpulse (e, std::ldexp (1.0f, -1 - (int) (song.channels[(size_t) c].sound[0] - 'a'))); },
                      { [] (te::Edit& e, const song::Plugin& p) { return p.name == "effect" ? createTag (e, p.id) : createImpulse (e, std::ldexp (1.0f, -5 - p.id % 7)); }, {}, [] (const std::string& sound) { return juce::File (sound); }, std::move (stretch), {} })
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
        file.deleteFile();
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

    //==============================================================================
    void writeSound (const juce::File& file, const juce::AudioBuffer<float>& sound, double rate)
    {
        juce::WavAudioFormat format;
        file.deleteFile();
        std::unique_ptr<juce::OutputStream> stream (file.createOutputStream());
        format.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (sound.getNumChannels()).withBitsPerSample (32))
            ->writeFromAudioSampleBuffer (sound, 0, sound.getNumSamples());
    }

    /** 32 bits with anything in them */
    void writeFloats (const juce::File& file, const juce::AudioBuffer<float>& sound, double rate)
    {
        juce::WavAudioFormat format;
        file.deleteFile();
        std::unique_ptr<juce::OutputStream> stream (file.createOutputStream());
        format.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (sound.getNumChannels()).withBitsPerSample (32)
                                            .withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint))
            ->writeFromAudioSampleBuffer (sound, 0, sound.getNumSamples());
    }

    juce::AudioBuffer<float> readSound (const juce::File& file)
    {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        const std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
        juce::AudioBuffer<float> sound (reader != nullptr ? (int) reader->numChannels : 1, reader != nullptr ? (int) reader->lengthInSamples : 0);

        if (reader != nullptr)
            reader->read (&sound, 0, sound.getNumSamples(), 0, true, true);

        return sound;
    }

    /** Hits with a thump and some noise in them, with a tone below that goes on. */
    juce::AudioBuffer<float> makeLoop (double rate, double seconds, const std::vector<double>& hits, float tone)
    {
        juce::Random random (5);
        juce::AudioBuffer<float> sound (2, (int) std::lround (rate * seconds));

        for (int i = 0; i < sound.getNumSamples(); ++i)
            for (int c = 0; c < 2; ++c)
                sound.setSample (c, i, tone * (float) std::sin (juce::MathConstants<double>::twoPi * 220.0 * i / rate));

        for (auto hit : hits)
            for (int i = 0, start = (int) std::lround (hit * rate); i < (int) (0.2 * rate) && start + i < sound.getNumSamples(); ++i)
            {
                const auto t = i / rate;
                const auto x = (float) (0.4 * std::exp (-t * 30.0) * std::cos (juce::MathConstants<double>::twoPi * 90.0 * t) + 0.5 * std::exp (-t * 60.0) * (random.nextFloat() - 0.5f));

                for (int c = 0; c < 2; ++c)
                    sound.addSample (c, start + i, x);
            }

        return sound;
    }

    /** From -1 to 1: 1 is the same but for the level. */
    double getLikeness (const juce::AudioBuffer<float>& a, int from, const juce::AudioBuffer<float>& b, int to, int length)
    {
        double ab = 0.0, aa = 1.0e-12, bb = 1.0e-12;

        for (int i = 0; i < length; ++i)
        {
            const double x = a.getSample (0, from + i), y = to + i >= 0 && to + i < b.getNumSamples() ? b.getSample (0, to + i) : 0.0f;
            ab += x * y;
            aa += x * x;
            bb += y * y;
        }

        return ab / std::sqrt (aa * bb);
    }

    void testStretcher()
    {
        std::cout << "\nStretching" << std::endl;
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        const juce::TemporaryFile source (".wav"), target (".wav");
        const std::vector<double> hits { 0.0, 0.25, 0.5, 0.625, 0.75, 1.0, 1.25, 1.5, 1.75 };
        juce::String wrongLength, moved, soft, early;

        for (auto tone : { 0.0f, 0.05f })
        {
            const auto loop = makeLoop (44100.0, 2.0, hits, tone);
            writeSound (source.getFile(), loop, 44100.0);

            for (auto speed : { 0.5, 0.8, 0.97, 1.07, 1.5, 2.0 })
            {
                const auto result = stretcher::render (formats, source.getFile(), target.getFile(), speed);
                const auto sound = readSound (target.getFile());
                const auto name = " " + juce::String (speed, 2) + (tone > 0.0f ? " with a tone" : "");

                if (result.failed() || sound.getNumSamples() != (int) std::lround (88200.0 / speed))
                    wrongLength << name << ": " << sound.getNumSamples();

                for (auto hit : hits)
                {
                    const auto from = (int) std::lround (hit * 44100.0), to = (int) std::lround (hit * 44100.0 / speed);
                    double best = 0.0;
                    int where = 0;

                    for (int offset = -60; offset <= 60; ++offset)
                        if (const auto l = getLikeness (loop, from, sound, to + offset, 440); l > best)
                            std::tie (best, where) = std::pair (l, offset);

                    if (std::abs (where) > 40)      // a millisecond
                        moved << name << " at " << hit << ": " << where;

                    if (best < 0.98)
                        soft << name << " at " << hit << ": " << juce::String (best, 3);

                    // A window that has the hit in it would let it be heard before its time.
                    if (from > 0)
                        if (const auto before = sound.getRMSLevel (0, to - 500, 400), original = loop.getRMSLevel (0, from - 500, 400); before > original * 1.5f + 0.004f)
                            early << name << " at " << hit << ": " << juce::String (before, 4) << " for " << juce::String (original, 4);
                }
            }
        }

        check ("A stretched sound is exactly as long as it should be", wrongLength.isEmpty(), wrongLength);
        check ("Every hit is in its place", moved.isEmpty(), moved);
        check ("... as hard as it was", soft.isEmpty(), soft);
        check ("... and not heard before", early.isEmpty(), early);

        juce::String wrongPitch, uneven, clicks;

        for (auto pitch : { 55.0, 440.0 })
        {
            juce::AudioBuffer<float> tone (2, 96000);

            for (int i = 0; i < tone.getNumSamples(); ++i)
                for (int c = 0; c < 2; ++c)
                    tone.setSample (c, i, 0.4f * (float) std::sin (juce::MathConstants<double>::twoPi * pitch * i / 48000.0));

            writeSound (source.getFile(), tone, 48000.0);

            for (auto speed : { 0.5, 0.9, 1.2, 2.0 })
            {
                stretcher::render (formats, source.getFile(), target.getFile(), speed);
                const auto sound = readSound (target.getFile());
                const auto name = " " + juce::String (pitch, 0) + " Hz at " + juce::String (speed, 1);
                int rises = 0, first = -1, last = 0;
                float step = 0.0f, lowest = 1.0f, highest = 0.0f;

                for (int i = 1; i < sound.getNumSamples(); ++i)
                {
                    step = std::max (step, std::abs (sound.getSample (0, i) - sound.getSample (0, i - 1)));

                    if (sound.getSample (0, i - 1) < 0.0f && sound.getSample (0, i) >= 0.0f)
                    {
                        ++rises;
                        last = i;
                        first = first < 0 ? i : first;
                    }
                }

                for (int i = 0; i + 2000 <= sound.getNumSamples(); i += 1000)
                {
                    lowest = std::min (lowest, sound.getMagnitude (0, i, 2000));
                    highest = std::max (highest, sound.getMagnitude (0, i, 2000));
                }

                if (const auto heard = (rises - 1) * 48000.0 / (last - first); std::abs (heard / pitch - 1.0) > 0.005)
                    wrongPitch << name << ": " << juce::String (heard, 2);

                if (lowest < 0.34f || highest > 0.47f)
                    uneven << name << ": " << juce::String (lowest, 2) << " to " << juce::String (highest, 2);

                if (const auto normal = 0.4 * juce::MathConstants<double>::twoPi * pitch / 48000.0; step > normal * 1.5 + 0.012)       // 0.012 is 30 dB below the tone
                    clicks << name << ": " << juce::String (step / normal, 2);
            }
        }

        check ("A tone keeps its pitch", wrongPitch.isEmpty(), wrongPitch);
        check ("... and its level", uneven.isEmpty(), uneven);
        check ("... without clicks", clicks.isEmpty(), clicks);

        juce::String strange;

        for (auto frames : { 1, 2, 63, 200, 1000, 3000, 7000 })
            for (auto speed : { 0.1, 0.8, 1.3, 9.0 })
            {
                juce::AudioBuffer<float> tiny (1, frames);

                for (int i = 0; i < frames; ++i)
                    tiny.setSample (0, i, i % 100 < 50 ? 0.5f : -0.5f);

                writeSound (source.getFile(), tiny, 48000.0);
                const auto result = stretcher::render (formats, source.getFile(), target.getFile(), speed);
                const auto sound = readSound (target.getFile());

                if (result.failed() || sound.getNumSamples() != (int) stretcher::getLength (frames, speed) || ! (sound.getMagnitude (0, sound.getNumSamples()) < 3.0f))
                    strange << " " << frames << " at " << speed << ": " << sound.getNumSamples() << result.getErrorMessage();
            }

        check ("Very short sounds are no problem", strange.isEmpty(), strange);

        // More samples a second than anybody can hear
        juce::String high;

        for (auto rate : { 8000.0, 192000.0, 352800.0, 384000.0, 705600.0 })
        {
            const auto loop = makeLoop (rate, 1.0, { 0.0, 0.25, 0.5 }, 0.05f);
            writeSound (source.getFile(), loop, rate);
            const auto result = stretcher::render (formats, source.getFile(), target.getFile(), 0.8);
            const auto sound = readSound (target.getFile());

            if (result.failed() || sound.getNumSamples() != (int) std::lround (rate / 0.8) || getLikeness (loop, (int) (rate / 4), sound, (int) (rate / 4 / 0.8), (int) (rate / 100)) < 0.95)
                high << " " << rate;
        }

        check ("Any sample rate that is in use will do", high.isEmpty(), high);
        writeSound (source.getFile(), makeLoop (48000.0, 5.0, { 0.0, 1.0, 2.0 }, 0.05f), 20.0e6);
        const auto before = juce::Time::getMillisecondCounter();
        check ("... and one that makes no sense is refused at once", stretcher::render (formats, source.getFile(), target.getFile(), 0.8).failed() && juce::Time::getMillisecondCounter() - before < 1000);

        // Numbers that are not sound
        auto damaged = makeLoop (48000.0, 2.0, { 0.0, 1.0 }, 0.1f);
        damaged.setSample (0, 30000, std::numeric_limits<float>::quiet_NaN());
        damaged.setSample (1, 40000, 1.0e30f);
        damaged.setSample (0, 60000, -std::numeric_limits<float>::infinity());
        writeFloats (source.getFile(), damaged, 48000.0);
        const bool isDone = stretcher::render (formats, source.getFile(), target.getFile(), 0.8).wasOk();
        const auto mended = readSound (target.getFile());
        bool isSound = isDone && mended.getNumSamples() == 120000;

        for (int c = 0; c < mended.getNumChannels(); ++c)
            for (int i = 0; i < mended.getNumSamples(); ++i)
                isSound = isSound && std::abs (mended.getSample (c, i)) < 2.0f;

        check ("Numbers in a file that are not sound are left out", isSound && mended.getRMSLevel (0, 100000, 15000) > 0.05f);

        // A packed file
        const juce::TemporaryFile packed (".ogg");
        {
            const auto loop = makeLoop (48000.0, 2.0, hits, 0.0f);
            std::unique_ptr<juce::OutputStream> stream (packed.getFile().createOutputStream());
            juce::OggVorbisAudioFormat().createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (48000.0).withNumChannels (2).withBitsPerSample (16).withQualityOptionIndex (8))
                ->writeFromAudioSampleBuffer (loop, 0, loop.getNumSamples());
            const auto result = stretcher::render (formats, packed.getFile(), target.getFile(), 0.8);
            const auto sound = readSound (target.getFile()), heard = readSound (packed.getFile());
            juce::String where;

            // A few samples late or early is less than anybody can hear.
            for (auto hit : hits)
            {
                double best = 0.0;

                for (int offset = -10; offset <= 10; ++offset)
                    best = std::max (best, getLikeness (heard, (int) (hit * 48000.0), sound, (int) std::lround (hit * 60000.0) + offset, 480));

                if (best < 0.95)
                    where << " " << hit << ": " << juce::String (best, 2);
            }

            check ("A packed file is stretched just as well", result.wasOk() && sound.getNumSamples() == 120000 && where.isEmpty(), where);
        }

        // Hours of nothing in a small file
        {
            packed.getFile().deleteFile();
            std::unique_ptr<juce::OutputStream> stream (packed.getFile().createOutputStream());
            auto writer = juce::OggVorbisAudioFormat().createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (8000.0).withNumChannels (1).withBitsPerSample (16).withQualityOptionIndex (0));
            juce::AudioBuffer<float> silence (1, 8000 * 60);
            silence.clear();

            for (int minute = 0; minute < 61; ++minute)
                writer->writeFromAudioSampleBuffer (silence, 0, silence.getNumSamples());

            writer = nullptr;
            int numAsked = 0;
            const auto result = stretcher::render (formats, packed.getFile(), target.getFile(), 1.5, [&] { ++numAsked; return false; });
            check ("A packed file that is too long is refused before it is unpacked", result.getErrorMessage() == "too long" && numAsked == 0);
        }

        target.getFile().deleteFile();
        int asked = 0;
        writeNoise (source.getFile(), 48000.0, 5.0);
        check ("It can be stopped, and then there is no file", stretcher::render (formats, source.getFile(), target.getFile(), 0.9, [&] { return ++asked > 20; }).failed() && ! target.getFile().exists());
        check ("It says no to what cannot be done", stretcher::render (formats, source.getFile(), target.getFile(), 0.0).failed() && stretcher::render (formats, source.getFile(), target.getFile(), 1.0e-9).failed()
                                                     && stretcher::render (formats, juce::File ("/gone.wav"), target.getFile(), 1.1).failed() && ! target.getFile().exists());
    }

    /** Audio that follows the tempo of the song */
    void testTempo (te::Engine& engine)
    {
        std::cout << "\nAudio that follows the tempo" << std::endl;
        constexpr auto audio = song::Placement::Kind::audio;

        song::Song s;
        s.bpm = 120.0;          // a beat is 24000 samples
        s.inserts = { { "1" } };
        s.tracks = { { "1" } };
        s.channels = { { "a", 0, "a" } };
        s.patterns = { { "1", 4.0 } };
        s.playlist = { { 1, 0, 1.0, 0, false, audio } };

        for (auto rate : { 48000.0, 44100.0 })
        {
            const auto name = juce::String (rate / 1000.0, 1) + " kHz: ";

            const juce::TemporaryFile temp (".wav"), copyFile (".wav");

            // Two bars at 100 beats per minute, with a hit on every beat
            const auto loop = makeLoop (rate, 8 * 0.6, { 0.0, 0.6, 1.2, 1.8, 2.4, 3.0, 3.6, 4.2 }, 0.03f);
            writeSound (temp.getFile(), loop, rate);
            s.playlist = { { 1, 0, 1.0, 0, false, audio } };
            s.audio = { { "loop", temp.getFile().getFullPathName().toStdString(), 4.8, 0, 0.0, 0.0, 0, 100.0 } };

            auto copy = std::make_shared<stretcher::Copy>();
            copy->file = copyFile.getFile();
            int numAsked = 0;
            Player live (engine, s, [&] (const juce::File& file, double speed)
            {
                ++numAsked;
                juce::AudioFormatManager formats;
                formats.registerBasicFormats();
                check (name + "A copy is made at the right speed", file == temp.getFile() && std::abs (speed - 1.2) < 1.0e-9 && stretcher::render (formats, file, copy->file, speed).wasOk());
                return copy;
            });
            const auto play = [&] { live.use (s); return render (*live.edit, 512, 6.0); };

            /** The first samples that are clearly louder than what was just before them. */
            const auto findHits = [] (const juce::AudioBuffer<float>& b)
            {
                std::vector<int> result;

                for (int i = 0; i < b.getNumSamples(); ++i)
                    if (std::abs (b.getSample (0, i)) > 0.2f && (result.empty() || i - result.back() > 9000))
                        result.push_back (i);

                return result;
            };
            const auto check8 = [&] (const juce::String& text, const std::vector<int>& found)
            {
                juce::String where;
                bool isRight = found.size() == 8;

                for (size_t i = 0; i < found.size(); ++i)
                {
                    const auto late = found[i] - 24000 * (int) (i + 1);
                    isRight = isRight && late > -30 && late < 60;
                    where << late << " ";
                }

                check (name + text, isRight, where);
            };

            const auto waiting = play();
            check (name + "It lasts as many beats at any tempo", song::getLength (s) == 9.0 && waiting.getMagnitude (0, 24000 * 9 + 10, 20000) < 1.0e-3f);
            check8 ("While the copy is not ready, the hits are on the beat", findHits (waiting));
            copy->state = stretcher::Copy::State::ready;
            const auto stretched = play();
            check8 ("... and they still are with the copy", findHits (stretched));
            check (name + "... which was only made once", numAsked == 1, juce::String (numAsked));

            const auto countRises = [] (const juce::AudioBuffer<float>& b, int from, int length)
            {
                int n = 0;

                for (int i = from + 1; i < from + length; ++i)
                    n += b.getSample (0, i - 1) < 0.0f && b.getSample (0, i) >= 0.0f;

                return n;
            };

            // The tone between the hits, in a fifth of a second: 220 Hz, or 264 when it is played faster
            const auto kept = countRises (stretched, 24000 * 3 + 13000, 9600), raised = countRises (waiting, 24000 * 3 + 13000, 9600);
            check (name + "The copy has the pitch of the file, and the other goes up", std::abs (kept - 44) <= 1 && std::abs (raised - 53) <= 1, juce::String (kept) + " and " + juce::String (raised));

            song::sliceClip (s, 1, 3.4);
            song::sliceClip (s, 2, 6.1);
            const auto sliced = play();
            const auto difference = compareAudio (sliced, 0, stretched, 0, stretched.getNumSamples());
            check (name + "Slicing it changes nothing that is heard", s.playlist.size() == 3 && difference < (rate == sampleRate ? 1.0e-5f : 0.02f), "off by " + juce::String (difference, 7));

            s.audio[0].keepsPitch = false;
            const auto record = play();
            check8 ("Without keeping the pitch, it goes on like a record", findHits (record));
            check (name + "... with the pitch that follows", std::abs (countRises (record, 24000 * 3 + 13000, 9600) - 53) <= 1);
            s.audio[0].keepsPitch = true;
        }

        // At its own tempo there is nothing to do.
        const juce::TemporaryFile temp (".wav");
        const auto noise = writeNoise (temp.getFile(), sampleRate, 2.0);
        s.playlist = { { 1, 0, 1.0, 0, false, audio } };
        s.audio = { { "noise", temp.getFile().getFullPathName().toStdString(), 2.0, 0, 0.0, 0.0, 0, 120.0 } };
        Player live (engine, s, [] (const juce::File&, double) { check ("Nothing is stretched at the tempo of the file", false); return nullptr; });
        const auto same = render (*live.edit, 512, 5.0);
        const auto error = compareAudio (same, 24000, noise, 0, 96000);
        check ("At its own tempo the file is played as it is", error < 1.0e-5f, "off by " + juce::String (error, 7));

        // The engine knows how to read a tempo too, and must leave it alone.
        const juce::TemporaryFile folder;
        const auto named = folder.getFile().getChildFile ("noise 100 bpm.wav");
        named.create();
        writeNoise (named, sampleRate, 2.4);
        const auto longer = readSound (named);
        s.audio = { { "noise", named.getFullPathName().toStdString(), 2.4 } };
        live.use (s);
        const auto plain = render (*live.edit, 512, 5.0);
        const auto plainError = compareAudio (plain, 24000, longer, 0, longer.getNumSamples());
        check ("Audio that does not follow the tempo is played as it is, whatever its name says", plainError < 1.0e-5f && plain.getMagnitude (0, 24000 + longer.getNumSamples() + 1, 40000) == 0.0f, "off by " + juce::String (plainError, 7));
        folder.getFile().deleteRecursively();
    }

    /** A sound that never changes, so that what comes out is the gain. */
    void testAutomation (te::Engine& engine)
    {
        const juce::TemporaryFile temp (".wav");
        {
            juce::AudioBuffer<float> sound (2, (int) sampleRate * 6);

            for (int c = 0; c < 2; ++c)
                juce::FloatVectorOperations::fill (sound.getWritePointer (c), 0.25f, sound.getNumSamples());

            juce::WavAudioFormat format;
            std::unique_ptr<juce::OutputStream> stream (temp.getFile().createOutputStream());
            format.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (sampleRate).withNumChannels (2).withBitsPerSample (32))->writeFromAudioSampleBuffer (sound, 0, sound.getNumSamples());
        }

        using Kind = song::Target::Kind;
        constexpr auto automation = song::Placement::Kind::automation;
        song::Song s;
        s.bpm = 120.0;          // a beat is 24000 samples
        s.masterDb = 0.0;
        s.inserts = { { "1" }, { "2", -6.0 } };
        s.tracks = { { "1" }, { "2" } };
        s.channels = { { "a", 0, "a" } };
        s.patterns = { { "1", 4.0 } };
        s.audio = { { "x", temp.getFile().getFullPathName().toStdString(), 6.0, 1 } };
        s.playlist = { { 1, 0, 0.0, 0, false, song::Placement::Kind::audio } };
        Player live (engine, s);
        const auto play = [&] { live.use (s); return render (*live.edit, 512, 5.0); };
        const auto plain = play();

        /** The gain at a beat, in dB. */
        const auto at = [] (const juce::AudioBuffer<float>& b, double beat, int side = 0) { return juce::Decibels::gainToDecibels (b.getSample (side, (int) (beat * 24000.0)) / 0.25f, -120.0f); };
        const auto isAbout = [] (float a, double b) { return std::abs (a - b) < 0.15; };
        check ("Without automation the fader decides", isAbout (at (plain, 1.0), -6.0) && isAbout (at (plain, 7.0), -6.0), juce::String (at (plain, 1.0), 2));

        // From beat 2 to 6: from silence to the top, and then it stays there.
        s.automation = { { "fade", { Kind::insertVolume, 1, {} }, { { 0.0, 0.0 }, { 4.0, 1.0 } } } };
        s.playlist.push_back ({ 2, 0, 2.0, 1, false, automation, 0.0, 4.0 });
        const auto fade = play();
        check ("Before the clip the fader decides, and after it the last value", isAbout (at (fade, 1.9), -6.0) && isAbout (at (fade, 6.5), 6.0) && isAbout (at (fade, 9.0), 6.0),
               juce::String (at (fade, 1.9), 2) + ", " + juce::String (at (fade, 6.5), 2));
        juce::String wrong;

        // The engine's faders take 15 milliseconds to get anywhere, so that they never click.
        constexpr double late = 0.015 * 2.0;

        for (auto beat : { 2.5, 3.0, 4.0, 5.0, 5.9 })
            if (const auto wanted = song::fromFader ((beat - late - 2.0) / 4.0); ! isAbout (at (fade, beat), wanted))
                wrong << beat << ": " << at (fade, beat) << " for " << wanted << "  ";

        check ("In between, the level is on the curve", wrong.isEmpty(), wrong);

        s.automation[0].points[0].bend = 0.6;
        const auto bent = play();
        const auto wanted = song::fromFader (song::getValue (s.automation[0].points, 2.0 - late));
        check ("... also when it is bent", isAbout (at (bent, 4.0), wanted) && at (bent, 4.0) < at (fade, 4.0) - 3.0f, juce::String (at (bent, 4.0), 2) + " for " + juce::String (wanted, 2));

        // Two clips of one curve, with a jump inside, and cut
        s.automation[0].points = { { 0.0, 1.0 }, { 1.0, 1.0 }, { 1.0, 0.0 }, { 2.0, 0.0 } };
        s.playlist[1] = { 2, 0, 1.0, 1, false, automation, 0.5, 1.0 };
        s.playlist.push_back ({ 3, 0, 6.0, 1, false, automation, 0.0, 1.5 });
        const auto jumps = play();
        int first = 0;

        while (first < jumps.getNumSamples() - 1 && ! (first > 26000 && std::abs (jumps.getSample (0, first)) < 1.0e-5f))
            ++first;

        check ("A jump comes at its place", first >= 36000 && first < 36000 + 730, juce::String (first - 36000) + " samples late");
        check ("Between two clips the value stays", isAbout (at (jumps, 1.2), 6.0) && at (jumps, 3.0) < -90.0f && at (jumps, 5.9) < -90.0f && isAbout (at (jumps, 6.5), 6.0) && at (jumps, 7.3) < -90.0f);

        // A short clip on top of a long one, and another that goes on after it
        {
            auto layered = s;
            layered.automation[0].points = { { 0.0, 0.5 } };
            layered.automation.push_back ({ "top", s.automation[0].target, { { 0.0, 0.2 } } });
            layered.playlist.resize (1);
            layered.playlist.push_back ({ 2, 0, 1.0, 1, false, automation, 0.0, 6.0 });
            layered.playlist.push_back ({ 3, 1, 2.0, 2, false, automation, 0.0, 1.0 });
            layered.playlist.push_back ({ 4, 1, 6.0, 2, false, automation, 0.0, 2.0 });
            live.use (layered);
            const auto sound = render (*live.edit, 512, 5.0);
            const auto below = song::fromFader (0.5), top = song::fromFader (0.2);
            check ("The clip that began last decides, and then the one below goes on", isAbout (at (sound, 0.9), -6.0) && isAbout (at (sound, 1.9), below) && isAbout (at (sound, 2.5), top) && isAbout (at (sound, 3.1), below)
                                                                                       && isAbout (at (sound, 5.9), below) && isAbout (at (sound, 6.5), top) && isAbout (at (sound, 7.5), top) && isAbout (at (sound, 9.0), top),
                   [&] { juce::String t; for (auto b : { 0.9, 1.9, 2.5, 3.1, 5.9, 6.5, 7.5, 9.0 }) t << at (sound, b) << " "; return t; }());

            layered.automation[0].points = { { 0.0, 0.2, song::hold }, { 2.0, 0.8, song::hold }, { 4.0, 0.4 } };
            layered.playlist.resize (2);
            live.use (layered);
            const auto held = render (*live.edit, 512, 5.0);
            // In thirds of a beat, sums do not land exactly on a point.
            juce::String wrongEnds;
            layered.automation[0].points = { { 0.0, 0.2, song::hold }, { 1.0, 0.8 } };

            for (int i = 1; i <= 20; ++i)
            {
                layered.playlist[1] = { 2, 0, i / 3.0, 1, false, automation, 0.0, 1.0 };
                live.use (layered);
                const auto afterwards = render (*live.edit, 512, 5.0);

                if (const auto end = i / 3.0 + 1.0; ! isAbout (at (afterwards, end - 0.03), song::fromFader (0.2)) || ! isAbout (at (afterwards, end + 0.1), song::fromFader (0.8)) || ! isAbout (at (afterwards, 9.5), song::fromFader (0.8)))
                    wrongEnds << i << "/3 ";
            }

            check ("The point at the end of a clip is what stays after it, wherever the clip begins", wrongEnds.isEmpty(), wrongEnds);
            // Cut at a step, and the second half moved
            juce::String wrongStarts;
            layered.automation[0].points = { { 0.0, 0.2, song::hold }, { 1.0 / 3.0, 0.8, song::hold }, { 2.0, 0.4 } };

            for (int i = 4; i <= 24; ++i)
            {
                layered.playlist.resize (1);
                layered.playlist.push_back ({ 2, 0, 1.0 / 3.0, 1, false, automation, 0.0, 2.0 });
                const bool isCut = song::sliceClip (layered, 2, 2.0 / 3.0);

                for (auto& p : layered.playlist)
                    if (p.kind == automation && p.id != 2)
                        p.startBeat = i / 3.0;

                live.use (layered);
                const auto cut = render (*live.edit, 512, 5.0);

                if (! isCut || ! isAbout (at (cut, i / 3.0 + 0.1), song::fromFader (0.8)) || ! isAbout (at (cut, i / 3.0 + 1.2), song::fromFader (0.8)))
                    wrongStarts << i << "/3: " << at (cut, i / 3.0 + 0.1) << ", " << at (cut, i / 3.0 + 1.2) << "  ";
            }

            check ("... and a clip that is cut at a step begins with it, wherever it is moved", wrongStarts.isEmpty(), wrongStarts);
            check ("A step stays until the next point", isAbout (at (held, 1.1), song::fromFader (0.2)) && isAbout (at (held, 2.98), song::fromFader (0.2)) && isAbout (at (held, 3.1), song::fromFader (0.8))
                                                        && isAbout (at (held, 4.98), song::fromFader (0.8)) && isAbout (at (held, 5.1), song::fromFader (0.4)));
        }

        s.playlist[2].mute = true;
        auto muted = song::forPlayback (s);
        live.use (muted);
        check ("A muted clip does nothing", at (render (*live.edit, 512, 5.0), 6.5) < -90.0f);
        s.playlist[2].mute = false;

        s.bpm = 60.0;
        live.use (s);
        const auto slow = render (*live.edit, 512, 5.0);
        check ("It follows the tempo", isAbout (at (slow, 2.4), 6.0) && at (slow, 3.4) < -90.0f, juce::String (at (slow, 2.4), 2) + ", " + juce::String (at (slow, 3.4), 2));
        s.bpm = 120.0;

        live.use (song::forPlayback (s, 0));
        s.playlist.resize (1);
        const auto back = play();
        check ("Without the clips everything is as it was", identical (back, plain));

        s.automation = { { "pan", { Kind::insertPan, 1, {} }, { { 0.0, 0.0 }, { 4.0, 0.0 }, { 4.0, 1.0 } } }, { "master", { Kind::masterVolume, 0, {} }, { { 0.0, 1.0 }, { 8.0, 1.0 }, { 8.0, 0.0 } } } };
        s.playlist.push_back ({ 2, 0, 0.0, 1, false, automation, 0.0, 10.0 });
        s.playlist.push_back ({ 3, 1, 0.0, 1, false, automation, 0.0, 10.0 });
        live.use (s);
        const auto panned = render (*live.edit, 512, 5.0, true);
        check ("Pan and the master can be automated", at (panned, 2.0, 1) < -80.0f && at (panned, 6.0, 0) < -80.0f && at (panned, 2.0, 0) > at (plain, 2.0) + 4.0f && at (panned, 6.0, 1) > at (plain, 6.0) + 4.0f
                                                         && at (panned, 8.5, 0) < -80.0f && at (panned, 8.5, 1) < -80.0f, [&] { juce::String t; for (auto b : { 2.0, 6.0, 8.5 }) for (auto c : { 0, 1 }) t << b << "/" << c << ": " << at (panned, b, c) << "  "; return t; }());
        s.inserts[1].volumeDb = -12.0;
        s.masterDb = -3.0;
        s.playlist.resize (1);
        live.use (s);
        const auto moved = at (render (*live.edit, 512, 5.0, true), 2.0);
        check ("A fader that was moved in the meantime counts afterwards", isAbout (moved, -15.0), juce::String (moved, 2));
    }

    /** Changes in the song reach the audio thread, also when it plays a block at that very moment. */
    void testWheelHandoff (te::Engine& engine)
    {
        std::cout << "\nWheels between two threads" << std::endl;
        auto edit = te::Edit::createSingleTrackEdit (engine, te::Edit::EditRole::forRendering);
        te::Plugin::Ptr owner;
        auto* player = SilentPlugin::create<WheelPlayer> (*edit, owner);
        player->baseClassInitialise ({ tracktion::TimePosition(), sampleRate, 480 });
        juce::AudioBuffer<float> audio (2, 480);
        te::MidiMessageArray midi;
        auto bend = -1;
        const auto playBlock = [&]
        {
            midi.clear();
            te::PluginRenderContext context (&audio, juce::AudioChannelSet::stereo(), 0, 480, &midi, 0.0,
                                             { tracktion::TimePosition::fromSeconds (1.0), tracktion::TimePosition::fromSeconds (1.01) }, true, false, false, false);
            player->applyToBuffer (context);

            for (auto& m : midi)
                if (m.isPitchWheel())
                    bend = m.getPitchWheelValue();
        };

        constexpr int numRounds = 50000;
        std::atomic<int> wanted { 0 }, done { 0 };
        std::thread thread ([&]
        {
            for (int seen = 0; seen < numRounds;)
                if (wanted.load() != seen)
                {
                    seen = wanted.load();
                    playBlock();
                    done = seen;
                }
        });

        int numLost = 0;

        for (int i = 1; i <= numRounds; ++i)
        {
            const auto set = [&] (float value) { WheelPlayer::Moves m; m[0] = { { 0.0, value } }; player->setMoves (std::move (m)); };
            const auto value = i % 2 == 0 ? 0.1f : 0.3f;
            set (value);
            wanted = i;                                     // one block, while the next change is made
            for (int wait = 0; wait < i % 400; ++wait) { std::atomic_signal_fence (std::memory_order_seq_cst); }
            set (value + 0.5f);
            while (done.load() != i) {}
            playBlock();
            numLost += bend != WheelPlayer::toMessage (song::Wheel::bend, value + 0.5f).getPitchWheelValue();
        }

        thread.join();
        check ("The last change always arrives", numLost == 0, juce::String (numLost) + " lost");

        // What is played now comes in after the notes of the clips, whenever it was played.
        const auto describe = [&]
        {
            juce::StringArray result;

            for (auto& m : midi)
                result.add (juce::String (juce::roundToInt (m.getTimeStamp() * 1000.0)) + (m.isNoteOn() ? "n" : m.isPitchWheel() ? "b" + juce::String (m.getPitchWheelValue()) : "?"));

            return result.joinIntoString (" ");
        };
        const auto playWith = [&] (double start, std::vector<std::pair<double, juce::MidiMessage>> messages, bool isAllNotesOff)
        {
            midi.clear();
            midi.isAllNotesOff = isAllNotesOff;

            for (auto& [time, m] : messages)
                midi.addMidiMessage (m, time, {});

            te::PluginRenderContext context (&audio, juce::AudioChannelSet::stereo(), 0, 480, &midi, 0.0,
                                             { tracktion::TimePosition::fromSeconds (start), tracktion::TimePosition::fromSeconds (start + 0.01) }, true, false, false, false);
            player->applyToBuffer (context);
            return describe();
        };
        const auto note = juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100);
        const auto turn = [] (double value) { return WheelPlayer::toMessage (song::Wheel::bend, value); };
        player->setMoves ({ { { { 0.0, 0.0f }, { 2.004, 0.5f }, { 2.6, 1.0f } }, {} } });
        playWith (1.99, {}, false);
        const auto sorted = playWith (2.0, { { 0.006, note }, { 0.002, turn (-1.0) } }, false);
        check ("A wheel in the hand comes before a later note, and the song waits", sorted == "2b0 6n" && player->isInHand (song::Wheel::bend), sorted);
        const auto again = playWith (2.01, { { 0.006, note } }, true);
        check ("After silence the instrument is told again", again == "0b0 6n", again);
        juce::String later;

        for (int i = 2; i < 61; ++i)
            if (const auto text = playWith (2.0 + i * 0.01, {}, false); text.isNotEmpty())
                later << i << ":" << text << " ";

        check ("... and then the song has something new", later == "60:0b16383 " && ! player->isInHand (song::Wheel::bend), later);
        player->baseClassDeinitialise();
    }

    void testWheels (te::Engine& engine)
    {
        std::cout << "\nWheels" << std::endl;
        constexpr auto bend = song::Wheel::bend, modulation = song::Wheel::modulation;
        song::Song s;
        s.bpm = 140.0;
        s.inserts = { { "1" } };
        s.tracks = { { "1" }, { "2" } };
        s.channels = { { "a", 0, "a" }, { "b", 0, "b" } };
        s.patterns = { { "turned", 4.0 }, { "notes only", 4.0 } };
        s.patterns[0].notesByChannel[0] = { { 0.0, 0.5, 60, 100 }, { 1.0, 0.5, 60, 100 } };
        s.patterns[1].notesByChannel[0] = { { 0.0, 0.5, 60, 100 } };
        s.patterns[0].wheels[{ 0, bend }] = { { 1.0, 0.5 }, { 1.5, -1.0 }, { 2.1, 0.25 } };
        s.patterns[0].wheels[{ 0, modulation }] = { { 0.0, 1.0 } };

        // The place in samples, and what is sent: "n" for a note, "b" and the bend, "m" and the modulation
        const auto play = [&] (const song::Song& song, int blockSize, double seconds)
        {
            auto edit = te::Edit::createSingleTrackEdit (engine, te::Edit::EditRole::forRendering);
            std::vector<MidiProbe*> probes;
            juce::StringArray result;
            {
                SongCompiler compiler (*edit, [&] (te::Edit& e, int) { te::Plugin::Ptr p; probes.push_back (SilentPlugin::create<MidiProbe> (e, p)); return p; });
                compiler.sync (song);
                render (*edit, blockSize, seconds);

                // A render begins a little before the song, and puts the wheels at rest there.
                for (auto& [at, m] : probes[0]->messages)
                    if (at < 0)                         continue;
                    else if (m.isNoteOn())                   result.add (juce::String (at) + " n");
                    else if (m.isPitchWheel())          result.add (juce::String (at) + " b" + juce::String (m.getPitchWheelValue()));
                    else if (m.isControllerOfType (1))  result.add (juce::String (at) + " m" + juce::String (m.getControllerValue()));

                check ("... and another channel gets nothing", probes[1]->messages.empty());
            }
            return result.joinIntoString (", ");
        };
        const auto at = [&] (double beat) { return juce::String (juce::roundToInt (beat * 60.0 / s.bpm * test::sampleRate)); };
        const auto one = [&] (double from) { return at (from) + " m127, " + at (from) + " n, " + at (from + 1.0) + " b12288, " + at (from + 1.0) + " n, " + at (from + 1.5) + " b0, " + at (from + 2.1) + " b10240"; };

        s.playlist = { { 1, 0, 2.0, 0 } };
        const auto expected = one (2.0) + ", " + at (6.0) + " b8192, " + at (6.0) + " m0";
        const auto first = play (s, 512, 4.0);
        check ("Wheels turn on the right sample, before the note, and rest after the clip", first == expected || first == one (2.0) + ", " + at (6.0) + " m0, " + at (6.0) + " b8192", first);
        check ("... whatever the size of the blocks is", play (s, 64, 4.0) == first && play (s, 1777, 4.0) == first);

        s.playlist = { { 1, 0, 0.0, 0 }, { 2, 0, 4.0, 0 }, { 3, 1, 8.0, 0 } };
        const auto repeated = play (s, 512, 6.0);
        check ("The next clip takes over at once, without a rest in between", repeated.contains (at (4.0) + " b8192, " + at (4.0) + " n") && ! repeated.contains (at (4.0) + " m"), repeated);
        check ("A clip without wheels has them at rest", repeated.contains (at (8.0) + " m0") && repeated.endsWith (at (8.0) + " n"), repeated);

        // The second half of the pattern, which begins with the wheel already turned
        s.playlist = { { 1, 0, 1.0, 0, false, song::Placement::Kind::pattern, 1.75, 1.0 } };
        const auto cut = play (s, 512, 3.0);
        check ("A clip that is cut begins with the wheel where it was", cut == at (1.0) + " b0, " + at (1.0) + " m127, " + at (1.35) + " b10240, " + at (2.0) + " b8192, " + at (2.0) + " m0", cut);

        // A clip with only a wheel, on top of the notes of another one
        s.patterns[1].wheels[{ 0, bend }] = { { 0.0, 1.0 } };
        s.playlist = { { 1, 0, 0.0, 0 }, { 2, 1, 1.25, 1, false, song::Placement::Kind::pattern, 0.0, 0.5 } };
        const auto layered = play (s, 512, 3.0);
        check ("The clip that began last turns the wheel, and then the one below goes on", layered.contains (at (1.25) + " b16383, " + at (1.25) + " n, " + at (1.75) + " b0, " + at (2.1) + " b10240"), layered);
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
    te::Engine engine ("SkDawPatternTest", nullptr, std::make_unique<Behaviour>());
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

    const auto uncut = s;
    s.playlist[1].offset = 1.5;
    s.playlist[2].length = 1.25;
    compiler.sync (s);
    compare ("Clips that are cut at the start and at the end", expectedHits (s), findHits (run (512)));
    check ("... play less than before", expectedHits (s).size() < expectedHits (uncut).size());
    s = uncut;
    compiler.sync (s);
    compare ("... and all of it when they are pulled out again", expectedHits (s), findHits (run (512)));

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
    testStretcher();
    testTempo (engine);
    testAutomation (engine);
    testWheels (engine);
    testWheelHandoff (engine);
    testRandomEdits (engine);
    testLimits (engine);
    return finish();
}
