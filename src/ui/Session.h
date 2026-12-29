// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "song/SongCompiler.h"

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
            virtual void playheadMoved() {}         ///< also called when the meters have new values
        };

        explicit Session (te::Engine&);
        ~Session() override;

        const song::Song& getSong() const                   { return song; }
        void change (const std::function<void (song::Song&)>&);

        /** Everything between these two becomes one step in the undo history. */
        void beginGesture();
        void endGesture();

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
        float getLevel (int insert, int side) const         { return levels[(size_t) insert][(size_t) side]; }
        int getMasterIndex() const                          { return (int) song.inserts.size(); }
        float getCpuUsage() const;

        /** Plays one note with the instrument of a channel, through the mixer, until stopNote() or the next note. */
        void playNote (int channel, int pitch, int velocity = 100);
        void stopNote();
        bool isNotePlaying() const                          { return notePlayingOn >= 0; }

        /** Plays a file, or a built-in sound, once. */
        void preview (const std::string& sound);

        /** The built-in sounds: their id and name. */
        static const std::vector<std::pair<std::string, juce::String>>& getBuiltInSounds();
        juce::File getSoundFile (const std::string& sound) const;       ///< does not exist for synths

        te::Engine& getEngine()                             { return engine; }

        void addListener (Listener* l)                      { listeners.add (l); }
        void removeListener (Listener* l)                   { listeners.remove (l); }

    private:
        void timerCallback() override;
        void step (std::vector<song::Song>& from, std::vector<song::Song>& to);
        void addUndoStep (song::Song);
        void songWasChanged();
        void syncEngine();
        void updateLoop();
        te::Plugin::Ptr createInstrument (te::Edit&, int channelIndex);

        te::Engine& engine;
        song::Song song, beforeGesture;
        bool inGesture = false;
        std::vector<song::Song> undoSteps, redoSteps;
        int pattern = 0, channel = 0, insert = 0;
        bool songMode = true, looping = true;

        juce::File soundFolder;
        std::unique_ptr<te::Edit> edit;
        std::unique_ptr<SongCompiler> compiler;

        struct Meter
        {
            te::LevelMeasurer* source = nullptr;
            te::LevelMeasurer::Client client;
        };

        std::vector<std::unique_ptr<Meter>> meters;
        std::vector<std::array<float, 2>> levels;
        juce::WeakReference<te::EditPlaybackContext> meteredContext;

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
