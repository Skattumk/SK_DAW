// SPDX-License-Identifier: AGPL-3.0-only
#include "ui/EditTools.h"
#include "ui/HintBar.h"
#include "ui/Panels.h"

#include <bitset>
#include <numeric>

namespace ui
{
namespace
{
    constexpr int keyHeight = 16, keysWidth = 78, blackKeyWidth = 48, rulerHeight = 22, barSize = 12, lowestPitch = 12, highestPitch = 108;

    bool isBlack (int pitch)
    {
        const auto k = pitch % 12;
        return k == 1 || k == 3 || k == 6 || k == 8 || k == 10;
    }

    /** Where a white key lies, in rows above the C of its octave. C to E share 5 rows and F to B share 7, so all white
        keys are nearly the same size and the black ones sit a little off the middle, as on a real piano. */
    std::pair<float, float> getWhiteKeySpan (int pitch)
    {
        static constexpr int number[] { 0, 0, 1, 1, 2, 3, 3, 4, 4, 5, 5, 6 };       // of the white key, from C
        const auto n = number[pitch % 12];
        const auto edge = [] (int i) { return i <= 3 ? (float) i * 5.0f / 3.0f : 5.0f + (float) (i - 3) * 7.0f / 4.0f; };
        return { edge (n), edge (n + 1) };
    }

    /** The notes of the selected channel in the selected pattern. */
    class NotesPanel : public Panel,
                       private Session::Listener,
                       private juce::ScrollBar::Listener
    {
    public:
        NotesPanel (Session& s, std::function<void (juce::PopupMenu)> show) : session (s), showMenu (std::move (show))
        {
            if (showMenu == nullptr)
                showMenu = [this] (juce::PopupMenu menu) { menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition().withDeletionCheck (*this)); };

            for (auto* bar : { &vertical, &horizontal })
            {
                addAndMakeVisible (bar);
                bar->addListener (this);
                bar->setAutoHide (false);
            }

            for (juce::Component* c : { (juce::Component*) &channel, (juce::Component*) &tools, (juce::Component*) &snapButton })
                toolbar.addAndMakeVisible (c);

            channel.hasMenuArrow = true;
            channel.onClick = [this] { showChannelMenu(); };
            setHint (*this, theme::utf8 ("Click to add a note  ·  Right-click to delete  ·  Drag the end to resize  ·  Shift+drag to copy  ·  Ctrl+drag to select  ·  Ctrl+wheel to zoom"));
            session.addListener (this);
            selectionChanged();
        }

        ~NotesPanel() override      { session.removeListener (this); }

        juce::Component* getToolbar() override      { return &toolbar; }

        void resized() override
        {
            const auto grid = getGrid();
            vertical.setBounds (getWidth() - barSize, grid.getY(), barSize, grid.getHeight());
            horizontal.setBounds (grid.getX(), getHeight() - barSize, grid.getWidth(), barSize);

            // The first time, and after a change of channel, the notes should be in view.
            if (needsCentring && getHeight() > rulerHeight)
                centreOnNotes();

            updateScrollBars();
        }

        void paint (juce::Graphics& g) override
        {
            const auto area = getGrid();
            theme::drawWell (g, area.withLeft (0).toFloat(), 0.0f);
            const auto& pattern = getPattern();

            {
                juce::Graphics::ScopedSaveState state (g);
                g.reduceClipRegion (area.withLeft (0));

                for (int pitch = lowestPitch; pitch <= highestPitch; ++pitch)
                {
                    const auto y = pitchToY (pitch);

                    if (y + keyHeight < area.getY() || y > area.getBottom())
                        continue;

                    g.setColour (juce::Colour (isBlack (pitch) ? 0xff0d0e10 : 0xff131416));
                    g.fillRect (area.getX(), y, area.getWidth(), keyHeight);

                    // Below every C, and more faintly below every F, where two white keys meet.
                    if (pitch % 12 == 0 || pitch % 12 == 5)
                    {
                        g.setColour (juce::Colour (pitch % 12 == 0 ? 0xff2c2d30 : 0xff1c1d1f));
                        g.fillRect (area.getX(), y + keyHeight - 1, area.getWidth(), 1);
                    }
                }

                drawGridLines (g, area);

                // What the other channels play, only to see.
                g.setColour (juce::Colours::white.withAlpha (0.09f));

                for (auto& [index, list] : pattern.notesByChannel)
                    if (index != session.getChannel())
                        for (auto& n : list)
                            g.fillRoundedRectangle (getBounds (n), 3.0f);

                const auto& tone = theme::tone (pattern.colour);

                for (int i = 0; i < (int) getNotes().size(); ++i)
                {
                    const auto& n = getNotes()[(size_t) i];
                    const auto b = getBounds (n);

                    if (n.mute)
                    {
                        g.setColour (tone.noteLow.withAlpha (0.35f));
                        g.drawRoundedRectangle (b.reduced (0.5f), 3.0f, 1.0f);

                        if (! isSelected (i))
                            continue;
                    }

                    g.setColour (juce::Colours::black.withAlpha (0.45f));
                    g.fillRoundedRectangle (b.translated (0.0f, 1.5f), 3.0f);
                    const auto strength = 0.55f + 0.45f * (float) n.velocity / 127.0f;
                    g.setGradientFill (juce::ColourGradient::vertical (tone.noteHigh.withMultipliedBrightness (strength), b.getY(),
                                                                       tone.noteLow.withMultipliedBrightness (strength), b.getBottom()));
                    g.fillRoundedRectangle (b, 3.0f);
                    g.setColour (juce::Colours::white.withAlpha (0.35f));
                    g.fillRect (b.getX() + 2.0f, b.getY(), b.getWidth() - 4.0f, 1.0f);

                    if (isSelected (i))
                    {
                        g.setColour (theme::accent());
                        g.drawRoundedRectangle (b.reduced (0.75f), 3.0f, 1.5f);
                    }
                }

                // After the end of the pattern. A note here makes the pattern longer.
                if (const auto end = juce::roundToInt (beatToX (pattern.lengthBeats)); end < area.getRight())
                {
                    g.setColour (juce::Colours::black.withAlpha (0.45f));
                    g.fillRect (area.withLeft (juce::jmax (end, area.getX())));
                    g.setColour (juce::Colour (0xff5a5b61));
                    g.fillRect (end, area.getY(), 1, area.getHeight());
                }

                marquee.draw (g);

                if (const auto beat = session.getPositionInPattern(); beat >= 0.0)
                {
                    g.setColour (juce::Colours::white);
                    g.fillRect (juce::roundToInt (beatToX (beat)), area.getY(), 1, area.getHeight());
                }

                drawPiano (g);
            }

            drawLane (g);

            g.setColour (theme::ruler);
            g.fillRect (0, 0, getWidth(), rulerHeight - 1);
            g.setColour (theme::wellEdge);
            g.fillRect (0, rulerHeight - 1, getWidth(), 1);
            g.setFont (theme::font (12.0f));

            juce::Graphics::ScopedSaveState state (g);
            g.reduceClipRegion (area.getX(), 0, area.getWidth(), rulerHeight);
            const auto every = getBeatWidth() > 34.0 ? 1 : getBeatWidth() * 4.0 > 34.0 ? 4 : 16;

            for (int i = 0; beatToX (i) < area.getRight(); i += every)
            {
                g.setColour (i < pattern.lengthBeats ? theme::textDim : theme::textDim.withAlpha (0.4f));
                g.drawText (every == 1 ? juce::String (i / 4 + 1) + "." + juce::String (i % 4 + 1) : juce::String (i / 4 + 1), juce::roundToInt (beatToX (i)) + 5, 0, 40, rulerHeight - 1,
                            juce::Justification::centredLeft, false);
            }
        }

