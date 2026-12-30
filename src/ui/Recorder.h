// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "AudioRecorder.h"
#include "Session.h"

namespace ui
{
    /** Records what is played into the song.

        In pattern mode the notes go into the selected pattern, which repeats while more is added. In song mode they get
        a pattern of their own in the playlist, from where the recording began.

        Sound from a microphone or a sound card always goes to the playlist, as an audio clip of a new file. Another try from
        the same place mutes the one before.
    */
    class Recorder : private Session::Listener
    {
    public:
        Recorder (Session&, juce::PropertiesFile&);
        ~Recorder() override;

        /** While this is on, playback records. */
        bool isArmed() const                    { return armed; }
        void setArmed (bool);

        enum class What { notes, audio };

        /** Empty until the user has chosen once. */
        std::optional<What> getWhat() const;

        /** Opens the input for audio, and closes it again for notes. */
        void setWhat (What);

        AudioRecorder::Input getInput() const;
        void setInput (const AudioRecorder::Input&);
        const AudioRecorder& getAudio() const   { return audio; }

        /** The mixer track that sound goes to. It is made if it is not there. */
        juce::String getInsertName() const;
        void setInsertName (const juce::String& name)       { settings.setValue ("recordInsert", name); }

        /** From 0 to 1 while the input is open for a recording. */
        float getInputLevel()                   { return armed && getWhat() == What::audio ? audio.getLevel() : 0.0f; }

        /** Where the files go. */
        std::function<juce::File()> getFolder;

        /** Called with a message for the user when a recording could not begin or go on. */
        std::function<void (const juce::String&)> onProblem;

        /** From the first click of the count-in. */
        bool isBusy() const                     { return take != nullptr; }

        /** Past the count-in, so that what is played now is kept. */
        bool isRecording() const                { return take != nullptr && take->hasBegun; }

        bool hasCountIn() const                 { return settings.getBoolValue ("recordCountIn", true); }
        void setCountIn (bool on)               { settings.setValue ("recordCountIn", on); }

        /** Notes that are recorded go to the nearest step. */
        bool isQuantising() const               { return settings.getBoolValue ("recordQuantise", false); }
        void setQuantising (bool on)            { settings.setValue ("recordQuantise", on); }

        /** Playback for the buttons and the keys, with a bar of count-in when it records. */
        void play();
        void stop();
        void togglePlay();

        /** Called when armed or recording changes. */
        std::function<void()> onChange;

        static constexpr double step = 0.25;

    private:
        struct Held { double beat = 0.0; int pass = 0, velocity = 0; };
        struct DoneNote { int channel = 0, pass = 0; song::Note note; };
        struct DoneMove { int channel = 0, pass = 0; song::Wheel wheel {}; song::WheelMove move; double until = 0.0; };

        /** On its way into the song */
        struct Done
        {
            std::vector<DoneNote> notes;
            std::vector<DoneMove> moves;

            bool isEmpty() const                { return notes.empty() && moves.empty(); }
        };

        /** A wheel that is being turned */
        struct Turning
        {
            double value = 0.0;
            double written = 0.0;               ///< the last value that goes into the song
            int writtenPass = -1, turnedPass = -1;          ///< and when that was, and when somebody last turned it
            std::optional<DoneMove> waiting;    ///< the last move, until the next one is far enough away
        };

        /** Where notes go. In the song that is a clip, which is known by its id, because patterns get other numbers
            when the user clones or removes one. */
        struct Destination
        {
            bool isSong = false;
            int pattern = 0, clip = 0;
            double start = 0.0;                 ///< the first beat of the clip's pattern
        };

        /** One file of sound, and which part of it belongs where. */
        struct Sound
        {
            struct Piece { double beat = 0.0, bpm = 120.0, fileStart = 0.0; };

            juce::File file;
            std::vector<Piece> pieces;
            double start = 0.0, seconds = 0.0;
            int track = 0;
        };

        struct Take
        {
            bool isAudio = false, hasBegun = false;
            double start = 0.0;                 ///< the first beat that is recorded, in song mode
            int pass = 0, firstPass = 0;        ///< how often the pattern has started again, and from when it is recorded
            double lastPosition = 0.0;
            std::map<std::pair<int, int>, Held> held;       ///< channel and pitch
            std::map<song::Pattern::WheelKey, Turning> wheels;
            std::vector<DoneMove> atStart;                  ///< wheels that were turned already. Written with the next thing that is played on their channel.
            bool isStartWritten = false, hasWheels = false;     ///< hasWheels: past the start, so that the wheels are recorded
            Done done;
            Destination destination;
            size_t numPatterns = 0;
            song::Pattern pattern;              ///< the one that is recorded into, to find it again
            Sound sound;
            double peakTime = 0.0;
        };

        void playheadMoved() override;
        void songChanged() override;
        void selectionChanged() override;
        void engineWillStop() override;
        void begin (bool withCountIn);
        void recordInto (int pattern);
        void finish();
        void update();
        void handleEvent (const LiveInput::Event&, const LiveClock::Reading&, double length);
        void endNote (int channel, int pitch, double beat, int pass, double length);
        void endHeldNotes();
        void handleWheel (const LiveInput::Event&, double beat, int pass);
        void leaveWheel (int channel, song::Wheel, double beat, int pass);
        void moveWheel (int channel, song::Wheel, double value, double beat, int pass);
        void endMove (Turning&);
        void startWheels();
        void setStart (int channel, song::Wheel, double value, double beat, int pass);
        void addStart (int channel, double beat, int pass);
        bool isTurnedBySong (int channel, song::Wheel, double beat) const;
        bool isHeardOverSong (int channel, song::Wheel, double beat, int pass);
        void writeNotes (double position);
        bool insert (Destination&, const Done&);
        bool openInput();
        bool startFile();
        void addPieces();
        void finishFile();
        void insert (const Sound&);
        void muteLastTake();
        void unmuteLast();
        void goOnAfterProblem();
        void updateLiveClip (double position);
        void tell (const juce::String& problem);
        void whenFree (std::function<void()>);
        double getPatternLength() const;
        void changed()                          { if (onChange != nullptr) onChange(); }

        Session& session;
        juce::PropertiesFile& settings;
        AudioRecorder audio;
        bool armed = false, isFinishing = false;
        std::unique_ptr<Take> take;

        /** What has to wait until the mouse is let go. */
        std::vector<std::function<void()>> waiting;

        /** The last recording of sound. A new one from the same place replaces it. */
        struct Last { double start = -1.0; std::string sound; song::Ids clips, muted; };
        Last last;
    };
}
