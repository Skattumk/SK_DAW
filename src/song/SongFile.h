// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "Song.h"

#include <variant>

/** Song files. The format is JSON, so that other programs and future versions can read it.

    A file may come from anyone, so everything is checked before it becomes a Song: sizes, ranges, names, and every
    index from one list into another. A Song from here is safe to give to SongCompiler and the panels.

    A plugin is stored as its name and id, never as a file to load. Only plugins the user has installed can be opened.
*/
namespace song
{
    struct FileError
    {
        /** newer: made by a later version of the app. damaged: `detail` says what is wrong, in English, for a bug report. */
        enum class Kind { notASong, newer, damaged };

        Kind kind = Kind::damaged;
        std::string detail;
    };

    /** The most of each that a song can have. The engine must allow as much, see SongEngineBehaviour. */
    constexpr size_t maxInserts = 500, maxChannels = 1000, maxClips = 200000, maxEffects = 64, maxTracks = 1000;

    constexpr double maxSeconds = 100000.0;                 ///< of a sound file

    /** 2: audio, and clips that are cut. 3: automation. 4: the wheels of a keyboard. 5: audio that follows the tempo. */
    constexpr int fileVersion = 5;
    constexpr size_t largestFile = 256 * 1024 * 1024;          ///< plugins can remember a lot

    std::string toText (const Song&);

    /** The ids of clips and plugins are not stored, so they are numbered from 1 in the order of the file. */
    std::variant<Song, FileError> fromText (const std::string&);

    /** What a plugin remembers can be many megabytes. It only has to be read when it comes from a file. */
    enum class States { check, trust };

    /** Whether every rule holds that the rest of the app relies on. `why` explains the first one that does not. */
    bool isValid (const Song&, std::string* why = nullptr, States = States::check);
}