        void mouseMove (const juce::MouseEvent& e) override
        {
            setLaneHover (e.getPosition());
            const auto i = findNote (e.getPosition());
            setMouseCursor (i < 0 || tools.get() == Tool::remove || tools.get() == Tool::mute ? juce::MouseCursor::NormalCursor
                                  : tools.get() == Tool::slice ? juce::MouseCursor::IBeamCursor
                                  : isOnEnd (i, e.x) ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::DraggingHandCursor);
        }

        void mouseExit (const juce::MouseEvent&) override       { setLaneHover ({ -1, -1 }); }

        void mouseDown (const juce::MouseEvent& e) override
        {
            action = Action::none;
            marquee.isActive = false;
            const auto beat = xToBeat (e.x);

            if (e.mods.isMiddleButtonDown())
            {
                action = Action::pan;
                panStart = { scrollX, scroll };
                return;
            }

            if (getLane().contains (e.getPosition()))
            {
                if (e.x < keysWidth)
                    return showMenu (createLaneMenu());

                action = wheel ? Action::wheel : Action::velocity;
                isResting = e.mods.isPopupMenu();
                session.beginGesture();
                return wheel ? dragWheel (e.getPosition(), e.getPosition()) : dragVelocity (e.getPosition(), e.getPosition());
            }

            if (e.x < keysWidth && getGrid().withLeft (0).contains (e.getPosition()))
            {
                action = Action::play;
                return press (getKeyAt (e.getPosition()));
            }

            // The ruler moves playback, when it is this pattern that plays.
            if (e.y < rulerHeight && e.x >= keysWidth && ! session.isSongMode())
                return session.setPosition (juce::jlimit (0.0, getPattern().lengthBeats, snapButton.round (beat, e.mods)));

            if (! getGrid().contains (e.getPosition()))
                return;

            held = findNote (e.getPosition());

            if (e.mods.isPopupMenu() || (tools.get() == Tool::remove && ! e.mods.isCtrlDown()))
            {
                action = Action::erase;
                session.beginGesture();

                // One of several selected notes takes the others with it.
                if (held >= 0 && isSelected (held))
                    change ([this] (auto& notes) { song::removeNotes (notes, std::exchange (selected, {})); });
                else
                    eraseAt (e.getPosition());

                return;
            }

            if (e.mods.isCtrlDown() || (tools.get() == Tool::select && held < 0))
            {
                action = Action::select;
                marquee = { e.getPosition(), e.getPosition(), false };
                selectedBefore = e.mods.isShiftDown() ? selected : song::Indices();
                return;
            }

            session.beginGesture();

            if (tools.get() == Tool::mute)
            {
                action = Action::mute;
                muteTo = held < 0 || ! getNotes()[(size_t) held].mute;
                return muteAt (e.getPosition());
            }

            if (tools.get() == Tool::slice)
            {
                action = Action::done;

                if (held >= 0)
                    change ([&, this] (auto& notes) { song::sliceNote (notes, held, snapButton.round (beat, e.mods)); selected.clear(); });

                return;
            }

            if (held < 0)
            {
                selected.clear();
                add (snapButton.floor (beat, e.mods), yToPitch (e.y));
                moving = { held };
                action = tools.get() == Tool::paint ? Action::paint : Action::move;
            }
            else
            {
                if (! isSelected (held))
                    selected = tools.get() == Tool::select ? song::Indices { held } : song::Indices();

                moving = selected.empty() ? song::Indices { held } : selected;
                action = isOnEnd (held, e.x) ? Action::resize : Action::move;

                // Shift leaves the originals, and drags copies.
                if (e.mods.isShiftDown() && action == Action::move)
                    leaveCopies();
            }

            original = getNotes();
            lengthBefore = getPattern().lengthBeats;
            grab = beat;
            const auto& n = getNotes()[(size_t) held];
            lastLength = n.lengthBeats;
            lastVelocity = n.velocity;

            if (action != Action::resize)
                press (n.pitch, n.velocity);
        }

