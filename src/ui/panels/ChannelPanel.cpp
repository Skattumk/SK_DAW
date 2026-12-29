// SPDX-License-Identifier: AGPL-3.0-only
#include "ui/Panels.h"
#include "ui/PatternChooser.h"

namespace ui
{
namespace
{
    constexpr int rowHeight = 40, nameWidth = 92, knobWidth = 36, insertWidth = 38, footer = 14, top = 20;

    bool isStep (const song::Note& n)
    {
        // Notes on the 1/16 grid at the normal pitch are shown as steps. Everything else belongs in the note view.
        return n.pitch == 60 && std::abs (n.startBeat * 4.0 - std::round (n.startBeat * 4.0)) < 0.001 && n.lengthBeats < 0.26;
    }

    class Rows : public juce::Component,
                 private Session::Listener
    {
    public:
        Rows (Session& s, std::function<void()> open) : session (s), openNotes (std::move (open))
        {
            session.addListener (this);
            songChanged();
        }

        ~Rows() override                { session.removeListener (this); }

        void setShowVelocity (bool v)   { showVelocity = v; repaint(); }

        int getIdealHeight() const      { return top + rowHeight * (int) session.getSong().channels.size() + footer; }

        void resized() override
        {
            // Narrow windows lose the knobs first, so that the steps stay usable.
            showKnobs = getWidth() > 14 * 2 + nameWidth + knobWidth * 2 + insertWidth + getNumSteps() * 13;
            auto area = getLocalBounds().reduced (14, 0);
            area.removeFromLeft (nameWidth);

            for (size_t i = 0; i < pans.size(); ++i)
            {
                pans[i]->setVisible (showKnobs);
                volumes[i]->setVisible (showKnobs);
                pans[i]->setBounds (area.getX(), getRowY ((int) i) + 5, 30, 30);
                volumes[i]->setBounds (area.getX() + knobWidth, getRowY ((int) i) + 5, 30, 30);
            }

            if (showKnobs)
                area.removeFromLeft (knobWidth * 2 + 4);

            area.removeFromRight (insertWidth);
            steps = area;
            const auto groups = juce::jmax (1, getNumSteps() / 4);
            stepWidth = juce::jlimit (8.0f, 34.0f, (float) (steps.getWidth() - (groups - 1) * groupGap) / (float) getNumSteps());
        }

        void paint (juce::Graphics& g) override
        {
            const auto& song = session.getSong();
            const auto clip = g.getClipBounds();

            if (clip.getY() < top)
            {
                g.setColour (theme::textDim);
                g.setFont (theme::font (12.0f));

                if (showKnobs)
                {
                    g.drawText ("Pan", pans[0]->getX() - 5, 0, 40, top, juce::Justification::centred, false);
                    g.drawText ("Vol", volumes[0]->getX() - 5, 0, 40, top, juce::Justification::centred, false);
                }

                for (int i = 0; i < getNumSteps(); i += 4)
                    g.drawText (juce::String (i + 1), getStepBounds (0, i).withY (0).withHeight (top).toNearestInt().expanded (4, 0), juce::Justification::centred, false);

                g.drawText ("Spor", getWidth() - 14 - insertWidth, 0, insertWidth, top, juce::Justification::centredRight, false);
            }

            for (int i = 0; i < (int) song.channels.size(); ++i)
                if (clip.intersects (juce::Rectangle<int> (0, getRowY (i), getWidth(), rowHeight)))
                    drawRow (g, i, song.channels[(size_t) i]);

            for (int i = 0; i < getNumSteps(); ++i)
            {
                g.setColour (i == playingStep ? theme::accent() : juce::Colour (i % 4 == 0 ? 0xff5c5d62 : 0xff3a3b3f));
                g.fillEllipse (juce::Rectangle<float> (4.0f, 4.0f).withCentre ({ getStepBounds (0, i).getCentreX(), (float) getRowY ((int) song.channels.size()) + 6.0f }));
            }
        }

        void mouseDown (const juce::MouseEvent& e) override
        {
            const auto row = getRowAt (e.y);

            if (row < 0)
                return;

            session.selectChannel (row);

            if (e.x < 14 + nameWidth)
            {
                if (e.x < 34)
                    session.change ([row] (song::Song& s) { s.channels[(size_t) row].mute = ! s.channels[(size_t) row].mute; });
                else
                    session.preview (session.getSong().channels[(size_t) row].sound);

                return;
            }

            if (e.x > getWidth() - 14 - insertWidth)
                return chooseInsert (row);

            const auto step = getStepAt (e.x);

            if (step < 0)
                return;

            if (! isStepRow (row))
                return openNotes();

            // The first step decides whether the whole drag adds or removes.
            const auto* note = findStep (row, step);
            session.beginGesture();
            dragRow = row;

            if (showVelocity && note != nullptr && ! e.mods.isPopupMenu())
            {
                velocityStep = step;
                setVelocity (e);
                return;
            }

            adding = note == nullptr && ! e.mods.isPopupMenu();
            setStep (row, step, adding);
        }

        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (dragRow < 0)
                return;

            if (velocityStep >= 0)
                return setVelocity (e);

            if (const auto step = getStepAt (e.x); step >= 0)
                setStep (dragRow, step, adding);
        }

