// SPDX-License-Identifier: AGPL-3.0-only
#include "SongFile.h"
#include "SongEdits.h"

#include <charconv>
#include <string_view>
#include <cmath>
#include <cstdint>
#include <utility>

namespace song
{
namespace
{
    constexpr size_t maxAudio = 20000, maxAutomation = 20000, maxPoints = 1000000, maxPatterns = 5000, maxNotes = 1000000,
                     maxName = 400, maxSound = 4000, maxState = 128 * 1024 * 1024, maxSettings = maxAutomation, maxValues = 2500000;
    constexpr int maxDepth = 12;

    struct Problem
    {
        FileError error;
    };

    [[noreturn]] void fail (const std::string& detail, FileError::Kind kind = FileError::Kind::damaged)
    {
        throw Problem { { kind, detail } };
    }

    //==============================================================================
    /** A JSON value. Only what a song file needs: keys that are not known are kept, but nobody asks for them. */
    struct Value
    {
        enum class Type { null, boolean, number, text, list, object };

        Type type = Type::null;
        bool boolean = false;
        double number = 0.0;
        std::string text;
        std::vector<Value> items;               ///< of a list, or the values of an object
        std::vector<std::string> keys;          ///< of an object, in step with items
        std::vector<double> row;                ///< of a list with only numbers. There are many of those, and this is much smaller.

        const Value* find (const char* key) const
        {
            for (size_t i = 0; i < keys.size(); ++i)
                if (keys[i] == key)
                    return &items[i];

            return nullptr;
        }
    };

    class Reader
    {
    public:
        explicit Reader (const std::string& s) : at (s.data()), end (s.data() + s.size()), begin (s.data()) {}

        Value readAll()
        {
            auto v = read (0);
            skipSpace();

            if (at != end)
                failHere ("text after the end");

            return v;
        }

    private:
        [[noreturn]] void failHere (const std::string& what) const
        {
            fail (what + " at byte " + std::to_string (at - begin));
        }

        void skipSpace()
        {
            while (at != end && (*at == ' ' || *at == '\n' || *at == '\r' || *at == '\t'))
                ++at;
        }

        bool take (char c)
        {
            skipSpace();

            if (at == end || *at != c)
                return false;

            ++at;
            return true;
        }

        void expect (char c)
        {
            if (! take (c))
                failHere (std::string ("expected ") + c);
        }

        bool takeWord (const char* word)
        {
            const std::string w (word);

            if ((size_t) (end - at) < w.size() || w.compare (0, w.size(), at, w.size()) != 0)
                return false;

            at += w.size();
            return true;
        }

        Value read (int depth)
        {
            // A small file must not be able to fill the memory.
            if (depth > maxDepth || ++numValues > maxValues)
                failHere ("too much in the file");

            skipSpace();

            if (at == end)
                failHere ("the file ends too early");

            Value v;

            if (*at == '{')
            {
                v.type = Value::Type::object;
                ++at;

                if (take ('}'))
                    return v;

                do
                {
                    skipSpace();
                    v.keys.push_back (readString());
                    expect (':');
                    v.items.push_back (read (depth + 1));
                }
                while (take (','));

                expect ('}');
            }
            else if (*at == '[')
            {
                v.type = Value::Type::list;
                ++at;

                if (take (']'))
                    return v;

                do
                {
                    skipSpace();

                    if (v.items.empty() && at != end && (*at == '-' || (*at >= '0' && *at <= '9')))
                    {
                        v.row.push_back (readNumber());
                        continue;
                    }

                    if (! v.row.empty())
                        failHere ("a list that mixes numbers and other values");

                    v.items.push_back (read (depth + 1));
                }
                while (take (','));

                expect (']');
            }
            else if (*at == '"')
            {
                v.type = Value::Type::text;
                v.text = readString();
            }
            else if (takeWord ("true"))     { v.type = Value::Type::boolean; v.boolean = true; }
            else if (takeWord ("false"))    { v.type = Value::Type::boolean; }
            else if (takeWord ("null"))     {}
            else
            {
                v.type = Value::Type::number;
                v.number = readNumber();
            }

            return v;
        }