        void mouseDrag (const juce::MouseEvent& e) override
        {
            const auto beat = xToBeat (e.x);

            switch (action)
            {
                case Action::play:      return press (getKeyAt (e.getPosition()));
                case Action::erase:     return eraseAt (e.getPosition());
                case Action::mute:      return muteAt (e.getPosition());
                case Action::velocity:  return dragVelocity (lastMouse, e.getPosition());
                case Action::wheel:     return dragWheel (lastMouse, e.getPosition());

                case Action::pan:
                    fit = fit && e.getDistanceFromDragStartX() == 0;
                    scrollX = panStart.x - e.getDistanceFromDragStartX();
                    scroll = panStart.y - e.getDistanceFromDragStartY();
                    return updateScrollBars();

                case Action::select:
                    marquee.end = e.getPosition();
                    marquee.isActive = marquee.isActive || e.getDistanceFromDragStart() > 3;
                    return selectInFrame();

                case Action::paint:
                {
                    if (held < 0 || held >= (int) getNotes().size())
                        return;

                    const auto last = getNotes()[(size_t) held];
                    const auto next = last.startBeat + juce::jmax (last.lengthBeats, snapButton.getStep());

                    if (beat >= next && next + last.lengthBeats <= song::maxPatternBeats)
                    {
                        add (next, yToPitch (e.y));
                        press (getNotes()[(size_t) held].pitch, last.velocity);
                    }

                    return;
                }

                case Action::move:
                case Action::resize:    break;
                case Action::done:
                case Action::none:      return;
            }

            if (held < 0 || held >= (int) original.size())
                return;

            const auto from = original[(size_t) held];
            const auto pitches = yToPitch (e.y) - from.pitch;

            change ([&, this] (auto& notes)
            {
                notes = original;

                if (action == Action::move)
                    return song::moveNotes (notes, moving, snapButton.round (from.startBeat + beat - grab, e.mods) - from.startBeat, pitches);

                const auto end = from.startBeat + from.lengthBeats;
                const auto longer = snapButton.round (end + beat - grab, e.mods) - end;

                for (auto i : moving)
                {
                    auto& n = notes[(size_t) i];
                    n.lengthBeats = juce::jlimit (song::shortestNote, song::maxPatternBeats - n.startBeat, juce::jmax (snapButton.get() > 0.0 && ! e.mods.isAltDown() ? juce::jmin (snapButton.get(), n.lengthBeats) : song::shortestNote,
                                                                                                                      n.lengthBeats + longer));
                }

                lastLength = notes[(size_t) held].lengthBeats;
            }, lengthBefore);

            if (action == Action::move)
                press (getNotes()[(size_t) held].pitch, getNotes()[(size_t) held].velocity);
        }

        void mouseUp (const juce::MouseEvent& e) override
        {
            if (action == Action::select && ! marquee.isActive)
            {
                // A click selects or releases one note.
                if (const auto i = findNote (e.getPosition()); i < 0)
                    selected.clear();
                else if (isSelected (i))
                    std::erase (selected, i);
                else
                    selected.insert (std::upper_bound (selected.begin(), selected.end(), i), i);
            }

            if (action != Action::none && action != Action::play && action != Action::pan && action != Action::select)
                session.endGesture();

            action = Action::none;
            marquee.isActive = false;
            press (-1);
            repaint();
        }

        void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
        {
            if (e.mods.isCtrlDown())
                return zoom (std::pow (1.6, (double) w.deltaY), e.x - getGrid().getX());

            if (const auto i = findNote (e.getPosition()); e.mods.isAltDown() && i >= 0)
            {
                const auto notes = isSelected (i) ? selected : song::Indices { i };
                return change ([&] (auto& list)
                {
                    for (auto k : notes)
                        list[(size_t) k].velocity = juce::jlimit (1, 127, list[(size_t) k].velocity + (w.deltaY > 0.0f ? 5 : -5));
                });
            }

            const bool sideways = e.mods.isShiftDown();
            scrollX -= (sideways ? w.deltaY : w.deltaX) * 320.0;
            scroll -= sideways ? 0.0 : w.deltaY * 220.0;
            updateScrollBars();
        }

        bool handleKey (const juce::KeyPress& k) override
        {
            using juce::KeyPress;
            const auto edit = [this] (auto&& f) { change (f); return true; };

            if (tools.handleKey (k))                            return true;
            if (isKey (k, KeyPress::pageUpKey))                 return zoom (1.25, getGrid().getWidth() / 2.0), true;
            if (isKey (k, KeyPress::pageDownKey))               return zoom (0.8, getGrid().getWidth() / 2.0), true;
            if (isKey (k, '1', shift))                          return zoom (200.0 / getBeatWidth(), getGrid().getWidth() / 2.0), true;
            if (isKey (k, '2', shift))                          return zoom (80.0 / getBeatWidth(), getGrid().getWidth() / 2.0), true;
            if (isKey (k, '3', shift))                          return zoom (30.0 / getBeatWidth(), getGrid().getWidth() / 2.0), true;
            if (isKey (k, '4', shift) || isKey (k, '5', shift)) return fitPattern(), true;
            if (isKey (k, 'v', ctrl))                           return paste(), true;

            if (isKey (k, 'a', ctrl))
            {
                selected = getAll();
                return repaint(), true;
            }

            // Without a selection the ones that make sense work on every note.
            const auto notes = selected.empty() ? getAll() : selected;
            const auto step = snapButton.getStep();

            if (notes.empty())
                return false;

            if (isKey (k, 'q', shift) || isKey (k, 'q', ctrl))  return edit ([&] (auto& list) { song::quantiseNotes (list, notes, step); });
            if (isKey (k, KeyPress::upKey, ctrl))               return edit ([&] (auto& list) { song::moveNotes (list, notes, 0.0, 12); });
            if (isKey (k, KeyPress::downKey, ctrl))             return edit ([&] (auto& list) { song::moveNotes (list, notes, 0.0, -12); });
            if (isKey (k, KeyPress::upKey, shift))              return edit ([&] (auto& list) { song::moveNotes (list, notes, 0.0, 1); });
            if (isKey (k, KeyPress::downKey, shift))            return edit ([&] (auto& list) { song::moveNotes (list, notes, 0.0, -1); });
            if (isKey (k, KeyPress::leftKey, shift))            return edit ([&] (auto& list) { song::moveNotes (list, notes, -step, 0); });
            if (isKey (k, KeyPress::rightKey, shift))           return edit ([&] (auto& list) { song::moveNotes (list, notes, step, 0); });
            if (isKey (k, 'b', ctrl))                           return clipboard = song::copyNotes (getNotes(), notes), paste(), true;

            if (selected.empty())
                return false;

            if (isKey (k, 'd', ctrl))                           return selected.clear(), repaint(), true;
            if (isKey (k, 'c', ctrl))                           return clipboard = song::copyNotes (getNotes(), selected), true;
            if (isKey (k, KeyPress::deleteKey))                 return edit ([this] (auto& list) { song::removeNotes (list, std::exchange (selected, {})); });
            if (isKey (k, 'g', ctrl))                           return edit ([this] (auto& list) { selected = song::glueNotes (list, selected); });
            if (isKey (k, 'm', alt) || isKey (k, 'm', alt | shift))
                return edit ([&] (auto& list) { for (auto i : selected) list[(size_t) i].mute = ! k.getModifiers().isShiftDown(); });
            if (isKey (k, KeyPress::leftKey, alt))              return edit ([&] (auto& list) { song::moveNotes (list, selected, -1.0 / 32.0, 0); });
            if (isKey (k, KeyPress::rightKey, alt))             return edit ([&] (auto& list) { song::moveNotes (list, selected, 1.0 / 32.0, 0); });

            if (isKey (k, 'x', ctrl))
            {
                clipboard = song::copyNotes (getNotes(), selected);
                return edit ([this] (auto& list) { song::removeNotes (list, std::exchange (selected, {})); });
            }

            return false;
        }