        void mouseUp (const juce::MouseEvent&) override
        {
            if (dragRow >= 0)
                session.endGesture();

            dragRow = velocityStep = -1;
        }

    private:
        static constexpr int groupGap = 6;

        const song::Pattern& getPattern() const     { return session.getSong().patterns[(size_t) session.getPattern()]; }
        int getNumSteps() const                     { return juce::jlimit (4, 64, juce::roundToInt (getPattern().lengthBeats * 4.0)); }
        int getRowY (int row) const                 { return top + row * rowHeight; }

        int getRowAt (int y) const
        {
            const auto row = (y - top) / rowHeight;
            return y >= top && row < (int) session.getSong().channels.size() ? row : -1;
        }

        juce::Rectangle<float> getStepBounds (int row, int step) const
        {
            return { (float) steps.getX() + (float) step * stepWidth + (float) (step / 4 * groupGap), (float) getRowY (row) + 4.0f, stepWidth, 32.0f };
        }

        int getStepAt (int x) const
        {
            for (int i = 0; i < getNumSteps(); ++i)
                if (const auto b = getStepBounds (0, i); x >= b.getX() && x < b.getRight())
                    return i;

            return -1;
        }

        const std::vector<song::Note>* getNotes (int row) const
        {
            const auto it = getPattern().notesByChannel.find (row);
            return it != getPattern().notesByChannel.end() && ! it->second.empty() ? &it->second : nullptr;
        }

        bool isStepRow (int row) const
        {
            const auto* notes = getNotes (row);
            return notes == nullptr || std::all_of (notes->begin(), notes->end(), isStep);
        }

        const song::Note* findStep (int row, int step) const
        {
            if (const auto* notes = getNotes (row))
                for (auto& n : *notes)
                    if (juce::roundToInt (n.startBeat * 4.0) == step)
                        return &n;

            return nullptr;
        }

        void setStep (int row, int step, bool on)
        {
            if ((findStep (row, step) != nullptr) == on)
                return;

            session.change ([=, pattern = session.getPattern()] (song::Song& s)
            {
                auto& notes = s.patterns[(size_t) pattern].notesByChannel[row];

                if (on)
                    notes.push_back ({ step * 0.25, 0.25, 60, 100 });
                else
                    std::erase_if (notes, [step] (auto& n) { return juce::roundToInt (n.startBeat * 4.0) == step; });
            });
        }

        void setVelocity (const juce::MouseEvent& e)
        {
            const auto b = getStepBounds (dragRow, velocityStep);
            const auto level = juce::jlimit (0.0f, 1.0f, (b.getBottom() - (float) e.y) / b.getHeight());
            session.change ([=, this, pattern = session.getPattern()] (song::Song& s)
            {
                for (auto& n : s.patterns[(size_t) pattern].notesByChannel[dragRow])
                    if (juce::roundToInt (n.startBeat * 4.0) == velocityStep)
                        n.velocity = juce::jlimit (1, 127, juce::roundToInt (level * 127.0f));
            });
        }

        void chooseInsert (int row)
        {
            juce::PopupMenu menu;
            const auto& song = session.getSong();

            for (int i = 0; i < (int) song.inserts.size(); ++i)
                menu.addItem (juce::String (i + 1) + "  " + juce::String::fromUTF8 (song.inserts[(size_t) i].name.c_str()), true,
                              song.channels[(size_t) row].insert == i,
                              [this, row, i] { session.change ([row, i] (song::Song& s) { s.channels[(size_t) row].insert = i; }); });

            menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition().withDeletionCheck (*this));
        }

