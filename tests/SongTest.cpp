// SPDX-License-Identifier: AGPL-3.0-only
/*  Song files and the editing functions. Neither JUCE nor the engine is needed. */
#include "song/SongEdits.h"
#include "song/SongFile.h"

#include <cmath>
#include <functional>
#include <iostream>
#include <random>

using namespace song;

namespace
{
    constexpr auto audio = Placement::Kind::audio, pattern = Placement::Kind::pattern;
    int failures = 0;

    void check (const std::string& name, bool ok, const std::string& detail = {})
    {
        std::cout << (ok ? "PASS  " : "FAIL  ") << name << (detail.empty() ? "" : "  (" + detail + ")") << std::endl;
        failures += ok ? 0 : 1;
    }

    /** Uses every field, with numbers that have no short decimal form and names with special characters. */
    Song createFullSong()
    {
        auto s = createEmptySong();
        s.bpm = 173.0 + 1.0 / 3.0;
        s.masterDb = -2.7;
        s.loopStart = 4.0;
        s.loopEnd = 36.5;
        s.inserts[1] = { "Bass \"dyp\" \\ æøå", -8.1, 0.3, true, true };
        s.channels[2] = { "Hat 🎩", 1, "C:\\Lyder\\Ny mappe\\hat #1.wav", -4.4, -1.0 / 3.0, true, true };
        s.channels[1].instrument = Plugin { 1, "vst3", "Synth \"X\"", "Noen æøå", "1a2b3c", true, {}, std::make_shared<const std::string> ("12.ABC+/=") };
        s.inserts[0].effects = { { 2, "reverb", {}, {}, {}, false, { { "roomSize", 1.0 / 3.0 }, { "wet", 0.0 } }, {} }, { 3, "vst3", "Comp", "", "ff", true, {}, {} } };
        s.masterEffects = { { 4, "eq", {}, {}, {}, true, {}, {} } };
        s.patterns[0].notesByChannel[0] = { { 0.0, 1.0 / 3.0, 60, 100 }, { 2.0 / 3.0, 0.1, 127, 1, true } };
        s.patterns[0].notesByChannel[3] = { { 3.75, 0.25, 0, 127 } };
        s.patterns.push_back ({ "Tomt", 32.0, {}, 7 });
        s.tracks[4] = { "Spor", true, true };
        s.audio = { { "Vokal \"1\"", "Opptak/vokal æ.wav", 12.0 + 1.0 / 3.0, 1, -3.3, 0.7, 4 }, { "Loop", "C:\\Lyder\\loop.wav", 2.0, 0, 0.0, 0.0, 5 } };
        s.playlist = { { 1, 0, 0.0, 0 }, { 2, 1, 4.0 / 3.0, 19, true }, { 3, 1, 8.0, 2, false, audio, 0.1, 1.0 / 3.0 }, { 4, 0, 9.0, 3, true, audio }, { 5, 1, 12.0, 0, false, pattern, 1.5, 7.0 } };
        return s;
    }

    std::string describe (const std::variant<Song, FileError>& r)
    {
        const auto* e = std::get_if<FileError> (&r);
        return e == nullptr ? "opened" : e->detail;
    }

    void testFiles()
    {
        std::cout << "\nFiles" << std::endl;
        const auto original = createFullSong();
        const auto text = toText (original);
        const auto read = fromText (text);
        check ("A song comes back exactly as it was", std::holds_alternative<Song> (read) && std::get<Song> (read) == original, describe (read));
        check ("Saving it again gives the same file", std::holds_alternative<Song> (read) && toText (std::get<Song> (read)) == text);

        const auto empty = fromText (toText (createEmptySong()));
        check ("An empty song can be opened", std::holds_alternative<Song> (empty) && std::get<Song> (empty) == createEmptySong(), describe (empty));

        const auto kindOf = [] (const std::string& t) { const auto r = fromText (t); const auto* e = std::get_if<FileError> (&r); return e != nullptr ? (int) e->kind : -1; };
        check ("Another kind of file is recognised", kindOf ("{\"format\": \"something\", \"version\": 1}") == (int) FileError::Kind::notASong);
        check ("A file from a newer version is recognised", kindOf ("{\"format\": \"skdaw-song\", \"version\": 3, \"news\": {}}") == (int) FileError::Kind::newer);

        // A later version 1.x may add keys. A file that leaves some out still opens.
        const auto sparse = fromText ("{\"format\":\"skdaw-song\",\"version\":1,\"mood\":[\"a\",{\"b\":null}],\"inserts\":[{}],\"channels\":[{\"name\":\"\\u00e6\\ud83c\\udfa9\"}],"
                                      "\"patterns\":[{}],\"tracks\":[{}],\"playlist\":[]}");
        check ("Unknown keys are skipped, and missing ones get their normal value",
               std::holds_alternative<Song> (sparse) && std::get<Song> (sparse).channels[0].name == "æ🎩" && std::get<Song> (sparse).bpm == 120.0, describe (sparse));
    }