    private:
        enum class Action { none, move, resize, erase, play, select, mute, velocity, wheel, paint, pan, done };

        /** Sounds a key until the next one, or until -1. */
        void press (int pitch, int velocity = 100)
        {
            if (std::exchange (pressedKey, pitch) == pitch)
                return;

            if (pitch < 0)
                session.stopNote();
            else
                session.playNote (session.getChannel(), pitch, velocity);

            repaint (0, rulerHeight, keysWidth, getHeight());
        }

        bool isLit (int pitch) const        { return pitch == pressedKey || sounding[(size_t) pitch]; }

        juce::Rectangle<float> getWhiteKey (int pitch) const
        {
            const auto [low, high] = getWhiteKeySpan (pitch);
            const auto octaveBottom = (float) (pitchToY (pitch - pitch % 12) + keyHeight);
            return { 0.0f, octaveBottom - high * (float) keyHeight, (float) keysWidth - 1.0f, (high - low) * (float) keyHeight };
        }

        juce::Rectangle<float> getBlackKey (int pitch) const
        {
            return { 0.0f, (float) pitchToY (pitch) + 0.5f, (float) blackKeyWidth, (float) keyHeight - 1.0f };
        }

        int getKeyAt (juce::Point<int> at) const
        {
            const auto row = yToPitch (at.y);

            if (isBlack (row) && at.x < blackKeyWidth)
                return row;

            // In front of the black keys only the white ones can be reached.
            for (auto pitch : { row, row - 1, row + 1 })
                if (pitch >= lowestPitch && pitch <= highestPitch && ! isBlack (pitch))
                    if (const auto key = getWhiteKey (pitch); (float) at.y >= key.getY() && (float) at.y < key.getBottom())
                        return pitch;

            return isBlack (row) ? row - 1 : row;
        }

        void drawPiano (juce::Graphics& g) const
        {
            const auto isVisible = [this] (juce::Rectangle<float> key) { return key.getBottom() > (float) rulerHeight - 4.0f && key.getY() < (float) getHeight() + 4.0f; };

            g.setColour (juce::Colour (0xff08090a));
            g.fillRect (0, rulerHeight, keysWidth, getHeight());

            const auto shape = [] (juce::Rectangle<float> r, float radius)
            {
                // Only the front of a key is rounded. The back goes in under the edge.
                juce::Path p;
                p.addRoundedRectangle (r.getX(), r.getY(), r.getWidth(), r.getHeight(), radius, radius, false, true, false, true);
                return p;
            };

            for (int pitch = lowestPitch; pitch <= highestPitch; ++pitch)
            {
                const auto key = getWhiteKey (pitch);

                if (isBlack (pitch) || ! isVisible (key))
                    continue;

                const bool lit = isLit (pitch);
                const auto r = key.withTrimmedBottom (1.0f);
                const auto top = lit ? theme::accent().interpolatedWith (juce::Colours::white, 0.18f) : juce::Colour (0xffe4e1d9);
                const auto low = lit ? theme::accent().interpolatedWith (juce::Colours::black, 0.10f) : juce::Colour (0xffc9c5bb);

                // The lip at the front, then the top of the key. A key that is held down shows less of its lip.
                g.setColour (low.darker (0.45f));
                g.fillPath (shape (r, 3.0f));
                g.setGradientFill (juce::ColourGradient::vertical (top, r.getY(), low, r.getBottom()));
                g.fillPath (shape (r.withTrimmedRight (lit ? 1.0f : 3.0f), 2.5f));

                // The back lies in the shadow of the panel edge.
                g.setGradientFill (juce::ColourGradient::horizontal (juce::Colours::black.withAlpha (0.30f), 0.0f, juce::Colours::transparentBlack, 12.0f));
                g.fillRect (r.withWidth (12.0f));

                if (pitch % 12 == 0)
                {
                    g.setColour (lit ? theme::accentInk() : juce::Colour (0xff55534d));
                    g.setFont (theme::font (11.0f, true));
                    g.drawText ("C" + juce::String (pitch / 12), r.withTrimmedRight (8.0f), juce::Justification::centredRight, false);
                }
            }

            for (int pitch = lowestPitch; pitch <= highestPitch; ++pitch)
            {
                const auto key = getBlackKey (pitch);

                if (! isBlack (pitch) || ! isVisible (key))
                    continue;

                const bool lit = isLit (pitch);
                g.setColour (juce::Colours::black.withAlpha (0.28f));
                g.fillPath (shape (key.translated (0.0f, 2.5f).withWidth (key.getWidth() + 1.5f), 3.0f));
                g.setColour (lit ? theme::accent().darker (0.6f) : juce::Colour (0xff0c0d0e));
                g.fillPath (shape (key, 2.5f));

                // The top is narrower than the foot, which gives the sloping front.
                const auto face = key.withTrimmedRight (lit ? 3.0f : 5.0f).withTrimmedBottom (2.5f).withTrimmedTop (1.0f);
                g.setGradientFill (juce::ColourGradient::vertical (lit ? theme::accent() : juce::Colour (0xff3d3e42), face.getY(),
                                                                   lit ? theme::accent().darker (0.25f) : juce::Colour (0xff212225), face.getBottom()));
                g.fillPath (shape (face, 2.0f));
                g.setColour (juce::Colours::white.withAlpha (0.16f));
                g.fillRect (face.withHeight (1.0f).withTrimmedRight (2.0f));
            }

            // The panel edge above the back of the keys, and the gap before the notes.
            g.setColour (juce::Colours::black.withAlpha (0.5f));
            g.fillRect (keysWidth - 1, rulerHeight, 1, getHeight());
        }

