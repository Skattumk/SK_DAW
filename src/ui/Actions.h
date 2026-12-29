// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "Controls.h"

/** What menus, shortcuts and dragging have in common, so that they all do the same. */
namespace ui::actions
{
    //==============================================================================
    // Audio in the playlist
    /** Puts a sound in the playlist, on a mixer track with this name. Returns the id of the clip, or 0 if the file cannot be read. */
    int addAudio (Session&, const std::string& sound, const juce::String& name, double beat, int track, const juce::String& insertName = "Lyd");
    void renameAudio (Session&, int audio, juce::Component* owner);

    /** The first track in the playlist with nothing on it, or the last one. */
    int getFreeTrack (const song::Song&);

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
    // Menus
    using ChoosePlugin = std::function<void (const juce::PluginDescription&)>;
    using ChooseSound = std::function<void (const std::string& sound, const juce::String& name)>;

    /** One item for each plugin, sorted by maker when there are many. Offers a search when there are none. */
    void addPlugins (juce::PopupMenu&, const juce::String& title, const std::vector<juce::PluginDescription>&, ChoosePlugin, std::function<void()> search);

    /** Everything a channel can play. */
    juce::PopupMenu createSoundMenu (Session&, ChooseSound, ChoosePlugin, std::function<void()> search);

    /** A small window that asks for a name. */
    void askForName (juce::Component* owner, const juce::String& title, const juce::String& old, std::function<void (juce::String)>);

    void renamePattern (Session&, juce::Component* owner);
    void renameInsert (Session&, int insert, juce::Component* owner);
    void renameChannel (Session&, int channel, juce::Component* owner);
    void renameTrack (Session&, int track, juce::Component* owner);
}
