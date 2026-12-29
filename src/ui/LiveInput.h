// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "song/SongCompiler.h"

#include <bitset>
#include <mutex>

namespace ui
{
    /** Notes on their way to one channel. Any thread may add, and the audio thread takes them out without waiting. */
    class LiveQueue
    {
    public:
        /** Forgets the message if the audio thread has not taken anything for a long while. `time` is getMillisecondCounterHiRes(). */
        void add (const juce::MidiMessage&, double time);

        /** Audio thread. Calls f (const juce::MidiMessage&, double time) for each. */
        template <typename Function>
        void take (Function&& f)
        {
            const auto scope = fifo.read (fifo.getNumReady());
            scope.forEach ([&] (int i) { f (juce::MidiMessage (items[(size_t) i].bytes, items[(size_t) i].size, 0.0), items[(size_t) i].time); });
        }

    private:
        struct Item { juce::uint8 bytes[3] {}; int size = 0; double time = 0.0; };

        std::mutex writers;             ///< the audio thread never takes it
        juce::AbstractFifo fifo { 1024 };
        std::array<Item, 1024> items;
    };

    /** Where the music was when the last block of sound was made. Written by the audio thread. */
    class LiveClock
    {
    public:
        struct Reading
        {
            double seconds = 0.0;       ///< the place in the song
            double time = 0.0;          ///< getMillisecondCounterHiRes()
            bool isPlaying = false;
        };

        void write (const Reading&);
        Reading read() const;

    private:
        std::atomic<juce::uint32> version { 0 };        ///< odd while it is being written
        std::atomic<double> seconds { 0.0 }, time { 0.0 };
        std::atomic<bool> playing { false };
    };

    /** What is played right now, on a MIDI keyboard, on the computer's keyboard or on the piano on the screen.

        It goes to the instrument of one channel with as little delay as possible: MIDI from a device never waits for the
        thread that draws the windows. Everything that was played is also remembered for a while, for recording.
    */
    class LiveInput : private juce::MidiInputCallback
    {
    public:
        explicit LiveInput (te::Engine&);
        ~LiveInput() override;

        /** One note, when it began or ended. */
        struct Event
        {
            double time = 0.0;          ///< getMillisecondCounterHiRes()
            int channel = 0, pitch = 0, velocity = 0;       ///< velocity 0 is the end of the note
        };

        /** Which channel the notes go to from now on. Notes that are held end where they began. */
        void setChannel (int);

        void noteOn (int channel, int pitch, int velocity);
        void noteOff (int channel, int pitch);
        void allNotesOff();

        /** The pitches that are held right now, on any channel. */
        std::bitset<128> getHeldNotes();

        /** The notes that began or ended since the last call. */
        std::vector<Event> takeEvents();

        /** Turns on every MIDI input that has not been seen before, so that a new keyboard just works. */
        void updateDevices (juce::PropertiesFile&);

        /** For the edit that is playing: takes in the notes of a channel, before its instrument. */
        te::Plugin::Ptr createInput (te::Edit&, int channel);

        /** For the edit that is playing: writes the clock. */
        te::Plugin::Ptr createClock (te::Edit&);

        LiveClock::Reading getClock() const                 { return clock->read(); }

        /** Any MIDI message, as if it came from a device. */
        void handleMessage (const juce::MidiMessage&);

    private:
        void handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage& m) override      { handleMessage (m); }
        LiveQueue& getQueue (int channel);
        void send (int channel, const juce::MidiMessage&, double time);

        te::Engine& engine;
        std::mutex lock;                ///< between the windows and the MIDI devices. Never taken by the audio thread.
        std::vector<std::shared_ptr<LiveQueue>> queues;     ///< one for each channel
        std::map<int, int> held;        ///< pitch on the MIDI device -> the channel where it began
        std::vector<Event> events;
        std::bitset<128> sounding;
        int current = 0;
        const std::shared_ptr<LiveClock> clock { std::make_shared<LiveClock>() };
    };
}
