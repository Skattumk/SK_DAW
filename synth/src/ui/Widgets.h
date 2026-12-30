// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "../Processor.h"
#include "Display.h"
#include "Layout.h"

namespace surr::ui
{
juce::String utf8 (const char*);
inline juce::String utf8 (const std::string& s) { return utf8 (s.c_str()); }

/** What all the parts of the window share. */
struct Context
{
    Context (Processor& p, Images& i) : synth (p), images (i) {}

    Processor& synth;
    Images& images;
    int kloss = 0;                                          // the chosen operator
    bool ringing = false;                                   // the matrix shows ring instead of FM
    float pixelScale = 1;                                   // of the last page that was drawn

    // What the display tells about: the setting that was touched last, for a moment.
    int touched = -1;
    juce::String message;
    juce::uint32 until = 0;
    void touch (int param)                                  { touched = param; message.clear(); until = juce::Time::getMillisecondCounter() + 1600; }
    void say (const juce::String& text, int ms = 3500)      { message = text; touched = -1; until = juce::Time::getMillisecondCounter() + juce::uint32 (ms); }
    bool telling() const                                    { return (touched >= 0 || message.isNotEmpty()) && juce::Time::getMillisecondCounter() < until; }

    /** "k_tilt" becomes "k2_tilt" when the second kloss is chosen. */
    int find (const char* param) const;
    juce::String textOf (int param) const                   { return utf8 (synth.parameter (param).info.text (synth.parameter (param).real())); }

    /** Tells on the display what happened. */
    void undo (bool redo);

    std::function<void (juce::Component&, int param)> showValue;    // the paper tag beside a control
    std::function<void (int param)> typeValue;
    std::function<void()> hideValue, showSizeMenu;
};

/** Something that changes one setting. Knobs, tiles and switches are made from it, so that all of them have the
    same mouse wheel, double-click, right-click, tooltip and undo steps in the host. */
class Control : public juce::Component, public juce::SettableTooltipClient
{
public:
    Control (Context&, std::function<int()> param);

    int param() const                   { return which(); }
    Parameter& target() const           { return context.synth.parameter (which()); }
    /** Draws again if the value has changed since last time. Called many times a second. */
    virtual void refresh();

    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseEnter (const juce::MouseEvent&) override  { hover = true; repaint(); }
    void mouseExit (const juce::MouseEvent&) override   { hover = false; repaint(); context.hideValue(); }
    juce::String getTooltip() override;

protected:
    void set (float position);                          // inside a gesture
    void setOnce (float position, bool wheel = false);  // a gesture of its own
    virtual float snapped (float position, bool fine) const;
    void showMenu();

    Context& context;
    bool hover = false, dragging = false;

private:
    std::function<int()> which;
    float dragPosition = 0, lastDrawn = -1, wheelLeft = 0;
    int lastParam = -1, lastY = 0, held = -1;
};

/** A knob from the film strips. */
class Knob : public Control
{
public:
    Knob (Context&, std::function<int()> param, float x, float y, std::function<const Images::Part&()> strip, float grip);
    void paint (juce::Graphics&) override;
    bool hitTest (int, int) override;
private:
    std::function<const Images::Part&()> strip;
    juce::Point<float> middle;
    float grip;
};

/** A small display with a choice. Click for all of them, or turn the mouse wheel. */
class Tile : public Control
{
public:
    Tile (Context&, std::function<int()> param, layout::Box);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override   {}
    void mouseUp (const juce::MouseEvent&) override     {}
    void mouseDoubleClick (const juce::MouseEvent&) override {}
    /** How the choices are grouped in the menu: a heading before some of them. */
    std::function<juce::String (int choice)> heading;
};

class Toggle : public Control
{
public:
    Toggle (Context&, std::function<int()> param, float x, float y);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override   {}
    void mouseUp (const juce::MouseEvent&) override     {}
    void mouseDoubleClick (const juce::MouseEvent&) override {}
private:
    juce::Point<float> middle;
};

/** The sixteen sliders for the overtones. Draw across them with the mouse held down. */
class Bars : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit Bars (Context&);
    void refresh();
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseExit (const juce::MouseEvent&) override   { context.hideValue(); }
private:
    int barAt (float x) const;
    int paramOf (int bar) const                         { return P::bar (context.kloss, bar); }
    void drawTo (const juce::MouseEvent&);
    void endGestures();
    Context& context;
    std::array<bool, numBars> touched {};
    std::array<float, numBars> drawn {};
    int drawnKloss = -1, lastBar = -1;
    float lastLevel = 0;
};

/** A button that is part of a picture: a picture of all of them pressed lies ready. */
class PictureButton : public juce::Component, public juce::SettableTooltipClient
{
public:
    /** ink: what is written on the buttons in the picture. The key must differ for different ink. */
    PictureButton (Context&, layout::Box, const Images::Part& pressed, juce::String key, std::vector<Ink> ink);
    std::function<void()> onClick, onRightClick;
    std::function<bool()> isDown;                       // stays down while this is true
    void refresh();
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseEnter (const juce::MouseEvent&) override  { hover = true; repaint(); }
    void mouseExit (const juce::MouseEvent&) override   { hover = false; repaint(); }
    bool round = false;
private:
    Context& context;
    const Images::Part& pressed;
    juce::String key;
    std::vector<Ink> ink;
    bool hover = false, held = false, drawnDown = false;
};

/** Undo or redo: a small sign in the corner of a display. */
class UndoButton : public juce::Component, public juce::SettableTooltipClient
{
public:
    UndoButton (Context&, bool redo, float x, float y);
    void refresh();
    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseEnter (const juce::MouseEvent&) override  { hover = true; repaint(); }
    void mouseExit (const juce::MouseEvent&) override   { hover = false; repaint(); }
    static constexpr int width = 32, height = 30;
private:
    Context& context;
    bool redo, hover = false;
    juce::String next;
    juce::Point<float> at;
};

/** Menus and hints that look like they belong to the toy. */
class PaperLook : public juce::LookAndFeel_V4
{
public:
    explicit PaperLook (Images&);
    juce::Font getPopupMenuFont() override              { return images.marker (19); }
    void drawPopupMenuBackground (juce::Graphics&, int, int) override;
    void drawPopupMenuItem (juce::Graphics&, const juce::Rectangle<int>&, bool, bool, bool, bool, bool, const juce::String&, const juce::String&, const juce::Drawable*, const juce::Colour*) override;
    void drawPopupMenuSectionHeader (juce::Graphics&, const juce::Rectangle<int>&, const juce::String&) override;
    void getIdealPopupMenuItemSize (const juce::String&, bool, int, int&, int&) override;
    juce::Rectangle<int> getTooltipBounds (const juce::String&, juce::Point<int>, juce::Rectangle<int>) override;
    void drawTooltip (juce::Graphics&, const juce::String&, int, int) override;
    void drawCornerResizer (juce::Graphics&, int, int, bool, bool) override;
private:
    juce::TextLayout tooltipLayout (const juce::String&) const;
    Images& images;
};
}
