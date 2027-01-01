// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include <algorithm>
#include <cmath>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <tuple>
#include <vector>

/** Our own song model. It knows nothing about JUCE or Tracktion, so the engine can be replaced. */
namespace song
{
    struct Note
    {
        double startBeat = 0.0;
        double lengthBeats = 0.25;
        int pitch = 60;
        int velocity = 100;
        bool mute = false;

        bool operator== (const Note&) const = default;
    };

    /** An effect in the mixer, or a VST3 instrument on a channel. */
    struct Plugin
    {
        int id = 0;                                 ///< unique in the song
        std::string type;                           ///< "vst3", "surr" for our own synth, or one of our own effects, such as "reverb"
        std::string name, maker, uid;               ///< how a VST3 is found again on this computer. Never a path to a file.
        bool on = true;
        std::map<std::string, double> settings;     ///< of our own effects. What is not here has its normal value. Of the others: where automated knobs are without automation, 0 to 1.
        std::shared_ptr<const std::string> state;   ///< what a VST3 or the synth remembers, in its own format. Shared, because it can be large.

        /** It looks after its own settings, and we only keep them for it. */
        bool keepsState() const                     { return type == "vst3" || type == "surr"; }

        bool operator== (const Plugin& o) const
        {
            const bool sameState = state == o.state || (state != nullptr && o.state != nullptr && *state == *o.state);
            return sameState && std::tie (id, type, name, maker, uid, on, settings) == std::tie (o.id, o.type, o.name, o.maker, o.uid, o.on, o.settings);
        }
    };

    /** One strip in the mixer. */
    struct Insert
    {
        std::string name;           ///< empty until the user or an instrument gives it one. Show getInsertName().
        double volumeDb = 0.0;
        double pan = 0.0;           ///< -1 is left, 1 is right
        bool mute = false, solo = false;
        std::vector<Plugin> effects;        ///< from the top, before the fader

        bool operator== (const Insert&) const = default;
    };

    /** One sound. Its notes live in the patterns. */
    struct Channel
    {
        std::string name;
        int insert = 0;
        std::string sound;          ///< a built-in sound or a file. A new value gives a new instrument.
        double volumeDb = 0.0;
        double pan = 0.0;
        bool mute = false, solo = false;
        std::optional<Plugin> instrument;   ///< a VST3 that plays instead of `sound`
        int stepPitch = 60;                 ///< what the steps play. Lower for a bass.

        bool operator== (const Channel&) const = default;
    };

    /** The two wheels on a keyboard. Bend goes from -1 to 1, and modulation from 0 to 1. Both are 0 at rest. */
    enum class Wheel { bend, modulation };

    /** Where a wheel is from one beat on, until the next move. */
    struct WheelMove
    {
        double beat = 0.0;
        double value = 0.0;

        bool operator== (const WheelMove&) const = default;
    };

    /** One reusable block holding notes for any number of channels. */
    struct Pattern
    {
        using WheelKey = std::pair<int, Wheel>;     ///< the channel and which of its wheels

        std::string name;
        double lengthBeats = 4.0;
        std::map<int, std::vector<Note>> notesByChannel;
        int colour = 0;
        std::map<WheelKey, std::vector<WheelMove>> wheels {};       ///< in order. A wheel is at rest until its first move, and after the pattern.

        bool operator== (const Pattern&) const = default;
    };

    /** A recording, a loop or another sound file that is used in the playlist. */
    struct Audio
    {
        std::string name;
        std::string sound;          ///< a file, like the sound of a channel
        double seconds = 1.0;       ///< how long the file is
        int insert = 0;
        double volumeDb = 0.0, pan = 0.0;
        int colour = 0;
        double bpm = 0.0;           ///< the tempo of what is in the file, which then follows the tempo of the song. 0: it always lasts as long as the file.
        bool keepsPitch = true;     ///< when it follows. Otherwise it is played faster and slower, like a record.

        bool operator== (const Audio&) const = default;
    };

