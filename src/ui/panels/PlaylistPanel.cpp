// SPDX-License-Identifier: AGPL-3.0-only
#include "ui/Panels.h"
#include "ui/Actions.h"
#include "ui/EditTools.h"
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
        PlaylistPanel (Session& s, std::function<void()> open) : session (s), openPattern (std::move (open))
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

            for (juce::Component* c : { (juce::Component*) &chooser, (juce::Component*) &tools, (juce::Component*) &snapButton, (juce::Component*) &zoomOut, (juce::Component*) &zoomIn })
                toolbar.addAndMakeVisible (c);

            zoomIn.onClick = [this] { zoom (1.25, (double) (getWidth() - headerWidth) / 2.0); };
            zoomOut.onClick = [this] { zoom (0.8, (double) (getWidth() - headerWidth) / 2.0); };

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
            setMouseCursor (p != nullptr && tools.get() != Tool::remove ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
        }

        void mouseDown (const juce::MouseEvent& e) override
        {
            action = Action::none;

            if (e.x < headerWidth)
            {
                if (const auto lane = getLaneAt (e.y); lane >= 0 && e.mods.isPopupMenu())
                {
                    juce::PopupMenu menu;
                    menu.addItem (theme::utf8 ("Gi nytt navn …"), [this, lane] { actions::renameTrack (session, lane, this); });
                    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition().withDeletionCheck (*this));
                }

                return;
            }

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
                    loopFrom = snapped (beat, e.mods);
                    session.beginGesture();
                    session.change ([] (song::Song& s) { s.loopStart = s.loopEnd = 0.0; });
                }
                else
                {
                    action = Action::seek;
                    session.setPosition (snapped (beat, e.mods));
                }

                return;
            }

            const auto lane = getLaneAt (e.y);
            const auto* clip = findPlacement (e.getPosition());
            marquee.isActive = false;

            if (e.mods.isPopupMenu() || (tools.get() == Tool::remove && ! e.mods.isCtrlDown()))
                return startErasing (e);

            if (e.mods.isCtrlDown() || (tools.get() == Tool::select && clip == nullptr))
            {
                // A frame. A click without moving selects or releases one clip.
                action = Action::select;
                marquee = { e.getPosition(), e.getPosition(), false };
                selectedBefore = e.mods.isShiftDown() ? selected : song::Ids();
                return;
            }

            if (lane < 0)
                return;

            session.beginGesture();

            if (tools.get() == Tool::mute)
            {
                action = Action::mute;
                muteTo = clip == nullptr || ! clip->mute;
                return muteAt (e.getPosition());
            }

            if (clip != nullptr)
            {
                session.selectPattern (clip->pattern);
                heldId = clip->id;

                if (selected.count (heldId) == 0)
                    selected = tools.get() == Tool::select ? song::Ids { heldId } : song::Ids();

                moving = selected.empty() ? song::Ids { heldId } : selected;

                if (e.mods.isShiftDown())
                    leaveCopies();

                return startMoving (beat, lane);
            }

            selected.clear();
            place (snapButton.floor (beat, e.mods), lane);

            if (tools.get() == Tool::paint)
            {
                action = Action::paint;
                return;
            }

            moving = { heldId };
            startMoving (beat, lane);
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

                case Action::seek:      session.setPosition (snapped (beat, e.mods)); break;
                case Action::erase:     eraseAt (e.getPosition()); break;
                case Action::mute:      muteAt (e.getPosition()); break;

                case Action::select:
                    marquee.end = e.getPosition();
                    marquee.isActive = marquee.isActive || e.getDistanceFromDragStart() > 3;
                    selectInFrame();
                    break;

                case Action::loop:
                {
                    const auto to = snapped (beat, e.mods);
                    session.change ([&, this] (song::Song& s) { s.loopStart = juce::jmin (loopFrom, to); s.loopEnd = juce::jmax (loopFrom, to); });
                    break;
                }

                case Action::paint:
                {
                    // One after the other, as far as the mouse goes.
                    const auto* last = findId (heldId);

                    if (last != nullptr)
                    {
                        const auto next = last->startBeat + session.getSong().patterns[(size_t) last->pattern].lengthBeats;

                        if (beat >= next && next < song::maxSongBeats)
                            place (next, last->track);
                    }

                    break;
                }

                case Action::move:
                {
                    const auto lane = juce::jlimit (0, (int) session.getSong().tracks.size() - 1, (e.y - rulerHeight + (int) scrollY) / laneHeight);
                    const auto held = std::find_if (original.begin(), original.end(), [this] (auto& p) { return p.id == heldId; });

                    if (held == original.end())
                        break;

                    const auto distance = snapped (held->startBeat + beat - grabBeat, e.mods) - held->startBeat;
                    session.change ([&, this] (song::Song& s)
                    {
                        s.playlist = original;
                        song::moveClips (s.playlist, moving, distance, lane - grabLane, (int) s.tracks.size());
                    });
                    break;
                }

                case Action::none:      break;
            }
        }

        void mouseUp (const juce::MouseEvent& e) override
        {
            if (action == Action::move || action == Action::erase || action == Action::loop || action == Action::mute || action == Action::paint)
                session.endGesture();

            if (action == Action::select && ! marquee.isActive)
            {
                if (const auto* clip = findPlacement (e.getPosition()))
                {
                    if (selected.erase (clip->id) == 0)
                        selected.insert (clip->id);
                }
                else
                {
                    selected.clear();
                }
            }

            action = Action::none;
            marquee.isActive = false;
            repaint();
        }

        void mouseDoubleClick (const juce::MouseEvent& e) override
        {
            if (const auto lane = getLaneAt (e.y); lane >= 0 && e.x < headerWidth && ! e.mods.isPopupMenu())
                return actions::renameTrack (session, lane, this);

            if (const auto* clip = findPlacement (e.getPosition()); clip != nullptr && ! e.mods.isPopupMenu() && tools.get() != Tool::remove)
            {
                session.selectPattern (clip->pattern);
                openPattern();
            }
        }

        bool handleKey (const juce::KeyPress& k) override
        {
            using juce::KeyPress;
            const auto edit = [this] (const std::function<void (song::Song&)>& f) { session.change (f); return true; };
            const auto move = [&] (double beats, int lanesDown)
            {
                return edit ([&] (song::Song& s) { song::moveClips (s.playlist, selected, beats, lanesDown, (int) s.tracks.size()); });
            };

            if (tools.handleKey (k))                            return true;
            if (isKey (k, KeyPress::pageUpKey))                 return zoomCentre (1.25), true;
            if (isKey (k, KeyPress::pageDownKey))               return zoomCentre (0.8), true;
            if (isKey (k, '1', shift))                          return setZoom (70.0), true;
            if (isKey (k, '2', shift))                          return setZoom (17.5), true;
            if (isKey (k, '3', shift))                          return setZoom (6.0), true;
            if (isKey (k, '4', shift))                          return showRange (0.0, juce::jmax (4.0, song::getLength (session.getSong()))), true;
            if (isKey (k, '5', shift))                          return showSelection(), true;
            if (isKey (k, 'v', ctrl))                           return paste(), true;

            if (isKey (k, 'a', ctrl))
            {
                for (auto& p : session.getSong().playlist)
                    selected.insert (p.id);

                return repaint(), true;
            }

            // The rest needs a selection. Without one the key may mean something else.
            if (selected.empty())
                return false;

            const auto step = snapButton.getStep();

            if (isKey (k, 'd', ctrl))                           return selected.clear(), repaint(), true;
            if (isKey (k, 'c', ctrl))                           return copy(), true;
            if (isKey (k, 'x', ctrl))                           return copy(), edit ([this] (song::Song& s) { song::removeClips (s.playlist, selected); });
            if (isKey (k, KeyPress::deleteKey))                 return edit ([this] (song::Song& s) { song::removeClips (s.playlist, selected); });
            if (isKey (k, 'b', ctrl))                           return copy(), paste(), true;
            if (isKey (k, 'u', ctrl))                           return makeUnique(), true;
            if (isKey (k, 'q', shift))                          return edit ([&] (song::Song& s) { song::quantiseClips (s.playlist, selected, step); });
            if (isKey (k, 'm', alt))                            return edit ([this] (song::Song& s) { setMuted (s, true); });
            if (isKey (k, 'm', alt | shift))                    return edit ([this] (song::Song& s) { setMuted (s, false); });
            if (isKey (k, KeyPress::leftKey, shift))            return move (-step, 0);
            if (isKey (k, KeyPress::rightKey, shift))           return move (step, 0);
            if (isKey (k, KeyPress::upKey, shift))              return move (0.0, -1);
            if (isKey (k, KeyPress::downKey, shift))            return move (0.0, 1);
            if (isKey (k, KeyPress::leftKey, alt))              return move (-1.0 / 16.0, 0);
            if (isKey (k, KeyPress::rightKey, alt))             return move (1.0 / 16.0, 0);

            return false;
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

        void addToEditMenu (juce::PopupMenu& menu) override
        {
            const auto add = [&] (const juce::String& name, const char* key, bool enabled, std::function<void()> f)
            {
                juce::PopupMenu::Item item (name);
                item.shortcutKeyDescription = key;
                item.isEnabled = enabled;
                item.action = std::move (f);
                menu.addItem (std::move (item));
            };
            const bool any = ! selected.empty();
            add ("Marker alle klipp", "Ctrl+A", true, [this] { handleKey (juce::KeyPress ('a', ctrl, 0)); });
            add ("Kopier klipp", "Ctrl+C", any, [this] { handleKey (juce::KeyPress ('c', ctrl, 0)); });
            add ("Lim inn klipp", "Ctrl+V", true, [this] { handleKey (juce::KeyPress ('v', ctrl, 0)); });
            add ("Gjenta klipp", "Ctrl+B", any, [this] { handleKey (juce::KeyPress ('b', ctrl, 0)); });
            add (theme::utf8 ("Gjør klippene uavhengige"), "Ctrl+U", any, [this] { makeUnique(); });
        }

    private:
        enum class Action { none, move, erase, loop, seek, pan, select, mute, paint };

        double beatToX (double beat) const          { return headerWidth + leftGap + beat * beatWidth - scrollX; }
        double xToBeat (int x) const                { return juce::jmax (0.0, ((double) x - headerWidth - leftGap + scrollX) / beatWidth); }
        int getLaneY (int lane) const               { return rulerHeight + lane * laneHeight - (int) scrollY; }
        int getFirstLane() const                    { return juce::jmax (0, (int) scrollY / laneHeight); }
        double snapped (double beat, const juce::ModifierKeys& mods) const      { return juce::jlimit (0.0, song::maxSongBeats, snapButton.round (beat, mods)); }

        int getLaneAt (int y) const
        {
            const auto lane = (y - rulerHeight + (int) scrollY) / laneHeight;
            return y >= rulerHeight && lane < (int) session.getSong().tracks.size() ? lane : -1;
        }

        const song::Placement* findId (int id) const
        {
            for (auto& p : session.getSong().playlist)
                if (p.id == id)
                    return &p;

            return nullptr;
        }

        void place (double beat, int lane)
        {
            session.change ([&, this] (song::Song& s)
            {
                heldId = song::getFreeId (s.playlist);
                s.playlist.push_back ({ heldId, session.getPattern(), juce::jmin (beat, song::maxSongBeats), lane });
            });
        }

        void startMoving (double beat, int lane)
        {
            action = Action::move;
            original = session.getSong().playlist;
            grabBeat = beat;
            grabLane = lane;
        }

        /** The copies are dragged, and the originals stay. */
        void leaveCopies()
        {
            song::Ids copies;
            session.change ([&, this] (song::Song& s)
            {
                auto id = song::getFreeId (s.playlist);

                for (auto p : song::copyClips (s.playlist, moving))
                {
                    heldId = p.id == heldId ? id : heldId;
                    p.id = id++;
                    copies.insert (p.id);
                    s.playlist.push_back (p);
                }
            });

            if (! selected.empty())
                selected = copies;

            moving = copies;
        }

        void startErasing (const juce::MouseEvent& e)
        {
            session.beginGesture();
            action = Action::erase;

            // One of several selected clips takes the others with it.
            if (const auto* clip = findPlacement (e.getPosition()); clip != nullptr && selected.count (clip->id) > 0)
                session.change ([this] (song::Song& s) { song::removeClips (s.playlist, selected); });
            else
                eraseAt (e.getPosition());
        }

        void muteAt (juce::Point<int> at)
        {
            if (const auto* p = findPlacement (at); p != nullptr && p->mute != muteTo)
                session.change ([id = p->id, this] (song::Song& s)
                {
                    for (auto& q : s.playlist)
                        if (q.id == id || (selected.count (id) > 0 && selected.count (q.id) > 0))
                            q.mute = muteTo;
                });
        }

        void makeUnique()
        {
            int pattern = -1;
            session.change ([&, this] (song::Song& s) { pattern = song::makeUnique (s, selected); });

            if (pattern >= 0)
                session.selectPattern (pattern);
        }

        void setMuted (song::Song& s, bool on) const
        {
            for (auto& p : s.playlist)
                if (selected.count (p.id) > 0)
                    p.mute = on;
        }

        void selectInFrame()
        {
            selected = selectedBefore;

            if (marquee.isActive)
                for (auto& p : session.getSong().playlist)
                    if (getBounds (p).getSmallestIntegerContainer().intersects (marquee.get()))
                        selected.insert (p.id);

            repaint();
        }

        void copy()         { clipboard = song::copyClips (session.getSong().playlist, selected); }

        void paste()
        {
            if (! clipboard.empty())
                session.change ([this] (song::Song& s) { selected = song::pasteClips (s, clipboard); });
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

        void zoomCentre (double factor)     { zoom (factor, (double) lanes.getWidth() / 2.0); }
        void setZoom (double width)         { zoomCentre (width / beatWidth); }

        void showRange (double from, double to)
        {
            beatWidth = juce::jlimit (3.0, 160.0, (lanes.getWidth() - leftGap - 12) / juce::jmax (1.0, to - from));
            scrollX = from * beatWidth;
            updateScrollBars();
        }

        void showSelection()
        {
            double from = song::maxSongBeats, to = 0.0;

            for (auto& p : session.getSong().playlist)
                if (selected.count (p.id) > 0)
                {
                    from = juce::jmin (from, p.startBeat);
                    to = juce::jmax (to, p.startBeat + session.getSong().patterns[(size_t) p.pattern].lengthBeats);
                }

            if (to > from)
                showRange (from, to);
        }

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

            marquee.draw (g);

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
            const auto alpha = p.mute ? 0.3f : song::isHeard (song.tracks, p.track) ? 1.0f : 0.45f;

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

            drawNotes (g, pattern, b.withTrimmedTop (18.0f).withTrimmedBottom (4.0f).reduced (2.0f, 0.0f), tone.ink.withMultipliedAlpha (0.82f * alpha));

            if (selected.count (p.id) > 0)
            {
                g.setColour (theme::accent());
                g.drawRoundedRectangle (b.reduced (0.75f), 3.0f, 1.5f);
            }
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

        /** Another song comes. What is being dragged is not in it. */
        void engineWillStop() override
        {
            action = Action::none;
            marquee.isActive = false;
            selected.clear();
        }

        void songChanged() override
        {
            const auto& tracks = session.getSong().tracks;
            std::erase_if (selected, [this] (int id) { return findId (id) == nullptr; });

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

            mutes.resize (tracks.size());
            solos.resize (tracks.size());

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

                const auto snapWidth = owner.snapButton.getIdealWidth(), toolsWidth = owner.tools.getIdealWidth();
                const bool all = r.getWidth() > snapWidth + 76, some = r.getWidth() > 72;
                owner.tools.setVisible (r.getWidth() > snapWidth + 76 + toolsWidth + 16);

                if (owner.tools.isVisible())
                    owner.tools.setBounds (r.withTrimmedLeft (10).withWidth (toolsWidth));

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
        std::function<void()> openPattern;
        juce::Component lanes;
        Playhead playhead;
        juce::ScrollBar horizontal { false }, vertical { true };
        std::vector<std::unique_ptr<SmallKey>> mutes, solos;
        PatternChooser chooser { session };
        ToolButtons tools { Tool::draw, Tool::paint, Tool::remove, Tool::mute, Tool::select };
        SnapButton snapButton { 4.0 };
        KeyButton zoomOut { theme::Icon::zoomOut, "Zoom ut (Ctrl + hjul)" }, zoomIn { theme::Icon::zoomIn, "Zoom inn (Ctrl + hjul)" };
        Toolbar toolbar { *this };

        double beatWidth = 17.5, scrollX = 0.0, scrollY = 0.0;
        Action action = Action::none;
        int heldId = 0, grabLane = 0;
        bool muteTo = true;
        Marquee marquee;
        song::Ids selected, selectedBefore, moving;
        std::vector<song::Placement> original, clipboard;
        double grabBeat = 0.0, loopFrom = 0.0;
        juce::Point<double> panStart;
    };
}

std::unique_ptr<Panel> createPlaylistPanel (Session& s, std::function<void()> openPattern)
{
    return std::make_unique<PlaylistPanel> (s, std::move (openPattern));
}
}