    void testDamagedFiles()
    {
        std::cout << "\nDamaged files" << std::endl;

        // Each of these breaks one rule in a song that is fine otherwise.
        const std::vector<std::pair<std::string, std::function<void (Song&)>>> mistakes {
            { "a tempo of 0", [] (Song& s) { s.bpm = 0.0; } },
            { "a tempo that is not a number", [] (Song& s) { s.bpm = std::nan (""); } },
            { "a channel without an insert", [] (Song& s) { s.channels[0].insert = 4; } },
            { "a negative insert", [] (Song& s) { s.channels[0].insert = -1; } },
            { "notes for a channel that is not there", [] (Song& s) { s.patterns[0].notesByChannel[4] = { {} }; } },
            { "a pitch of 128", [] (Song& s) { s.patterns[0].notesByChannel[0][0].pitch = 128; } },
            { "a velocity of 0", [] (Song& s) { s.patterns[0].notesByChannel[0][0].velocity = 0; } },
            { "a note before the start", [] (Song& s) { s.patterns[0].notesByChannel[0][0].startBeat = -1.0; } },
            { "a note without length", [] (Song& s) { s.patterns[0].notesByChannel[0][0].lengthBeats = 0.0; } },
            { "a pattern without length", [] (Song& s) { s.patterns[0].lengthBeats = 0.0; } },
            { "an endless pattern", [] (Song& s) { s.patterns[0].lengthBeats = 1.0e9; } },
            { "a clip of a pattern that is not there", [] (Song& s) { s.playlist[0].item = 2; } },
            { "a clip on a track that is not there", [] (Song& s) { s.playlist[0].track = 20; } },
            { "a loop that ends before it starts", [] (Song& s) { s.loopEnd = 1.0; } },
            { "a pan of 2", [] (Song& s) { s.inserts[0].pan = 2.0; } },
            { "a level of 500 dB", [] (Song& s) { s.channels[0].volumeDb = 500.0; } },
            { "a plugin without a type", [] (Song& s) { s.masterEffects[0].type = ""; } },
            { "a plugin that is a path", [] (Song& s) { s.masterEffects[0].type = "C:\\bad.dll"; } },
            { "a plugin uid that is a path", [] (Song& s) { s.inserts[0].effects[1].uid = "\\\\server\\share"; } },
            { "a plugin state with odd characters", [] (Song& s) { s.channels[1].instrument->state = std::make_shared<const std::string> ("a<b"); } },
            { "no channels", [] (Song& s) { s.channels.clear(); s.patterns[0].notesByChannel.clear(); } },
            { "no patterns", [] (Song& s) { s.patterns.clear(); s.playlist.clear(); } },
            { "a name that is far too long", [] (Song& s) { s.tracks[0].name = std::string (100000, 'x'); } },
            { "a name that is not UTF-8", [] (Song& s) { s.tracks[0].name = "\xff\xfe"; } } };

        for (auto& [name, damage] : mistakes)
        {
            auto s = createFullSong();
            damage (s);
            const auto r = fromText (toText (s));
            check ("Refuses " + name, ! isValid (s) && ! std::holds_alternative<Song> (r), describe (r));
        }

        for (auto& [name, text] : std::vector<std::pair<std::string, std::string>> {
                 { "nothing", "" }, { "a binary file", std::string ("\x89PNG\r\n\x1a\n\0\0\0", 12) }, { "a million brackets", std::string (1000000, '[') },
                 { "a million objects", [] { std::string t; for (int i = 0; i < 1000000; ++i) t += "{\"a\":"; return t; }() },
                 { "a text that never ends", "{\"format\": \"skdaw" }, { "half a \\u code", "{\"format\": \"\\u00" }, { "a number that is too large", "{\"format\": 1e999}" } })
            check ("Refuses " + name, ! std::holds_alternative<Song> (fromText (text)));

        // Whatever is opened must be valid, also when a file is damaged at random.
        const auto text = toText (createFullSong());
        std::mt19937 random (3);
        int opened = 0, broken = 0;

        for (int i = 0; i < 60000; ++i)
        {
            auto damaged = text;
            const auto times = 1 + random() % 4;

            for (unsigned k = 0; k < times; ++k)
            {
                const auto at = random() % damaged.size();

                switch (random() % 5)
                {
                    case 0:     damaged[at] = (char) random(); break;
                    case 1:     damaged.erase (at, 1 + random() % 20); break;
                    case 2:     damaged.insert (at, damaged.substr (random() % damaged.size(), random() % 30)); break;
                    case 3:     damaged[at] = "0123456789-e.,[]{}\""[random() % 19]; break;
                    default:    damaged.resize (at + 1); break;
                }

                if (damaged.empty())
                    damaged = " ";
            }

            if (const auto r = fromText (damaged); const auto* s = std::get_if<Song> (&r))
            {
                ++opened;
                broken += isValid (*s) ? 0 : 1;
            }
        }

        check ("60000 damaged files never give a song that breaks a rule", broken == 0 && opened > 1000, std::to_string (opened) + " could still be opened");
    }

