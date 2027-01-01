// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "Controls.h"

/** What menus, shortcuts and dragging have in common, so that they all do the same. */
namespace ui::actions
{
    //==============================================================================
    // Audio in the playlist

    /** Puts a sound in the playlist, on a mixer track with this name. A new track is made in the playlist if there are too few.
        Returns the id of the clip, or 0 if the file cannot be read. */
    int addAudio (Session&, const std::string& sound, const juce::String& name, double beat, int track, const juce::String& insertName = "Audio");

    /** Only makes the sound, on a mixer track with this name, and returns its number. The tempo is 0 if it does not follow the song. */
    int addAudio (song::Song&, const std::string& sound, const juce::String& name, double seconds, const juce::String& insertName, double bpm);

    /** What a clip with audio does when the tempo changes, and how long it lasts. */
    void addTempoItems (juce::PopupMenu&, Session&, int clip, juce::Component* owner);

    /** "128", or "92,5" */
    juce::String describeTempo (double bpm);

    /** What somebody wrote, like "ca. 128 bpm". 0 if there is no possible tempo in it. */
    double parseTempo (const juce::String&);
    void renameAudio (Session&, int audio, juce::Component* owner);
    void renameAutomation (Session&, int automation, juce::Component* owner);

    // Channels. A drum goes to the selected mixer track, and an instrument gets a track of its own.
    void addChannel (Session&, const std::string& sound, const juce::String& name);
    void addChannel (Session&, const juce::PluginDescription&);

    /** Another sound on the selected channel. Its name follows if it was named after the old one. */
    void replaceSound (Session&, int channel, const std::string& sound, const juce::String& name);
    void replaceSound (Session&, int channel, const juce::PluginDescription&);

    void cloneChannel (Session&);
    void removeChannel (Session&);
    void moveChannel (Session&, int from, int to);
    void fillSteps (Session&, int every);

    //==============================================================================
    // Patterns
    enum class Pattern { nextEmpty, firstEmpty };
    void goToEmptyPattern (Session&, Pattern);
    void clonePattern (Session&);
    void removePattern (Session&);

    //==============================================================================
    // Effects. The insert after the last one is the master.
    int addEffect (Session&, int insert, const char* type);         ///< both return the id
    int addEffect (Session&, int insert, const juce::PluginDescription&);
    void removeEffect (Session&, int id);
    void moveEffect (Session&, int id, int steps);
    void addInsert (Session&);
    void removeInsert (Session&);          ///< the selected one

    //==============================================================================
    // Automation

    /** "Kick - Volum" */
    juce::String describe (Session&, const song::Target&);

    /** What a knob says at this place, from 0 to 1. */
    juce::String describeValue (Session&, const song::Target&, double value);

    /** A clip that turns something, flat at the value it has now. It is as long as the loop, or else the song. Returns its id. */
    int addAutomation (Session&, const song::Target&);

    /** What there is already, and a new one. */
    void addAutomationItems (juce::PopupMenu&, Session&, const song::Target&);

    /** Everything that can be automated in a VST3, with what was turned last at the top. */
    void addAutomationMenu (juce::PopupMenu&, Session&, int plugin);

    //==============================================================================
    // Menus
    using ChoosePlugin = std::function<void (const juce::PluginDescription&)>;
    using ChooseSound = std::function<void (const std::string& sound, const juce::String& name)>;

    /** One item for each plugin, sorted by maker when there are many. Offers a search when there are none. */
    void addPlugins (juce::PopupMenu&, const juce::String& title, const std::vector<juce::PluginDescription>&, ChoosePlugin, std::function<void()> search);

    /** Everything a channel can play. */
    juce::PopupMenu createSoundMenu (Session&, ChooseSound, ChoosePlugin, std::function<void()> search);

    /** A small window that asks for a name. */
    void askForName (juce::Component* owner, const juce::String& title, const juce::String& old, std::function<void (juce::String)>, bool canBeEmpty = false);

    /** Takes what is written in a field that is still open, for example before the song is saved. */
    void finishNaming();

    void renamePattern (Session&, juce::Component* owner);
    void renameInsert (Session&, int insert, juce::Component* owner);
    void renameChannel (Session&, int channel, juce::Component* owner);
    void renameTrack (Session&, int track, juce::Component* owner);
}