        int getLaneHeight() const               { return getHeight() > 260 ? 64 : 0; }

        juce::Rectangle<int> getGrid() const
        {
            return getLocalBounds().withTrimmedLeft (keysWidth).withTrimmedRight (barSize).withTrimmedTop (rulerHeight).withTrimmedBottom (barSize + getLaneHeight());
        }

        juce::Rectangle<int> getLane() const
        {
            const auto grid = getGrid();
            return { 0, grid.getBottom(), grid.getRight(), getLaneHeight() };
        }
        const song::Pattern& getPattern() const     { return session.getSong().patterns[(size_t) session.getPattern()]; }

        const std::vector<song::Note>& getNotes() const
        {
            static const std::vector<song::Note> none;
            const auto it = getPattern().notesByChannel.find (session.getChannel());
            return it != getPattern().notesByChannel.end() ? it->second : none;
        }

        /** Until the user zooms, the whole pattern fits in the window. */
        double getBeatWidth() const                 { return fit ? juce::jmax (1, getGrid().getWidth() - 2) / getPattern().lengthBeats : beatWidth; }
        double beatToX (double beat) const          { return getGrid().getX() + beat * getBeatWidth() - scrollX; }
        double xToBeat (int x) const                { return juce::jmax (0.0, (x - getGrid().getX() + scrollX) / getBeatWidth()); }
        int pitchToY (int pitch) const              { return rulerHeight + (highestPitch - pitch) * keyHeight - (int) scroll; }
        int yToPitch (int y) const                  { return juce::jlimit (lowestPitch, highestPitch, highestPitch - juce::roundToInt (std::floor ((y - rulerHeight + scroll) / keyHeight))); }

        using juce::Component::getBounds;

        juce::Rectangle<float> getBounds (const song::Note& n) const
        {
            return { (float) beatToX (n.startBeat) + 1.0f, (float) pitchToY (n.pitch) + 1.0f,
                     juce::jmax (4.0f, (float) (n.lengthBeats * getBeatWidth()) - 1.0f), (float) keyHeight - 2.0f };
        }

        int findNote (juce::Point<int> at) const
        {
            if (! getGrid().contains (at))
                return -1;

            for (int i = (int) getNotes().size(); --i >= 0;)
                if (getBounds (getNotes()[(size_t) i]).expanded (0.0f, 1.0f).contains (at.toFloat()))
                    return i;

            return -1;
        }

        bool isOnEnd (int note, int x) const
        {
            const auto b = getBounds (getNotes()[(size_t) note]);
            return b.getWidth() > 12.0f && (float) x > b.getRight() - 6.0f;
        }

        /** Notes past the end make the pattern longer. While dragging it starts from the length it had, so that it can get shorter again. */
        void change (const std::function<void (std::vector<song::Note>&)>& f, double lengthFrom = 0.0)
        {
            const juce::ScopedValueSetter<bool> own (ownChange, true);
            session.change ([&, this] (song::Song& s)
            {
                auto& p = s.patterns[(size_t) session.getPattern()];
                f (p.notesByChannel[session.getChannel()]);

                if (p.notesByChannel[session.getChannel()].empty())
                    p.notesByChannel.erase (session.getChannel());

                if (lengthFrom > 0.0)
                    p.lengthBeats = lengthFrom;

                song::growToFit (p);
            });
        }

        void eraseAt (juce::Point<int> at)
        {
            if (const auto i = findNote (at); i >= 0)
                change ([i, this] (auto& notes) { notes.erase (notes.begin() + i); selected.clear(); });
        }

        song::Indices getAll() const
        {
            song::Indices all (getNotes().size());
            std::iota (all.begin(), all.end(), 0);
            return all;
        }

        bool isSelected (int note) const        { return std::binary_search (selected.begin(), selected.end(), note); }

        void add (double beat, int pitch)
        {
            const song::Note n { juce::jmin (beat, song::maxPatternBeats - lastLength), lastLength, pitch, lastVelocity };
            change ([&] (auto& notes) { notes.push_back (n); });
            held = (int) getNotes().size() - 1;
        }

        void leaveCopies()
        {
            const auto copies = song::copyNotes (getNotes(), moving);
            const auto first = (int) getNotes().size();
            const auto heldAt = (int) (std::find (moving.begin(), moving.end(), held) - moving.begin());
            change ([&] (auto& notes) { notes.insert (notes.end(), copies.begin(), copies.end()); });
            std::iota (moving.begin(), moving.end(), first);
            held = first + heldAt;

            if (! selected.empty())
                selected = moving;
        }