        /** Never depends on the language of the computer, and gives back exactly what to_chars wrote. */
        double readNumber()
        {
            double d = 0.0;
            const auto [stop, error] = std::from_chars (at, end, d);

            if (error != std::errc() || ! std::isfinite (d))
                failHere ("not a value");

            at = stop;
            return d;
        }

        unsigned readHex()
        {
            unsigned code = 0;

            if (end - at < 4 || std::from_chars (at, at + 4, code, 16).ptr != at + 4)
                failHere ("a broken \\u code");

            at += 4;
            return code;
        }

        std::string readString()
        {
            if (at == end || *at != '"')
                failHere ("expected a text");

            ++at;
            std::string s;

            while (at != end && *at != '"')
            {
                const auto c = *at++;

                if ((unsigned char) c < 0x20)
                    failHere ("a control character in a text");

                if (c != '\\')
                {
                    s += c;
                    continue;
                }

                if (at == end)
                    break;

                switch (*at++)
                {
                    case '"':   s += '"'; break;
                    case '\\':  s += '\\'; break;
                    case '/':   s += '/'; break;
                    case 'b':   s += '\b'; break;
                    case 'f':   s += '\f'; break;
                    case 'n':   s += '\n'; break;
                    case 'r':   s += '\r'; break;
                    case 't':   s += '\t'; break;
                    case 'u':
                    {
                        auto code = readHex();

                        if (code >= 0xd800 && code < 0xdc00 && takeWord ("\\u"))
                            if (const auto low = readHex(); low >= 0xdc00 && low < 0xe000)
                                code = 0x10000 + ((code - 0xd800) << 10) + (low - 0xdc00);

                        appendUtf8 (s, code);
                        break;
                    }
                    default:    failHere ("an unknown escape in a text");
                }
            }

            if (at == end)
                failHere ("a text that never ends");

            ++at;
            return s;
        }

        void appendUtf8 (std::string& s, unsigned code)
        {
            if (code == 0 || (code >= 0xd800 && code < 0xe000))
                failHere ("a \\u code that is not a character");

            if (code < 0x80)
                s += (char) code;
            else if (code < 0x800)
                s += { (char) (0xc0 | (code >> 6)), (char) (0x80 | (code & 63)) };
            else if (code < 0x10000)
                s += { (char) (0xe0 | (code >> 12)), (char) (0x80 | ((code >> 6) & 63)), (char) (0x80 | (code & 63)) };
            else
                s += { (char) (0xf0 | (code >> 18)), (char) (0x80 | ((code >> 12) & 63)), (char) (0x80 | ((code >> 6) & 63)), (char) (0x80 | (code & 63)) };
        }

        const char* at;
        const char* end;
        const char* begin;
        size_t numValues = 0;
    };

    bool isUtf8 (const std::string& s)
    {
        for (size_t i = 0; i < s.size();)
        {
            const auto c = (unsigned char) s[i];
            const auto more = c < 0x80 ? 0u : c >= 0xc2 && c < 0xe0 ? 1u : c >= 0xe0 && c < 0xf0 ? 2u : c >= 0xf0 && c < 0xf5 ? 3u : 9u;

            if (more == 9 || i + more >= s.size() + (more == 0 ? 1 : 0))
                return false;

            std::uint32_t code = more == 0 ? c : c & (0x3fu >> more);

            for (size_t k = 1; k <= more; ++k)
            {
                if (((unsigned char) s[i + k] & 0xc0) != 0x80)
                    return false;

                code = (code << 6) | ((unsigned char) s[i + k] & 0x3fu);
            }

            // Not the short form, half of a pair, or outside Unicode.
            if ((more == 2 && code < 0x800) || (more == 3 && code < 0x10000) || (code >= 0xd800 && code < 0xe000) || code > 0x10ffff)
                return false;

            i += more + 1;
        }

        return true;
    }

    //==============================================================================
    // Reading a song out of the values. A key that is missing keeps its normal value, so that old files still open.