    //==============================================================================
    void testNotes()
    {
        std::cout << "\nNotes" << std::endl;
        const std::vector<Note> notes { { 0.0, 0.5, 60 }, { 1.0, 0.5, 64 }, { 2.0, 1.0, 64 } };

        auto n = notes;
        moveNotes (n, { 0, 1 }, 1.5, 2);
        check ("Selected notes move together", n[0] == Note { 1.5, 0.5, 62 } && n[1] == Note { 2.5, 0.5, 66 } && n[2] == notes[2]);
        n = notes;
        moveNotes (n, { 0, 1 }, -5.0, 100);
        check ("... and keep their distance at the edge", n[0] == Note { 0.0, 0.5, 123 } && n[1] == Note { 1.0, 0.5, 127 });

        n = notes;
        removeNotes (n, { 0, 2 });
        check ("Selected notes are removed", n.size() == 1 && n[0] == notes[1]);

        n = { { 0.1, 0.5 }, { 0.9, 0.5 } };
        quantiseNotes (n, { 0, 1 }, 0.25);
        check ("Notes go to the grid", n[0].startBeat == 0.0 && n[1].startBeat == 1.0);

        n = { { 1.0, 1.0, 60 }, { 0.0, 1.0, 60 }, { 2.5, 0.5, 60 }, { 2.0, 0.5, 61 } };
        const auto left = glueNotes (n, { 0, 1, 2, 3 });
        check ("Notes that touch are glued, others are not", n.size() == 3 && left.size() == 3 && n[0] == Note { 0.0, 2.0, 60 });

        n = notes;
        check ("A note is cut in two", sliceNote (n, 2, 2.25) && n.size() == 4 && n[2] == Note { 2.0, 0.25, 64 } && n[3] == Note { 2.25, 0.75, 64 });
        check ("... but not at its end", ! sliceNote (n, 3, 3.0) && n.size() == 4);

        n = notes;
        const auto copied = copyNotes (n, { 0, 1 });
        auto fresh = pasteNotes (n, copied);
        check ("A copy continues where the original ends", fresh == Indices { 3, 4 } && n[3].startBeat == 2.0 && n[4].startBeat == 3.0);
        fresh = pasteNotes (n, copied);
        check ("... and the next copy after that", n[(size_t) fresh[0]].startBeat == 4.0);
        std::vector<Note> elsewhere;
        pasteNotes (elsewhere, copied);
        check ("In another pattern it lands at the same beats", elsewhere == copied);
    }

