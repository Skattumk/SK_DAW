// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <map>

namespace surr::ui
{
/** Handwriting on a picture. Positions are in window pixels at 100 %. */
struct Ink
{
    juce::String text;
    float x = 0, y = 0, size = 16, angle = 0;       // the middle of the text
    juce::Colour colour { 0xff1b1a1c };
    float width = 0;                                // more than 0: starts at x, y and wraps at this width
};

/** The pictures of the toy at the size they are shown. The originals are for 200 %, and are only unpacked while
    a new size is being made. Message thread only. */
class Images
{
public:
    /** What a picture shows: where its top left corner is and how large it is at 100 %. */
    struct Part { const char* name; float x = 0, y = 0, width = 0, height = 0; int frames = 1; };

    Images();

    /** A picture without transparency, with ink on it. The first letters of the key tell which ink it is. */
    const juce::Image& page (const Part&, const juce::String& key, const std::vector<Ink>&, float pixelScale);
    /** One frame of a film strip. */
    const juce::Image& frame (const Part&, int index, float pixelScale);
    bool isReady (const Part& p) const                      { return made.count (p.name) > 0; }
    /** Unpacks a strip before it is needed. */
    void prepare (const Part& p, float pixelScale)          { frame (p, 0, pixelScale); }

    juce::Font marker (float height) const                  { return juce::Font (juce::FontOptions (handwriting).withHeight (height)); }

    /** Draws a picture. If it was made for this pixel scale, its pixels are not changed. x and y are in the window,
        and origin is where the component that draws it is. */
    static void draw (juce::Graphics&, const juce::Image&, const Part&, float x, float y, juce::Point<int> origin, float pixelScale, float opacity = 1);

    /** While the window is being dragged to a new size: use the pictures we have, whatever their size. */
    bool inHurry = false;
    static juce::Image resize (const juce::Image&, int width, int height);

private:
    static juce::Image decode (const char* name);
    void write (juce::Image&, const Part&, const std::vector<Ink>&, float pixelScale) const;

    juce::Typeface::Ptr handwriting;
    struct Entry { float scale = 0; std::vector<juce::Image> frames; };
    std::map<juce::String, Entry> made;
};

/** How many real pixels there are to one pixel of the layout, where this is being drawn. */
float pixelScaleOf (juce::Graphics&);

namespace parts
{
    using Part = Images::Part;
    inline constexpr Part front { "front", 0, 0, 1080, 700 };
    inline constexpr Part keys[] { { "keys_a", 69, 474, 942, 194 }, { "keys_b", 69, 474, 942, 194 }, { "keys_c", 69, 474, 942, 194 } };
    inline constexpr Part buttonsDown { "buttons", 270, 214, 522, 54 }, lidDown { "lid", 936, 72, 100, 104 }, lampOn { "lamp", 896, 32, 60, 52 };
    inline constexpr Part tabsDown { "pressed_tabs", 620, 20, 324, 60 }, innerLidDown { "pressed_lid2", 962, 8, 76, 80 };
    inline constexpr Part blocksDown { "pressed_blocks", 28, 92, 662, 62 }, modesDown { "pressed_modes", 878, 92, 172, 46 };
    inline constexpr Part trays[] { { "tray_klosser", 0, 0, 1080, 700 }, { "tray_form", 0, 0, 1080, 700 }, { "tray_ledninger", 0, 0, 1080, 700 } };
    inline constexpr int turns = 64;
    // Knobs: x and y are from the middle of the knob.
    inline constexpr Part macros[] { { "macro0", -59, -73.92f, 118, 132, turns }, { "macro1", -59, -73.92f, 118, 132, turns }, { "macro2", -59, -73.92f, 118, 132, turns },
                                     { "macro3", -59, -73.92f, 118, 132, turns }, { "macro4", -59, -73.92f, 118, 132, turns }, { "macro5", -59, -73.92f, 118, 132, turns } };
    inline constexpr Part volume { "macro6", -42, -52.64f, 84, 94, turns };
    inline constexpr Part smallKnobs[] { { "knob_0_m", -27, -33.6f, 54, 60, turns }, { "knob_1_m", -27, -33.6f, 54, 60, turns }, { "knob_2_m", -27, -33.6f, 54, 60, turns }, { "knob_3_m", -27, -33.6f, 54, 60, turns },
                                         { "knob_dark_m", -27, -33.6f, 54, 60, turns } };
    inline constexpr Part largeKnob { "knob_dark_l", -40, -49.28f, 80, 88, turns };
    inline constexpr Part caps[] { { "cap0", -18, -16, 36, 32 }, { "cap1", -18, -16, 36, 32 }, { "cap2", -18, -16, 36, 32 }, { "cap3", -18, -16, 36, 32 } };
    inline constexpr Part toggles[] { { "toggle0", -22, -32, 44, 56 }, { "toggle1", -22, -32, 44, 56 } };
    inline constexpr Part paper { "paper", 90, 20, 900, 660 }, note { "note", 334, 204, 412, 292 }, tag { "tag", -68, -22, 136, 44 };
}
}