    const Value& need (const Value& object, const char* key, Value::Type type)
    {
        const auto* v = object.find (key);

        if (v == nullptr || v->type != type)
            fail (std::string (key) + " is missing or has the wrong type");

        return *v;
    }

    void take (const Value& object, const char* key, double& result)
    {
        if (object.find (key) != nullptr)
            result = need (object, key, Value::Type::number).number;
    }

    void take (const Value& object, const char* key, bool& result)
    {
        if (object.find (key) != nullptr)
            result = need (object, key, Value::Type::boolean).boolean;
    }

    void take (const Value& object, const char* key, std::string& result)
    {
        if (object.find (key) != nullptr)
            result = need (object, key, Value::Type::text).text;
    }

    int toInt (double d, const char* what)
    {
        if (d != std::floor (d) || d < -1.0e9 || d > 1.0e9)
            fail (std::string (what) + " is not a whole number");

        return (int) d;
    }

    void take (const Value& object, const char* key, int& result)
    {
        if (object.find (key) != nullptr)
            result = toInt (need (object, key, Value::Type::number).number, key);
    }

    /** One row of plain numbers, such as a note. */
    const std::vector<double>& toRow (const Value& v, size_t least, const char* what)
    {
        if (v.row.size() < least)
            fail (std::string (what) + " is not a list of numbers");

        return v.row;
    }

    const std::vector<Value>& needObjects (const Value& object, const char* key)
    {
        const auto& list = need (object, key, Value::Type::list);

        if (! list.row.empty() || std::any_of (list.items.begin(), list.items.end(), [] (auto& i) { return i.type != Value::Type::object; }))
            fail (std::string (key) + " has something else than objects in it");

        return list.items;
    }

    Plugin toPlugin (const Value& v)
    {
        Plugin p;
        p.type = need (v, "type", Value::Type::text).text;
        take (v, "name", p.name);
        take (v, "maker", p.maker);
        take (v, "uid", p.uid);
        bool off = false;
        take (v, "off", off);
        p.on = ! off;

        if (v.find ("settings") != nullptr)
        {
            const auto& settings = need (v, "settings", Value::Type::object);

            for (size_t i = 0; i < settings.keys.size(); ++i)
            {
                if (settings.items[i].type != Value::Type::number)
                    fail ("a setting is not a number");

                p.settings[settings.keys[i]] = settings.items[i].number;
            }
        }

        if (v.find ("state") != nullptr)
            p.state = std::make_shared<const std::string> (need (v, "state", Value::Type::text).text);

        return p;
    }

    void take (const Value& object, const char* key, std::vector<Plugin>& result)
    {
        if (object.find (key) != nullptr)
            for (auto& item : needObjects (object, key))
                result.push_back (toPlugin (item));
    }

    /** In the file a kind of target is a word. */
    constexpr std::pair<Target::Kind, const char*> targetNames[] { { Target::Kind::masterVolume, "masterVolume" }, { Target::Kind::insertVolume, "insertVolume" },
                                                                    { Target::Kind::insertPan, "insertPan" }, { Target::Kind::channelVolume, "channelVolume" },
                                                                    { Target::Kind::channelPan, "channelPan" }, { Target::Kind::plugin, "plugin" } };

    Automation toAutomation (const Value& v)
    {
        Automation a;
        take (v, "name", a.name);
        take (v, "index", a.target.index);
        take (v, "parameter", a.target.parameter);
        take (v, "colour", a.colour);

        const auto& name = need (v, "target", Value::Type::text).text;
        const auto it = std::find_if (std::begin (targetNames), std::end (targetNames), [&] (auto& t) { return name == t.second; });

        if (it == std::end (targetNames))
            fail ("automation of something unknown");

        a.target.kind = it->first;

        for (auto& item : need (v, "points", Value::Type::list).items)
        {
            const auto& row = toRow (item, 2, "a point");
            a.points.push_back ({ row[0], row[1], row.size() > 2 ? row[2] : 0.0 });
        }

        return a;
    }

    /** Until 2027 the app named every track "Spor 1", "Spor 2" and so on. Now they have no name until they get one. */
    void dropOldName (std::string& name, size_t index)
    {
        if (name == "Spor " + std::to_string (index + 1))
            name.clear();
    }