    void testPatterns()
    {
        std::cout << "\nPatterns" << std::endl;
        auto s = createFullSong();

        auto p = s.patterns[0];
        p.notesByChannel[0].push_back ({ 7.9, 0.5 });
        growToFit (p);
        check ("A pattern grows by whole bars", p.lengthBeats == 12.0, std::to_string (p.lengthBeats));
        setLength (p, 4.0);
        check ("A shorter pattern loses the notes after its end", p.notesByChannel[0].size() == 2 && p.lengthBeats == 4.0);

        Pattern steps { "", 4.0, { { 0, { { 0.0, 0.25 }, { 3.75, 0.25 } } } } };
        rotateSteps (steps, 0, 1);
        check ("Steps move round the end", steps.notesByChannel[0][0].startBeat == 0.25 && steps.notesByChannel[0][1].startBeat == 0.0);
        rotateSteps (steps, 0, -1);
        check ("... and back", steps.notesByChannel[0][0].startBeat == 0.0 && steps.notesByChannel[0][1].startBeat == 3.75);
        fillSteps (steps, 0, 4);
        check ("Every fourth step is filled", steps.notesByChannel[0].size() == 4 && steps.notesByChannel[0][3].startBeat == 3.0);

        const auto clone = clonePattern (s, 0);
        check ("A copy of a pattern comes right after it, and clips keep their pattern",
               clone == 1 && s.patterns[1].name == "Pattern 2" && s.patterns[1].notesByChannel == s.patterns[0].notesByChannel && s.playlist[1].item == 2 && isValid (s));
        removePattern (s, 0);
        check ("A removed pattern takes its clips along", s.patterns.size() == 2 && s.playlist.size() == 4 && s.playlist[0].item == 1 && isValid (s));
        check ("The next empty pattern is found", findEmptyPattern (s, 0) == 1 && s.patterns.size() == 2);
        check ("... or made", findEmptyPattern (s, 1) == 2 && s.patterns.size() == 3 && isValid (s));
        s.patterns.resize (1);
        s.playlist.clear();
        removePattern (s, 0);
        check ("The last pattern is only emptied", s.patterns.size() == 1 && isEmpty (s.patterns[0]));
        check ("Names of copies are counted", makeCopyName ("Kick") == "Kick 2" && makeCopyName ("Kick 9") == "Kick 10" && makeCopyName ("808") == "808 2" && makeCopyName ("") == " 2");
    }

    void testChannels()
    {
        std::cout << "\nChannels" << std::endl;
        const auto original = createFullSong();
        const auto notesOf = [] (const Song& s, const std::string& name)
        {
            for (size_t i = 0; i < s.channels.size(); ++i)
                if (s.channels[i].name == name)
                    if (const auto it = s.patterns[0].notesByChannel.find ((int) i); it != s.patterns[0].notesByChannel.end())
                        return it->second;

            return std::vector<Note>();
        };

        auto s = original;
        const auto added = addChannel (s, "Bass", "synth:bass", 99);
        check ("A new channel comes last, on an insert that exists", added == 4 && s.channels[4].insert == 3 && isValid (s));

        cloneChannel (s, 0, getFreePluginId (s));
        check ("A copy of a channel has the same notes, and the others keep theirs",
               s.channels[1].name == "Kick 2" && notesOf (s, "Kick 2") == notesOf (original, "Kick") && notesOf (s, "Snare") == notesOf (original, "Snare") && isValid (s));

        moveChannel (s, 0, 4);
        check ("Notes follow a channel that moves down", s.channels[4].name == "Kick" && notesOf (s, "Kick") == notesOf (original, "Kick") && notesOf (s, "Snare") == notesOf (original, "Snare"));
        moveChannel (s, 4, 0);
        check ("... and up", s.channels[0].name == "Kick" && notesOf (s, "Kick") == notesOf (original, "Kick") && notesOf (s, "Snare") == notesOf (original, "Snare"));

        removeChannel (s, 1);
        removeChannel (s, 4);
        check ("Removing what was added gives the old song back", s == original);

        while (s.channels.size() > 1)
            removeChannel (s, 0);

        removeChannel (s, 0);
        check ("The last channel stays", s.channels.size() == 1 && isValid (s));

        auto mixer = createFullSong();
        mixer.channels[0].insert = 1;
        mixer.channels[1].insert = 2;
        const auto third = mixer.inserts[2].name;
        removeInsert (mixer, 1);
        check ("Without a mixer track, its channels go to the first and the others stay where they were",
               mixer.channels[0].insert == 0 && mixer.inserts[(size_t) mixer.channels[1].insert].name == third && isValid (mixer));
    }

