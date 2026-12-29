// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "PluginLibrary.h"
#include "song/SongEdits.h"

namespace ui
{
    /** The open song, what is selected in it, and its playback. Every panel works through this.

        All changes to the song go through change(), which makes them undoable and sends them to
        the engine. Panels never talk to the engine themselves.
    */
    class Session : private juce::Timer
    {
    public:
        struct Listener
        {
            virtual ~Listener() = default;
            virtual void songChanged() {}
            virtual void selectionChanged() {}
            virtual void engineWillStop() {}        ///< the last chance to let go of plugins
            virtual void playheadMoved() {}         ///< also called when the meters have new values
        };

        Session (te::Engine&, PluginLibrary&);
        ~Session() override;

        const song::Song& getSong() const                   { return song; }

        /** Puts another song in, for example from a file, and forgets the undo history. The song must be valid. */
        void openSong (song::Song);

        /** Does nothing if the result would break a rule of song::isValid(), for example when there are too many clips. */
        void change (const std::function<void (song::Song&)>&);

        /** Everything between these two becomes one step in the undo history. */
        void beginGesture();
        void endGesture();
        bool isInGesture() const                            { return inGesture; }

        bool canUndo() const                                { return ! undoSteps.empty(); }
        bool canRedo() const                                { return ! redoSteps.empty(); }
        void undo()                                         { step (undoSteps, redoSteps); }
        void redo()                                         { step (redoSteps, undoSteps); }

        int getPattern() const                              { return pattern; }
        int getChannel() const                              { return channel; }
        int getInsert() const                               { return insert; }
        void selectPattern (int);
        void selectChannel (int);
        void selectInsert (int);

        //==============================================================================
        /** New channels go to the insert that is selected in the mixer, or to the first if that is the master. */
        int getInsertForNewChannel() const                  { return insert < (int) song.inserts.size() ? insert : 0; }

        /** For a new plugin. A number is never used twice, so that undo cannot mix two of them up. */
        int makePluginId()                                  { return ++lastPluginId; }

        /** The running plugin, or nullptr if it is not installed or could not start. */
        te::Plugin* getPlugin (int id) const                { return compiler->getPlugin (id); }

        /** A VST3 changes inside its own window, where the song does not see it. This copies what the plugins remember
            into the song. It is not a step to undo. */
        void updatePluginStates();

        /** The song as it is now, with what the plugins remember, for a file. */
        song::Song getSongForFile() const;

        /** Plugins that the song uses, but that cannot run here. */
        juce::StringArray getMissingPlugins() const;

        /** Files with sounds that are not there. */
        juce::StringArray getMissingSounds() const;

        /** After a search for plugins. */
        void retryMissingPlugins();

        /** Goes up when something is turned in the window of a plugin. Any thread. */
        std::atomic<int> numPluginTouches { 0 };

        PluginLibrary& getPluginLibrary()                   { return library; }
        SongCompiler::PluginFactory getPluginFactory() const;

        void play();
        void stop();
        void togglePlay()                                   { shouldPlay ? pause() : play(); }
        void pause();
        bool isPlaying() const;
        bool isSongMode() const                             { return songMode; }
        void setSongMode (bool);
        bool isLooping() const                              { return looping; }
        void setLooping (bool);

        /** Where playback is, in beats from the start of the song, or of the pattern in pattern mode. */
        double getPosition() const;
        void setPosition (double beat);

        /** Where in the selected pattern playback is now, or -1 if it is not being played. */
        double getPositionInPattern() const;

        /** A level in dB that falls slowly, so that it can be read. The last insert is followed by the master. */
        float getLevel (int insert, int side) const         { return insert < (int) levels.size() ? levels[(size_t) insert][(size_t) side] : -100.0f; }
        int getMasterIndex() const                          { return (int) song.inserts.size(); }
        float getCpuUsage() const;

        /** Plays one note with the instrument of a channel, through the mixer, until stopNote() or the next note. */
        void playNote (int channel, int pitch, int velocity = 100);
        void stopNote();
        bool isNotePlaying() const                          { return notePlayingOn >= 0; }

        /** Plays a file, or a built-in sound, once. */
        void preview (const std::string& sound);
        void stopPreview();

        /** The built-in sounds: their id and name. */
        static const std::vector<std::pair<std::string, juce::String>>& getBuiltInSounds();
        juce::File getSoundFile (const std::string& sound) const;       ///< does not exist for synths

        static bool isSynth (const std::string& sound)      { return sound.rfind ("synth:", 0) == 0; }
        static const std::vector<std::pair<std::string, juce::String>>& getSynths();

        /** An instrument that plays a sound, for any edit. */
        te::Plugin::Ptr createInstrument (te::Edit&, const std::string& sound) const;

        te::Engine& getEngine()                             { return engine; }

        void addListener (Listener* l)                      { listeners.add (l); }
        void removeListener (Listener* l)                   { listeners.remove (l); }

    private:
        void timerCallback() override;
        void step (std::vector<song::Song>& from, std::vector<song::Song>& to);
        void addUndoStep (song::Song);
        void songWasChanged();
        void keepStates (song::Song& leaving, const song::Song& entering) const;
        void syncEngine();
        void updateLoop();
        void startEngine();
        void stopEngine();

        te::Engine& engine;
        PluginLibrary& library;
        song::Song song, beforeGesture;
        int lastPluginId = 0;
        bool inGesture = false;
        std::vector<song::Song> undoSteps, redoSteps;
        int pattern = 0, channel = 0, insert = 0;
        bool songMode = true, looping = true;

        juce::File soundFolder;
        std::unique_ptr<te::Edit> edit;
        std::unique_ptr<SongCompiler> compiler;

        /** Listens to one level in the engine, which must not know of it when it is gone. */
        struct Meter
        {
            ~Meter()        { listenTo (nullptr); }

            /** True if it is another one than before. */
            bool listenTo (te::LevelMeasurer*);

            juce::WeakReference<te::LevelMeasurer> source;
            te::LevelMeasurer::Client client;
        };

        std::vector<std::unique_ptr<Meter>> meters;
        std::vector<std::array<float, 2>> levels;

        bool shouldPlay = false;        ///< what the user asked for. The engine can stop by itself.
        double playedPosition = 0.0;
        int notePlayingOn = -1;         ///< the channel of the note from playNote()
        juce::uint32 lastResume = 0;

        juce::TimeSliceThread previewThread { "Preview" };
        std::unique_ptr<juce::AudioFormatReaderSource> previewReader;
        juce::AudioTransportSource previewSource;
        juce::AudioSourcePlayer previewPlayer;
        juce::AudioFormatManager formats;

        juce::ListenerList<Listener> listeners;
    };

    song::Song createDemoSong();
}
