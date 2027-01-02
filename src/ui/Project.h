// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "Session.h"
#include "Theme.h"

namespace ui
{
    /** The file behind the open song: opening, saving, recent files, backups, and a copy to come back to after a crash.
        It shows no windows of its own, so it can be tested. */
    class Project : private Session::Listener,
                    private juce::Timer
    {
    public:
        static constexpr const char* extension = ".skdaw";
        static constexpr int maxBackups = 30, maxRecent = 10;     ///< backups for each project

        /** The folder is for backups and the recovery copy. */
        Project (Session&, juce::PropertiesFile&, const juce::File& folder);
        ~Project() override;

        /** The name or the modified state may have changed. */
        std::function<void()> onChange;

        juce::File getFile() const                      { return file; }
        juce::String getName() const                    { return file == juce::File() ? theme::utf8 ("Untitled") : file.getFileNameWithoutExtension(); }
        bool isModified() const;

        void startNew();
        void startDemo();

        /** Nothing changes if it fails. The message is for the user. */
        juce::Result open (const juce::File&);

        /** Writes to a file next to it first, so that a failure never destroys the old one, which also goes to the backups. */
        juce::Result save (const juce::File&);

        /** "Beat.skdaw" becomes "Beat 2.skdaw", or the first number that is free. */
        juce::File getNextVersion() const;

        std::vector<juce::File> getRecentFiles() const;
        juce::File getBackupFolder() const              { return folder.getChildFile ("Backup"); }

        /** What the song uses that could not be found, after open(). Empty if all is well. */
        juce::StringArray getMissing() const;

        //==============================================================================
        struct Recovery
        {
            juce::File original;        ///< does not exist if the song was never saved
            juce::Time time;
        };

        /** A copy left behind by a crash. */
        std::optional<Recovery> findRecovery() const;
        juce::Result recover();

        /** Puts it with the backups. When the user does not want it now, it may still be missed later. */
        void setRecoveryAside();

        void discardRecovery();

        /** Normally on a timer. */
        void writeRecovery();

    private:
        void songChanged() override;
        void selectionChanged() override {}
        void timerCallback() override;
        void setClean (const juce::File&);
        void addRecent (const juce::File&);
        void backUp (const juce::File&) const;
        juce::Array<juce::File> getBackups (const juce::String& name) const;       ///< the newest first
        juce::File getRecoveryFile() const              { return folder.getChildFile ("Recovery.skdaw"); }

        static juce::Result read (const juce::File&, song::Song&);
        void resolveSounds (song::Song&, const juce::File& projectFolder) const;
        static void makeSoundsRelative (song::Song&, const juce::File& projectFolder);
        bool mayOpenSound (const juce::String& path, const juce::File& projectFolder) const;

        Session& session;
        juce::PropertiesFile& settings;
        const juce::File folder;
        juce::File file;
        song::Song savedSong;
        bool changedSinceRecovery = false;
        juce::uint32 firstChange = 0, lastChange = 0, lastRecovery = 0;
        juce::uint32 lastFailure = 0;
        int numFailures = 0;
        int savedTouches = 0, recoveredTouches = 0;        ///< see Session::numPluginTouches
    };
}
