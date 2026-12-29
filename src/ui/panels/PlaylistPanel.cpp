// SPDX-License-Identifier: AGPL-3.0-only
#include "ui/Panels.h"
#include "ui/PatternChooser.h"

namespace ui
{
namespace
{
    constexpr int laneHeight = 46, rulerHeight = 38, headerWidth = 150, leftGap = 8;

    /** The line that shows where playback is. It is a component of its own, so that moving it repaints almost nothing. */
    class Playhead : public juce::Component
    {
    public:
        Playhead()      { setInterceptsMouseClicks (false, false); setSize (11, 10); }

        void paint (juce::Graphics& g) override
        {
            juce::Path flag;
            flag.startNewSubPath (0.5f, 0.0f);
            flag.lineTo (10.5f, 0.0f);
            flag.lineTo (10.5f, 3.0f);
            flag.lineTo (5.5f, 8.0f);
            flag.lineTo (0.5f, 3.0f);
            flag.closeSubPath();
            g.setColour (juce::Colours::black.withAlpha (0.45f));
            g.fillRect (4, 7, 3, getHeight());
            g.setColour (juce::Colours::white);
            g.fillRect (5, 7, 1, getHeight());
            g.setColour (theme::accent());
            g.fillPath (flag);
        }
    };

    class PlaylistPanel : public Panel,
                          private Session::Listener,
                          private juce::ScrollBar::Listener
    {
    public:
        explicit PlaylistPanel (Session& s) : session (s)
        {
            for (auto* bar : { &horizontal, &vertical })
            {
                addAndMakeVisible (bar);
                bar->addListener (this);
                bar->setAutoHide (false);
            }

            lanes.setInterceptsMouseClicks (false, false);
            addAndMakeVisible (lanes);
            lanes.addAndMakeVisible (playhead);

            for (juce::Component* c : { (juce::Component*) &chooser, (juce::Component*) &snapButton, (juce::Component*) &zoomOut, (juce::Component*) &zoomIn })
                toolbar.addAndMakeVisible (c);

            snapButton.hasMenuArrow = true;
            snapButton.icon = theme::Icon::magnet;
            snapButton.onClick = [this] { showSnapMenu(); };
            zoomIn.onClick = [this] { zoom (1.25, (double) (getWidth() - headerWidth) / 2.0); };
            zoomOut.onClick = [this] { zoom (0.8, (double) (getWidth() - headerWidth) / 2.0); };
            updateSnapText();

            session.addListener (this);
            songChanged();
        }

        ~PlaylistPanel() override       { session.removeListener (this); }

        juce::Component* getToolbar() override      { return &toolbar; }

        void resized() override
        {
            auto r = getLocalBounds();
            vertical.setBounds (r.removeFromRight (12).withTrimmedTop (rulerHeight).withTrimmedBottom (12));
            horizontal.setBounds (r.removeFromBottom (12).withTrimmedLeft (headerWidth));
            lanes.setBounds (r.withTrimmedLeft (headerWidth));
            updateScrollBars();
            placeHeaders();
            placePlayhead();
        }

        void paint (juce::Graphics& g) override
        {
            const auto area = lanes.getBounds();
            const auto& song = session.getSong();

            {
                juce::Graphics::ScopedSaveState state (g);
                g.reduceClipRegion (area);
                paintLanes (g, area);
            }

            // Track names on the left.
            juce::Graphics::ScopedSaveState state (g);
            g.reduceClipRegion (0, rulerHeight, headerWidth, area.getHeight() - rulerHeight);

            for (int i = getFirstLane(); i < (int) song.tracks.size() && getLaneY (i) < getHeight(); ++i)
            {
                const auto y = getLaneY (i);
                const bool heard = song::isHeard (song.tracks, i);
                g.setColour (juce::Colours::white.withAlpha (0.05f));
                g.fillRect (0, y, headerWidth, 1);
                g.setColour (juce::Colour (0xff131416));
                g.fillRect (0, y + laneHeight - 1, headerWidth, 1);
                g.setColour (heard ? theme::text : theme::textDim);
                g.setFont (theme::font (13.0f, true));
                g.drawText (juce::String::fromUTF8 (song.tracks[(size_t) i].name.c_str()), 14, y, headerWidth - 70, laneHeight, juce::Justification::centredLeft);
            }
        }

        void mouseMove (const juce::MouseEvent& e) override
        {
            const auto* p = findPlacement (e.getPosition());
            setMouseCursor (p != nullptr ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
        }

        void mouseDown (const juce::MouseEvent& e) override
        {
            action = Action::none;

            if (e.x < headerWidth)
                return;

            if (e.mods.isMiddleButtonDown())
            {
                action = Action::pan;
                panStart = { scrollX, scrollY };
                return;
            }

            const auto beat = xToBeat (e.x);

            if (e.y < rulerHeight)
            {
                // The upper half of the ruler sets the loop, the lower half moves playback.
                if (e.y < 18)
                {
                    action = Action::loop;
                    loopFrom = snapped (beat);
                    session.beginGesture();
                    session.change ([] (song::Song& s) { s.loopStart = s.loopEnd = 0.0; });
                }
                else
                {
                    action = Action::seek;
                    session.setPosition (snapped (beat));
                }

                return;
            }

            const auto lane = getLaneAt (e.y);

            if (lane < 0)
                return;

            session.beginGesture();

            if (e.mods.isPopupMenu())
            {
                action = Action::erase;
                return eraseAt (e.getPosition());
            }

            action = Action::move;

            if (const auto* p = findPlacement (e.getPosition()))
            {
                auto held = *p;
                session.selectPattern (held.pattern);

                // Shift leaves a copy behind.
                if (e.mods.isShiftDown())
                {
                    held.id = getNextId();
                    session.change ([&] (song::Song& s) { s.playlist.push_back (held); });
                }

                heldId = held.id;
                grabBeat = beat - held.startBeat;
                return;
            }

            const auto length = session.getSong().patterns[(size_t) session.getPattern()].lengthBeats;
            const auto start = std::floor (beat / getSnap()) * getSnap();
            heldId = getNextId();
            grabBeat = juce::jmin (beat - start, length);
            session.change ([&, this] (song::Song& s) { s.playlist.push_back ({ heldId, session.getPattern(), start, lane }); });
        }

        void mouseDrag (const juce::MouseEvent& e) override
        {
            const auto beat = xToBeat (e.x);

            switch (action)
            {
                case Action::pan:
                    scrollX = panStart.x - e.getDistanceFromDragStartX();
                    scrollY = panStart.y - e.getDistanceFromDragStartY();
                    updateScrollBars();
                    break;

                case Action::seek:      session.setPosition (snapped (beat)); break;
                case Action::erase:     eraseAt (e.getPosition()); break;

                case Action::loop:
                {
                    const auto to = snapped (beat);
                    session.change ([&, this] (song::Song& s) { s.loopStart = juce::jmin (loopFrom, to); s.loopEnd = juce::jmax (loopFrom, to); });
                    break;
                }

                case Action::move:
                {
                    const auto start = juce::jmax (0.0, std::round ((beat - grabBeat) / getSnap()) * getSnap());
                    const auto lane = juce::jlimit (0, (int) session.getSong().tracks.size() - 1, (e.y - rulerHeight + (int) scrollY) / laneHeight);
                    session.change ([&, this] (song::Song& s)
                    {
                        for (auto& p : s.playlist)
                            if (p.id == heldId)
                                p.startBeat = start, p.track = lane;
                    });
                    break;
                }

                case Action::none:      break;
            }
        }

        void mouseUp (const juce::MouseEvent&) override
        {
            if (action == Action::move || action == Action::erase || action == Action::loop)
                session.endGesture();

            action = Action::none;
        }

        void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
        {
            if (e.mods.isCtrlDown())
                return zoom (std::pow (1.6, (double) w.deltaY), e.x - headerWidth);

            const bool sideways = e.mods.isShiftDown();
            scrollX -= (sideways ? w.deltaY : w.deltaX) * 320.0;
            scrollY -= sideways ? 0.0 : w.deltaY * 220.0;
            updateScrollBars();
        }

    private:
        enum class Action { none, move, erase, loop, seek, pan };

        double beatToX (double beat) const          { return headerWidth + leftGap + beat * beatWidth - scrollX; }
        double xToBeat (int x) const                { return juce::jmax (0.0, ((double) x - headerWidth - leftGap + scrollX) / beatWidth); }
        int getLaneY (int lane) const               { return rulerHeight + lane * laneHeight - (int) scrollY; }
        int getFirstLane() const                    { return juce::jmax (0, (int) scrollY / laneHeight); }
        double getSnap() const                      { return snap; }
        double snapped (double beat) const          { return juce::jmax (0.0, std::round (beat / snap) * snap); }

        int getLaneAt (int y) const
        {
            const auto lane = (y - rulerHeight + (int) scrollY) / laneHeight;
            return y >= rulerHeight && lane < (int) session.getSong().tracks.size() ? lane : -1;
        }

        int getNextId() const
        {
            int id = 0;

            for (auto& p : session.getSong().playlist)
                id = juce::jmax (id, p.id);

            return id + 1;
        }

        juce::Rectangle<float> getBounds (const song::Placement& p) const
        {
            const auto length = session.getSong().patterns[(size_t) p.pattern].lengthBeats;
            const auto x = std::round (beatToX (p.startBeat)), end = std::round (beatToX (p.startBeat + length));
            return { (float) x + 1.0f, (float) getLaneY (p.track) + 1.0f, (float) (end - x) - 1.0f, (float) laneHeight - 3.0f };
        }

        using juce::Component::getBounds;

        const song::Placement* findPlacement (juce::Point<int> at) const
        {
            const auto& playlist = session.getSong().playlist;

            if (at.x < headerWidth || at.y < rulerHeight)
                return nullptr;

            for (auto it = playlist.rbegin(); it != playlist.rend(); ++it)
                if (getBounds (*it).contains (at.toFloat()))
                    return &*it;

            return nullptr;
        }

        void eraseAt (juce::Point<int> at)
        {
            if (const auto* p = findPlacement (at))
                session.change ([id = p->id] (song::Song& s) { std::erase_if (s.playlist, [id] (auto& q) { return q.id == id; }); });
        }

        double getEndBeat() const       { return juce::jmax (64.0, std::ceil (song::getLength (session.getSong()) / 4.0) * 4.0 + 32.0); }

        void zoom (double factor, double around)
        {
            const auto beat = (around - leftGap + scrollX) / beatWidth;
            beatWidth = juce::jlimit (3.0, 160.0, beatWidth * factor);
            scrollX = beat * beatWidth + leftGap - around;
            updateScrollBars();
        }

        void updateScrollBars()
        {
            const auto wide = getEndBeat() * beatWidth + leftGap, tall = (double) session.getSong().tracks.size() * laneHeight;
            const auto viewWidth = (double) lanes.getWidth(), viewHeight = (double) lanes.getHeight() - rulerHeight;
            scrollX = juce::jlimit (0.0, juce::jmax (0.0, wide - viewWidth), scrollX);
            scrollY = juce::jlimit (0.0, juce::jmax (0.0, tall - viewHeight), scrollY);
            horizontal.setRangeLimits (0.0, juce::jmax (wide, viewWidth), juce::dontSendNotification);
            horizontal.setCurrentRange (scrollX, viewWidth, juce::dontSendNotification);
            vertical.setRangeLimits (0.0, juce::jmax (tall, viewHeight), juce::dontSendNotification);
            vertical.setCurrentRange (scrollY, juce::jmax (1.0, viewHeight), juce::dontSendNotification);
            placeHeaders();
            placePlayhead();
            repaint();
        }

        void scrollBarMoved (juce::ScrollBar* bar, double start) override
        {
            (bar == &horizontal ? scrollX : scrollY) = start;
            placeHeaders();
            placePlayhead();
            repaint();
        }

        void placeHeaders()
        {
            for (int i = 0; i < (int) mutes.size(); ++i)
            {
                const auto y = getLaneY (i);
                const bool visible = y >= rulerHeight - 12 && y < getHeight() - 24;

                for (auto* b : { mutes[(size_t) i].get(), solos[(size_t) i].get() })
                {
                    b->setVisible (visible);
                    b->setBounds (headerWidth - (b == mutes[(size_t) i].get() ? 52 : 29), y + 14, 20, 18);
                }
            }
        }

        void placePlayhead()
        {
            const auto x = juce::roundToInt (beatToX (session.getPosition())) - headerWidth;
            playhead.setVisible (session.isSongMode() && x >= 0 && x < lanes.getWidth());
            playhead.setBounds (x - 5, rulerHeight - 8, 11, juce::jmax (1, lanes.getHeight() - rulerHeight + 8));
        }

        void paintLanes (juce::Graphics& g, juce::Rectangle<int> area)
        {
            const auto& song = session.getSong();
            const auto clip = g.getClipBounds();
            theme::drawWell (g, area.toFloat().expanded (0.0f, 1.0f), 0.0f);

            const auto firstBar = juce::jmax (0, (int) (xToBeat (clip.getX()) / 4.0));
            const auto barWidth = beatWidth * 4.0;

            // Every other group of four bars is a little lighter.
            g.setColour (juce::Colour (0xff111214));

            for (int bar = firstBar / 4 * 4; beatToX (bar * 4.0) < clip.getRight(); bar += 4)
                if (bar / 4 % 2 == 1)
                    g.fillRect (juce::Rectangle<double> (beatToX (bar * 4.0), rulerHeight, barWidth * 4.0, area.getHeight()).toNearestInt());

            if (beatWidth > 7.0)
            {
                g.setColour (juce::Colour (0xff191a1c));

                for (int beat = firstBar * 4; beatToX (beat) < clip.getRight(); ++beat)
                    g.fillRect (juce::roundToInt (beatToX (beat)), rulerHeight, 1, area.getHeight());
            }

            g.setColour (juce::Colour (0xff1c1d1f));

            for (int i = getFirstLane(); i <= (int) song.tracks.size() && getLaneY (i) < area.getBottom(); ++i)
                g.fillRect (area.getX(), getLaneY (i), area.getWidth(), 1);

            g.setColour (juce::Colour (0xff27282b));

            for (int bar = firstBar; beatToX (bar * 4.0) < clip.getRight(); ++bar)
                g.fillRect (juce::roundToInt (beatToX (bar * 4.0)), rulerHeight, 1, area.getHeight());

            for (auto& p : song.playlist)
                if (const auto b = getBounds (p); b.getSmallestIntegerContainer().intersects (clip))
                    drawClip (g, p, b);

            drawRuler (g, area, firstBar);
        }

        void drawRuler (juce::Graphics& g, juce::Rectangle<int> area, int firstBar)
        {
            const auto& song = session.getSong();
            g.setColour (theme::ruler);
            g.fillRect (area.withHeight (rulerHeight - 1));
            g.setColour (theme::wellEdge);
            g.fillRect (area.getX(), rulerHeight - 1, area.getWidth(), 1);

            if (song.loopEnd > song.loopStart)
            {
                const auto x = juce::roundToInt (beatToX (song.loopStart)), end = juce::roundToInt (beatToX (song.loopEnd));
                g.setColour (juce::Colour (0xff2c2d30));
                g.fillRect (x, 0, end - x, 17);
                g.setColour (session.isLooping() ? theme::accent() : theme::textDim);
                g.fillRect (x, 15, end - x, 2);
                g.setColour (theme::text);
                g.setFont (theme::font (12.0f, true));
                g.drawText ("Loop", x + 6, 0, juce::jmax (0, end - x - 6), 15, juce::Justification::centredLeft, false);
            }

            // Skip numbers when they would touch each other.
            int every = 1;

            while (beatWidth * 4.0 * every < 34.0)
                every *= 2;

            g.setFont (theme::font (12.0f));

            for (int bar = firstBar; beatToX (bar * 4.0) < area.getRight(); ++bar)
            {
                const auto x = juce::roundToInt (beatToX (bar * 4.0));
                g.setColour (juce::Colour (0xff4a4b50));
                g.fillRect (x, bar % every == 0 ? 29 : 34, 1, bar % every == 0 ? 8 : 3);

                if (bar % every == 0)
                {
                    g.setColour (theme::textDim);
                    g.drawText (juce::String (bar + 1), x + 6, 17, 40, 14, juce::Justification::centredLeft, false);
                }
            }
        }

        void drawClip (juce::Graphics& g, const song::Placement& p, juce::Rectangle<float> b)
        {
            const auto& song = session.getSong();
            const auto& pattern = song.patterns[(size_t) p.pattern];
            const auto& tone = theme::tone (pattern.colour);
            const auto alpha = song::isHeard (song.tracks, p.track) ? 1.0f : 0.45f;

            g.setColour (juce::Colours::black.withAlpha (0.45f * alpha));
            g.fillRoundedRectangle (b.translated (0.0f, 1.5f), 3.0f);
            g.setGradientFill (juce::ColourGradient::vertical (tone.body.withMultipliedAlpha (alpha), b.getY(), tone.bodyLow.withMultipliedAlpha (alpha), b.getBottom()));
            g.fillRoundedRectangle (b, 3.0f);

            juce::Graphics::ScopedSaveState state (g);
            g.reduceClipRegion (b.getSmallestIntegerContainer());
            juce::Path strip;
            strip.addRoundedRectangle (b.getX(), b.getY(), b.getWidth(), 15.0f, 3.0f, 3.0f, true, true, false, false);
            g.setColour (tone.strip.withMultipliedAlpha (alpha));
            g.fillPath (strip);
            g.setColour (juce::Colours::white.withAlpha (0.2f * alpha));
            g.fillRect (b.getX() + 2.0f, b.getY(), b.getWidth() - 4.0f, 1.0f);

            if (b.getWidth() > 26.0f && ! isRepeat (p))
            {
                g.setColour (tone.name.withMultipliedAlpha (alpha));
                g.setFont (theme::font (12.0f, true));
                g.drawText (juce::String::fromUTF8 (pattern.name.c_str()), b.withHeight (15.0f).reduced (6.0f, 0.0f), juce::Justification::centredLeft, false);
            }

            drawNotes (g, pattern, b.withTrimmedTop (18.0f).withTrimmedBottom (4.0f).reduced (2.0f, 0.0f), tone.ink.withMultipliedAlpha (alpha));
        }

        /** The same pattern right before this one, on the same lane, already shows the name. */
        bool isRepeat (const song::Placement& p) const
        {
            const auto& song = session.getSong();
            return std::any_of (song.playlist.begin(), song.playlist.end(), [&] (auto& q)
            {
                return q.track == p.track && q.pattern == p.pattern
                        && std::abs (q.startBeat + song.patterns[(size_t) q.pattern].lengthBeats - p.startBeat) < 0.001;
            });
        }

        static void drawNotes (juce::Graphics& g, const song::Pattern& pattern, juce::Rectangle<float> area, juce::Colour ink)
        {
            // Drums get one row per channel, a melody one row per pitch.
            std::vector<int> rows;
            const bool melodic = pattern.notesByChannel.size() == 1;

            for (auto& [channel, notes] : pattern.notesByChannel)
                for (auto& n : notes)
                    rows.push_back (melodic ? -n.pitch : channel);

            if (rows.empty())
                return;

            const auto [low, high] = std::minmax_element (rows.begin(), rows.end());
            const auto count = *high - *low;
            const auto rowHeight = juce::jmin (4.0f, (area.getHeight() - 2.0f) / (float) juce::jmax (1, count));
            const auto top = area.getCentreY() - (rowHeight * (float) count + 2.0f) / 2.0f;

            for (auto& [channel, notes] : pattern.notesByChannel)
                for (auto& n : notes)
                {
                    const auto row = (melodic ? -n.pitch : channel) - *low;
                    const auto x = area.getX() + (float) (n.startBeat / pattern.lengthBeats) * area.getWidth();
                    const auto w = juce::jmax (1.5f, (float) (n.lengthBeats / pattern.lengthBeats) * area.getWidth() - 1.5f);
                    g.setColour (n.velocity > 80 ? ink : ink.withMultipliedAlpha (0.5f));
                    g.fillRect (x, top + (float) row * rowHeight, w, 2.0f);
                }
        }

        void showSnapMenu()
        {
            juce::PopupMenu menu;

            for (auto& [name, beats] : getSnaps())
                menu.addItem (name, true, beats == snap, [this, b = beats] { snap = b; updateSnapText(); });

            menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (snapButton).withDeletionCheck (*this));
        }

        static const std::vector<std::pair<juce::String, double>>& getSnaps()
        {
            static const std::vector<std::pair<juce::String, double>> all { { "1 takt", 4.0 }, { "1/2 takt", 2.0 }, { "1 slag", 1.0 }, { "1/2 slag", 0.5 }, { "1/4 slag", 0.25 } };
            return all;
        }

        void updateSnapText()
        {
            for (auto& [name, beats] : getSnaps())
                if (beats == snap)
                    snapButton.setButtonText (name);

            toolbar.resized();
        }

        void songChanged() override
        {
            const auto& tracks = session.getSong().tracks;

            while (mutes.size() < tracks.size())
            {
                const auto i = mutes.size();
                mutes.push_back (std::make_unique<SmallKey> ("M", false));
                solos.push_back (std::make_unique<SmallKey> ("S", true));
                mutes[i]->onClick = [this, i] { session.change ([i] (song::Song& s) { s.tracks[i].mute = ! s.tracks[i].mute; }); };
                solos[i]->onClick = [this, i] { session.change ([i] (song::Song& s) { s.tracks[i].solo = ! s.tracks[i].solo; }); };
                addAndMakeVisible (*mutes[i]);
                addAndMakeVisible (*solos[i]);
            }

            for (size_t i = 0; i < tracks.size(); ++i)
            {
                mutes[i]->setToggleState (tracks[i].mute, juce::dontSendNotification);
                solos[i]->setToggleState (tracks[i].solo, juce::dontSendNotification);
            }

            updateScrollBars();
        }

        void selectionChanged() override
        {
            placePlayhead();
            repaint();
        }

        void playheadMoved() override       { placePlayhead(); }

        struct Toolbar : public juce::Component
        {
            explicit Toolbar (PlaylistPanel& p) : owner (p)     { setInterceptsMouseClicks (false, true); }

            void resized() override
            {
                auto r = getLocalBounds().withSizeKeepingCentre (getWidth(), 28);
                owner.chooser.setBounds (r.removeFromLeft (juce::jlimit (0, 180, r.getWidth())));

                const auto snapWidth = owner.snapButton.getIdealWidth();
                const bool all = r.getWidth() > snapWidth + 76, some = r.getWidth() > 72;

                for (auto* b : { &owner.zoomIn, &owner.zoomOut })
                {
                    b->setVisible (some);

                    if (some)
                        b->setBounds (r.removeFromRight (30).reduced (1, 0));
                }

                owner.snapButton.setVisible (all);
                r.removeFromRight (6);
                owner.snapButton.setBounds (r.removeFromRight (snapWidth));
            }

            PlaylistPanel& owner;
        };

        Session& session;
        juce::Component lanes;
        Playhead playhead;
        juce::ScrollBar horizontal { false }, vertical { true };
        std::vector<std::unique_ptr<SmallKey>> mutes, solos;
        PatternChooser chooser { session };
        KeyButton snapButton { "1 takt", KeyButton::Style::flat };
        KeyButton zoomOut { theme::Icon::zoomOut, "Zoom ut (Ctrl + hjul)" }, zoomIn { theme::Icon::zoomIn, "Zoom inn (Ctrl + hjul)" };
        Toolbar toolbar { *this };

        double beatWidth = 17.5, scrollX = 0.0, scrollY = 0.0, snap = 4.0;
        Action action = Action::none;
        int heldId = 0;
        double grabBeat = 0.0, loopFrom = 0.0;
        juce::Point<double> panStart;
    };
}

std::unique_ptr<Panel> createPlaylistPanel (Session& s)     { return std::make_unique<PlaylistPanel> (s); }
}
