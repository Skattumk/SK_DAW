// SPDX-License-Identifier: AGPL-3.0-only
/*  Song files and the editing functions. Neither JUCE nor the engine is needed. */
#include "song/SongEdits.h"
#include "song/SongFile.h"

#include <cmath>
#include <functional>
#include <iostream>
#include <random>
#include <set>

using namespace song;

namespace
{
    constexpr auto audio = Placement::Kind::audio, pattern = Placement::Kind::pattern, automation = Placement::Kind::automation;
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
        s.patterns[0].wheels = { { { 0, Wheel::bend }, { { 0.0, -1.0 }, { 1.0 / 3.0, 1.0 / 3.0 }, { 2.0, 0.0 } } }, { { 3, Wheel::modulation }, { { 0.1, 1.0 } } } };
        s.tracks[4] = { "Track", true, true };
        s.audio = { { "Vokal \"1\"", "Recordings/vokal æ.wav", 12.0 + 1.0 / 3.0, 1, -3.3, 0.7, 4 }, { "Loop", "C:\\Lyder\\loop.wav", 2.0, 0, 0.0, 0.0, 5, 92.0 + 1.0 / 3.0, false } };
        s.playlist = { { 1, 0, 0.0, 0 }, { 2, 1, 4.0 / 3.0, 19, true }, { 3, 1, 8.0, 2, false, audio, 0.1, 1.0 / 3.0 }, { 4, 0, 9.0, 3, true, audio }, { 5, 1, 12.0, 0, false, pattern, 1.5, 7.0 } };

        // Every kind of target. The plugins have the numbers that they get when a file is opened.
        s.automation = { { "a", { Target::Kind::masterVolume, 0, {} }, { { 0.0, 1.0 / 3.0 } }, 1 }, { "b", { Target::Kind::insertVolume, 1, {} }, { { 0.0, 0.0, 0.1 }, { 1.0 / 3.0, 1.0, -1.0 }, { 1.0 / 3.0, 0.2 } }, 2 },
                         { "c", { Target::Kind::insertPan, 0, {} }, { { 2.0, 0.5 } } }, { "d", { Target::Kind::channelVolume, 3, {} }, { { 2.0, 0.5 } } }, { "e", { Target::Kind::channelPan, 0, {} }, { { 2.0, 0.5 } } },
                         { "f", { Target::Kind::plugin, 2, "roomSize" }, { { 0.0, 0.5 } } }, { "g", { Target::Kind::plugin, 1, "ID \"7\" æ" }, { { 0.0, 0.5 } } } };

        for (int i = 0; i < 7; ++i)
            s.playlist.push_back ({ 6 + i, i, 1.0 + i / 3.0, 5 + i, i == 2, automation, 0.1 * i, 8.0 });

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
        check ("A file from a newer version is recognised", kindOf ("{\"format\": \"skdaw-song\", \"version\": 6, \"news\": {}}") == (int) FileError::Kind::newer);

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
            { "a channel without an insert", [] (Song& s) { s.channels[0].insert = (int) s.inserts.size(); } },
            { "a negative insert", [] (Song& s) { s.channels[0].insert = -1; } },
            { "a wheel for a channel that is not there", [] (Song& s) { s.patterns[0].wheels[{ 4, Wheel::bend }] = { {} }; } },
            { "a wheel that is turned too far", [] (Song& s) { s.patterns[0].wheels[{ 0, Wheel::modulation }] = { { 0.0, -0.1 } }; } },
            { "a wheel that goes back in time", [] (Song& s) { s.patterns[0].wheels[{ 0, Wheel::bend }] = { { 1.0, 0.1 }, { 0.5, 0.2 } }; } },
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
        check ("A removed pattern takes its clips along", s.patterns.size() == 2 && s.playlist.size() == 11 && s.playlist[0].item == 1 && isValid (s));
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
        check ("A new channel comes last, on an insert that exists", added == 4 && s.channels[4].insert == (int) s.inserts.size() - 1 && isValid (s));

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