        void muteAt (juce::Point<int> at)
        {
            if (const auto i = findNote (at); i >= 0 && getNotes()[(size_t) i].mute != muteTo)
                change ([&, this] (auto& notes)
                {
                    for (auto k : isSelected (i) ? selected : song::Indices { i })
                        notes[(size_t) k].mute = muteTo;
                });
        }

        void selectInFrame()
        {
            selected = selectedBefore;

            if (marquee.isActive)
                for (int i = 0; i < (int) getNotes().size(); ++i)
                    if (! isSelected (i) && getBounds (getNotes()[(size_t) i]).getSmallestIntegerContainer().intersects (marquee.get()))
                        selected.insert (std::upper_bound (selected.begin(), selected.end(), i), i);

            repaint();
        }

        void paste()
        {
            if (! clipboard.empty())
                change ([this] (auto& notes) { selected = song::pasteNotes (notes, clipboard); });
        }

        //==============================================================================
        /** Sets the notes that the mouse passed between two positions. Selected notes come first if there are any. */
        void dragVelocity (juce::Point<int> from, juce::Point<int> to)
        {
            lastMouse = to;
            const auto lane = getLane().reduced (0, 6);
            const auto left = juce::jmin (from.x, to.x) - 4, right = juce::jmax (from.x, to.x) + 4;

            change ([&, this] (auto& notes)
            {
                for (int i = 0; i < (int) notes.size(); ++i)
                {
                    const auto x = juce::roundToInt (beatToX (notes[(size_t) i].startBeat));

                    if (x < left || x > right || (! selected.empty() && ! isSelected (i)))
                        continue;

                    // In a fast drag each note gets the height the mouse had above it.
                    const auto t = from.x == to.x ? 1.0 : juce::jlimit (0.0, 1.0, (double) (x - from.x) / (to.x - from.x));
                    const auto y = from.y + t * (to.y - from.y);
                    notes[(size_t) i].velocity = juce::jlimit (1, 127, juce::roundToInt ((lane.getBottom() - y) / lane.getHeight() * 127.0));
                    lastVelocity = notes[(size_t) i].velocity;
                }
            });
        }

        //==============================================================================
        const std::vector<song::WheelMove>& getMoves (song::Wheel w) const
        {
            static const std::vector<song::WheelMove> none;
            const auto it = getPattern().wheels.find ({ session.getChannel(), w });
            return it != getPattern().wheels.end() ? it->second : none;
        }

        static juce::String getName (song::Wheel w)     { return w == song::Wheel::bend ? "Pitch bend" : "Mod wheel"; }

        /** The middle of the lane is at rest for the bend, and the bottom for the modulation. */
        float wheelToY (double value) const
        {
            const auto lane = getLane().reduced (0, 6).toFloat();
            return *wheel == song::Wheel::bend ? lane.getCentreY() - (float) value * lane.getHeight() / 2.0f : lane.getBottom() - (float) value * lane.getHeight();
        }

        double yToWheel (int y) const
        {
            const auto lane = getLane().reduced (0, 6).toFloat();
            const auto low = *wheel == song::Wheel::bend ? -1.0 : 0.0;
            const auto value = low + (1.0 - low) * (lane.getBottom() - (float) y) / lane.getHeight();

            // Rest is easy to hit.
            return std::abs ((float) y - wheelToY (0.0)) < 3.0f ? 0.0 : juce::jlimit (low, 1.0, value);
        }

        /** The left button draws, and the right one puts the wheel at rest. */
        void dragWheel (juce::Point<int> from, juce::Point<int> to)
        {
            lastMouse = to;
            const auto toMove = [this] (juce::Point<int> p) { return song::WheelMove { xToBeat (p.x), isResting ? 0.0 : yToWheel (p.y) }; };

            // Outside the pattern there is nothing to draw on, and it should not get longer from this.
            if (juce::jmin (xToBeat (from.x), xToBeat (to.x)) < getPattern().lengthBeats)
            {
                const juce::ScopedValueSetter<bool> own (ownChange, true);
                session.change ([&, this] (song::Song& s) { song::drawWheel (s.patterns[(size_t) session.getPattern()], session.getChannel(), *wheel, toMove (from), toMove (to)); });
            }

            setLaneHover (to);
        }

        juce::PopupMenu createLaneMenu()
        {
            juce::PopupMenu menu;
            const auto choose = [this] (std::optional<song::Wheel> w) { return [safe = SafePointer<NotesPanel> (this), w] { if (safe != nullptr) { safe->wheel = safe->chosenWheel = w; safe->repaint(); } }; };
            menu.addItem ("Velocity", true, ! wheel, choose ({}));

            for (auto w : { song::Wheel::bend, song::Wheel::modulation })
                menu.addItem (getName (w) + (getMoves (w).empty() ? "" : theme::utf8 (" •")), true, wheel == w, choose (w));

            menu.addSeparator();

            for (auto w : { song::Wheel::bend, song::Wheel::modulation })
                menu.addItem ("Clear " + getName (w).toLowerCase(), ! getMoves (w).empty(), false, [safe = SafePointer<NotesPanel> (this), w]
                {
                    if (safe != nullptr)
                        safe->session.change ([&] (song::Song& s) { s.patterns[(size_t) safe->session.getPattern()].wheels.erase ({ safe->session.getChannel(), w }); });
                });

            return menu;
        }

        /** What the wheel is at the mouse, under the name of the lane. */
        void setLaneHover (juce::Point<int> at)
        {
            const auto lane = getLane();
            juce::String text;

            if (wheel && at.x >= keysWidth && lane.contains (at))
            {
                const auto value = song::getWheel (getMoves (*wheel), xToBeat (at.x));
                text = juce::String (juce::roundToInt (value * 100.0)).replace ("-", theme::utf8 ("−")) + "%";
            }

            if (std::exchange (hoverText, text) != text)
                repaint (lane.withWidth (keysWidth));
        }

