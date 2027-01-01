// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "Song.h"

#include <functional>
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
    void fillSteps (Pattern&, int channel, int every, int pitch = 60);

    /** Where a wheel is at a beat of the pattern. */
    double getWheel (const std::vector<WheelMove>&, double beat);
    double getWheel (const Pattern&, int channel, Wheel, double beat);

    /** Drawn curves are made of steps of this many beats. */
    constexpr double wheelStep = 1.0 / 32.0;

    /** A line from one place to another. What is before and after it stays as it was. */
    void drawWheel (Pattern&, int channel, Wheel, WheelMove from, WheelMove to);

    /** One move from a keyboard. It replaces what was there from the same moment, and before the beat `until`. */
    void recordWheel (Pattern&, int channel, Wheel, WheelMove, double until);

    /** Short notes on the grid of sixteenths, all at the pitch of the channel, are shown as steps. Everything else belongs in the notes. */
    bool isStep (const Note&, int stepPitch);

    /** Gives a channel another pitch for its steps, and moves those it has. */
    void setStepPitch (Song&, int channel, int pitch);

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
    // Clips in the playlist, and its tracks

    /** The first track with nothing on it. It is one past the end if there is none. */
    int getFreeTrack (const Song&);

    /** Like getFreeTrack(), but makes a new one if there is none. */
    int makeFreeTrack (Song&);

    /** Puts an empty track above this one. */
    void insertTrack (Song&, int before);

    /** Removes the track and its clips. The last one stays. */
    void removeTrack (Song&, int track);
    void moveTrack (Song&, int from, int to);

    int getFreeId (const std::vector<Placement>&);
    void moveClips (std::vector<Placement>&, const Ids&, double beats, int tracks, int numTracks);
    void removeClips (std::vector<Placement>&, const Ids&);
    void quantiseClips (std::vector<Placement>&, const Ids&, double grid);
    std::vector<Placement> copyClips (const std::vector<Placement>&, const Ids&);

    /** Clips, and what they play. The patterns can be in another order when the clips are pasted, or be gone. */
    struct Clipboard
    {
        std::vector<Placement> clips;
        std::vector<Pattern> patterns;
        std::vector<Audio> audio;
        std::vector<Automation> automation;
    };

    Clipboard copy (const Song&, const Ids&);

    /** Cuts a clip in two. Does nothing at its ends. */
    bool sliceClip (Song&, int id, double beat);

    /** Moves the start and the end of clips, and leaves what they play where it is. None becomes shorter than `shortest`,
        except those that already are. */
    void trimClips (Song&, const Ids&, double startBeats, double endBeats, double shortest = shortestClip);

    /** Says what the tempo in a sound is, or 0 if it is not to follow the song. So all the clips of it become longer or shorter.
        Clips of it that lie right after each other still do, such as the pieces of a cut or copies in a row. All others begin
        where they did. False if the tempo is impossible. */
    bool setAudioTempo (Song&, int audio, double bpm);

    /** Makes a clip with audio last this many beats, in the same way. */
    bool stretchClip (Song&, int id, double beats);

    /** For a file. While the song is open it stays, because what was cut out may be put in again. */
    void removeUnusedAudio (Song&);

    /** Like pasteNotes(). What the clips play is put in again if it is gone. Clips on a track that is gone are left out. */
    Ids pasteClips (Song&, Clipboard);

    /** Gives these clips patterns, audio or curves of their own, so that a change in one is not heard in the others.
        Returns the last new pattern, or -1. */
    int makeUnique (Song&, const Ids&);

    //==============================================================================
    // Automation

    /** True if there is something to turn. */
    bool exists (const Song&, const Target&);

    /** Takes out automation of what is no longer in the song, and its clips. */
    void removeLostAutomation (Song&);

    /** For a file, like removeUnusedAudio(). */
    void removeUnusedAutomation (Song&);

    /** The value that the song has without automation, 0 to 1. Not for plugins. */
    double getStaticValue (const Song&, const Target&);

    /** Puts a point in its place, and returns which one it is. */
    int addPoint (std::vector<Point>&, Point);

    /** Not past its neighbours. */
    void movePoint (std::vector<Point>&, int index, double beat, double value);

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

    /** A mixer track for something new: one that has this name and is not used, or else the first one that nobody has touched,
        which then gets the name. It makes a new one if there is none, and returns 0 if the mixer is full. */
    int takeInsert (Song&, const std::string& name);

    /** An empty song to begin with: four drums with a mixer track each, and one empty pattern. */
    Song createEmptySong();
}
