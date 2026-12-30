// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "Images.h"

namespace surr::ui
{
/** Draws dots on a small display. Everything is in window pixels at 100 %, and lands on whole pixels when it can. */
class Dots
{
public:
    Dots (juce::Graphics&, juce::Point<int> origin);

    /** Letters are 5 dots wide and 7 high. Returns where the next one would be. */
    float text (const juce::String&, float x, float y, float dot = 2, float strength = 1);
    static float widthOf (const juce::String& s, float dot = 2)     { return float (s.length() * 6 - 1) * dot; }
    /** Are there dots for every letter in it? The others are drawn as a question mark. */
    static bool canWrite (const juce::String&);
    /** Shortens a text that is too long, with dots at the end. */
    static juce::String fit (const juce::String&, float width, float dot = 2);
    void block (float x, float y, float w, float h, float strength = 1);
    /** A line made of dots: one height for each column. */
    void curve (const std::vector<float>& heights, float x, float dot, float floor, bool filled);
    ~Dots();

private:
    float snap (float v) const { return std::round (v * scale) / scale; }
    juce::Graphics& g;
    juce::Point<int> origin;
    float scale;
    std::array<juce::RectangleList<float>, 4> lists;    // by strength
};

/** The colour of dots that are on. */
inline const juce::Colour dotColour { 0xff232b1f };
}
