// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "SilentPlugin.h"
#include "Song.h"

#include <array>
#include <atomic>
#include <memory>

/** Decides where the wheels of one instrument are, before the instrument gets its notes.

    The song knows where they are at every place in it. So they are right after a jump, at the start of a loop and in an
    export. That is why they are not a part of the MIDI clips: the engine only sends what a clip passes, and leaves a wheel
    where it happened to be.

    Whoever plays has wheels too. Where no clip turns a wheel, it is where it stands on the keyboard. Where a clip does, the
    song decides until somebody turns the wheel. From then on it is in their hand, until the song has something new for it
    at least `hold` seconds after the last touch, or starts somewhere else. Recorder and SongCompiler follow the same rule,
    so that a recording over an old curve sounds the way it did when it was made.
*/
class WheelPlayer : public SilentPlugin
{
public:
    static constexpr size_t numWheels = 2;

    /** Seconds in the song and the value from there on, for each wheel. In order, and never two at the same place. */
    using Moves = std::array<std::vector<std::pair<double, float>>, numWheels>;

    /** Instead of a value: from here on, no clip turns the wheel. It is also like that before the first move. */
    static constexpr float noClip = 2.0f;

    /** Seconds after a touch when what the song already had for the wheel does not count. */
    static constexpr double hold = 0.5;

    /** A wheel on the keyboard comes in on one of these MIDI channels. The instrument gets everything on the first one. */
    static constexpr int turned = 1;            ///< somebody turns it now
    static constexpr int standing = 2;          ///< it only is there

    explicit WheelPlayer (te::PluginCreationInfo info) : SilentPlugin (info) {}
    ~WheelPlayer() override;

    static constexpr const char* xmlTypeName = "skdawWheels";
    static const char* getPluginName()                          { return "Wheels"; }

    /** Message thread. The audio thread gets it without waiting. Does nothing if it is the same as before. */
    void setMoves (Moves);

    static juce::MidiMessage toMessage (song::Wheel, double value, int midiChannel = turned);

    /** Any thread: whether the wheel is in the hand of whoever plays, and not where the song has it. */
    bool isInHand (song::Wheel w) const                         { return inHand[(size_t) w]; }

    /** The wheel of a message and where it is now, if it is about one. */
    static std::optional<std::pair<song::Wheel, double>> fromMessage (const juce::MidiMessage&);

    juce::String getName() const override                       { return getPluginName(); }
    juce::String getPluginType() override                       { return xmlTypeName; }
    bool takesMidiInput() override                              { return true; }
    void initialise (const te::PluginInitialisationInfo&) override;
    void applyToBuffer (const te::PluginRenderContext&) override;

private:
    Moves latest;                                               ///< of the message thread

    /** From the message thread to the audio thread, and back again to be deleted. */
    struct Parcel
    {
        const Moves moves;
        Parcel* below = nullptr;                                ///< in the pile of used ones
    };

    std::atomic<Parcel*> next { nullptr }, used { nullptr };

    static void deleteAll (Parcel* pile);

    // Audio thread
    struct State
    {
        float onKeyboard = 0.0f, inSong = noClip, sent = 0.0f;
        bool isInHand = false;
        double handUntil = 0.0;                                 ///< seconds in the song. What it has for the wheel until then does not count.
        const std::pair<double, float>* at = nullptr;           ///< the next move in the song
        const std::pair<double, float>* end = nullptr;

        float getValue() const                                  { return isInHand || inSong == noClip ? onKeyboard : inSong; }

        /** The song goes past a move, now or earlier. */
        void pass (const std::pair<double, float>& move, bool isNow)
        {
            inSong = move.second;
            isInHand = isInHand && ! (isNow && move.second != noClip && move.first >= handUntil);
        }
    };

    Parcel* current = nullptr;
    std::array<State, numWheels> wheels;
    std::array<std::atomic<bool>, numWheels> inHand {};         ///< for the other threads
    bool isKnown = false;                                       ///< false when the instrument can have forgotten what it was sent
    bool wasPlaying = false;
    double expected = 0.0;                                      ///< where the next block begins if nothing jumps
    te::MidiMessageArray incoming;
};
