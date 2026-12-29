// SPDX-License-Identifier: AGPL-3.0-only
#include "ui/Panels.h"

#include <bitset>

namespace ui
{
namespace
{
    constexpr int keyHeight = 16, keysWidth = 78, blackKeyWidth = 48, rulerHeight = 22, lowestPitch = 12, highestPitch = 108;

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
        explicit NotesPanel (Session& s) : session (s)
        {
            addAndMakeVisible (vertical);
            vertical.addListener (this);
            vertical.setAutoHide (false);
            toolbar.addAndMakeVisible (channel);
            channel.hasMenuArrow = true;
            channel.onClick = [this] { showChannelMenu(); };
            session.addListener (this);
            selectionChanged();
        }

        ~NotesPanel() override      { session.removeListener (this); }

        juce::Component* getToolbar() override      { return &toolbar; }

        void resized() override
        {
            vertical.setBounds (getLocalBounds().removeFromRight (12).withTrimmedTop (rulerHeight));

            // The first time, and after a change of channel, the notes should be in view.
            if (needsCentring && getHeight() > rulerHeight)
                centreOnNotes();

            updateScrollBar();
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

                const auto steps = juce::roundToInt (pattern.lengthBeats * 4.0);

                for (int i = 0; i <= steps; ++i)
                {
                    g.setColour (juce::Colour (i % 16 == 0 ? 0xff3a3b3f : i % 4 == 0 ? 0xff2a2b2e : 0xff1a1b1d));
                    g.fillRect (juce::roundToInt (beatToX (i * 0.25)), area.getY(), 1, area.getHeight());
                }

                // What the other channels play, only to see.
                g.setColour (juce::Colours::white.withAlpha (0.09f));

                for (auto& [index, list] : pattern.notesByChannel)
                    if (index != session.getChannel())
                        for (auto& n : list)
                            g.fillRoundedRectangle (getBounds (n), 3.0f);

                const auto& tone = theme::tone (pattern.colour);

                for (auto& n : getNotes())
                {
                    const auto b = getBounds (n);
                    g.setColour (juce::Colours::black.withAlpha (0.45f));
                    g.fillRoundedRectangle (b.translated (0.0f, 1.5f), 3.0f);
                    const auto strength = 0.55f + 0.45f * (float) n.velocity / 127.0f;
                    g.setGradientFill (juce::ColourGradient::vertical (tone.noteHigh.withMultipliedBrightness (strength), b.getY(),
                                                                       tone.noteLow.withMultipliedBrightness (strength), b.getBottom()));
                    g.fillRoundedRectangle (b, 3.0f);
                    g.setColour (juce::Colours::white.withAlpha (0.35f));
                    g.fillRect (b.getX() + 2.0f, b.getY(), b.getWidth() - 4.0f, 1.0f);
                }

                if (const auto beat = session.getPositionInPattern(); beat >= 0.0)
                {
                    g.setColour (juce::Colours::white);
                    g.fillRect (juce::roundToInt (beatToX (beat)), area.getY(), 1, area.getHeight());
                }

                drawPiano (g);
            }

            g.setColour (theme::ruler);
            g.fillRect (0, 0, getWidth(), rulerHeight - 1);
            g.setColour (theme::wellEdge);
            g.fillRect (0, rulerHeight - 1, getWidth(), 1);
            g.setFont (theme::font (12.0f));

            for (int i = 0; i < juce::roundToInt (pattern.lengthBeats); ++i)
            {
                g.setColour (theme::textDim);
                g.drawText (juce::String (i / 4 + 1) + "." + juce::String (i % 4 + 1), juce::roundToInt (beatToX (i)) + 5, 0, 40, rulerHeight - 1,
                            juce::Justification::centredLeft, false);
            }
        }

        void mouseMove (const juce::MouseEvent& e) override
        {
            const auto i = findNote (e.getPosition());
            setMouseCursor (i < 0 ? juce::MouseCursor::NormalCursor
                                  : isOnEnd (i, e.x) ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::DraggingHandCursor);
        }

        void mouseDown (const juce::MouseEvent& e) override
        {
            action = Action::none;

            if (e.x < keysWidth && e.y >= rulerHeight)
            {
                action = Action::play;
                return press (getKeyAt (e.getPosition()));
            }

            if (! getGrid().contains (e.getPosition()))
                return;

            session.beginGesture();
            held = findNote (e.getPosition());

            if (e.mods.isPopupMenu())
            {
                action = Action::erase;
                return eraseAt (e.getPosition());
            }

            const auto beat = xToBeat (e.x);

            if (held < 0)
            {
                const song::Note n { std::floor (beat * 4.0) / 4.0, lastLength, yToPitch (e.y), 100 };
                change ([&] (auto& notes) { notes.push_back (n); });
                held = (int) getNotes().size() - 1;
                grab = beat - n.startBeat;
                action = Action::move;
                return press (n.pitch, n.velocity);
            }

            const auto n = getNotes()[(size_t) held];
            action = isOnEnd (held, e.x) ? Action::resize : Action::move;
            grab = action == Action::resize ? beat - (n.startBeat + n.lengthBeats) : beat - n.startBeat;
            lastLength = n.lengthBeats;

            if (action == Action::move)
                press (n.pitch, n.velocity);
        }