        void drawWheelCurve (juce::Graphics& g, juce::Rectangle<int> lane)
        {
            const auto& moves = getMoves (*wheel);
            const auto& tone = theme::tone (getPattern().colour);
            const auto rest = wheelToY (0.0), end = (float) beatToX (getPattern().lengthBeats);
            g.setColour (juce::Colours::white.withAlpha (0.14f));
            g.fillRect ((float) lane.getX(), std::floor (rest), (float) lane.getWidth(), 1.0f);

            // Only what is in view, from the move before it
            const auto left = xToBeat (lane.getX()), right = xToBeat (lane.getRight());
            auto it = std::upper_bound (moves.begin(), moves.end(), left, [] (double b, auto& m) { return b < m.beat; });
            juce::Path line;
            auto y = wheelToY (it != moves.begin() ? std::prev (it)->value : 0.0);
            line.startNewSubPath ((float) beatToX (left), y);

            for (; it != moves.end() && it->beat <= right; ++it)
            {
                const auto x = juce::jmin (end, (float) beatToX (it->beat));
                line.lineTo (x, y);
                y = wheelToY (it->value);
                line.lineTo (x, y);
            }

            const auto last = juce::jmin (end, (float) beatToX (right));
            line.lineTo (last, y);

            auto filled = line;
            filled.lineTo (last, rest);
            filled.lineTo ((float) beatToX (left), rest);
            filled.closeSubPath();
            g.setColour (tone.noteHigh.withAlpha (0.28f));
            g.fillPath (filled);
            g.setColour (tone.noteHigh);
            g.strokePath (line, juce::PathStrokeType (1.5f));
        }

        void drawLane (juce::Graphics& g)
        {
            const auto lane = getLane();

            if (lane.isEmpty())
                return;

            juce::Graphics::ScopedSaveState state (g);
            g.reduceClipRegion (lane);
            g.setColour (theme::wellFill);
            g.fillRect (lane);
            g.setColour (theme::satinBottom);
            g.fillRect (lane.withWidth (keysWidth));
            auto label = lane.withWidth (keysWidth - 4).withTrimmedLeft (6);
            g.setColour (theme::textSoft);
            g.setFont (theme::font (12.0f));
            g.drawText (wheel ? getName (*wheel) : "Velocity", label.withHeight (24), juce::Justification::centredLeft, false);
            theme::drawIcon (g, theme::Icon::down, label.withHeight (24).removeFromRight (10).toFloat(), theme::textDim);
            g.setColour (theme::textDim);
            g.drawText (hoverText, label.withTrimmedTop (22).withHeight (18), juce::Justification::centredLeft, false);

            // Another lane has something too.
            if (const auto isThere = [this] (song::Wheel w) { return wheel != w && ! getMoves (w).empty(); }; isThere (song::Wheel::bend) || isThere (song::Wheel::modulation))
            {
                g.setColour (theme::accent());
                g.fillEllipse (juce::Rectangle<int> (label.getX(), lane.getBottom() - 14, 5, 5).toFloat());
            }

            g.reduceClipRegion (lane.withLeft (keysWidth));
            drawGridLines (g, lane.withLeft (keysWidth));

            if (wheel)
            {
                drawWheelCurve (g, lane.withLeft (keysWidth));

                if (const auto& c = session.getSong().channels[(size_t) session.getChannel()]; ! c.instrument && ! Session::isSynth (c.sound))
                {
                    g.setColour (theme::textDim);
                    g.drawText (theme::utf8 ("This channel plays an audio file, which does not respond to the wheels"), lane.withLeft (keysWidth + 8).withHeight (24), juce::Justification::centredLeft, true);
                }

                g.setColour (theme::wellEdge);
                return g.fillRect (lane.withHeight (1));
            }

            const auto area = lane.reduced (0, 6);
            const auto& tone = theme::tone (getPattern().colour);

            for (int i = 0; i < (int) getNotes().size(); ++i)
            {
                const auto& n = getNotes()[(size_t) i];
                const auto x = (float) juce::roundToInt (beatToX (n.startBeat)) + 1.0f;
                const auto y = (float) area.getBottom() - (float) area.getHeight() * (float) n.velocity / 127.0f;
                g.setColour (isSelected (i) ? theme::accent() : tone.noteHigh.withAlpha (n.mute ? 0.4f : 1.0f));
                g.fillRect (x, y, 2.0f, (float) lane.getBottom() - y);
                g.fillEllipse (x - 2.0f, y - 3.0f, 6.0f, 6.0f);
            }

            g.setColour (theme::wellEdge);
            g.fillRect (lane.withHeight (1));
        }

        void drawGridLines (juce::Graphics& g, juce::Rectangle<int> area) const
        {
            const auto step = getBeatWidth() > 24.0 ? 1 : getBeatWidth() > 7.0 ? 4 : 16;

            for (int i = (int) (xToBeat (area.getX()) * 4.0) / step * step; beatToX (i * 0.25) < area.getRight(); i += step)
            {
                g.setColour (juce::Colour (i % 16 == 0 ? 0xff46474c : i % 4 == 0 ? 0xff2c2d30 : 0xff1c1d1f));
                g.fillRect (juce::roundToInt (beatToX (i * 0.25)), area.getY(), 1, area.getHeight());
            }
        }

        //==============================================================================
        void zoom (double factor, double around)
        {
            const auto beat = (around + scrollX) / getBeatWidth();
            beatWidth = juce::jlimit (4.0, 600.0, getBeatWidth() * factor);
            fit = false;
            scrollX = beat * beatWidth - around;
            updateScrollBars();
        }

        void fitPattern()
        {
            fit = true;
            scrollX = 0.0;
            updateScrollBars();
        }

        void centreOnNotes()
        {
            int low = 127, high = 0;

            for (auto& n : getNotes())
                low = juce::jmin (low, n.pitch), high = juce::jmax (high, n.pitch);

            const auto middle = high == 0 ? 60 : (low + high) / 2;
            scroll = (highestPitch - middle) * keyHeight - getGrid().getHeight() / 2;
            needsCentring = false;
        }

