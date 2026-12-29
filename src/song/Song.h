// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include <algorithm>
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
        std::string type;                           ///< "vst3", or one of our own effects, such as "reverb"
        std::string name, maker, uid;               ///< how a VST3 is found again on this computer. Never a path to a file.
        bool on = true;
        std::map<std::string, double> settings;     ///< of our own effects. What is not here has its normal value.
        std::shared_ptr<const std::string> state;   ///< what a VST3 remembers, in its own format. Shared, because it can be large.

        bool isVst3() const                         { return type == "vst3"; }

        bool operator== (const Plugin& o) const
        {
            const bool sameState = state == o.state || (state != nullptr && o.state != nullptr && *state == *o.state);
            return sameState && std::tie (id, type, name, maker, uid, on, settings) == std::tie (o.id, o.type, o.name, o.maker, o.uid, o.on, o.settings);
        }
    };

    /** One strip in the mixer. */
    struct Insert
    {
        std::string name;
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

        bool operator== (const Channel&) const = default;
    };

    /** One reusable block holding notes for any number of channels. */
    struct Pattern
    {
        std::string name;
        double lengthBeats = 4.0;
        std::map<int, std::vector<Note>> notesByChannel;
        int colour = 0;

        bool operator== (const Pattern&) const = default;
    };

    /** A pattern placed in the playlist. It refers to the pattern, it never copies it. */
    struct Placement
    {
        int id = 0;
        int pattern = 0;
        double startBeat = 0.0;
        int track = 0;
        bool mute = false;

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

    /** The end of the last pattern in the playlist, in beats. */
    inline double getLength (const Song& s)
    {
        double end = 0.0;

        for (auto& p : s.playlist)
            end = std::max (end, p.startBeat + s.patterns[(size_t) p.pattern].lengthBeats);

        return end;
    }
}
