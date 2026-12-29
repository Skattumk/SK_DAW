// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "Actions.h"

namespace ui
{
    /** The name of the pattern, with arrows to step through them all. */
    class PatternChooser : public juce::Component,
                           private Session::Listener
    {
    public:
        explicit PatternChooser (Session& s) : session (s)
        {
            for (auto* b : { &previous, &next })
                addAndMakeVisible (b);

            previous.onClick = [this] { move (-1); };
            next.onClick = [this] { move (1); };
            session.addListener (this);
        }

        ~PatternChooser() override      { session.removeListener (this); }

        void resized() override
        {
            previous.setBounds (getLocalBounds().removeFromLeft (26));
            next.setBounds (getLocalBounds().removeFromRight (26));
        }

        void paint (juce::Graphics& g) override
        {
            const auto& pattern = session.getSong().patterns[(size_t) session.getPattern()];
            // A key, so that it shows that it can be clicked.
            theme::drawKey (g, getLocalBounds().toFloat().reduced (0.5f), 4.0f, isOver ? theme::KeyLook::hover : theme::KeyLook::up);
            g.setColour (theme::tone (pattern.colour).chip);
            g.fillRoundedRectangle (30.0f, (float) getHeight() / 2.0f - 7.0f, 3.0f, 14.0f, 1.0f);
            g.setColour (theme::text);
            g.setFont (theme::font (13.0f, true));
            g.drawText (juce::String::fromUTF8 (pattern.name.c_str()), getLocalBounds().withTrimmedLeft (40).withTrimmedRight (44), juce::Justification::centredLeft);
            theme::drawIcon (g, theme::Icon::down, juce::Rectangle<float> (14.0f, 14.0f).withCentre ({ (float) getWidth() - 35.0f, (float) getHeight() / 2.0f }), theme::textDim);
        }

        void mouseDown (const juce::MouseEvent&) override
        {
            juce::PopupMenu menu, colours, lengths;
            const auto& patterns = session.getSong().patterns;
            const auto pattern = session.getPattern();

            for (int i = 0; i < (int) patterns.size(); ++i)
            {
                juce::PopupMenu::Item item (juce::String::fromUTF8 (patterns[(size_t) i].name.c_str()));
                item.isTicked = i == pattern;
                item.colour = theme::tone (patterns[(size_t) i].colour).chip;
                item.action = [this, i] { session.selectPattern (i); };
                menu.addItem (std::move (item));
            }

            for (int i = 0; i < theme::getNumTones(); ++i)
            {
                juce::PopupMenu::Item item ("Farge " + juce::String (i + 1));
                item.isTicked = patterns[(size_t) pattern].colour % theme::getNumTones() == i;
                item.colour = theme::tone (i).chip;
                item.action = [this, i, pattern] { session.change ([=] (song::Song& s) { s.patterns[(size_t) pattern].colour = i; }); };
                colours.addItem (std::move (item));
            }

            for (auto bars : { 1, 2, 4, 8, 16 })
                lengths.addItem (juce::String (bars) + (bars == 1 ? " takt" : " takter"), true, patterns[(size_t) pattern].lengthBeats == bars * song::beatsPerBar,
                                 [this, bars, pattern] { session.change ([=] (song::Song& s) { song::setLength (s.patterns[(size_t) pattern], bars * song::beatsPerBar); }); });

            const auto add = [&menu] (const juce::String& name, const char* key, std::function<void()> f)
            {
                juce::PopupMenu::Item item (name);
                item.shortcutKeyDescription = key;
                item.action = std::move (f);
                menu.addItem (std::move (item));
            };

            menu.addSeparator();
            add ("Nytt pattern", "Ctrl+F4", [this] { actions::goToEmptyPattern (session, actions::Pattern::nextEmpty); });
            add (theme::utf8 ("Gi nytt navn …"), "F2", [this] { actions::renamePattern (session, this); });
            add ("Klon", "Ctrl+Shift+C", [this] { actions::clonePattern (session); });
            menu.addSubMenu ("Lengde", lengths);
            menu.addSubMenu ("Farge", colours);
            menu.addSeparator();
            add ("Slett", "Ctrl+Shift+Del", [this] { actions::removePattern (session); });
            menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (*this).withMinimumWidth (220).withDeletionCheck (*this));
        }

        void mouseEnter (const juce::MouseEvent&) override      { isOver = true; repaint(); }
        void mouseExit (const juce::MouseEvent&) override       { isOver = false; repaint(); }

    private:
        void songChanged() override             { repaint(); }
        void selectionChanged() override        { repaint(); }

        void move (int step)
        {
            const auto count = (int) session.getSong().patterns.size();
            session.selectPattern ((session.getPattern() + step + count) % count);
        }

        Session& session;
        bool isOver = false;
        KeyButton previous { theme::Icon::left, "Forrige pattern" }, next { theme::Icon::right, "Neste pattern" };
    };
}
