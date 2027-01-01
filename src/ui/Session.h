// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "LiveInput.h"
#include "PluginLibrary.h"
#include "StretchCache.h"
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
            virtual void copiesChanged() {}         ///< see getCopyState()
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
        /** With a key, several that come right after each other are one step to undo: each click of a mouse wheel on a knob. */
        void endGesture (const void* key = nullptr);

        /** Moves the playhead and the meters. The window calls it every time the screen is about to be drawn. */
        void tickWithScreen()       { lastScreen = juce::Time::getMillisecondCounter(); tick(); }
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

        /** The automation clip in the curve editor. 0 if there is none. */
        int getCurveClip() const                            { return curveClip; }

        /** Selects it, and asks for the editor. */
        void editCurve (int clip);
        std::function<void()> onEditCurve;

        /** True if a clip in the playlist turns this. */
        bool isAutomated (const song::Target&) const;

        /** From 0 to 1, where automation has a knob right now. Nothing while the song stands still, or if it does not turn it. */
        std::optional<double> getAutomatedValue (const song::Target&) const;

        /** Whether a wheel is in the hand of whoever plays right now, and not where the song has it. */
        bool isWheelInHand (int channel, song::Wheel w) const       { return compiler->isWheelInHand (channel, w); }

        /** The running parameter of an automation target, and what it gives. Only for plugins. */
        SongCompiler::PluginFactory::Knob getKnob (const song::Target&) const;

        //==============================================================================
        /** New channels go to the insert that is selected in the mixer, or to the first if that is the master. */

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

        /** The number of the plugin and of the parameter that was turned last, in the window of a VST3. Any thread. */
        std::atomic<juce::int64> lastTouched { -1 };

        PluginLibrary& getPluginLibrary()                   { return library; }
        SongCompiler::PluginFactory getPluginFactory() const;

        void play();

        /** Like play(), but from here. Before the start of the song there is only silence and the metronome, for a count-in. */
        void playFrom (double beat);
        void stop();
        void togglePlay()                                   { shouldPlay ? pause() : play(); }
        void pause();
        bool isPlaying() const;

        /** Also true for the moment it takes the engine to go on after a sound card came or went. */
        bool isPlayWanted() const                           { return shouldPlay; }
        bool isSongMode() const                             { return songMode; }
        void setSongMode (bool);
        bool isLooping() const                              { return looping; }
        void setLooping (bool);

        bool hasMetronome() const                           { return metronome; }
        void setMetronome (bool);

        /** Clicks here even when the metronome is off. Empty for nowhere. */
        void setCountIn (double startBeat, double endBeat);

        /** Where playback is, in beats from the start of the song, or of the pattern in pattern mode. */
        double getPosition() const;
        void setPosition (double beat);

        /** Where in the selected pattern playback is now, or -1 if it is not being played. */
        double getPositionInPattern() const;

        /** A level in dB that falls slowly, so that it can be read. The last insert is followed by the master. */
        float getLevel (int insert, int side) const         { return insert < (int) levels.size() ? levels[(size_t) insert][(size_t) side] : -100.0f; }
        int getMasterIndex() const                          { return (int) song.inserts.size(); }
        float getCpuUsage() const;

        /** What is played right now. It goes to the selected channel. */
        LiveInput& getLiveInput()                           { return live; }

        /** How much later than the engine makes it a sound is heard, in seconds. */
        double getOutputDelay() const;

        /** The place in the song, in beats, for a time from LiveClock. */
        double toBeats (double seconds) const               { return edit->tempoSequence.toBeats (tracktion::TimePosition::fromSeconds (seconds)).inBeats(); }

        double toSeconds (double beat) const                { return edit->tempoSequence.toTime (tracktion::BeatPosition::fromBeats (beat)).inSeconds(); }

        /** A change from a recording that is going on. All of them are one step to undo, up to finishRecording()
            or to the next thing the user does. False if it was not possible: while something is dragged, because the
            drag would undo it, or when the result would break a rule. */
        bool record (const std::function<void (song::Song&)>&);
        void finishRecording();

        /** While something is recorded into the song, it plays on past the end instead of starting again. */
        void setPlayingOn (bool);

        /** Sound that is being recorded, as the playlist shows it until it is a clip. */
        struct LiveClip
        {
            int track = 0;
            double startBeat = 0.0, endBeat = 0.0;
            std::vector<std::pair<double, float>> peaks;        ///< the beat, and 0 to 1
        };

        std::optional<LiveClip> liveClip;

        /** Plays one note with the instrument of a channel, through the mixer, until stopNote() or the next note. */
        void playNote (int channel, int pitch, int velocity = 100);
        void stopNote();
        bool isNotePlaying() const                          { return notePlaying.has_value(); }

        /** Plays a file, or a built-in sound, once. */
        void preview (const std::string& sound);
        void stopPreview();

        /** The built-in sounds: their id and name. */
        static const std::vector<std::pair<std::string, juce::String>>& getBuiltInSounds();
        juce::File getSoundFile (const std::string& sound) const;       ///< does not exist for synths
        double getSeconds (const std::string& sound);                   ///< 0 if it cannot be read

        /** True while copies of sounds are made at another tempo. Until then, they are heard at another pitch. */
        bool isStretching() const                                       { return stretches.isBusy(); }

        /** The same for one clip. Nothing if it does not need a copy. */
        std::optional<stretcher::Copy::State> getCopyState (int clip) const     { return compiler->getCopyState (clip); }

        /** The tempo that a sound says it has: in the file, or else in its name. 0 if it does not, or if it is not a loop. */
        double findTempo (const std::string& sound, const juce::String& name);
        juce::AudioFormatManager& getFormats()              { return formats; }

        /** The kinds of files that a project may open again. */
        static bool isSoundFile (const juce::File&);

        /** One of the instruments that are a part of the app, and not a file. */
        static bool isSynth (const std::string& sound)      { return sound.rfind ("synth:", 0) == 0 || sound.rfind ("surr:", 0) == 0; }
        static const std::vector<std::pair<std::string, juce::String>>& getSynths();

        /** An instrument that plays a sound, for any edit. */
        te::Plugin::Ptr createInstrument (te::Edit&, const std::string& sound) const;

        te::Engine& getEngine()                             { return engine; }

        void addListener (Listener* l)                      { listeners.add (l); }
        void removeListener (Listener* l)                   { listeners.remove (l); }

    private:
        void tick();

        /** Only when no screen does it, for example when the window is minimised. */
        void timerCallback() override       { if (juce::Time::getMillisecondCounter() - lastScreen > 50) tick(); }
        void step (std::vector<song::Song>& from, std::vector<song::Song>& to);
        void addUndoStep (song::Song);
        song::Song replaceSong (song::Song);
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
        const void* lastGestureKey = nullptr;
        juce::uint32 lastGestureEnd = 0, lastTick = 0, lastScreen = 0;
        bool inGesture = false;
        std::vector<song::Song> undoSteps, redoSteps;
        int pattern = 0, channel = 0, insert = 0, curveClip = 0;
        bool songMode = true, looping = true, metronome = false, playsOn = false;
        std::optional<song::Song> beforeRecording;

        juce::File soundFolder;
        LiveInput live;
        mutable StretchCache stretches { StretchCache::getDefaultFolder() };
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
        std::optional<std::pair<int, int>> notePlaying;     ///< the channel and pitch of the note from playNote()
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
