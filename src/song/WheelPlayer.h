// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "SilentPlugin.h"
#include "Song.h"

#include <array>
#include <atomic>
#include <memory>

/** Turns the wheels of one instrument while the song plays, before the instrument gets its notes.

    It knows where the wheels are at every place in the song. So they are right after a jump, at the start of a loop and
    in an export, and at rest where no clip turns them and when the song stops. That is why they are not a part of the
    MIDI clips: the engine only sends what a clip passes, and leaves a wheel where it happened to be.
*/
class WheelPlayer : public SilentPlugin
{
public:
    static constexpr size_t numWheels = 2;

    /** Seconds in the song and the value from there on, for each wheel. In order, and never two at the same place. */
    using Moves = std::array<std::vector<std::pair<double, float>>, numWheels>;

    explicit WheelPlayer (te::PluginCreationInfo info) : SilentPlugin (info) {}
    ~WheelPlayer() override;

    static constexpr const char* xmlTypeName = "skdawWheels";
    static const char* getPluginName()                          { return "Wheels"; }

    /** Message thread. The audio thread gets it without waiting. Does nothing if it is the same as before. */
    void setMoves (Moves);

    static juce::MidiMessage toMessage (song::Wheel, double value);

    juce::String getName() const override                       { return getPluginName(); }
    juce::String getPluginType() override                       { return xmlTypeName; }
    bool takesMidiInput() override                              { return true; }
    void initialise (const te::PluginInitialisationInfo&) override      { isKnown = false; }
    void applyToBuffer (const te::PluginRenderContext&) override;

private:
    Moves latest;                                               ///< of the message thread

    // From the message thread to the audio thread, and back again to be deleted
    std::atomic<const Moves*> next { nullptr }, used { nullptr };

    // Audio thread
    const Moves* current = nullptr;
    std::array<float, numWheels> sent {};
    bool isKnown = false;                                       ///< false when the instrument can have forgotten what it was sent
    te::MidiMessageArray others;
};
