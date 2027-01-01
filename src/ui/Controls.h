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

    class Knob;

    /** Automation, typing a value, and back to normal. */
    void showKnobMenu (Knob&, Session&);

    /** From the 0 to 1 of automation to the value of the knob that it turns. */
    double toKnobValue (const Session&, const song::Target&, double);

    /** A knob or a fader. One whole drag is one step in the undo history. */
    class Knob : public juce::Slider,
                 private Session::Listener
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
            session.addListener (this);
        }

        ~Knob() override
        {
            session.removeListener (this);

            // Its window can be closed with a key while the mouse is still down.
            if (isInGesture)
                session.endGesture();
        }

        void startedDragging() override     { isInGesture = true; session.beginGesture(); }
        void stoppedDragging() override     { isInGesture = false; session.endGesture (isWheel ? this : nullptr); }

        /** What automation turns when it turns this. Empty if it cannot. */
        std::optional<song::Target> target;

        /** Where it is drawn: where automation has it while the song plays, and otherwise where the user has put it. */
        double getShownValue() const        { return shown.value_or (getValue()); }

        /** Called when automation has moved it. */
        std::function<void()> onShownValueChange;

        /** Between the value and the number that the user types, for example in percent. */
        std::function<double (double)> toTyped, fromTyped;

        void setTypedInPercent()
        {
            toTyped = [] (double v) { return v * 100.0; };
            fromTyped = [] (double v) { return v / 100.0; };
        }

        void mouseDown (const juce::MouseEvent& e) override
        {
            if (e.mods.isPopupMenu())
                showKnobMenu (*this, session);
            else
                Slider::mouseDown (e);
        }

        // A right click never drags, and two quick ones do not set it back to normal.
        void mouseDoubleClick (const juce::MouseEvent& e) override  { if (! e.mods.isPopupMenu()) Slider::mouseDoubleClick (e); }

        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (e.mods.isPopupMenu())
                return;

            // The pointer is hidden and has no edge of the screen to stop at. Afterwards it is back on the knob.
            if (isRotary() && ! isUnbounded && e.getDistanceFromDragStart() > 2 && e.source.canDoUnboundedMovement())
            {
                isUnbounded = true;
                pressedAt = e.source.getLastMouseDownPosition();
                e.source.enableUnboundedMouseMovement (true);
            }

            Slider::mouseDrag (e);
        }

        void mouseUp (const juce::MouseEvent& e) override
        {
            if (e.mods.isPopupMenu())
                return;

            Slider::mouseUp (e);

            if (std::exchange (isUnbounded, false))
            {
                e.source.enableUnboundedMouseMovement (false);
                juce::Desktop::setMousePosition (pressedAt.roundToInt());
            }
        }

        void mouseEnter (const juce::MouseEvent& e) override
        {
            Slider::mouseEnter (e);
            enteredAt = e.getScreenPosition();
            lastScroll = juce::Time::getMillisecondCounter();
        }

        /** A knob that comes under the pointer because the list is scrolled does not take over the wheel. */
        void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
        {
            const auto now = juce::Time::getMillisecondCounter();

            if (e.getScreenPosition() == enteredAt && now - lastScroll < 400)
            {
                lastScroll = now;
                return juce::Component::mouseWheelMove (e, w);
            }

            const juce::ScopedValueSetter<bool> wheel (isWheel, true);
            Slider::mouseWheelMove (e, w);
        }

        void paintOverChildren (juce::Graphics& g) override
        {
            // Turned by automation
            if (target && session.isAutomated (*target))
            {
                const auto dot = juce::Rectangle<float> (5.0f, 5.0f).withCentre ({ isRotary() ? (float) getWidth() - 4.0f : (float) getWidth() / 2.0f, 4.0f });
                g.setColour (theme::satinBottom);
                g.fillEllipse (dot.expanded (1.5f));
                g.setColour (theme::accent());
                g.fillEllipse (dot);
            }
        }

    private:
        void playheadMoved() override
        {
            if (! isShowing())
                return;

            // The hand on it decides what it looks like.
            const auto automated = target && ! isInGesture ? session.getAutomatedValue (*target) : std::nullopt;
            const auto now = automated ? std::optional (juce::jlimit (getMinimum(), getMaximum(), toKnobValue (session, *target, *automated))) : std::nullopt;

            if (std::exchange (shown, now) == now)
                return;

            if (shown)
                getProperties().set ("shown", valueToProportionOfLength (*shown));
            else
                getProperties().remove ("shown");

            repaint();

            if (onShownValueChange != nullptr)
                onShownValueChange();
        }

        Session& session;
        std::optional<double> shown;
        bool isInGesture = false, isWheel = false, isUnbounded = false;
        juce::Point<float> pressedAt;
        juce::Point<int> enteredAt { -1, -1 };
        juce::uint32 lastScroll = 0;
    };

    inline juce::String describePan (double pan)
    {
        const auto percent = juce::roundToInt (std::abs (pan) * 100.0);
        return percent == 0 ? juce::String ("Center") : juce::String (percent) + (pan < 0 ? "% L" : "% R");
    }

    /** The dB range of a small volume knob, with 0 dB at three quarters of the way. */
    inline juce::NormalisableRange<double> knobVolumeRange()
    {
        juce::NormalisableRange<double> range (-60.0, 6.0);
        range.setSkewForCentre (-12.0);
        return range;
    }
}
