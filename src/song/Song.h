// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include <map>
#include <string>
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

        bool operator== (const Note&) const = default;
    };

    struct Insert   { std::string name; };
    struct Channel  { std::string name; int insert = 0; };

    /** One reusable block holding notes for any number of channels. */
    struct Pattern
    {
        std::string name;
        double lengthBeats = 4.0;
        std::map<int, std::vector<Note>> notesByChannel;
    };

    /** A pattern placed in the playlist. It refers to the pattern, it never copies it. */
    struct Placement
    {
        int id = 0;
        int pattern = 0;
        double startBeat = 0.0;
    };

    struct Song
    {
        double bpm = 120.0;
        std::vector<Insert> inserts;
        std::vector<Channel> channels;
        std::vector<Pattern> patterns;
        std::vector<Placement> playlist;
    };
}
