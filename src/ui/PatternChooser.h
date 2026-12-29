// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "Controls.h"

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
            theme::drawWell (g, getLocalBounds().toFloat(), 4.0f);
            g.setColour (theme::tone (pattern.colour).chip);
            g.fillRoundedRectangle (30.0f, (float) getHeight() / 2.0f - 7.0f, 3.0f, 14.0f, 1.0f);
            g.setColour (theme::text);
            g.setFont (theme::font (13.0f, true));
            g.drawText (juce::String::fromUTF8 (pattern.name.c_str()), getLocalBounds().withTrimmedLeft (40).withTrimmedRight (26), juce::Justification::centredLeft);
        }

        void mouseDown (const juce::MouseEvent&) override
        {
            juce::PopupMenu menu;

            for (int i = 0; i < (int) session.getSong().patterns.size(); ++i)
                menu.addItem (juce::String::fromUTF8 (session.getSong().patterns[(size_t) i].name.c_str()), true, i == session.getPattern(),
                              [this, i] { session.selectPattern (i); });

            menu.addSeparator();
            menu.addItem ("Nytt pattern", [this] { addPattern (session); });
            menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (*this).withDeletionCheck (*this));
        }

        static void addPattern (Session& session)
        {
            session.change ([] (song::Song& s)
            {
                const auto number = (int) s.patterns.size() + 1;
                s.patterns.push_back ({ "Pattern " + std::to_string (number), 4.0, {}, number - 1 });
            });
            session.selectPattern ((int) session.getSong().patterns.size() - 1);
        }

    private:
        void songChanged() override             { repaint(); }
        void selectionChanged() override        { repaint(); }

        void move (int step)
        {
            const auto count = (int) session.getSong().patterns.size();
            session.selectPattern ((session.getPattern() + step + count) % count);
        }

        Session& session;
        KeyButton previous { theme::Icon::left, "Forrige pattern" }, next { theme::Icon::right, "Neste pattern" };
    };
}