        void drawRow (juce::Graphics& g, int row, const song::Channel& channel)
        {
            const auto y = getRowY (row);
            const bool selected = row == session.getChannel();

            if (selected)
            {
                g.setColour (juce::Colours::white.withAlpha (0.035f));
                g.fillRect (0, y, getWidth(), rowHeight);
            }

            const auto led = juce::Rectangle<float> (6.0f, 6.0f).withCentre ({ 18.0f, (float) y + 20.0f });
            g.setColour (juce::Colour (0xff111214));
            g.fillEllipse (led.expanded (1.5f));
            g.setColour (channel.mute ? theme::ledOff : theme::accent());
            g.fillEllipse (led);

            g.setColour (channel.mute ? theme::textDim : theme::text);
            g.setFont (theme::font (13.0f, true));
            g.drawText (juce::String::fromUTF8 (channel.name.c_str()), 30, y, nameWidth - 18, rowHeight, juce::Justification::centredLeft);

            if (channel.mute)
                g.beginTransparencyLayer (0.5f);

            if (isStepRow (row))
            {
                for (int i = 0; i < getNumSteps(); ++i)
                {
                    const auto* note = findStep (row, i);
                    const auto level = note == nullptr ? 0.0f : showVelocity ? (float) note->velocity / 127.0f : 1.0f;
                    theme::drawStep (g, getStepBounds (row, i), level, i == playingStep && ! channel.mute, i / 4 % 2 == 1);
                }
            }
            else
            {
                drawNotes (g, row);
            }

            const auto well = juce::Rectangle<float> ((float) getWidth() - 14.0f - 22.0f, (float) y + 9.0f, 22.0f, 22.0f);
            theme::drawWell (g, well, 3.0f);
            g.setColour (theme::textSoft);
            g.setFont (theme::font (12.0f));
            g.drawText (juce::String (channel.insert + 1), well, juce::Justification::centred, false);

            if (channel.mute)
                g.endTransparencyLayer();
        }

        /** A small picture of the notes. A click opens the note view. */
        void drawNotes (juce::Graphics& g, int row)
        {
            const auto last = getStepBounds (row, getNumSteps() - 1);
            const auto area = getStepBounds (row, 0).withRight (last.getRight()).reduced (1.0f, 2.0f);
            theme::drawWell (g, area, 3.0f);
            const auto& notes = *getNotes (row);
            int low = 127, high = 0;

            for (auto& n : notes)
                low = juce::jmin (low, n.pitch), high = juce::jmax (high, n.pitch);

            const auto inner = area.reduced (3.0f, 5.0f);
            const auto range = (float) juce::jmax (1, high - low);
            g.setColour (theme::tone (getPattern().colour).ink);

            for (auto& n : notes)
                g.fillRect (inner.getX() + (float) (n.startBeat / getPattern().lengthBeats) * inner.getWidth(),
                            inner.getBottom() - 2.0f - (float) (n.pitch - low) / range * (inner.getHeight() - 2.0f),
                            juce::jmax (2.0f, (float) (n.lengthBeats / getPattern().lengthBeats) * inner.getWidth() - 1.0f), 2.0f);

            if (const auto beat = session.getPositionInPattern(); beat >= 0.0 && session.isPlaying())
            {
                g.setColour (juce::Colours::white);
                g.fillRect (area.getX() + (float) (beat / getPattern().lengthBeats) * area.getWidth(), area.getY(), 1.0f, area.getHeight());
            }
        }

        void songChanged() override
        {
            const auto& channels = session.getSong().channels;

            while (pans.size() < channels.size())
            {
                const auto i = pans.size();
                pans.push_back (std::make_unique<Knob> (session, "Pan", -1.0, 1.0, 0.0, true));
                volumes.push_back (std::make_unique<Knob> (session, "Volum", -60.0, 6.0, 0.0, false));
                volumes[i]->setNormalisableRange (knobVolumeRange());
                pans[i]->textFromValueFunction = describePan;
                volumes[i]->textFromValueFunction = [] (double v) { return theme::describeDb (v) + " dB"; };
                pans[i]->onValueChange = [this, i] { session.change ([this, i] (song::Song& s) { s.channels[i].pan = pans[i]->getValue(); }); };
                volumes[i]->onValueChange = [this, i] { session.change ([this, i] (song::Song& s) { s.channels[i].volumeDb = volumes[i]->getValue(); }); };
                addAndMakeVisible (*pans[i]);
                addAndMakeVisible (*volumes[i]);
            }

            for (size_t i = 0; i < channels.size(); ++i)
            {
                pans[i]->setValue (channels[i].pan, juce::dontSendNotification);
                volumes[i]->setValue (channels[i].volumeDb, juce::dontSendNotification);
                pans[i]->setAlpha (channels[i].mute ? 0.5f : 1.0f);
                volumes[i]->setAlpha (channels[i].mute ? 0.5f : 1.0f);
            }

            resized();
            repaint();
        }

