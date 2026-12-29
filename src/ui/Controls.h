// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "Session.h"
#include "Theme.h"

namespace ui
{
    /** A button drawn as a raised key, or flat until it is on. */
    class KeyButton : public juce::Button
    {
    public:
        enum class Style { raised, flat };

        explicit KeyButton (const juce::String& label, Style s = Style::raised) : Button (label), style (s)
        {
            setWantsKeyboardFocus (false);
        }

        KeyButton (theme::Icon i, const juce::String& tip, Style s = Style::flat) : KeyButton (juce::String(), s)
        {
            icon = i;
            setTitle (tip);
            setTooltip (tip);
        }

        std::optional<theme::Icon> icon;
        juce::Colour litColour;         ///< lights the whole key when it is on. Transparent: the key is sunk instead.
        bool hasMenuArrow = false;

        /** Without this, a right click is the same as a left click. */
        std::function<void()> onRightClick;

        void mouseDown (const juce::MouseEvent& e) override
        {
            if (e.mods.isPopupMenu() && onRightClick != nullptr)
                onRightClick();
            else
                Button::mouseDown (e);
        }

        int getIdealWidth() const
        {
            const auto textWidth = getButtonText().isEmpty() ? 0 : theme::textWidth (theme::font (13.0f, true), getButtonText());
            return textWidth + (icon ? 18 : 0) + (icon && textWidth > 0 ? 6 : 0) + (hasMenuArrow ? 16 : 0) + 18;
        }

        void paintButton (juce::Graphics& g, bool over, bool down) override
        {
            using theme::KeyLook;
            const auto r = getLocalBounds().toFloat();
            const bool on = getToggleState(), lit = on && ! litColour.isTransparent();

            if (lit)
                theme::drawKey (g, r, 4.0f, KeyLook::lit, litColour);
            else if (on || (down && style == Style::raised))
                theme::drawKey (g, r, 4.0f, KeyLook::sunk);
            else if (style == Style::raised)
                theme::drawKey (g, r, 4.0f, over ? KeyLook::hover : KeyLook::up);
            else if (over)
            {
                g.setColour (juce::Colours::white.withAlpha (0.05f));
                g.fillRoundedRectangle (r, 4.0f);
            }

            const auto ink = lit ? (litColour == theme::accent() ? theme::accentInk()
                                                                 : litColour.getPerceivedBrightness() > 0.62f ? juce::Colour (0xff17181a) : juce::Colours::white)
                                 : on ? theme::accent() : over ? theme::text : theme::textSoft;
            auto area = getLocalBounds().withSizeKeepingCentre (getIdealWidth() - 18, getHeight());

            if (icon)
                theme::drawIcon (g, *icon, area.removeFromLeft (18).toFloat(), isEnabled() ? ink : ink.withAlpha (0.4f));

            if (icon)
                area.removeFromLeft (6);

            if (hasMenuArrow)
                theme::drawIcon (g, theme::Icon::down, area.removeFromRight (14).toFloat(), theme::textDim);

            g.setColour (isEnabled() ? ink : ink.withAlpha (0.4f));
            g.setFont (theme::font (13.0f, true));
            g.drawText (getButtonText(), area, juce::Justification::centredLeft, false);
        }

    private:
        const Style style;
    };

    /** M or S on a track or a mixer strip. */
    class SmallKey : public juce::Button
    {
    public:
        SmallKey (const juce::String& letter, bool useAccent) : Button (letter), accent (useAccent)
        {
            setButtonText (letter);
            setWantsKeyboardFocus (false);
        }

        void paintButton (juce::Graphics& g, bool over, bool) override
        {
            const auto r = getLocalBounds().toFloat();
            const auto lit = accent ? theme::accent() : theme::light;
            theme::drawKey (g, r, 3.0f, getToggleState() ? theme::KeyLook::lit : over ? theme::KeyLook::hover : theme::KeyLook::up, lit);
            g.setColour (! getToggleState() ? theme::textSoft : accent ? theme::accentInk() : juce::Colour (0xff17181a));
            g.setFont (theme::font (12.0f, true));
            g.drawText (getButtonText(), getLocalBounds(), juce::Justification::centred, false);
        }

    private:
        const bool accent;
    };

    /** A knob. One whole drag is one step in the undo history. */
    class Knob : public juce::Slider
    {
    public:
        Knob (Session& s, const juce::String& name, double low, double high, double normal, bool bipolar)
            : Slider (RotaryVerticalDrag, NoTextBox), session (s)
        {
            setTitle (name);
            setRange (low, high);
            setDoubleClickReturnValue (true, normal);
            setMouseDragSensitivity (160);
            setPopupDisplayEnabled (true, true, nullptr);
            setWantsKeyboardFocus (false);
            getProperties().set ("bipolar", bipolar);
        }

        ~Knob() override
        {
            // Its window can be closed with a key while the mouse is still down.
            if (isInGesture)
                session.endGesture();
        }

        void startedDragging() override     { isInGesture = true; session.beginGesture(); }
        void stoppedDragging() override     { isInGesture = false; session.endGesture(); }

    private:
        Session& session;
        bool isInGesture = false;
    };

    inline juce::String describePan (double pan)
    {
        const auto percent = juce::roundToInt (std::abs (pan) * 100.0);
        return percent == 0 ? juce::String ("Midt") : juce::String (percent) + (pan < 0 ? " % V" : theme::utf8 (" % H"));
    }

    /** The dB range of a small volume knob, with 0 dB at three quarters of the way. */
    inline juce::NormalisableRange<double> knobVolumeRange()
    {
        juce::NormalisableRange<double> range (-60.0, 6.0);
        range.setSkewForCentre (-12.0);
        return range;
    }
}