    Song toSong (const Value& v)
    {
        Song s;
        take (v, "masterEffects", s.masterEffects);
        take (v, "bpm", s.bpm);
        take (v, "masterDb", s.masterDb);
        take (v, "loopStart", s.loopStart);
        take (v, "loopEnd", s.loopEnd);

        for (auto& item : needObjects (v, "inserts"))
        {
            Insert in;
            take (item, "name", in.name);
            dropOldName (in.name, s.inserts.size());
            take (item, "volumeDb", in.volumeDb);
            take (item, "pan", in.pan);
            take (item, "mute", in.mute);
            take (item, "solo", in.solo);
            take (item, "effects", in.effects);
            s.inserts.push_back (std::move (in));
        }

        for (auto& item : needObjects (v, "channels"))
        {
            Channel c;
            take (item, "name", c.name);
            take (item, "sound", c.sound);
            take (item, "insert", c.insert);
            take (item, "volumeDb", c.volumeDb);
            take (item, "pan", c.pan);
            take (item, "mute", c.mute);
            take (item, "solo", c.solo);

            if (item.find ("stepPitch") != nullptr)
                take (item, "stepPitch", c.stepPitch);

            if (item.find ("instrument") != nullptr)
                c.instrument = toPlugin (need (item, "instrument", Value::Type::object));

            s.channels.push_back (std::move (c));
        }

        for (auto& item : needObjects (v, "patterns"))
        {
            Pattern p;
            take (item, "name", p.name);
            take (item, "length", p.lengthBeats);
            take (item, "colour", p.colour);

            if (item.find ("notes") != nullptr)
                for (auto& part : needObjects (item, "notes"))
                {
                    int channel = 0;
                    take (part, "channel", channel);
                    auto& notes = p.notesByChannel[channel];

                    for (auto& n : need (part, "list", Value::Type::list).items)
                    {
                        const auto& row = toRow (n, 4, "a note");
                        notes.push_back ({ row[0], row[1], toInt (row[2], "a pitch"), toInt (row[3], "a velocity"), row.size() > 4 && row[4] != 0.0 });
                    }
                }

            if (item.find ("wheels") != nullptr)
                for (auto& part : needObjects (item, "wheels"))
                {
                    int channel = 0;
                    std::string wheel;
                    take (part, "channel", channel);
                    take (part, "wheel", wheel);

                    if (wheel != "bend" && wheel != "modulation")
                        fail ("a wheel that is unknown");

                    auto& moves = p.wheels[{ channel, wheel == "bend" ? Wheel::bend : Wheel::modulation }];

                    for (auto& m : need (part, "list", Value::Type::list).items)
                    {
                        const auto& row = toRow (m, 2, "a move of a wheel");
                        moves.push_back ({ row[0], row[1] });
                    }
                }

            s.patterns.push_back (std::move (p));
        }

        for (auto& item : needObjects (v, "tracks"))
        {
            Track t;
            take (item, "name", t.name);
            dropOldName (t.name, s.tracks.size());
            take (item, "mute", t.mute);
            take (item, "solo", t.solo);
            s.tracks.push_back (std::move (t));
        }

        if (v.find ("audio") != nullptr)
            for (auto& item : needObjects (v, "audio"))
            {
                Audio a;
                take (item, "name", a.name);
                take (item, "sound", a.sound);
                take (item, "seconds", a.seconds);
                take (item, "insert", a.insert);
                take (item, "volumeDb", a.volumeDb);
                take (item, "pan", a.pan);
                take (item, "colour", a.colour);
                take (item, "bpm", a.bpm);
                bool changesPitch = false;
                take (item, "changesPitch", changesPitch);
                a.keepsPitch = ! changesPitch;
                s.audio.push_back (std::move (a));
            }

        if (v.find ("automation") != nullptr)
            for (auto& item : needObjects (v, "automation"))
                s.automation.push_back (toAutomation (item));

        for (auto& item : need (v, "playlist", Value::Type::list).items)
        {
            const auto& row = toRow (item, 3, "a clip");
            Placement p { (int) s.playlist.size() + 1, toInt (row[0], "what a clip plays"), row[1], toInt (row[2], "a track number"), row.size() > 3 && row[3] != 0.0 };

            if (row.size() > 4)
            {
                if (row.size() < 7 || (row[4] != 0.0 && row[4] != 1.0 && row[4] != 2.0))
                    fail ("an unknown kind of clip");

                p.kind = (Placement::Kind) (int) row[4];
                p.offset = row[5];
                p.length = row[6];
            }

            s.playlist.push_back (p);
        }

        int id = 0;
        forEachPlugin (s, [&id] (auto& p) { p.id = ++id; });
        return s;
    }