    /** Something that can be turned by itself while the song plays. */
    struct Target
    {
        enum class Kind { masterVolume, insertVolume, insertPan, channelVolume, channelPan, plugin };

        Kind kind = Kind::masterVolume;
        int index = 0;              ///< the insert, the channel or the id of the plugin
        std::string parameter;      ///< of a plugin: one of our own settings, or what the VST3 calls it

        bool operator== (const Target&) const = default;
        bool operator< (const Target& o) const      { return std::tie (kind, index, parameter) < std::tie (o.kind, o.index, o.parameter); }
    };

    /** A corner of an automation curve. */
    struct Point
    {
        double beat = 0.0;
        double value = 0.0;         ///< 0 to 1, from one end of the knob to the other
        double bend = 0.0;          ///< of the line to the next point. 0 is straight, 1 waits until the end, -1 hurries, and `hold` is a step.

        bool operator== (const Point&) const = default;
    };

    /** A curve that turns one knob. The points are in order. Two at the same place are a jump. */
    struct Automation
    {
        std::string name;
        Target target;
        std::vector<Point> points;
        int colour = 0;

        bool operator== (const Automation&) const = default;
    };

    /** A clip in the playlist. It refers to what it plays, it never copies it. */
    struct Placement
    {
        enum class Kind { pattern, audio, automation };

        int id = 0;
        int item = 0;               ///< which pattern, audio or automation
        double startBeat = 0.0;
        int track = 0;
        bool mute = false;
        Kind kind = Kind::pattern;
        double offset = 0.0;        ///< how much is cut off at the start: seconds of the file for audio, or beats
        double length = 0.0;        ///< how much is played, in the same unit. 0 is the rest of it, but automation has no end of its own.

        bool operator== (const Placement&) const = default;
    };

    /** One lane in the playlist. Any pattern can be placed on any lane. */
    struct Track
    {
        std::string name;
        bool mute = false, solo = false;

        bool operator== (const Track&) const = default;
    };

    struct Song
    {
        double bpm = 120.0;
        std::vector<Insert> inserts;
        std::vector<Channel> channels;
        std::vector<Pattern> patterns;
        std::vector<Placement> playlist;
        std::vector<Track> tracks;
        std::vector<Audio> audio;
        std::vector<Automation> automation;
        double loopStart = 0.0, loopEnd = 0.0;      ///< in beats. No loop range if they are equal.
        double masterDb = 0.0;
        std::vector<Plugin> masterEffects;

        bool operator== (const Song&) const = default;
    };

    /** Calls a function with every plugin in the song. */
    template <typename AnySong, typename Function>
    void forEachPlugin (AnySong& s, Function&& f)
    {
        for (auto& c : s.channels)
            if (c.instrument)
                f (*c.instrument);

        for (auto& i : s.inserts)
            for (auto& p : i.effects)
                f (p);

        for (auto& p : s.masterEffects)
            f (p);
    }

    /** Calls a function with every sound in the song: a built-in one, or a file. */
    template <typename AnySong, typename Function>
    void forEachSound (AnySong& s, Function&& f)
    {
        for (auto& c : s.channels)
            if (! c.instrument)
                f (c.sound);

        for (auto& a : s.audio)
            f (a.sound);
    }

    /** Without a name of its own, it is called by its number. That stays right when others are moved or deleted. */
    inline std::string getInsertName (const Song& s, int i)
    {
        const auto& name = s.inserts[(size_t) i].name;
        return name.empty() ? "Insert " + std::to_string (i + 1) : name;
    }

    inline std::string getTrackName (const Song& s, int i)
    {
        const auto& name = s.tracks[(size_t) i].name;
        return name.empty() ? "Track " + std::to_string (i + 1) : name;
    }

    /** With a solo anywhere, only the soloed ones are heard. Mute always wins. */
    template <typename Item>
    bool isHeard (const std::vector<Item>& items, int index)
    {
        if (index < 0 || index >= (int) items.size())
            return true;

        const auto& item = items[(size_t) index];
        return ! item.mute && (item.solo || std::none_of (items.begin(), items.end(), [] (auto& i) { return i.solo; }));
    }

