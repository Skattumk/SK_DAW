// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "song/SongCompiler.h"

#include <bitset>
#include <mutex>
#include <set>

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

        /** Where the wheels stand for this channel. Only for the audio thread. Here, because the plugin that takes the messages comes and goes. */
        int bend = 8192, modulation = 0;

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
        LiveInput() = default;
        ~LiveInput() override                               { devices.clear(); }

        /** One note, when it began or ended, or a wheel that was turned. */
        struct Event
        {
            double time = 0.0;          ///< getMillisecondCounterHiRes()
            int channel = 0, pitch = 0, velocity = 0;       ///< velocity 0 is the end of the note
            std::optional<song::Wheel> wheel {};            ///< set: this wheel went to `value`, and there is no note
            double value = 0.0;
            bool isTurned = true;       ///< false: nobody turned it. It came along to this channel, or left it.
        };

        /** Which channel the notes go to from now on. Notes that are held end where they began. */
        void setChannel (int);

        void noteOn (int channel, int pitch, int velocity);
        void noteOff (int channel, int pitch);
        void allNotesOff();

        /** The pitches that are held right now, on any channel. */
        std::bitset<128> getHeldNotes();

        /** Where a wheel on the keyboard is now, without the trembling. */
        double getWheel (song::Wheel);

        /** The notes that began or ended since the last call, and the wheels that were turned. */
        std::vector<Event> takeEvents();

        /** Opens every MIDI input that is there, except those that the user has turned off. Call it when one comes or goes. */
        void updateDevices (juce::PropertiesFile&);

        /** Turns a MIDI input on or off, also for the next time. */
        static void setDeviceOn (juce::PropertiesFile&, const juce::String& identifier, bool);
        static bool isDeviceOn (juce::PropertiesFile&, const juce::String& identifier);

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
        void addEvent (double time, int channel, int pitch, int velocity);
        void restWheels();
        void add (const Event&);

        std::mutex lock;                ///< between the windows and the MIDI devices. Never taken by the audio thread.
        std::vector<std::shared_ptr<LiveQueue>> queues;     ///< one for each channel
        std::map<int, int> held;        ///< pitch on the MIDI device -> the channel where it began
        std::vector<Event> events;
        std::bitset<128> sounding;
        int current = 0;
        bool isPedalDown = false;
        std::map<song::Wheel, double> wheels;               ///< where they were last turned to. At rest if they are not here.
        std::set<std::pair<int, int>> sustained;            ///< channel and pitch of keys that are up, but still heard
        std::map<juce::String, std::unique_ptr<juce::MidiInput>> devices;       ///< by identifier. Closed first, because they call us.
        const std::shared_ptr<LiveClock> clock { std::make_shared<LiveClock>() };
    };
}
