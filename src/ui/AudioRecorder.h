// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "LiveInput.h"

namespace ui
{
    /** Writes what comes into the sound card to a file, and remembers which place in the song each part belongs to.

        The engine can record too, but it throws the recording away when a sound card or a MIDI device comes or goes.
    */
    class AudioRecorder : private juce::AudioIODeviceCallback
    {
    public:
        AudioRecorder (te::Engine&, const LiveInput&);
        ~AudioRecorder() override;

        struct Input
        {
            juce::String device;            ///< empty for the one that is chosen with the output, or else what the system prefers
            int channel = 0;                ///< the first one
            bool stereo = false;

            bool operator== (const Input&) const = default;
        };

        juce::StringArray getDevices() const;

        /** Opens the input beside the output that is in use. The sound stops for a moment. If it fails, only the output is open. */
        juce::Result open (const Input&);
        void close();                                   ///< leaves an input alone that was open before open()

        /** Opens an output again if there is none that runs, for example because a microphone took it along when it went. */
        void restoreOutput();
        bool isOpen() const;
        bool shouldClose() const                    { return isOurs; }

        /** How many channels the open input has. */
        int getNumChannels() const;

        /** How loud the input is now, 0 to 1. */
        float getLevel();

        /** Writes a new file from the next time that the song plays. `delay` is how much later than the engine makes it a
            sound is heard, in seconds. */
        juce::Result start (const juce::File& target, double delay);

        /** Playback began or jumped. From here on, the file belongs to another place in the song. All in seconds. */
        struct Piece { double songStart = 0.0, fileStart = 0.0; };

        /** The pieces that have begun since the last call. */
        std::vector<Piece> takePieces();

        /** Closes the file. After this, takePieces() has the last ones. Returns how long the file is, in seconds. */
        double stop();

        bool isRunning() const                      { return take != nullptr; }

        /** The sound card stopped. The file is safe, but only a new one can go on. */
        bool isInterrupted() const;

        /** The file cannot be written, for example because the disk is full. */
        bool hasFailed() const;

        /** What has been recorded since the last call. One peak for every hundredth of a second. */
        std::vector<float> takePeaks();

        double getSeconds() const;                  ///< in the file so far

    private:
        struct Take;
        void openOutputOnly();

        void audioDeviceIOCallbackWithContext (const float* const*, int, float* const*, int, int, const juce::AudioIODeviceCallbackContext&) override;
        void audioDeviceAboutToStart (juce::AudioIODevice*) override {}
        void audioDeviceStopped() override;

        juce::AudioDeviceManager& manager;
        te::DeviceManager& engineDevices;
        const LiveInput& live;
        juce::AudioDeviceManager::LevelMeter::Ptr meter;
        std::unique_ptr<Take> take;
        std::vector<Piece> lastPieces;
        bool isOurs = false;                            ///< we opened the input, and not the user in the settings
        juce::String inputBefore;
        juce::BigInteger channelsBefore;
    };
}