        const auto fresh = pasteClips (s, copy (s, { 5, 9 }));
        check ("A copy continues after the original, at the same place in the bar", fresh == Ids { 10, 11 } && s.playlist[2].startBeat == 10.0 && s.playlist[3].startBeat == 14.0 && isValid (s));

        // Copied, and then the song changes
        {
            auto t = s;
            t.patterns.push_back ({ "Third", 4.0, { { 0, { { 1.0, 1.0, 50, 90 } } } } });
            t.playlist = { { 1, 1, 0.0, 0 }, { 2, 2, 4.0, 1 } };
            const auto copied = copy (t, { 2 });
            clonePattern (t, 0);
            pasteClips (t, copied);
            check ("A copied clip keeps its pattern when the patterns get other numbers", t.patterns[(size_t) t.playlist.back().item].name == "Third" && isValid (t));
            removePattern (t, t.playlist.back().item);
            const auto before = t.patterns.size();
            pasteClips (t, copied);
            check ("... and brings it back when it is gone", t.patterns.size() == before + 1 && t.patterns.back().name == "Third" && t.playlist.back().item == (int) before && isValid (t));
            t.playlist = { { 1, 0, 0.0, 30 } };
            check ("Clips on a track that is gone are not pasted", pasteClips (t, copy (t, { 1 })).empty());
        }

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

    void testNames()
    {
        std::cout << "\nMixer tracks" << std::endl;
        auto s = createEmptySong();
        check ("Nobody has named them yet", std::all_of (s.inserts.begin(), s.inserts.end(), [] (auto& i) { return i.name.empty(); }) && getInsertName (s, 2) == "Insert 3");
        check ("Each drum has its own", std::set<int> { s.channels[0].insert, s.channels[1].insert, s.channels[2].insert, s.channels[3].insert }.size() == 4);
        const auto count = s.inserts.size();
        const auto first = takeInsert (s, "Lead");
        check ("Something new gets the first free one", first == 4 && s.inserts[4].name == "Lead" && s.inserts.size() == count);
        check ("... and the same one again when it is not used", takeInsert (s, "Lead") == 4);
        s.channels[0].insert = 4;
        s.inserts[5].volumeDb = -3.0;
        s.automation = { { "a", { Target::Kind::insertVolume, 6, {} }, { { 0.0, 0.5 } } } };
        check ("... but never one that somebody uses or has touched", takeInsert (s, "Lead") == 0 && takeInsert (s, "Pad") == 7);

        for (auto& i : s.inserts)
            i.volumeDb = -1.0;

        check ("A full mixer gets one more", takeInsert (s, "New") == (int) count && s.inserts.size() == count + 1 && isValid (s));

        auto old = createEmptySong();
        old.tracks[0].name = "Spor 1";
        old.tracks[1].name = "Spor 7";
        old.inserts[1].name = "Spor 2";
        const auto read = fromText (toText (old));
        const auto* now = std::get_if<Song> (&read);
        check ("Automatic names in old songs become the new ones", now != nullptr && getTrackName (*now, 0) == "Track 1" && getTrackName (*now, 1) == "Spor 7" && getInsertName (*now, 1) == "Insert 2");
    }