        void mouseDrag (const juce::MouseEvent& e) override
        {
            const auto beat = xToBeat (e.x);
            const auto snap = [&] (double b) { return e.mods.isAltDown() ? b : std::round (b * 4.0) / 4.0; };

            if (action == Action::play)
                return press (getKeyAt (e.getPosition()));

            if (action == Action::erase)
                return eraseAt (e.getPosition());

            if (action == Action::none || held < 0 || held >= (int) getNotes().size())
                return;

            change ([&, this] (auto& notes)
            {
                auto& n = notes[(size_t) held];

                if (action == Action::resize)
                {
                    n.lengthBeats = juce::jmax (0.0625, snap (beat - grab) - n.startBeat);
                    lastLength = n.lengthBeats;
                }
                else
                {
                    n.startBeat = juce::jlimit (0.0, juce::jmax (0.0, getPattern().lengthBeats - 0.0625), snap (beat - grab));
                    n.pitch = yToPitch (e.y);
                }
            });

            if (action == Action::move)
                press (getNotes()[(size_t) held].pitch, getNotes()[(size_t) held].velocity);
        }

        void mouseUp (const juce::MouseEvent&) override
        {
            if (action != Action::none && action != Action::play)
                session.endGesture();

            action = Action::none;
            press (-1);
        }

        void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w) override
        {
            scroll -= w.deltaY * 220.0;
            updateScrollBar();
        }

    private:
        enum class Action { none, move, resize, erase, play };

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
                    g.drawText ("C" + juce::String (pitch / 12 - 1), r.withTrimmedRight (8.0f), juce::Justification::centredRight, false);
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

        juce::Rectangle<int> getGrid() const        { return getLocalBounds().withTrimmedLeft (keysWidth).withTrimmedRight (12).withTrimmedTop (rulerHeight); }
        const song::Pattern& getPattern() const     { return session.getSong().patterns[(size_t) session.getPattern()]; }

        const std::vector<song::Note>& getNotes() const
        {
            static const std::vector<song::Note> none;
            const auto it = getPattern().notesByChannel.find (session.getChannel());
            return it != getPattern().notesByChannel.end() ? it->second : none;
        }

        double getBeatWidth() const                 { return juce::jmax (1, getGrid().getWidth() - 2) / getPattern().lengthBeats; }
        double beatToX (double beat) const          { return getGrid().getX() + beat * getBeatWidth(); }
        double xToBeat (int x) const                { return (x - getGrid().getX()) / getBeatWidth(); }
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

        void change (const std::function<void (std::vector<song::Note>&)>& f)
        {
            session.change ([&, this] (song::Song& s) { f (s.patterns[(size_t) session.getPattern()].notesByChannel[session.getChannel()]); });
        }

        void eraseAt (juce::Point<int> at)
        {
            if (const auto i = findNote (at); i >= 0)
                change ([i] (auto& notes) { notes.erase (notes.begin() + i); });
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

        void updateScrollBar()
        {
            const auto tall = (double) (highestPitch - lowestPitch + 1) * keyHeight, view = (double) juce::jmax (1, getGrid().getHeight());
            scroll = juce::jlimit (0.0, juce::jmax (0.0, tall - view), scroll);
            vertical.setRangeLimits (0.0, tall, juce::dontSendNotification);
            vertical.setCurrentRange (scroll, view, juce::dontSendNotification);
            repaint();
        }

        void scrollBarMoved (juce::ScrollBar*, double start) override
        {
            scroll = start;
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

        void songChanged() override             { update(); }

        void selectionChanged() override
        {
            if (const std::pair now { session.getPattern(), session.getChannel() }; std::exchange (shown, now) != now)
            {
                needsCentring = true;
                resized();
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

            // Keys light up while their notes play.
            std::bitset<128> now;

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
            explicit Toolbar (KeyButton& b) : button (b)        { setInterceptsMouseClicks (false, true); }
            void resized() override     { button.setBounds (getLocalBounds().withWidth (juce::jmin (getWidth(), button.getIdealWidth())).withSizeKeepingCentre (juce::jmin (getWidth(), button.getIdealWidth()), 28)); }
            KeyButton& button;
        };

        Session& session;
        juce::ScrollBar vertical { true };
        KeyButton channel { juce::String(), KeyButton::Style::flat };
        Toolbar toolbar { channel };
        Action action = Action::none;
        int held = -1, playheadX = -10, pressedKey = -1;
        std::bitset<128> sounding;
        double scroll = 0.0, grab = 0.0, lastLength = 1.0;
        bool needsCentring = true;
        std::pair<int, int> shown { -1, -1 };
    };
}

std::unique_ptr<Panel> createNotesPanel (Session& s)    { return std::make_unique<NotesPanel> (s); }
}
