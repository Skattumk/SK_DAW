// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

/** Colours, type and the few materials everything is drawn with. docs/DESIGN.md explains the rules.

    Three materials: panels are flat satin, displays are sunk into them, and only the things
    you can grab are raised. The accent colour means "on, chosen or playing now", nothing else.
*/
namespace theme
{
    using juce::Colour;

    inline const Colour gap { 0xff0b0c0d }, satinTop { 0xff26272a }, satinBottom { 0xff212225 },
                        wellFill { 0xff0d0e10 }, wellEdge { 0xff08090a }, ruler { 0xff1a1b1d },
                        text { 0xffe9e9ec }, textSoft { 0xffb4b5ba }, textDim { 0xff9a9ba1 },
                        light { 0xffdfdcd3 }, lightLow { 0xff4f4d47 }, ledOff { 0xff2b2c2f },
                        recordRed { 0xffd4523f }, meterHigh { 0xfff0b45a }, meterOver { 0xffe0523f };

    Colour accent();
    void setAccent (Colour);
    Colour accentHigh();
    Colour accentLow();
    Colour accentInk();         ///< readable on top of the accent

    /** One colour of music: the shades a clip, its notes and its label are drawn in. */
    struct Tone
    {
        Colour ink, strip, body, bodyLow, name, chip, noteHigh, noteLow;
    };

    int getNumTones();
    const Tone& tone (int index);

    juce::Font font (float pixels, bool strong = false);

    void drawSatin (juce::Graphics&, juce::Rectangle<int>);
    void drawWell (juce::Graphics&, juce::Rectangle<float>, float radius);

    enum class KeyLook { up, hover, sunk, lit };
    void drawKey (juce::Graphics&, juce::Rectangle<float>, float radius, KeyLook, Colour litColour = {});

    /** A step key. `level` is how high the light stands in it, from 0 (off) to 1. */
    void drawStep (juce::Graphics&, juce::Rectangle<float>, float level, bool isPlaying, bool oddBeat);

    /** The arc is only in the accent colour while the knob belongs to what is selected, or is being touched. */
    void drawKnob (juce::Graphics&, juce::Rectangle<float>, float value, bool bipolar, bool enabled, bool lit);
    void drawFaderCap (juce::Graphics&, juce::Rectangle<float>);

    enum class Icon { pencil, magnet, loop, search, zoomIn, zoomOut, left, right, down, plus, close, more, play, stop,
                      velocity, folder, sound, maximise, window, brush, eraser, mute, slice, select,
                      record, metronome, keyboard };
    void drawIcon (juce::Graphics&, Icon, juce::Rectangle<float>, Colour);

    /** Decibels to a position on a mixer scale, 0 at the bottom and 1 at the top (+6 dB). */
    double dbToPosition (double db);
    double positionToDb (double position);
    juce::String describeDb (double db);

    /** Rounded up, with a pixel to spare: a text that is a hair too wide loses its last letter. */
    inline int textWidth (const juce::Font& f, const juce::String& s)
    {
        return (int) std::ceil (juce::GlyphArrangement::getStringWidth (f, s)) + 1;
    }

    inline juce::String utf8 (const char* s)    { return juce::String (juce::CharPointer_UTF8 (s)); }

    class Look : public juce::LookAndFeel_V4
    {
    public:
        Look();
        void refresh();         ///< call after the accent has changed

        void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float position, float, float, juce::Slider&) override;
        void drawLinearSlider (juce::Graphics&, int x, int y, int w, int h, float position, float, float,
                               juce::Slider::SliderStyle, juce::Slider&) override;
        int getSliderThumbRadius (juce::Slider&) override       { return 20; }

        void drawPopupMenuBackgroundWithOptions (juce::Graphics&, int w, int h, const juce::PopupMenu::Options&) override;
        void drawCallOutBoxBackground (juce::CallOutBox&, juce::Graphics&, const juce::Path&, juce::Image&) override;
        float getCallOutBoxCornerSize (const juce::CallOutBox&) override      { return 4.0f; }
        void drawPopupMenuItem (juce::Graphics&, const juce::Rectangle<int>&, bool isSeparator, bool isActive, bool isHighlighted,
                                bool isTicked, bool hasSubMenu, const juce::String& text, const juce::String& shortcut,
                                const juce::Drawable*, const juce::Colour*) override;
        void getIdealPopupMenuItemSize (const juce::String&, bool isSeparator, int, int& w, int& h) override;
        juce::Font getPopupMenuFont() override                  { return font (13.0f); }

        void drawScrollbar (juce::Graphics&, juce::ScrollBar&, int x, int y, int w, int h, bool vertical, int thumbStart, int thumbSize,
                            bool over, bool down) override;
        int getDefaultScrollbarWidth() override                 { return 10; }

        void drawTooltip (juce::Graphics&, const juce::String&, int w, int h) override;
        juce::Rectangle<int> getTooltipBounds (const juce::String&, juce::Point<int>, juce::Rectangle<int>) override;

        juce::Font getTextButtonFont (juce::TextButton&, int) override      { return font (13.0f, true); }
        juce::Font getLabelFont (juce::Label&) override                     { return font (13.0f); }
        juce::Font getAlertWindowTitleFont() override                       { return font (15.0f, true); }
        juce::Font getAlertWindowMessageFont() override                     { return font (13.0f); }
        juce::Font getAlertWindowFont() override                            { return font (13.0f); }
        void drawProgressBar (juce::Graphics&, juce::ProgressBar&, int w, int h, double progress, const juce::String&) override;
        void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool over, bool down) override;
        juce::Font getSliderPopupFont (juce::Slider&) override              { return font (12.0f, true); }
    };
}