    void testTracks()
    {
        std::cout << "\nTracks" << std::endl;
        auto s = createEmptySong();
        s.tracks = { { "a" }, { "b" }, { "c" } };
        s.playlist = { { 1, 0, 0.0, 0 }, { 2, 0, 0.0, 2 } };
        const auto names = [&s] { std::string result; for (auto& t : s.tracks) result += t.name.empty() ? '-' : t.name[0]; return result; };
        const auto trackOf = [&s] (int id) { return std::find_if (s.playlist.begin(), s.playlist.end(), [id] (auto& p) { return p.id == id; })->track; };
        check ("The first track without clips is found", getFreeTrack (s) == 1 && makeFreeTrack (s) == 1 && s.tracks.size() == 3);
        moveTrack (s, 2, 0);
        check ("A track takes its clips along when it is moved", names() == "cab" && trackOf (2) == 0 && trackOf (1) == 1);
        moveTrack (s, 0, 2);
        check ("... and back", names() == "abc" && trackOf (1) == 0 && trackOf (2) == 2);
        insertTrack (s, 1);
        check ("A new track pushes the others down", names() == "a-bc" && getTrackName (s, 1) == "Track 2" && trackOf (1) == 0 && trackOf (2) == 3 && isValid (s));
        removeTrack (s, 0);
        check ("A removed track takes its clips with it", names() == "-bc" && getTrackName (s, 0) == "Track 1" && s.playlist.size() == 1 && trackOf (2) == 2 && isValid (s));
        s.playlist = { { 1, 0, 0.0, 0 }, { 2, 0, 0.0, 1 }, { 3, 0, 0.0, 2 } };
        check ("When all are used, there will be one more", makeFreeTrack (s) == 3 && s.tracks.size() == 4 && isValid (s));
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

        // Two bars at 100 beats per minute, in a song at 120
        {
            auto t = createEmptySong();
            t.bpm = 120.0;
            t.audio = { { "a", "a.wav", 4.8, 0, 0.0, 0.0, 0, 100.0 } };
            t.playlist = { { 1, 0, 4.0, 0, false, audio } };
            const auto near = [] (double x, double y) { return std::abs (x - y) < 1.0e-9; };
            const auto lasts = [&] (double bpm) { t.bpm = bpm; return getLength (t, t.playlist[0]); };
            check ("Audio with a tempo of its own lasts as many beats at any tempo", near (lasts (60.0), 8.0) && near (lasts (173.0), 8.0) && near (getSpeed (t, t.audio[0]), 1.73));
            t.bpm = 150.0;
            check ("... and is cut in the right place in the file", sliceClip (t, 1, 7.0) && near (t.playlist[1].offset, 1.8) && near (t.playlist[0].length, 1.8) && near (getLength (t, t.playlist[1]), 5.0));
            trimClips (t, { 2 }, 1.0, -2.0);
            check ("... also at the ends", near (t.playlist[1].startBeat, 8.0) && near (t.playlist[1].offset, 2.4) && near (t.playlist[1].length, 1.2) && isValid (t));

            const auto stretched = stretchClip (t, 1, 4.0);
            check ("It can be stretched to a length, and so are the other clips of it", stretched && near (getLength (t, t.playlist[0]), 4.0) && near (getLength (t, t.playlist[1]), 2.0 * 4.0 / 3.0) && near (t.audio[0].bpm, 400.0 / 3.0));
            const auto before = t;
            check ("... but not to a tempo that is impossible", ! stretchClip (t, 1, 0.0) && ! stretchClip (t, 1, 1000.0) && ! stretchClip (t, 1, -4.0) && ! stretchClip (t, 77, 4.0) && t == before);

            // A loop in three pieces after each other, another one further on, and one on the next track
            t.playlist = { { 1, 0, 4.0, 0, false, audio, 0.0, 1.2 }, { 2, 0, 0.0, 0, false, audio, 2.4, 0.0 }, { 3, 0, 0.0, 0, false, audio, 1.2, 1.2 }, { 4, 0, 40.0, 0, false, audio }, { 5, 0, 6.0, 1, false, audio } };
            t.audio[0].bpm = 100.0;
            t.playlist[2].startBeat = 6.0;
            t.playlist[1].startBeat = 8.0;
            check ("Pieces of a sound still go on after each other when it is stretched", setAudioTempo (t, 0, 200.0) && t.playlist[0].startBeat == 4.0 && near (t.playlist[2].startBeat, 8.0) && near (t.playlist[1].startBeat, 12.0)
                                                                                            && t.playlist[3].startBeat == 40.0 && t.playlist[4].startBeat == 6.0 && isValid (t));
            check ("... and when it goes back", setAudioTempo (t, 0, 100.0) && near (t.playlist[2].startBeat, 6.0) && near (t.playlist[1].startBeat, 8.0));

            // Two loops in four pieces each, in any order. When they are twice as long they can lie on top of each other, but
            // nothing is mixed up.
            for (auto second : { 13.0, 12.0, 8.0 })
                for (auto& order : std::vector<std::vector<int>> { { 0, 1, 2, 3 }, { 0, 2, 1, 3 }, { 3, 1, 0, 2 } })
                {
                    t.playlist.clear();

                    for (int i = 0; i < 8; ++i)
                    {
                        const auto piece = order[(size_t) i % 4];
                        t.playlist.push_back ({ i + 1, 0, (i < 4 ? 0.0 : second) + (i % 4) * 2.0, 0, false, audio, piece * 1.2, piece == 3 ? 0.0 : 1.2 });
                    }

                    // The second one follows if it is right after the first.
                    const auto isAt = [&] (double beats)
                    {
                        bool result = true;

                        for (int i = 0; i < 8; ++i)
                            result = result && near (t.playlist[(size_t) i].startBeat, (i < 4 ? 0.0 : second == 8.0 ? 4.0 * beats : second) + (i % 4) * beats);

                        return result;
                    };
                    t.audio[0].bpm = 100.0;
                    const bool isRight = setAudioTempo (t, 0, 200.0) && isAt (4.0) && setAudioTempo (t, 0, 100.0) && isAt (2.0) && setAudioTempo (t, 0, 50.0) && isAt (1.0) && setAudioTempo (t, 0, 100.0) && isAt (2.0);
                    check ("... also with another loop from beat " + std::to_string ((int) second) + ", in the order " + std::to_string (order[0]) + std::to_string (order[1]) + std::to_string (order[2]) + std::to_string (order[3]), isRight);
                }

            // Copies in a row
            t.playlist = { { 1, 0, 0.0, 0, false, audio }, { 2, 0, 8.0, 0, false, audio }, { 3, 0, 16.0, 0, false, audio }, { 4, 0, 60.0, 0, false, audio } };
            const auto isAt = [&] (double beats) { return near (t.playlist[1].startBeat, beats) && near (t.playlist[2].startBeat, 2.0 * beats) && t.playlist[3].startBeat == 60.0; };
            check ("... and copies in a row", setAudioTempo (t, 0, 200.0) && isAt (16.0) && setAudioTempo (t, 0, 50.0) && isAt (4.0) && setAudioTempo (t, 0, 100.0) && isAt (8.0));

            auto slow = t, fast = t, none = t;
            slow.audio[0].bpm = 9.0;
            fast.audio[0].bpm = 1000.0;
            none.audio[0].bpm = 0.0;
            check ("A tempo that makes no sense is refused in a file", ! isValid (slow) && ! isValid (fast) && isValid (none)
                                                                        && std::holds_alternative<FileError> (fromText (toText (slow))) && std::holds_alternative<Song> (fromText (toText (none))));
        }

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

    void testAutomation()
    {
        {
            auto s = createFullSong();
            s.patterns[0].notesByChannel[0].clear();
            fillSteps (s.patterns[0], 0, 4);
            s.patterns.push_back ({ "Melody", 4.0, { { 0, { { 0.0, 1.5, 64, 100 } } } } });
            setStepPitch (s, 0, 36);
            check ("The steps of a channel move with its pitch, and a melody stays", s.channels[0].stepPitch == 36 && s.patterns[0].notesByChannel[0].at (1).pitch == 36 && isStep (s.patterns[0].notesByChannel[0][1], 36)
                                                                                       && s.patterns.back().notesByChannel[0][0].pitch == 64);
            const auto again = fromText (toText (s));
            check ("... also in a file", std::holds_alternative<Song> (again) && std::get<Song> (again).channels[0].stepPitch == 36);
            s.channels[0].stepPitch = 128;
            check ("A step is a note that exists", ! isValid (s));
        }

        std::cout << "\nWheels" << std::endl;
        {
            constexpr auto bend = Wheel::bend, modulation = Wheel::modulation;
            Pattern p { "p", 4.0, {} };
            const auto at = [&] (double beat, int channel = 0, Wheel wheel = Wheel::bend) { return getWheel (p, channel, wheel, beat); };
            drawWheel (p, 0, bend, { 1.0, 0.0 }, { 2.0, 1.0 });
            check ("A line can be drawn, and is at rest outside it", at (0.9) == 0.0 && std::abs (at (1.5) - 0.5) < 0.04 && at (2.0) == 1.0 && at (2.1) == 0.0 && at (3.9) == 0.0);
            drawWheel (p, 0, bend, { 3.0, 0.5 }, { 2.5, -0.5 });
            check ("... also towards the left", at (2.5) == -0.5 && std::abs (at (3.0) - 0.5) < 1.0e-9 && at (3.1) == 0.0 && at (2.0) == 1.0);
            const auto before = p;
            drawWheel (p, 0, bend, { 1.5, 0.2 }, { 1.5, 0.2 });
            check ("A click changes one step only", at (1.5) == 0.2 && at (1.5 - 0.01) == getWheel (before, 0, bend, 1.5 - 0.01) && at (1.5 + 0.04) == getWheel (before, 0, bend, 1.5 + 0.04));
            drawWheel (p, 0, bend, { 0.0, 0.0 }, { 9.0, 0.0 });
            check ("Drawn flat, nothing is left", p.wheels.empty() && isEmpty (p));
            drawWheel (p, 0, bend, { 3.5, 1.0 }, { 99.0, 1.0 });
            check ("Nothing is drawn after the end", at (3.99) == 1.0 && p.wheels.at ({ 0, bend }).size() == 1 && p.lengthBeats == 4.0);
            drawWheel (p, 0, bend, { 4.0, 0.3 }, { 5.0, 0.3 });
            check ("... or when it begins there", p.wheels.at ({ 0, bend }).size() == 1);
            p.wheels.clear();

            // Two rounds from a keyboard. The second one is turned between beat 1 and 2.
            for (int i = 0; i < 8; ++i)
                recordWheel (p, 0, modulation, { i * 0.5, 0.1 * (i + 1) }, i * 0.5 + 1.0);

            recordWheel (p, 0, modulation, { 1.1, 0.9 }, 2.0);
            recordWheel (p, 0, modulation, { 1.9, 0.95 }, 2.0);
            const auto& moves = p.wheels.at ({ 0, modulation });
            check ("A new turn replaces what was under it, and nothing else", moves.size() == 9 && at (1.05, 0, modulation) == 0.1 * 3 && at (1.6, 0, modulation) == 0.9 && at (1.95, 0, modulation) == 0.95
                                                                                && at (2.0, 0, modulation) == 0.1 * 5, std::to_string (moves.size()));
            check ("... and it stays in order", std::is_sorted (moves.begin(), moves.end(), [] (auto& a, auto& b) { return a.beat < b.beat; }));

            auto s = createEmptySong();
            s.patterns[0] = p;
            const auto clone = cloneChannel (s, 0, 9);
            const auto& wheels = s.patterns[0].wheels;
            check ("A cloned channel has the same wheels", clone == 1 && wheels.size() == 2 && wheels.at ({ 0, modulation }) == wheels.at ({ 1, modulation }));
            removeChannel (s, 0);
            check ("... and a removed one takes its own along", wheels.size() == 1 && wheels.count ({ 0, modulation }) == 1);
            moveChannel (s, 0, 2);
            check ("... and they follow when it moves", wheels.size() == 1 && wheels.count ({ 2, modulation }) == 1);
            check ("A pattern with only a wheel is not empty", ! isEmpty (s.patterns[0]));
            setLength (s.patterns[0], 2.0);
            check ("A shorter pattern loses what is after its end", wheels.at ({ 2, modulation }).back().beat < 2.0);
            recordWheel (s.patterns[0], 2, modulation, { 5.0, 0.5 }, 6.0);
            growToFit (s.patterns[0]);
            check ("A recorded turn after the end makes it longer", s.patterns[0].lengthBeats == 8.0 && isValid (s));
        }

        std::cout << "\nAutomation" << std::endl;
        const auto isNear = [] (double a, double b) { return std::abs (a - b) < 1.0e-9; };
        const std::vector<Point> points { { 1.0, 0.2 }, { 3.0, 0.8 }, { 3.0, 0.4, 1.0 }, { 5.0, 1.0, -1.0 }, { 7.0, 0.0 } };
        check ("A curve stands still before and after its points, and goes straight between them",
               getValue (points, 0.0) == 0.2 && getValue (points, 99.0) == 0.0 && isNear (getValue (points, 2.0), 0.5) && getValue ({}, 1.0) == 0.0);
        check ("Two points in one place are a jump", isNear (getValue (points, 3.0 - 1.0e-12), 0.8) && getValue (points, 3.0) == 0.4);
        check ("A line can wait or hurry", getValue (points, 4.0) < 0.45 && getValue (points, 4.0) > 0.4 && getValue (points, 6.0) < 0.05 && getValue (points, 6.0) > 0.0);

        bool isRising = true;

        for (auto bend : { -1.0, -0.3, 0.0, 0.0001, 0.5, 1.0 })
            for (int i = 0; i < 100; ++i)
                isRising = isRising && bendLine (i / 100.0, bend) < bendLine ((i + 1) / 100.0, bend) && isNear (bendLine (0.0, bend), 0.0) && isNear (bendLine (1.0, bend), 1.0);

        check ("... and always gets where it is going", isRising);
        const std::vector<Point> steps { { 0.0, 0.2, hold }, { 2.0, 0.8, hold }, { 4.0, 0.0 } };
        check ("... or stay until the next point", getValue (steps, 1.999) == 0.2 && getValue (steps, 2.0) == 0.8 && getValue (steps, 3.999) == 0.8 && getValue (steps, 4.0) == 0.0);
        check ("The scale of the faders goes both ways", isNear (fromFader (toFader (-12.0)), -12.0) && isNear (toFader (6.0), 1.0) && toFader (-200.0) == 0.0 && fromFader (0.0) == -100.0);

        std::vector<Point> line { { 0.0, 0.5 }, { 4.0, 0.5 } };
        const auto added = addPoint (line, { 2.0, 7.0 });
        check ("A point gets its place in the row", added == 1 && line.size() == 3 && line[1].beat == 2.0 && line[1].value == 1.0);
        std::vector<Point> stairs { { 0.0, 0.5, hold }, { 4.0, 0.9 } };
        addPoint (stairs, { 2.0, 0.1 });
        check ("... and in the middle of a step, the rest is still a step", getValue (stairs, 1.9) == 0.5 && getValue (stairs, 3.9) == 0.1);
        movePoint (line, 1, 99.0, -3.0);
        check ("... and cannot be dragged past its neighbours", line[1].beat == 4.0 && line[1].value == 0.0);
        movePoint (line, 0, -5.0, 0.1);
        check ("... or out of the clip", line[0].beat == 0.0);

        const auto full = createFullSong();
        const auto names = [] (const Song& x) { std::string result; for (auto& a : x.automation) result += a.name; return result; };
        auto s = full;
        removeInsert (s, 1);
        check ("Automation goes with its mixer track", names (s) == "acdefg" && isValid (s) && s.playlist.size() == full.playlist.size() - 1);
        removeInsert (s, 0);
        check ("... also the effects on it", names (s) == "adeg" && isValid (s));

        s = full;
        moveChannel (s, 3, 0);
        check ("It follows a channel that is moved", s.automation[3].target.index == 0 && s.automation[4].target.index == 1 && isValid (s));
        removeChannel (s, 0);
        check ("... and goes when the channel is removed", names (s) == "abcefg" && s.automation[3].target.index == 0 && isValid (s));

        s = full;
        s.inserts[0].effects.clear();
        check ("Automation of an effect that is gone breaks the rules", ! isValid (s));
        removeLostAutomation (s);
        check ("... until it is taken out", isValid (s) && names (s) == "abcdeg");

        s.playlist.pop_back();
        removeUnusedAutomation (s);
        check ("Automation without a clip is not kept in a file", names (s) == "abcde" && isValid (s));

        const auto id = s.playlist.back().id;
        check ("An automation clip can be divided", sliceClip (s, id, s.playlist.back().startBeat + 3.0) && s.playlist.back().offset > 3.0 && isValid (s));
        trimClips (s, { id }, 0.0, 1000.0);
        check ("... and pulled out as long as you like", std::any_of (s.playlist.begin(), s.playlist.end(), [&] (auto& p) { return p.id == id && p.length > 1000.0; }) && isValid (s));
        const auto before = s.automation.size();
        makeUnique (s, { id });
        check ("... and made independent", s.automation.size() == before + 1 && isValid (s));

        const auto refused = [] (Song x) { return ! isValid (x) && std::holds_alternative<FileError> (fromText (toText (x))); };
        auto a = full, b = full, c = full, d = full, e = full, f = full;
        std::swap (a.automation[1].points[0], a.automation[1].points[1]);
        b.automation[1].points[0].value = 1.1;
        c.automation[1].points.clear();
        d.automation[1].target.index = 99;
        e.playlist.back().length = 0.0;
        f.automation[1].points[0].bend = -2.0;
        check ("Points out of order, wrong values and curves of nothing are refused", refused (a) && refused (b) && refused (c) && refused (d) && refused (e) && refused (f));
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

            switch (random() % 34)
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
                case 16:    if (s.playlist.size() < 200) pasteClips (s, copy (s, ids)); break;
                case 17:    moveClips (s.playlist, ids, (double) (random() % 800) / 10.0 - 40.0, (int) (random() % 40) - 20, (int) s.tracks.size()); break;
                case 18:    removeClips (s.playlist, ids); break;
                case 19:    s.playlist.push_back ({ getFreeId (s.playlist), pattern, (double) (random() % 100), (int) (random() % s.tracks.size()) }); break;
                case 20:    if (s.patterns.size() < 12) makeUnique (s, ids); break;
                case 21:    removeInsert (s, (int) (random() % 9)); break;
                case 22:    if (s.inserts.size() < 8) s.inserts.push_back ({ "New" }); break;
                case 33:    if (! s.playlist.empty()) stretchClip (s, s.playlist[random() % s.playlist.size()].id, (double) (random() % 400) / 10.0); break;
                case 23:    trimClips (s, ids, (double) (random() % 200) / 10.0 - 10.0, (double) (random() % 200) / 10.0 - 10.0); break;
                case 24:    if (! s.playlist.empty() && s.playlist.size() < 200) sliceClip (s, s.playlist[random() % s.playlist.size()].id, (double) (random() % 1600) / 16.0); break;
                case 25:    removeUnusedAudio (s); removeUnusedAutomation (s); break;
                case 31:
                    switch (const auto track = (int) (random() % s.tracks.size()); random() % 3)
                    {
                        case 0:     if (s.tracks.size() < 30) insertTrack (s, track); break;
                        case 1:     if (s.tracks.size() > 10) removeTrack (s, track); break;
                        default:    moveTrack (s, track, (int) (random() % 40) - 5); break;
                    }

                    break;
                case 27:    if (! s.automation.empty()) addPoint (s.automation[random() % s.automation.size()].points, { (double) (random() % 100) / 3.0, (double) (random() % 100) / 99.0 }); break;
                case 28:
                    if (! s.automation.empty())
                    {
                        auto& points = s.automation[random() % s.automation.size()].points;
                        movePoint (points, (int) (random() % points.size()), (double) (random() % 200) - 50.0, (double) (random() % 300) / 100.0 - 1.0);
                    }

                    break;
                case 29:
                case 30:
                    if (s.automation.size() < 12)
                        s.automation.push_back ({ "New", { (Target::Kind) (random() % 5), 0, {} }, { { 0.0, 0.5 } } });

                    s.playlist.push_back ({ getFreeId (s.playlist), (int) (random() % s.automation.size()), (double) (random() % 100), (int) (random() % s.tracks.size()), false, automation, 0.0, 4.0 });
                    break;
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
    testNames();
    testTracks();
    testAudioClips();
    testAutomation();
    testRandomEdits();
    std::cout << (failures == 0 ? "\nALL PASSED" : "\nFAILED: " + std::to_string (failures)) << std::endl;
    return failures == 0 ? 0 : 1;
}