        void selectionChanged() override
        {
            resized();
            repaint();

            // Choosing a pattern can also choose a channel further down.
            if (const auto channel = session.getChannel(); std::exchange (shownChannel, channel) != channel)
                if (auto* view = findParentComponentOfClass<juce::Viewport>())
                {
                    const auto visible = view->getViewArea();
                    const auto y = getRowY (channel);

                    if (y < visible.getY())
                        view->setViewPosition (0, y - top);
                    else if (y + rowHeight > visible.getBottom())
                        view->setViewPosition (0, y + rowHeight - visible.getHeight());
                }
        }

        void playheadMoved() override
        {
            const auto beat = session.isPlaying() ? session.getPositionInPattern() : -1.0;
            const auto step = beat < 0.0 ? -1 : (int) (beat * 4.0) % getNumSteps();

            if (const auto old = std::exchange (playingStep, step); old != step)
                for (auto changed : { old, step })
                    if (changed >= 0)
                        repaint (getStepBounds (0, changed).withBottom ((float) getHeight()).getSmallestIntegerContainer().expanded (3, 0));

            // The line in the small note pictures.
            if (beat >= 0.0)
                for (int i = 0; i < (int) session.getSong().channels.size(); ++i)
                    if (! isStepRow (i))
                        repaint (steps.getX(), getRowY (i), steps.getWidth(), rowHeight);
        }

        Session& session;
        std::function<void()> openNotes;
        std::vector<std::unique_ptr<Knob>> pans, volumes;
        juce::Rectangle<int> steps;
        float stepWidth = 24.0f;
        bool showKnobs = true, showVelocity = false, adding = false;
        int playingStep = -1, dragRow = -1, velocityStep = -1, shownChannel = 0;
    };

    class ChannelPanel : public Panel
    {
    public:
        ChannelPanel (Session& s, std::function<void()> openNotes) : rows (s, std::move (openNotes)), chooser (s)
        {
            view.setViewedComponent (&rows, false);
            view.setScrollBarsShown (true, false);
            addAndMakeVisible (view);

            toolbar.addAndMakeVisible (chooser);
            toolbar.addAndMakeVisible (velocity);
            velocity.icon = theme::Icon::velocity;
            velocity.setTooltip (theme::utf8 ("Vis hvor hardt hvert steg slår. Dra opp eller ned i et steg for å endre det."));
            velocity.onClick = [this]
            {
                velocity.setToggleState (! velocity.getToggleState(), juce::dontSendNotification);
                rows.setShowVelocity (velocity.getToggleState());
            };
        }

        juce::Component* getToolbar() override      { return &toolbar; }

        void resized() override
        {
            view.setBounds (getLocalBounds());
            const auto needsBar = rows.getIdealHeight() > getHeight();
            rows.setSize (getWidth() - (needsBar ? view.getScrollBarThickness() : 0), juce::jmax (getHeight(), rows.getIdealHeight()));
        }

    private:
        struct Toolbar : public juce::Component
        {
            explicit Toolbar (ChannelPanel& p) : owner (p)      { setInterceptsMouseClicks (false, true); }

            void resized() override
            {
                auto r = getLocalBounds().withSizeKeepingCentre (getWidth(), 28);
                owner.chooser.setBounds (r.removeFromLeft (juce::jlimit (0, 180, r.getWidth())));
                owner.velocity.setVisible (r.getWidth() >= owner.velocity.getIdealWidth() + 8);
                owner.velocity.setBounds (r.removeFromRight (owner.velocity.getIdealWidth()));
            }

            ChannelPanel& owner;
        };

        Rows rows;
        juce::Viewport view;
        PatternChooser chooser;
        KeyButton velocity { "Velocity", KeyButton::Style::flat };
        Toolbar toolbar { *this };
    };
}

std::unique_ptr<Panel> createChannelPanel (Session& s, std::function<void()> openNotes)
{
    return std::make_unique<ChannelPanel> (s, std::move (openNotes));
}
}