    /** The song as the engine should play it: without silent clips and lanes, or with one pattern alone. */
    inline Song forPlayback (Song s, int onlyPattern = -1)
    {
        if (onlyPattern >= 0)
            s.playlist = { { -1, onlyPattern, 0.0 } };
        else
            std::erase_if (s.playlist, [&] (auto& p) { return p.mute || ! isHeard (s.tracks, p.track); });

        return s;
    }

    constexpr double maxSongBeats = 100000.0;       ///< no clip starts later than this

    /** How long a clip can be, in the unit of its offset and length. */
    inline double getFullLength (const Song& s, const Placement& p)
    {
        return p.kind == Placement::Kind::audio ? s.audio[(size_t) p.item].seconds
             : p.kind == Placement::Kind::automation ? maxSongBeats : s.patterns[(size_t) p.item].lengthBeats;
    }

    constexpr double minBpm = 10.0, maxBpm = 999.0;

    /** The beats per minute of the file itself. Sound that follows the tempo lasts as many beats at any tempo of the song. */
    inline double getBpm (const Song& s, const Audio& a)                    { return a.bpm > 0.0 ? a.bpm : s.bpm; }

    /** How fast a file is played. */
    inline double getSpeed (const Song& s, const Audio& a)                  { return s.bpm / getBpm (s, a); }

    /** From the unit of a clip's offset and length to beats, and back. For audio, it is seconds of the file. */
    inline double toBeats (const Song& s, const Placement& p, double v)     { return p.kind == Placement::Kind::audio ? v * getBpm (s, s.audio[(size_t) p.item]) / 60.0 : v; }
    inline double fromBeats (const Song& s, const Placement& p, double b)   { return p.kind == Placement::Kind::audio ? b * 60.0 / getBpm (s, s.audio[(size_t) p.item]) : b; }

    /** How long a clip is, in beats. 0 if what it plays has become shorter than what is cut off. */
    inline double getLength (const Song& s, const Placement& p)
    {
        const auto rest = std::max (0.0, getFullLength (s, p) - p.offset);
        return toBeats (s, p, p.length > 0.0 ? std::min (p.length, rest) : rest);
    }

    /** The end of the last clip in the playlist, in beats. */
    inline double getLength (const Song& s)
    {
        double end = 0.0;

        for (auto& p : s.playlist)
            end = std::max (end, p.startBeat + getLength (s, p));

        return end;
    }

    //==============================================================================
    /** Stays where it is until the next point. */
    constexpr double hold = 2.0;

    /** How far a line has come after a part `t` of its way, from 0 to 1. */
    inline double bendLine (double t, double bend)
    {
        if (bend == hold)
            return t < 1.0 ? 0.0 : 1.0;

        const auto k = bend * 8.0;
        return std::abs (k) < 1.0e-3 ? t : (std::exp (k * t) - 1.0) / (std::exp (k) - 1.0);
    }

    /** The value of a curve. Before the first point and after the last one it stands still. */
    inline double getValue (const std::vector<Point>& points, double beat)
    {
        const auto next = std::upper_bound (points.begin(), points.end(), beat, [] (double b, const Point& p) { return b < p.beat; });

        if (next == points.begin())     return points.empty() ? 0.0 : points.front().value;
        if (next == points.end())       return points.back().value;

        const auto& a = *(next - 1);
        return a.value + (next->value - a.value) * bendLine ((beat - a.beat) / (next->beat - a.beat), a.bend);
    }

    /** Faders are automated by their place and not by their level, so that a fade sounds even. 0 is silence and 1 is +6 dB. */
    inline double toFader (double db)       { return db <= -100.0 ? 0.0 : std::clamp (std::exp ((db - 6.0) / 20.0), 0.0, 1.0); }
    inline double fromFader (double v)      { return v <= 0.0 ? -100.0 : std::max (-100.0, 20.0 * std::log (v) + 6.0); }
}
