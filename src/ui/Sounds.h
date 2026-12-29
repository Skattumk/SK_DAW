// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

/** Simple drum sounds made with arithmetic, so that the app needs no sample files yet. */
namespace sounds
{
    constexpr double sampleRate = 48000.0;

    /** Ids: kick, snare, hat, openhat, clap, perc, crash, shaker. Empty for an unknown id. */
    juce::AudioBuffer<float> create (const juce::String& id);
}
