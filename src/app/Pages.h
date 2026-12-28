// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "song/SongCompiler.h"

namespace theme
{
    const juce::Colour background { 0xff16181d }, panel { 0xff20242b }, line { 0xff343a45 },
                       text { 0xffe8eaee }, dim { 0xff98a1af }, accent { 0xff3ecfb2 };

    inline juce::Colour forIndex (int i)
    {
        static const juce::Colour colours[] { juce::Colour (0xff3ecfb2), juce::Colour (0xff7b9cff), juce::Colour (0xffe58bd0),
                                              juce::Colour (0xffe9c46a), juce::Colour (0xff8fd16f), juce::Colour (0xffb79bff) };
        return colours[i % 6];
    }
}

/** Test 1: a small step sequencer and playlist that play through Tracktion Engine. */
std::unique_ptr<juce::Component> createPatternPage (te::Engine&);

/** Test 5: draws a large timeline and measures frame times.
    The callback receives a text report when a measurement has finished. */
std::unique_ptr<juce::Component> createTimelinePage (std::function<void (juce::String)> onReport = {},
                                                     bool startImmediately = false);