    void testClips()
    {
        std::cout << "\nClips" << std::endl;
        auto s = createFullSong();
        s.playlist = { { 5, 0, 2.0, 0 }, { 9, 0, 6.0, 1 } };

        auto clips = s.playlist;
        moveClips (clips, { 5, 9 }, 4.0, 1, 20);
        check ("Clips move together", clips[0].startBeat == 6.0 && clips[0].track == 1 && clips[1].startBeat == 10.0 && clips[1].track == 2);
        moveClips (clips, { 5, 9 }, -100.0, -100, 20);
        check ("... and keep their distance at the edge", clips[0].startBeat == 0.0 && clips[0].track == 0 && clips[1].startBeat == 4.0 && clips[1].track == 1);

        const auto fresh = pasteClips (s, copyClips (s.playlist, { 5, 9 }));
        check ("A copy continues after the original, at the same place in the bar", fresh == Ids { 10, 11 } && s.playlist[2].startBeat == 10.0 && s.playlist[3].startBeat == 14.0 && isValid (s));
        check ("Clips of patterns that are gone are not pasted", pasteClips (s, { { 1, 77, 0.0, 0 }, { 2, 0, 0.0, 99 } }).empty());

        auto muted = s;
        muted.tracks[4].solo = false;
        muted.playlist[0].mute = true;
        check ("A muted clip is not played", forPlayback (muted).playlist.size() == 3);

        // Two patterns, each used by two clips. One clip of each gets its own.
        s.patterns.resize (2);
        s.patterns[1].notesByChannel[1] = { { 1.0, 0.5, 40, 90 } };
        s.playlist = { { 1, 0, 0.0, 0 }, { 2, 0, 4.0, 0 }, { 3, 1, 8.0, 0 }, { 4, 1, 40.0, 0 } };
        const auto before = s;
        const auto last = makeUnique (s, { 2, 4 });
        const auto sounds = [] (const Song& x, int clip) { return x.patterns[(size_t) x.playlist[(size_t) clip].item].notesByChannel; };
        check ("Clips can be made independent", s.patterns.size() == 4 && isValid (s) && last == s.playlist[3].item
                                                    && s.playlist[0].item != s.playlist[1].item && s.playlist[2].item != s.playlist[3].item);
        check ("... and play the same as before", sounds (s, 0) == sounds (before, 0) && sounds (s, 1) == sounds (before, 1) && sounds (s, 2) == sounds (before, 2) && sounds (s, 3) == sounds (before, 3));
    }

