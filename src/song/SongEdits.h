// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "Song.h"

#include <set>

/** Changes to a song that take more than one line. All of them are plain functions, so that they can be tested alone.

    Selected notes are given as sorted indices into a list of notes, and selected clips as their ids.
*/
namespace song
{
    using Indices = std::vector<int>;
    using Ids = std::set<int>;

    constexpr double beatsPerBar = 4.0;
    constexpr double maxPatternBeats = 1024.0;
    constexpr double maxSongBeats = 100000.0;       ///< no clip starts later than this
    constexpr double shortestNote = 1.0 / 64.0, shortestClip = 1.0 / 16.0;

    //==============================================================================
    // Notes

    /** Moves together: if one of them cannot go further, none of them does. */
    void moveNotes (std::vector<Note>&, const Indices&, double beats, int semitones);

    void removeNotes (std::vector<Note>&, const Indices&);

    /** Rounds the starts to a grid. */
    void quantiseNotes (std::vector<Note>&, const Indices&, double grid);

    /** Joins selected notes with the same pitch that touch or overlap. Returns what is left of the selection. */
    Indices glueNotes (std::vector<Note>&, const Indices&);

    /** Cuts a note in two. Does nothing at its ends. */
    bool sliceNote (std::vector<Note>&, int index, double beat);

    /** The selected notes as they are, to be pasted later. */
    std::vector<Note> copyNotes (const std::vector<Note>&, const Indices&);

    /** Adds notes at the beats they were copied from. If they are already there, they go right after, as often as needed.
        Returns the new notes. */
    Indices pasteNotes (std::vector<Note>&, const std::vector<Note>& copied);

    /** How far a copy of these notes is moved, so that it continues where they end: whole beats, at least one. */
    double getSpan (const std::vector<Note>&);

    //==============================================================================
    // Patterns

    /** Makes the pattern longer, in whole bars, if a note goes past its end. */
    void growToFit (Pattern&);

    /** Sets the length. Notes that start after the new end are removed. */
    void setLength (Pattern&, double beats);

    bool isEmpty (const Pattern&);

    /** The first empty pattern after `from`, or a new one at the end. */
    int findEmptyPattern (Song&, int from);

    int clonePattern (Song&, int pattern);

    /** Removes the pattern and its clips. The last pattern is only emptied. */
    void removePattern (Song&, int pattern);

    /** Moves the notes of a channel by steps, and round to the other side of the pattern. */
    void rotateSteps (Pattern&, int channel, int steps);

    /** Replaces the notes of a channel with a hit on every n-th step. */
    void fillSteps (Pattern&, int channel, int every);

    //==============================================================================
    // Channels

    int addChannel (Song&, const std::string& name, const std::string& sound, int insert);

    /** Puts a copy, with its notes in all patterns, right after the channel. If it has a plugin, the copy gets the id given here. */
    int cloneChannel (Song&, int channel, int pluginId);

    /** Removes the channel and its notes. The last channel stays. */
    void removeChannel (Song&, int channel);

    void moveChannel (Song&, int from, int to);

    /** "Kick" becomes "Kick 2", and "Kick 2" becomes "Kick 3". */
    std::string makeCopyName (const std::string&);

    //==============================================================================
    // Clips in the playlist

    int getFreeId (const std::vector<Placement>&);
    void moveClips (std::vector<Placement>&, const Ids&, double beats, int tracks, int numTracks);
    void removeClips (std::vector<Placement>&, const Ids&);
    void quantiseClips (std::vector<Placement>&, const Ids&, double grid);
    std::vector<Placement> copyClips (const std::vector<Placement>&, const Ids&);

    /** Cuts a clip in two. Does nothing at its ends. */
    bool sliceClip (Song&, int id, double beat);

    /** Moves the start and the end of clips, and leaves what they play where it is. */
    void trimClips (Song&, const Ids&, double startBeats, double endBeats);

    /** For a file. While the song is open it stays, because what was cut out may be put in again. */
    void removeUnusedAudio (Song&);

    /** Like pasteNotes(). Clips whose pattern, audio or track no longer exists are left out. */
    Ids pasteClips (Song&, const std::vector<Placement>& copied);

    /** Gives these clips patterns or audio of their own, so that a change in one is not heard in the others.
        Returns the last new pattern, or -1. */
    int makeUnique (Song&, const Ids&);

    //==============================================================================
    // Mixer

    /** Its channels and its audio go to the first insert. The last insert stays. */
    void removeInsert (Song&, int insert);

    //==============================================================================
    // Plugins

    /** The effects of an insert. The number after the last insert is the master. */
    std::vector<Plugin>& getEffects (Song&, int insert);
    const std::vector<Plugin>& getEffects (const Song&, int insert);

    int getFreePluginId (const Song&);
    Plugin* findPlugin (Song&, int id);
    const Plugin* findPlugin (const Song&, int id);

    /** An empty song to begin with: four drums, four mixer strips and one empty pattern. */
    Song createEmptySong();
}
