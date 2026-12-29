// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "song/SongCompiler.h"

namespace ui
{
    /** The VST3 plugins on this computer.

        They are searched for in another process, so one that crashes or hangs only loses itself. The list is
        remembered by the engine. A song names a plugin by its id and never by a file, and only plugins from this
        list are ever loaded.
    */
    class PluginLibrary : public juce::ChangeBroadcaster,
                          private juce::ChangeListener,
                          private juce::Thread,
                          private juce::AsyncUpdater
    {
    public:
        PluginLibrary (te::Engine&, juce::PropertiesFile&);
        ~PluginLibrary() override;

        std::vector<juce::PluginDescription> getInstruments() const     { return get (true); }
        std::vector<juce::PluginDescription> getEffects() const         { return get (false); }

        /** What goes into the song. The caller gives it an id. */
        static song::Plugin describe (const juce::PluginDescription&);

        /** Finds a plugin from a song, also if it is a newer version or installed in another folder. */
        std::optional<juce::PluginDescription> find (const song::Plugin&) const;

        //==============================================================================
        /** Folders to search in, besides the usual ones. */
        juce::StringArray getFolders() const;
        void setFolders (const juce::StringArray&);

        void startSearch();
        void stopSearch();
        bool isSearching() const                { return isThreadRunning(); }

        struct Progress
        {
            float done = 0.0f;                  ///< 0 to 1
            juce::String file;                  ///< the one that is being looked at
            int found = 0;                      ///< plugins in the list
            juce::StringArray failed;           ///< files that crashed, hung or could not be read
        };

        Progress getProgress() const;

        /** Called on the message thread when a search ends, also when it was stopped. */
        std::function<void()> onSearchDone;

    private:
        std::vector<juce::PluginDescription> get (bool instruments) const;
        juce::AudioPluginFormat* getFormat() const;
        void run() override;
        void handleAsyncUpdate() override;
        void changeListenerCallback (juce::ChangeBroadcaster*) override     { sendChangeMessage(); }

        te::Engine& engine;
        juce::PropertiesFile& settings;
        juce::StringArray searchFolders;        ///< read before the thread starts
        mutable juce::CriticalSection lock;
        Progress progress;
    };
}
