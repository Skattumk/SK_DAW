// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "Controls.h"

namespace ui
{
    /** Shortcuts compare the key itself, because Shift+1 gives "!" and other signs on other keyboards. */
    inline bool isKey (const juce::KeyPress& k, int key, int modifiers = 0)
    {
        const auto held = k.getModifiers().getRawFlags() & (juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::shiftModifier | juce::ModifierKeys::altModifier);
        const auto lower = [] (int c) { return c > 0 && c < 128 ? std::tolower (c) : c; };
        return lower (k.getKeyCode()) == lower (key) && held == modifiers;
    }

    constexpr int ctrl = juce::ModifierKeys::ctrlModifier, shift = juce::ModifierKeys::shiftModifier, alt = juce::ModifierKeys::altModifier;

    enum class Tool { draw, paint, remove, mute, slice, select };

    /** The tools of an editor, with the keys they have in FL Studio. */
    class ToolButtons : public juce::Component
    {
    public:
        explicit ToolButtons (std::initializer_list<Tool> wanted)
        {
            setInterceptsMouseClicks (false, true);

            for (auto tool : wanted)
            {
                const auto& info = getInfo (tool);
                auto button = std::make_unique<KeyButton> (info.icon, theme::utf8 (info.name) + " (" + juce::String::charToString ((juce::juce_wchar) info.key) + ")");
                button->onClick = [this, tool] { set (tool); };
                addAndMakeVisible (*button);
                buttons.emplace_back (tool, std::move (button));
            }

            set (Tool::draw);
        }

        Tool get() const                { return current; }
        int getIdealWidth() const       { return (int) buttons.size() * 28; }

        void set (Tool t)
        {
            current = t;

            for (auto& [tool, button] : buttons)
                button->setToggleState (tool == t, juce::dontSendNotification);

            if (onChange != nullptr)
                onChange();
        }

        bool handleKey (const juce::KeyPress& k)
        {
            for (auto& [tool, button] : buttons)
                if (isKey (k, getInfo (tool).key))
                    return set (tool), true;

            return false;
        }

        void resized() override
        {
            auto r = getLocalBounds();

            for (auto& b : buttons)
                b.second->setBounds (r.removeFromLeft (28).withSizeKeepingCentre (26, 26));
        }

        std::function<void()> onChange;

    private:
        struct Info { theme::Icon icon; const char* name; char key; };

        static const Info& getInfo (Tool t)
        {
            static const Info all[] { { theme::Icon::pencil, "Tegn", 'P' }, { theme::Icon::brush, "Mal", 'B' }, { theme::Icon::eraser, "Slett", 'D' },
                                      { theme::Icon::mute, "Demp", 'T' }, { theme::Icon::slice, "Del", 'C' }, { theme::Icon::select, "Marker", 'E' } };
            return all[(int) t];
        }

        std::vector<std::pair<Tool, std::unique_ptr<KeyButton>>> buttons;
        Tool current = Tool::draw;
    };

    /** The grid that things snap to. */
    class SnapButton : public KeyButton
    {
    public:
        explicit SnapButton (double beats) : KeyButton (juce::String(), Style::flat), snap (beats)
        {
            icon = theme::Icon::magnet;
            hasMenuArrow = true;
            setTooltip (theme::utf8 ("Hva ting fester seg til. Hold Alt for å slippe fri."));
            updateText();
            onClick = [this]
            {
                juce::PopupMenu menu;

                for (auto& [name, value] : getAll())
                    menu.addItem (name, true, value == snap, [this, v = value] { snap = v; updateText(); });

                menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (*this).withDeletionCheck (*this));
            };
        }

        /** In beats. 0 is no grid. */
        double get() const          { return snap; }

        /** What arrow keys move by. */
        double getStep() const      { return snap > 0.0 ? snap : 0.25; }

        double round (double beat, const juce::ModifierKeys& mods) const
        {
            return snap <= 0.0 || mods.isAltDown() ? beat : std::round (beat / snap) * snap;
        }

        double floor (double beat, const juce::ModifierKeys& mods) const
        {
            return snap <= 0.0 || mods.isAltDown() ? beat : std::floor (beat / snap + 1.0e-6) * snap;
        }

    private:
        static const std::vector<std::pair<juce::String, double>>& getAll()
        {
            static const std::vector<std::pair<juce::String, double>> all { { "1 takt", 4.0 }, { "1/2 takt", 2.0 }, { "1 slag", 1.0 }, { "1/2 slag", 0.5 }, { "1/3 slag", 1.0 / 3.0 },
                                                                            { "1 steg", 0.25 }, { "1/6 slag", 1.0 / 6.0 }, { "1/2 steg", 0.125 }, { "Av", 0.0 } };
            return all;
        }

        void updateText()
        {
            for (auto& [name, value] : getAll())
                if (value == snap)
                    setButtonText (name);

            if (auto* parent = getParentComponent())
                parent->resized();
        }

        double snap;
    };

    /** The frame that is dragged round things to select them. */
    struct Marquee
    {
        juce::Point<int> start, end;
        bool isActive = false;

        juce::Rectangle<int> get() const    { return juce::Rectangle<int> (start, end); }

        void draw (juce::Graphics& g) const
        {
            if (! isActive)
                return;

            g.setColour (theme::accent().withAlpha (0.12f));
            g.fillRect (get());
            g.setColour (theme::accent());
            g.drawRect (get());
        }
    };
}