    //==============================================================================
    class Writer
    {
    public:
        std::string text;

        void number (double d)
        {
            char buffer[40];
            const auto result = std::to_chars (buffer, buffer + sizeof (buffer), d);
            text.append (buffer, result.ptr);
        }

        void string (const std::string& s)
        {
            text += '"';

            for (auto c : s)
            {
                if (c == '"' || c == '\\')
                    (text += '\\') += c;
                else if ((unsigned char) c < 0x20)
                    text += ' ';
                else
                    text += c;
            }

            text += '"';
        }

        void field (const char* name, double d)                 { key (name); number (d); }
        void field (const char* name, const std::string& s)     { key (name); string (s); }

        /** Only what is on is written. */
        void flag (const char* name, bool on)
        {
            if (on)
            {
                key (name);
                text += "true";
            }
        }

        void key (const char* name)
        {
            if (text.back() != '{')
                text += ", ";

            string (name);
            text += ": ";
        }

        /** One line for each item. */
        template <typename Items, typename Function>
        void list (const char* name, const Items& items, Function&& write, const char* indent = "    ")
        {
            text += "\"" + std::string (name) + "\": [";
            bool first = true;

            for (auto& item : items)
            {
                text += first ? "\n" : ",\n";
                text += indent;
                first = false;
                write (item);
            }

            text += "]";
        }
    };
}

//==============================================================================
bool isValid (const Song& s, std::string* why, States states)
{
    const auto check = [why] (bool ok, const std::string& what)
    {
        if (! ok && why != nullptr && why->empty())
            *why = what;

        return ok;
    };
    const auto isName = [] (const std::string& name) { return name.size() <= maxName && isUtf8 (name); };
    const auto inRange = [] (double v, double low, double high) { return std::isfinite (v) && v >= low && v <= high; };
    const auto isLevel = [&] (double db, double pan) { return inRange (db, -200.0, 24.0) && inRange (pan, -1.0, 1.0); };
    const auto isIndex = [] (int i, size_t size) { return i >= 0 && (size_t) i < size; };

    if (why != nullptr)
        why->clear();

    // The panels expect at least one of each.
    if (! check (! s.inserts.empty() && s.inserts.size() <= maxInserts, "the number of inserts")
         || ! check (! s.channels.empty() && s.channels.size() <= maxChannels, "the number of channels")
         || ! check (! s.patterns.empty() && s.patterns.size() <= maxPatterns, "the number of patterns")
         || ! check (! s.tracks.empty() && s.tracks.size() <= maxTracks, "the number of tracks")
         || ! check (s.playlist.size() <= maxClips, "the number of clips")
         || ! check (inRange (s.bpm, minBpm, maxBpm), "the tempo")
         || ! check (inRange (s.masterDb, -200.0, 24.0), "the master volume")
         || ! check (inRange (s.loopStart, 0.0, maxSongBeats) && inRange (s.loopEnd, s.loopStart, maxSongBeats), "the loop"))
        return false;

    std::set<int> pluginIds;
    bool pluginsAreGood = true;
    const auto isPlain = [] (const std::string& text, const char* others)
    {
        return std::all_of (text.begin(), text.end(), [others] (char c) { return std::isalnum ((unsigned char) c) != 0 || std::string_view (others).find (c) != std::string_view::npos; });
    };

    forEachPlugin (s, [&] (const Plugin& p)
    {
        pluginsAreGood = pluginsAreGood
                          && check (pluginIds.insert (p.id).second && p.id > 0, "the number of a plugin")
                          && check (! p.type.empty() && p.type.size() < 40 && isPlain (p.type, "-_"), "the type of a plugin")
                          && check (isName (p.name) && isName (p.maker) && p.uid.size() < 100 && isPlain (p.uid, "-_"), "the name of a plugin")
                          && check (p.settings.size() <= maxSettings
                                     && std::all_of (p.settings.begin(), p.settings.end(), [&] (auto& e) { return e.first.size() < 100 && isPlain (e.first, "-_") && inRange (e.second, -1.0e6, 1.0e6); }),
                                    "the settings of a plugin")
                          && check (p.state == nullptr || (p.state->size() <= maxState && (states == States::trust || isPlain (*p.state, ".+/="))), "what a plugin remembers");
    });

    if (! pluginsAreGood || ! check (s.masterEffects.size() <= maxEffects, "the number of effects"))
        return false;

    for (auto& i : s.inserts)
        if (! check (i.effects.size() <= maxEffects, "the number of effects") || ! check (isName (i.name) && isLevel (i.volumeDb, i.pan), "an insert"))
            return false;

    for (auto& c : s.channels)
        if (! check (isName (c.name) && isLevel (c.volumeDb, c.pan) && c.sound.size() <= maxSound && isUtf8 (c.sound) && inRange (c.stepPitch, 0, 127), "a channel")
             || ! check (isIndex (c.insert, s.inserts.size()), "the insert of a channel"))
            return false;

    size_t numNotes = 0, numMoves = 0;

    for (auto& p : s.patterns)
    {
        if (! check (isName (p.name) && inRange (p.lengthBeats, 0.25, maxPatternBeats) && inRange (p.colour, 0, 1.0e6), "a pattern"))
            return false;

        for (auto& [channel, notes] : p.notesByChannel)
        {
            numNotes += notes.size();

            if (! check (isIndex (channel, s.channels.size()), "the channel of some notes") || ! check (numNotes + numMoves <= maxNotes, "the number of notes"))
                return false;

            for (auto& n : notes)
                if (! check (inRange (n.startBeat, 0.0, maxPatternBeats) && inRange (n.lengthBeats, 1.0e-4, maxPatternBeats)
                              && inRange (n.pitch, 0, 127) && inRange (n.velocity, 1, 127), "a note"))
                    return false;
        }

        for (auto& [key, moves] : p.wheels)
        {
            numMoves += moves.size();

            if (! check (isIndex (key.first, s.channels.size()), "the channel of a wheel") || ! check (numNotes + numMoves <= maxNotes, "the number of moves"))
                return false;

            auto last = 0.0;

            for (auto& m : moves)
                if (! check (inRange (m.beat, std::exchange (last, m.beat), maxPatternBeats) && inRange (m.value, key.second == Wheel::bend ? -1.0 : 0.0, 1.0), "a move of a wheel"))
                    return false;
        }
    }

    for (auto& t : s.tracks)
        if (! check (isName (t.name), "a track"))
            return false;

    if (! check (s.audio.size() <= maxAudio, "the number of sound files"))
        return false;

    for (auto& a : s.audio)
        if (! check (isName (a.name) && isLevel (a.volumeDb, a.pan) && a.sound.size() <= maxSound && isUtf8 (a.sound) && isIndex (a.insert, s.inserts.size())
                      && inRange (a.seconds, 1.0e-3, maxSeconds) && inRange (a.colour, 0, 1.0e6) && (a.bpm == 0.0 || inRange (a.bpm, minBpm, maxBpm)), "a sound file"))
            return false;

    if (! check (s.automation.size() <= maxAutomation, "the number of curves"))
        return false;

    size_t numPoints = 0;

    for (auto& a : s.automation)
    {
        numPoints += a.points.size();

        if (! check (isName (a.name) && inRange (a.colour, 0, 1.0e6) && a.target.parameter.size() <= maxName && isUtf8 (a.target.parameter), "a curve")
             || ! check (exists (s, a.target), "what a curve turns") || ! check (! a.points.empty() && numPoints <= maxPoints, "the number of points"))
            return false;

        for (size_t i = 0; i < a.points.size(); ++i)
            if (const auto& p = a.points[i]; ! check (inRange (p.beat, i > 0 ? a.points[i - 1].beat : 0.0, maxSongBeats) && inRange (p.value, 0.0, 1.0) && (inRange (p.bend, -1.0, 1.0) || p.bend == hold), "a point"))
                return false;
    }

    std::set<int> ids;

    for (auto& p : s.playlist)
        if (! check (isIndex (p.item, p.kind == Placement::Kind::audio ? s.audio.size() : p.kind == Placement::Kind::automation ? s.automation.size() : s.patterns.size())
                       && (p.kind != Placement::Kind::automation || p.length > 0.0) && isIndex (p.track, s.tracks.size())
                       && inRange (p.startBeat, 0.0, maxSongBeats) && inRange (p.offset, 0.0, maxSeconds) && inRange (p.length, 0.0, maxSeconds), "a clip")
             || ! check (ids.insert (p.id).second, "the number of a clip"))
            return false;

    return true;
}

std::string toText (const Song& s)
{
    Writer w;

    const auto plugin = [&w] (const Plugin& p)
    {
        w.text += "{";
        w.field ("type", p.type);

        for (auto& [key, value] : { std::pair ("name", &p.name), std::pair ("maker", &p.maker), std::pair ("uid", &p.uid) })
            if (! value->empty())
                w.field (key, *value);

        w.flag ("off", ! p.on);

        if (! p.settings.empty())
        {
            w.key ("settings");
            w.text += "{";

            for (auto& [key, value] : p.settings)
                w.field (key.c_str(), value);

            w.text += "}";
        }

        if (p.state != nullptr)
            w.field ("state", *p.state);

        w.text += "}";
    };

    const auto effects = [&] (const char* name, const std::vector<Plugin>& list, const char* indent)
    {
        if (! list.empty())
        {
            w.text += ", ";
            w.list (name, list, plugin, indent);
        }
    };

    w.text = "{\n  \"format\": \"skdaw-song\",\n  \"version\": " + std::to_string (fileVersion) + ",\n  \"bpm\": ";
    w.number (s.bpm);
    w.text += ",\n  \"masterDb\": ";
    w.number (s.masterDb);
    w.text += ",\n  \"loopStart\": ";
    w.number (s.loopStart);
    w.text += ",\n  \"loopEnd\": ";
    w.number (s.loopEnd);
    effects ("masterEffects", s.masterEffects, "    ");

    w.text += ",\n  ";
    w.list ("inserts", s.inserts, [&] (const Insert& i)
    {
        w.text += "{";
        w.field ("name", i.name);
        w.field ("volumeDb", i.volumeDb);
        w.field ("pan", i.pan);
        w.flag ("mute", i.mute);
        w.flag ("solo", i.solo);
        effects ("effects", i.effects, "      ");
        w.text += "}";
    });

    w.text += ",\n  ";
    w.list ("channels", s.channels, [&] (const Channel& c)
    {
        w.text += "{";
        w.field ("name", c.name);
        w.field ("sound", c.sound);
        w.field ("insert", c.insert);
        w.field ("volumeDb", c.volumeDb);
        w.field ("pan", c.pan);
        w.flag ("mute", c.mute);
        w.flag ("solo", c.solo);

        if (c.stepPitch != 60)
            w.field ("stepPitch", c.stepPitch);

        if (c.instrument)
        {
            w.key ("instrument");
            plugin (*c.instrument);
        }

        w.text += "}";
    });

    const auto row = [&w] (std::initializer_list<double> values, bool mute)
    {
        w.text += "[";

        for (auto v : values)
        {
            if (w.text.back() != '[')
                w.text += ", ";

            w.number (v);
        }

        w.text += mute ? ", 1]" : "]";
    };

    w.text += ",\n  ";
    w.list ("patterns", s.patterns, [&] (const Pattern& p)
    {
        w.text += "{";
        w.field ("name", p.name);
        w.field ("length", p.lengthBeats);
        w.field ("colour", p.colour);
        w.text += ", ";
        w.list ("notes", p.notesByChannel, [&] (auto& entry)
        {
            w.text += "{";
            w.field ("channel", entry.first);
            w.text += ", ";
            w.list ("list", entry.second, [&] (const Note& n) { row ({ n.startBeat, n.lengthBeats, (double) n.pitch, (double) n.velocity }, n.mute); }, "        ");
            w.text += "}";
        }, "      ");

        if (! p.wheels.empty())
        {
            w.text += ", ";
            w.list ("wheels", p.wheels, [&] (auto& entry)
            {
                w.text += "{";
                w.field ("channel", entry.first.first);
                w.field ("wheel", std::string (entry.first.second == Wheel::bend ? "bend" : "modulation"));
                w.text += ", ";
                w.list ("list", entry.second, [&] (const WheelMove& m) { row ({ m.beat, m.value }, false); }, "        ");
                w.text += "}";
            }, "      ");
        }

        w.text += "}";
    });

    w.text += ",\n  ";
    w.list ("tracks", s.tracks, [&] (const Track& t)
    {
        w.text += "{";
        w.field ("name", t.name);
        w.flag ("mute", t.mute);
        w.flag ("solo", t.solo);
        w.text += "}";
    });

    w.text += ",\n  ";
    w.list ("audio", s.audio, [&] (const Audio& a)
    {
        w.text += "{";
        w.field ("name", a.name);
        w.field ("sound", a.sound);
        w.field ("seconds", a.seconds);
        w.field ("insert", a.insert);
        w.field ("volumeDb", a.volumeDb);
        w.field ("pan", a.pan);
        w.field ("colour", a.colour);

        if (a.bpm > 0.0)
            w.field ("bpm", a.bpm);

        w.flag ("changesPitch", ! a.keepsPitch);
        w.text += "}";
    });

    // Plugins get new numbers when a file is opened: the order they come in.
    std::map<int, int> pluginNumbers;
    forEachPlugin (s, [&] (auto& p) { pluginNumbers.emplace (p.id, (int) pluginNumbers.size() + 1); });

    w.text += ",\n  ";
    w.list ("automation", s.automation, [&] (const Automation& a)
    {
        w.text += "{";
        w.field ("name", a.name);
        w.field ("target", std::string (targetNames[(size_t) a.target.kind].second));
        w.field ("index", a.target.kind == Target::Kind::plugin ? pluginNumbers[a.target.index] : a.target.index);

        if (! a.target.parameter.empty())
            w.field ("parameter", a.target.parameter);

        w.field ("colour", a.colour);
        w.text += ", ";
        w.list ("points", a.points, [&] (const Point& p) { p.bend == 0.0 ? row ({ p.beat, p.value }, false) : row ({ p.beat, p.value, p.bend }, false); }, "      ");
        w.text += "}";
    });

    w.text += ",\n  ";
    w.list ("playlist", s.playlist, [&] (const Placement& p)
    {
        if (p.kind == Placement::Kind::pattern && p.offset == 0.0 && p.length == 0.0)
            row ({ (double) p.item, p.startBeat, (double) p.track }, p.mute);
        else
            row ({ (double) p.item, p.startBeat, (double) p.track, p.mute ? 1.0 : 0.0, (double) (int) p.kind, p.offset, p.length }, false);
    });
    w.text += "\n}\n";
    return w.text;
}

std::variant<Song, FileError> fromText (const std::string& text)
{
    if (text.size() > largestFile)
        return FileError { FileError::Kind::damaged, "the file is too large" };

    try
    {
        const auto v = Reader (text).readAll();
        const auto* format = v.find ("format");

        if (format == nullptr || format->text != "skdaw-song")
            fail ("no song in the file", FileError::Kind::notASong);

        if (const auto& version = need (v, "version", Value::Type::number); version.number > fileVersion)
            fail ("version " + std::to_string (version.number), FileError::Kind::newer);

        auto s = toSong (v);

        if (std::string why; ! isValid (s, &why))
            fail (why);

        return s;
    }
    catch (const Problem& p)
    {
        return p.error;
    }
}
}
