// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include <juce_audio_formats/juce_audio_formats.h>

#include <atomic>
#include <functional>
#include <memory>
#include <vector>

/** Makes a sound last longer or shorter without changing its pitch.

    It is done once for a whole file, and not while it plays. So playback costs no more than for any other file, and a jump
    or a loop needs nothing to be calculated again.

    A stretcher works on windows of about a tenth of a second, and smears whatever begins inside one. That is what makes
    drums sound soft. So the sound is divided where something new begins. The start of each part is copied as it is to where
    it belongs, and only what comes after it is stretched.
*/
namespace stretcher
{
    /** Where something new begins, such as the hits of a drum loop. In frames, in order. */
    std::vector<juce::int64> findOnsets (juce::AudioFormatReader&, const std::function<bool()>& shouldStop = {});

    /** How long a sound is when it plays `speed` times as fast. */
    juce::int64 getLength (juce::int64 frames, double speed);

    /** What we are willing to write, in seconds. A whole song is far below it. */
    constexpr double maxSeconds = 3600.0;

    /** Writes `source` to `target` as a WAV that plays `speed` times as fast. The target is only there when it is done. */
    juce::Result render (juce::AudioFormatManager&, const juce::File& source, const juce::File& target, double speed,
                         const std::function<bool()>& shouldStop = {});

    /** A stretched copy of a sound, which somebody makes in the background. Hold on to it for as long as it is needed. */
    struct Copy
    {
        enum class State { waiting, ready, failed };

        juce::File file;                                ///< only there when it is ready
        std::atomic<State> state { State::waiting };
    };
}