    void testAudioClips()
    {
        std::cout << "\nAudio clips, and parts of clips" << std::endl;
        auto s = createEmptySong();
        s.bpm = 120.0;          // two beats a second
        s.patterns[0].lengthBeats = 8.0;
        s.audio = { { "a", "a.wav", 10.0 }, { "b", "b.wav", 3.0 } };
        s.playlist = { { 1, 0, 4.0, 0, false, audio }, { 2, 0, 0.0, 1 } };
        const auto clip = [&s] (int id) { return *std::find_if (s.playlist.begin(), s.playlist.end(), [id] (auto& p) { return p.id == id; }); };
        check ("Audio is as long as its file, whatever the tempo", getLength (s, clip (1)) == 20.0 && (s.bpm = 60.0, getLength (s, clip (1)) == 10.0));
        s.bpm = 120.0;

        const bool sliced = sliceClip (s, 1, 7.0) && sliceClip (s, 2, 3.0);
        const auto second = clip (3), fourth = clip (4);
        check ("A slice leaves two clips that go on after each other", sliced && isValid (s) && getLength (s, clip (1)) == 3.0 && second.startBeat == 7.0 && second.offset == 1.5
                                                                         && getLength (s, second) == 17.0 && getLength (s, clip (2)) == 3.0 && fourth.offset == 3.0 && getLength (s, fourth) == 5.0);
        check ("A slice outside a clip does nothing", ! sliceClip (s, 1, 4.0) && ! sliceClip (s, 1, 7.0) && ! sliceClip (s, 1, 99.0) && ! sliceClip (s, 77, 5.0) && s.playlist.size() == 4);

        trimClips (s, { 3 }, 1.0, -2.0);
        check ("A clip can be cut at both ends", clip (3).startBeat == 8.0 && clip (3).offset == 2.0 && getLength (s, clip (3)) == 14.0);
        trimClips (s, { 3 }, -100.0, 100.0);
        check ("... and pulled out again, but not longer than the file", clip (3).startBeat == 4.0 && clip (3).offset == 0.0 && clip (3).length == 0.0 && getLength (s, clip (3)) == 20.0);
        trimClips (s, { 1, 2, 3 }, 100.0, 0.0);
        check ("Something is always left", isValid (s) && getLength (s, clip (1)) >= shortestClip - 1.0e-9 && getLength (s, clip (2)) >= shortestClip - 1.0e-9 && getLength (s, clip (3)) >= shortestClip - 1.0e-9);

        s.playlist = { { 1, 0, 0.0, 0, false, audio, 1.0, 9.0 }, { 2, 0, 0.0, 1, false, pattern, 6.0, 0.0 } };
        trimClips (s, { 1, 2 }, -100.0, 0.0);
        check ("The start of the song is a limit too", clip (1).startBeat == 0.0 && clip (1).offset == 1.0 && clip (2).startBeat == 0.0 && clip (2).offset == 6.0);

        // The pattern becomes shorter than what is cut off the clip.
        setLength (s.patterns[0], 4.0);
        check ("A clip of something that is gone has no length, and does no harm", getLength (s, clip (2)) == 0.0 && isValid (s) && ! sliceClip (s, 2, 0.5)
                                                                                    && std::holds_alternative<Song> (fromText (toText (s))));

        s.playlist = { { 1, 1, 0.0, 0, false, audio }, { 2, 0, 0.0, 1 }, { 3, 1, 8.0, 0, false, audio } };
        const auto unique = makeUnique (s, { 3 });
        check ("Audio can be made independent", s.audio.size() == 3 && clip (3).item == 2 && clip (1).item == 1 && clip (2).item == 0 && s.audio[2].sound == "b.wav" && unique == -1);
        removeUnusedAudio (s);
        check ("Audio that no clip plays can be taken out", s.audio.size() == 2 && s.audio[0].name == "b" && clip (1).item == 0 && clip (3).item == 1 && clip (2).item == 0 && isValid (s));

        s.audio[1].insert = 1;
        s.inserts.push_back ({ "x" });
        const auto numInserts = s.inserts.size();
        removeInsert (s, 1);
        check ("Without its mixer track, audio goes to the first", s.inserts.size() == numInserts - 1 && s.audio[1].insert == 0 && isValid (s));
        removePattern (s, 0);
        check ("Removing a pattern leaves the audio with the same number", s.playlist.size() == 2 && isValid (s));

        const auto refused = [] (Song x) { return ! isValid (x) && std::holds_alternative<FileError> (fromText (toText (x))); };
        auto a = s, b = s, c = s, d = s;
        a.playlist[0].item = 2;
        b.playlist[0].offset = -1.0;
        c.audio[0].seconds = 0.0;
        d.audio[0].insert = 40;
        check ("Audio that is not there, and numbers that make no sense, are refused", refused (a) && refused (b) && refused (c) && refused (d));
    }