        void updateScrollBars()
        {
            const auto tall = (double) (highestPitch - lowestPitch + 1) * keyHeight, view = (double) juce::jmax (1, getGrid().getHeight());
            scroll = juce::jlimit (0.0, juce::jmax (0.0, tall - view), scroll);
            vertical.setRangeLimits (0.0, tall, juce::dontSendNotification);
            vertical.setCurrentRange (scroll, view, juce::dontSendNotification);

            // With some room after the end to draw in.
            const auto across = (double) juce::jmax (1, getGrid().getWidth());
            const auto wide = fit ? across : (getPattern().lengthBeats + 16.0) * getBeatWidth();
            scrollX = juce::jlimit (0.0, juce::jmax (0.0, wide - across), scrollX);
            horizontal.setRangeLimits (0.0, juce::jmax (wide, across), juce::dontSendNotification);
            horizontal.setCurrentRange (scrollX, across, juce::dontSendNotification);
            repaint();
        }

        void scrollBarMoved (juce::ScrollBar* bar, double start) override
        {
            (bar == &vertical ? scroll : scrollX) = start;
            repaint();
        }

        void showChannelMenu()
        {
            juce::PopupMenu menu;
            const auto& channels = session.getSong().channels;

            for (int i = 0; i < (int) channels.size(); ++i)
                menu.addItem (juce::String::fromUTF8 (channels[(size_t) i].name.c_str()), true, i == session.getChannel(), [this, i] { session.selectChannel (i); });

            menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (channel).withDeletionCheck (*this));
        }

        /** Another song comes. What is being dragged is not in it. */
        void engineWillStop() override
        {
            action = Action::none;
            marquee.isActive = false;
        }

        void songChanged() override
        {
            // Someone else changed the notes, for example with undo, so the numbers of the selected ones mean nothing.
            if (! ownChange && knownNotes != getNotes())
                selected.clear();

            knownNotes = getNotes();
            updateScrollBars();
            update();
        }

        void selectionChanged() override
        {
            if (const std::pair now { session.getPattern(), session.getChannel() }; std::exchange (shown, now) != now)
            {
                needsCentring = true;
                selected.clear();
                knownNotes = getNotes();
                fitPattern();
                resized();

                // Without any notes, a wheel would be easy to miss.
                wheel = chosenWheel;

                if (! wheel && getNotes().empty())
                    for (auto w : { song::Wheel::modulation, song::Wheel::bend })
                        if (! getMoves (w).empty())
                            wheel = w;
            }

            update();
        }

        void update()
        {
            channel.setButtonText (juce::String::fromUTF8 (session.getSong().channels[(size_t) session.getChannel()].name.c_str()));
            toolbar.resized();
            repaint();
        }

        void playheadMoved() override
        {
            if (! isShowing())
                return;

            const auto beat = session.getPositionInPattern();

            // Keys light up while their notes play, or are played on a keyboard.
            auto now = session.getLiveInput().getHeldNotes();

            if (session.isPlaying() && beat >= 0.0)
                for (auto& n : getNotes())
                    if (beat >= n.startBeat && beat < n.startBeat + n.lengthBeats)
                        now.set ((size_t) juce::jlimit (0, 127, n.pitch));

            if (std::exchange (sounding, now) != now)
                repaint (0, rulerHeight, keysWidth, getHeight());

            const auto x = beat < 0.0 ? -10 : juce::roundToInt (beatToX (beat));

            if (const auto old = std::exchange (playheadX, x); old != x)
                for (auto changed : { old, x })
                    repaint (changed - 1, rulerHeight, 3, getHeight());
        }

        struct Toolbar : public juce::Component
        {
            explicit Toolbar (NotesPanel& p) : owner (p)        { setInterceptsMouseClicks (false, true); }

            void resized() override
            {
                auto r = getLocalBounds().withSizeKeepingCentre (getWidth(), 28);
                owner.channel.setBounds (r.removeFromLeft (juce::jmin (r.getWidth(), owner.channel.getIdealWidth())));
                const auto snapWidth = owner.snapButton.getIdealWidth(), toolsWidth = owner.tools.getIdealWidth();
                owner.snapButton.setVisible (r.getWidth() > snapWidth + 8);
                owner.snapButton.setBounds (r.removeFromRight (snapWidth));
                owner.tools.setVisible (r.getWidth() > toolsWidth + 16);
                owner.tools.setBounds (r.withTrimmedLeft (10).withWidth (toolsWidth));
            }

            NotesPanel& owner;
        };

        Session& session;
        std::function<void (juce::PopupMenu)> showMenu;
        juce::ScrollBar vertical { true }, horizontal { false };
        KeyButton channel { juce::String(), KeyButton::Style::flat };
        ToolButtons tools { Tool::draw, Tool::paint, Tool::remove, Tool::mute, Tool::slice, Tool::select };
        SnapButton snapButton { 0.25 };
        Toolbar toolbar { *this };
        Action action = Action::none;
        int held = -1, playheadX = -10, pressedKey = -1;
        std::bitset<128> sounding;
        double scroll = 0.0, scrollX = 0.0, beatWidth = 80.0, grab = 0.0, lastLength = 1.0, lengthBefore = 4.0;
        int lastVelocity = 100;
        std::optional<song::Wheel> wheel, chosenWheel;  ///< what the lane under the notes shows, and what the user wants there. Empty: the velocities.
        juce::String hoverText;
        bool fit = true, muteTo = true, ownChange = false, isResting = false;
        Marquee marquee;
        song::Indices selected, selectedBefore, moving;
        std::vector<song::Note> original, clipboard, knownNotes;
        juce::Point<double> panStart;
        juce::Point<int> lastMouse;
        bool needsCentring = true;
        std::pair<int, int> shown { -1, -1 };
    };
}

std::unique_ptr<Panel> createNotesPanel (Session& s, std::function<void (juce::PopupMenu)> showMenu)     { return std::make_unique<NotesPanel> (s, std::move (showMenu)); }
}