    void testRandomEdits()
    {
        std::cout << "\nRandom edits" << std::endl;
        std::mt19937 random (11);
        auto s = createFullSong();
        std::string why;
        int step = 0;

        for (; step < 30000 && why.empty(); ++step)
        {
            const auto pattern = (int) (random() % s.patterns.size()), channel = (int) (random() % s.channels.size());
            auto& p = s.patterns[(size_t) pattern];
            auto& notes = p.notesByChannel[channel];
            Indices some;
            Ids ids;

            for (int i = 0; i < (int) notes.size(); ++i)
                if (random() % 2 == 0)
                    some.push_back (i);

            for (auto& c : s.playlist)
                if (random() % 3 == 0)
                    ids.insert (c.id);

            switch (random() % 28)
            {
                case 0:     if (s.channels.size() < 12) addChannel (s, "New", "kick", (int) (random() % 9)); break;
                case 1:     if (s.channels.size() < 12) cloneChannel (s, channel, getFreePluginId (s)); break;
                case 2:     removeChannel (s, channel); break;
                case 3:     moveChannel (s, channel, (int) (random() % 14) - 1); break;
                case 4:     if (s.patterns.size() < 12) clonePattern (s, pattern); break;
                case 5:     removePattern (s, pattern); break;
                case 6:     findEmptyPattern (s, pattern); break;
                case 7:     moveNotes (notes, some, (double) (random() % 800) / 10.0 - 40.0, (int) (random() % 60) - 30); growToFit (p); break;
                case 8:     removeNotes (notes, some); break;
                case 9:     quantiseNotes (notes, some, 0.25); growToFit (p); break;
                case 10:    glueNotes (notes, some); break;
                case 11:    if (! notes.empty()) sliceNote (notes, (int) (random() % notes.size()), (double) (random() % 640) / 16.0); break;
                case 12:    if (notes.size() < 200) { pasteNotes (notes, copyNotes (notes, some)); growToFit (p); } break;
                case 13:    setLength (p, (double) (random() % 20)); break;
                case 14:    rotateSteps (p, channel, (int) (random() % 40) - 20); break;
                case 15:    fillSteps (p, channel, (int) (random() % 5)); break;
                case 16:    if (s.playlist.size() < 200) pasteClips (s, copyClips (s.playlist, ids)); break;
                case 17:    moveClips (s.playlist, ids, (double) (random() % 800) / 10.0 - 40.0, (int) (random() % 40) - 20, (int) s.tracks.size()); break;
                case 18:    removeClips (s.playlist, ids); break;
                case 19:    s.playlist.push_back ({ getFreeId (s.playlist), pattern, (double) (random() % 100), (int) (random() % s.tracks.size()) }); break;
                case 20:    if (s.patterns.size() < 12) makeUnique (s, ids); break;
                case 21:    removeInsert (s, (int) (random() % 9)); break;
                case 22:    if (s.inserts.size() < 8) s.inserts.push_back ({ "New" }); break;
                case 23:    trimClips (s, ids, (double) (random() % 200) / 10.0 - 10.0, (double) (random() % 200) / 10.0 - 10.0); break;
                case 24:    if (! s.playlist.empty() && s.playlist.size() < 200) sliceClip (s, s.playlist[random() % s.playlist.size()].id, (double) (random() % 1600) / 16.0); break;
                case 25:    removeUnusedAudio (s); break;
                case 26:
                    if (s.audio.size() < 12)
                        s.audio.push_back ({ "New", "x.wav", 0.1 + (double) (random() % 100), (int) (random() % s.inserts.size()) });

                    s.playlist.push_back ({ getFreeId (s.playlist), (int) (random() % s.audio.size()), (double) (random() % 100), (int) (random() % s.tracks.size()), false, audio });
                    break;
                default:    notes.push_back ({ (double) (random() % 400) / 100.0, 0.25, (int) (random() % 128), 1 + (int) (random() % 127) }); growToFit (p); break;
            }

            isValid (s, &why);

            for (auto& c : s.playlist)
                if (why.empty() && (getLength (s, c) < 0.0 || getLength (s, c) > toBeats (s, c, getFullLength (s, c)) + 1.0e-6))
                    why = "a clip that is longer than what it plays";
        }

        check ("30000 random edits keep every rule", why.empty(), why.empty() ? "" : why + " after step " + std::to_string (step));
        const auto r = fromText (toText (s));
        auto renumbered = s;

        for (size_t i = 0; i < renumbered.playlist.size(); ++i)
            renumbered.playlist[i].id = (int) i + 1;

        int id = 0;
        forEachPlugin (renumbered, [&id] (auto& p) { p.id = ++id; });

        check ("... and the result survives a file", std::holds_alternative<Song> (r) && std::get<Song> (r) == renumbered, describe (r));
    }
}

int main()
{
    testFiles();
    testDamagedFiles();
    testNotes();
    testPatterns();
    testChannels();
    testClips();
    testAudioClips();
    testRandomEdits();
    std::cout << (failures == 0 ? "\nALL PASSED" : "\nFAILED: " + std::to_string (failures)) << std::endl;
    return failures == 0 ? 0 : 1;
}
