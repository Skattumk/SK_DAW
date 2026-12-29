// SPDX-License-Identifier: AGPL-3.0-only
#include "ui/Actions.h"
#include "ui/EditTools.h"
#include "ui/Panels.h"

namespace ui
{
namespace
{
    constexpr int rulerHeight = 24, axisWidth = 76, barSize = 12, margin = 10;

    /** The curve of one automation clip. The bars are those of the song, so that they are the same as in the playlist. */
    class CurvePanel : public Panel,
                       private Session::Listener,
                       private juce::ScrollBar::Listener
    {
    public:
        CurvePanel (Session& s, std::function<void (juce::PopupMenu)> show) : session (s), showMenu (std::move (show))
        {
            addAndMakeVisible (bar);
            bar.addListener (this);
            bar.setAutoHide (false);

            for (juce::Component* c : { (juce::Component*) &snapButton, (juce::Component*) &zoomOut, (juce::Component*) &zoomIn })
                toolbar.addAndMakeVisible (c);

            if (showMenu == nullptr)
                showMenu = [this] (juce::PopupMenu menu) { menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition().withDeletionCheck (*this)); };

            zoomIn.onClick = [this] { zoom (1.4, getArea().getCentreX()); };
            zoomOut.onClick = [this] { zoom (1.0 / 1.4, getArea().getCentreX()); };
            session.addListener (this);
        }

        ~CurvePanel() override      { session.removeListener (this); }

        juce::Component* getToolbar() override      { return &toolbar; }

        void resized() override
        {
            bar.setBounds (axisWidth, getHeight() - barSize, juce::jmax (0, getWidth() - axisWidth), barSize);

            // The clip can have been chosen before there was a window to show it in.
            if (needsFit && getArea().getWidth() > 50)
                showClip();

            updateScrollBar();
        }

        void paint (juce::Graphics& g) override
        {
            const auto area = getArea();
            theme::drawWell (g, getLocalBounds().toFloat(), 0.0f);
            const auto* clip = getClip();

            if (clip == nullptr)
            {
                g.setColour (theme::textDim);
                g.setFont (theme::font (14.0f));
                g.drawFittedText (theme::utf8 ("Høyreklikk på en knott eller en fader, og velg Lag automation-klipp.\nEller dobbeltklikk på et automation-klipp i playlisten."),
                                  getLocalBounds().reduced (20), juce::Justification::centred, 3);
                return;
            }

            const auto& curve = getCurve();
            const auto& tone = theme::tone (curve.colour);

            // The values on the left
            for (int i = 0; i <= 4; ++i)
            {
                const auto y = juce::roundToInt (valueToY (i / 4.0));
                g.setColour (juce::Colour (i % 4 == 0 ? 0xff2c2d30 : 0xff1c1d1f));
                g.fillRect (area.getX(), y, area.getWidth(), 1);

                if (area.getHeight() < 90 && i % 2 == 1)
                    continue;

                g.setColour (theme::textDim);
                g.setFont (theme::font (12.0f));
                g.drawText (getAxisLabel (i), 4, y - 8, axisWidth - 12, 16, juce::Justification::centredRight, true);
            }

            {
                juce::Graphics::ScopedSaveState state (g);
                g.reduceClipRegion (area.withTop (0).withBottom (getHeight() - barSize));
                drawGrid (g, area);

                // Only this part is played.
                const auto from = (float) beatToX (clip->startBeat), to = (float) beatToX (clip->startBeat + clip->length);
                const auto line = createPath (curve.points, from, to);
                auto fill = line;
                fill.lineTo (to, (float) area.getBottom());
                fill.lineTo (from, (float) area.getBottom());
                fill.closeSubPath();
                g.setGradientFill (juce::ColourGradient::vertical (tone.strip.withAlpha (0.55f), (float) area.getY(), tone.strip.withAlpha (0.12f), (float) area.getBottom()));
                g.fillPath (fill);
                g.setColour (tone.ink);
                g.strokePath (line, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved));

                g.setColour (juce::Colours::black.withAlpha (0.45f));
                g.fillRect (area.toFloat().withRight (from));
                g.fillRect (area.toFloat().withLeft (to));

                for (int i = 0; i < (int) curve.points.size(); ++i)
                {
                    if (hasHandle (i))
                    {
                        const auto r = juce::Rectangle<float> (7.0f, 7.0f).withCentre (getHandle (i));
                        g.setColour (theme::satinBottom);
                        g.fillEllipse (r);
                        g.setColour (hovered == Part { i, true } ? theme::accent() : tone.ink.withAlpha (0.8f));
                        g.drawEllipse (r, 1.5f);
                    }

                    const bool isHot = hovered == Part { i, false };
                    const auto r = juce::Rectangle<float> (isHot ? 12.0f : 10.0f, isHot ? 12.0f : 10.0f).withCentre (getPosition (i));
                    g.setColour (juce::Colours::black.withAlpha (0.5f));
                    g.fillEllipse (r.expanded (1.5f));
                    g.setColour (isHot ? theme::accent() : juce::Colours::white);
                    g.fillEllipse (r);
                }

                if (session.isSongMode())
                {
                    g.setColour (juce::Colours::white.withAlpha (0.8f));
                    g.fillRect (juce::roundToInt (beatToX (session.getPosition())), area.getY(), 1, area.getHeight());
                }

                if (hovered.point >= 0 && ! hovered.isHandle)
                    drawLabel (g, hovered.point);
            }

            g.setColour (theme::textDim);
            g.setFont (theme::font (12.0f, true));
            g.drawFittedText (juce::String::fromUTF8 (curve.name.c_str()), 6, 2, axisWidth - 10, rulerHeight - 2, juce::Justification::centredLeft, 2, 0.7f);
        }

        void mouseMove (const juce::MouseEvent& e) override
        {
            const auto part = getClip() != nullptr ? findPart (e.position) : Part();
            setHovered (part);
            setMouseCursor (part.point < 0 ? juce::MouseCursor::NormalCursor : part.isHandle ? juce::MouseCursor::UpDownResizeCursor : juce::MouseCursor::DraggingHandCursor);
        }

        void mouseExit (const juce::MouseEvent&) override       { if (action == Action::none) setHovered ({}); }

        void mouseDown (const juce::MouseEvent& e) override
        {
            action = Action::none;
            const auto* clip = getClip();

            if (clip == nullptr || e.x < axisWidth)
                return;

            if (e.mods.isMiddleButtonDown())
            {
                action = Action::pan;
                panStart = scrollX;
                return;
            }

            if (e.y < rulerHeight)
            {
                action = Action::seek;
                return session.setPosition (snapped (xToBeat (e.x), e.mods));
            }

            auto part = findPart (e.position);

            // As in FL Studio: a right click makes a point where there is none, and has a menu where there is one.
            if (e.mods.isPopupMenu() && part.point >= 0)
            {
                if (part.isHandle)
                    change ([part] (auto& points, auto&) { points[(size_t) part.point].bend = 0.0; });
                else
                    showMenu (createPointMenu (part.point));

                return;
            }

            session.beginGesture();
            const bool isNew = part.point < 0;
            lengthBefore = clip->length;
            room = getRoom();

            if (isNew)
            {
                // In time with the bars of the song, whatever the clip starts at
                const song::Point p { snapped (xToBeat (e.x), e.mods) - getOrigin(), juce::jlimit (0.0, 1.0, yToValue (e.position.y)), 0.0 };

                if (p.beat < 0.0)
                    return session.endGesture();

                change ([&] (auto& points, auto& c)
                {
                    part.point = song::addPoint (points, p);
                    c.length = getLengthWith (p.beat - c.offset);
                });
            }

            held = part;
            action = part.isHandle ? Action::bend : Action::move;
            before = getPoint (held.point) != nullptr ? *getPoint (held.point) : song::Point();
            hasMovedX = hasMovedY = isNew;
            canExtend = before.beat <= getClip()->offset + getClip()->length;
            grabbed = isNew ? juce::Point<double>() : juce::Point<double> (getOrigin() + before.beat - xToBeat (e.x), before.value - yToValue (e.position.y));
            setHovered (held);
        }

        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (action == Action::pan)
            {
                scrollX = panStart - e.getDistanceFromDragStartX();
                return updateScrollBar();
            }

            if (action == Action::seek)
                return session.setPosition (snapped (xToBeat (e.x), e.mods));

            const auto* p = getPoint (held.point);
            const auto* next = getPoint (held.point + 1);

            if (action == Action::move && p != nullptr)
            {
                // So that a new value does not move the point in time, and the other way round.
                hasMovedX = hasMovedX || std::abs (e.getDistanceFromDragStartX()) > 4;
                hasMovedY = hasMovedY || std::abs (e.getDistanceFromDragStartY()) > 2;
                const auto beat = hasMovedX ? snapped (xToBeat (e.x) + grabbed.x, e.mods) - getOrigin() : before.beat;
                const auto value = hasMovedY ? yToValue (e.position.y) + grabbed.y : before.value;

                change ([&, this] (auto& points, auto& c)
                {
                    song::movePoint (points, held.point, beat, value);

                    // A point that is dragged out of the clip should be heard.
                    if (canExtend)
                        c.length = getLengthWith (points[(size_t) held.point].beat - c.offset);
                });
            }
            else if (action == Action::bend && p != nullptr && next != nullptr)
            {
                // The line goes the way that the mouse does.
                const auto up = -e.getDistanceFromDragStartY() / 100.0 * (next->value > p->value ? -1.0 : 1.0);
                change ([&, this] (auto& points, auto&) { points[(size_t) held.point].bend = juce::jlimit (-1.0, 1.0, before.bend + up); });
            }
        }

        void mouseUp (const juce::MouseEvent& e) override
        {
            if (std::exchange (action, Action::none) != Action::none && session.isInGesture())
                session.endGesture();

            mouseMove (e);
        }

        void mouseDoubleClick (const juce::MouseEvent& e) override
        {
            if (const auto part = getClip() != nullptr ? findPart (e.position) : Part(); part.point >= 0 && ! part.isHandle && ! e.mods.isPopupMenu())
                askForValue (part.point);
        }

        void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
        {
            if (e.mods.isCtrlDown())
                return zoom (std::pow (1.6, (double) w.deltaY), e.x);

            scrollX -= (std::abs (w.deltaX) > std::abs (w.deltaY) ? w.deltaX : w.deltaY) * 320.0;
            updateScrollBar();
        }

        bool handleKey (const juce::KeyPress& k) override
        {
            if (isKey (k, juce::KeyPress::pageUpKey))       return zoom (1.4, getArea().getCentreX()), true;
            if (isKey (k, juce::KeyPress::pageDownKey))     return zoom (1.0 / 1.4, getArea().getCentreX()), true;
            if (isKey (k, '4', shift) || isKey (k, '5', shift))     return showClip(), true;
            return false;
        }

    private:
        enum class Action { none, move, bend, seek, pan };

        /** A point, or the handle on the line after it. */
        struct Part
        {
            int point = -1;
            bool isHandle = false;
            bool operator== (const Part&) const = default;
        };

        const song::Placement* getClip() const
        {
            for (auto& p : session.getSong().playlist)
                if (p.id == session.getCurveClip() && p.kind == song::Placement::Kind::automation)
                    return &p;

            return nullptr;
        }

        const song::Automation& getCurve() const        { return session.getSong().automation[(size_t) getClip()->item]; }

        const song::Point* getPoint (int i) const
        {
            if (getClip() == nullptr || i < 0 || i >= (int) getCurve().points.size())
                return nullptr;

            return &getCurve().points[(size_t) i];
        }

        /** Where in the song the curve has its beat 0. */
        double getOrigin() const                        { return getClip()->startBeat - getClip()->offset; }

        juce::Rectangle<int> getArea() const            { return getLocalBounds().withTrimmedLeft (axisWidth).withTrimmedTop (rulerHeight).withTrimmedBottom (barSize); }
        double beatToX (double songBeat) const          { return axisWidth + margin + songBeat * beatWidth - scrollX; }
        double xToBeat (double x) const                 { return (x - axisWidth - margin + scrollX) / beatWidth; }

        float valueToY (double v) const
        {
            const auto r = getArea().reduced (0, margin);
            return (float) r.getBottom() - (float) v * (float) r.getHeight();
        }

        /** Below 0 and above 1 outside the curve */
        double yToValue (float y) const
        {
            const auto r = getArea().reduced (0, margin);
            return (double) ((float) r.getBottom() - y) / juce::jmax (1, r.getHeight());
        }

        /** On the grid of the song */
        double snapped (double songBeat, const juce::ModifierKeys& mods) const
        {
            return snapButton.round (juce::jlimit (0.0, song::maxSongBeats, songBeat), mods);
        }

        juce::Point<float> getPosition (int i) const
        {
            const auto& p = *getPoint (i);
            return { (float) beatToX (getOrigin() + p.beat), valueToY (p.value) };
        }

        juce::Point<float> getHandle (int i) const
        {
            const auto& points = getCurve().points;
            const auto beat = (points[(size_t) i].beat + points[(size_t) i + 1].beat) / 2.0;
            return { (float) beatToX (getOrigin() + beat), valueToY (song::getValue (points, beat)) };
        }

        /** Only where there is something to bend, and room to take hold of it. */
        bool hasHandle (int i) const
        {
            const auto* p = getPoint (i);
            const auto* next = getPoint (i + 1);
            return p != nullptr && next != nullptr && p->bend != song::hold && p->value != next->value && (next->beat - p->beat) * beatWidth > 30.0;
        }

        Part findPart (juce::Point<float> at) const
        {
            Part result;
            auto best = 10.0f;

            if (! getArea().toFloat().contains (at))
                return result;

            // The last of two in the same place is the one on top. A point wins over a handle.
            for (int i = 0; i < (int) getCurve().points.size(); ++i)
                if (const auto d = getPosition (i).getDistanceFrom (at); d <= best)
                {
                    best = d;
                    result = { i, false };
                }

            for (int i = 0; result.point < 0 && i < (int) getCurve().points.size(); ++i)
                if (hasHandle (i) && getHandle (i).getDistanceFrom (at) < 8.0f)
                    result = { i, true };

            return result;
        }

        void change (const std::function<void (std::vector<song::Point>&, song::Placement&)>& f)
        {
            if (getClip() == nullptr)
                return;

            session.change ([&] (song::Song& s)
            {
                for (auto& p : s.playlist)
                    if (p.id == session.getCurveClip())
                        return f (s.automation[(size_t) p.item].points, p);
            });
        }

        /** How long the clip can be without lying on top of the next one for the same knob. */
        double getRoom() const
        {
            const auto& song = session.getSong();
            const auto& clip = *getClip();
            const auto end = clip.startBeat + clip.length;
            auto next = song::maxSongBeats;

            for (auto& p : song.playlist)
                if (p.kind == clip.kind && p.id != clip.id && p.startBeat >= end - 1.0e-6 && song.automation[(size_t) p.item].target == song.automation[(size_t) clip.item].target)
                    next = juce::jmin (next, p.startBeat);

            return next - clip.startBeat;
        }

        /** The clip gets longer for a point after its end, if there is room, so that the point is heard. */
        double getLengthWith (double point) const      { return juce::jmax (lengthBefore, juce::jmin (point, room)); }

        /** For a menu or a question, which can be answered after the song has changed. */
        std::function<void (const std::function<void (std::vector<song::Point>&, size_t)>&)> forPoint (int i)
        {
            return [safe = SafePointer<CurvePanel> (this), clip = session.getCurveClip(), i, old = *getPoint (i)] (const auto& f)
            {
                if (safe == nullptr || safe->session.getCurveClip() != clip)
                    return;

                if (const auto* p = safe->getPoint (i); p != nullptr && *p == old)
                    safe->change ([&] (auto& points, auto&) { f (points, (size_t) i); });
            };
        }

        juce::PopupMenu createPointMenu (int i)
        {
            const auto isLast = getPoint (i + 1) == nullptr;
            const auto isHeld = getPoint (i)->bend == song::hold;
            const auto changePoint = forPoint (i);
            juce::PopupMenu menu;
            menu.addItem ("Linje til neste punkt", ! isLast, ! isLast && ! isHeld, [changePoint, isHeld]
            {
                if (isHeld)
                    changePoint ([] (auto& points, size_t p) { points[p].bend = 0.0; });
            });
            menu.addItem ("Hold verdien til neste punkt", ! isLast, ! isLast && isHeld, [changePoint] { changePoint ([] (auto& points, size_t p) { points[p].bend = song::hold; }); });
            menu.addSeparator();
            menu.addItem (theme::utf8 ("Skriv inn verdi …"), [safe = SafePointer<CurvePanel> (this), i] { if (safe != nullptr) safe->askForValue (i); });

            // A curve has one point at least.
            menu.addItem ("Slett punktet", getCurve().points.size() > 1, false, [changePoint] { changePoint ([] (auto& points, size_t p) { points.erase (points.begin() + (int) p); }); });
            return menu;
        }

        void askForValue (int i)
        {
            if (getPoint (i) == nullptr)
                return;

            const auto old = juce::String (getPoint (i)->value * 100.0, 1).replaceCharacter ('.', ',');
            actions::askForName (this, "Verdi i prosent av knotten", old, [changePoint = forPoint (i)] (juce::String text)
            {
                if (text.containsAnyOf ("0123456789"))
                    changePoint ([value = juce::jlimit (0.0, 1.0, text.replaceCharacter (',', '.').getDoubleValue() / 100.0)] (auto& points, size_t p) { points[p].value = value; });
            });
        }

        /** Kept, because a VST3 can be slow to answer, and the window is drawn again for every step of the playhead. */
        const juce::String& getAxisLabel (int i)
        {
            if (axisLabels.empty())
                for (int k = 0; k <= 4; ++k)
                    axisLabels.push_back (actions::describeValue (session, getCurve().target, k / 4.0));

            return axisLabels[(size_t) i];
        }

        juce::Path createPath (const std::vector<song::Point>& points, float from, float to) const
        {
            const auto origin = getOrigin();
            const auto toY = [&] (double songBeat) { return valueToY (song::getValue (points, songBeat - origin)); };
            juce::Path path;
            path.startNewSubPath (from, toY (getClip()->startBeat));

            for (size_t i = 0; i < points.size(); ++i)
            {
                const auto x = (float) beatToX (origin + points[i].beat);

                if (i > 0 && (float) beatToX (origin + points[i - 1].beat) >= to)
                    break;

                if (i > 0 && points[i - 1].bend == song::hold)
                {
                    if (x > from)
                        path.lineTo (juce::jmin (x, to), valueToY (points[i - 1].value));
                }
                // A bent line in short pieces, and a straight one in one.
                else if (i > 0 && points[i - 1].bend != 0.0 && points[i - 1].value != points[i].value)
                {
                    const auto start = juce::jmax (from, (float) beatToX (origin + points[i - 1].beat), (float) axisWidth - 4.0f);

                    for (auto step = start + 3.0f; step < juce::jmin (x, to, (float) getWidth() + 4.0f); step += 3.0f)
                        path.lineTo (step, toY (xToBeat (step)));
                }

                if (x > from && x < to + 0.01f)
                    path.lineTo (juce::jmin (x, to), valueToY (points[i].value));
            }

            // With a step at the very end, because that is what stays after the clip
            path.lineTo (to, toY (getClip()->startBeat + getClip()->length + 1.0e-6));
            return path;
        }

        void drawGrid (juce::Graphics& g, juce::Rectangle<int> area) const
        {
            const auto first = juce::jmax (0, (int) xToBeat (area.getX()));

            if (beatWidth > 7.0)
            {
                g.setColour (juce::Colour (0xff191a1c));

                for (int beat = first; beatToX (beat) < area.getRight(); ++beat)
                    g.fillRect (juce::roundToInt (beatToX (beat)), area.getY(), 1, area.getHeight());
            }

            int every = 1;

            while (beatWidth * 4.0 * every < 40.0)
                every *= 2;

            g.setFont (theme::font (12.0f));

            for (int i = first / 4 / every * every; beatToX (i * 4.0) < area.getRight(); i += every)
            {
                const auto x = juce::roundToInt (beatToX (i * 4.0));
                g.setColour (juce::Colour (0xff27282b));
                g.fillRect (x, area.getY(), 1, area.getHeight());
                g.setColour (theme::textDim);
                g.drawText (juce::String (i + 1), x + 5, 0, 40, rulerHeight, juce::Justification::centredLeft, false);
            }
        }

        /** What the point is worth, and where it is. */
        void drawLabel (juce::Graphics& g, int i)
        {
            const auto& p = *getPoint (i);
            const auto text = actions::describeValue (session, getCurve().target, p.value) + "   " + describePosition (getOrigin() + p.beat);
            const auto font = theme::font (12.0f, true);
            const auto width = theme::textWidth (font, text) + 16;
            const auto at = getPosition (i).toInt();
            auto r = juce::Rectangle<int> (width, 22).withCentre ({ at.x, at.y - 22 });
            r = r.constrainedWithin (getArea().reduced (2));

            if (r.contains (at))
                r.setY (at.y + 12);

            g.setColour (juce::Colour (0xff232427));
            g.fillRoundedRectangle (r.toFloat(), 3.0f);
            g.setColour (juce::Colour (0xff3a3b3f));
            g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 3.0f, 1.0f);
            g.setColour (theme::text);
            g.setFont (font);
            g.drawText (text, r, juce::Justification::centred, false);
        }

        void setHovered (Part p)
        {
            if (std::exchange (hovered, p) != p)
                repaint();
        }

        /** The whole clip, from edge to edge. */
        void showClip()
        {
            needsFit = getArea().getWidth() <= 50;

            if (const auto* clip = getClip())
            {
                beatWidth = juce::jlimit (1.0, 400.0, (getArea().getWidth() - 2.0 * margin) / juce::jmax (1.0, clip->length));
                scrollX = clip->startBeat * beatWidth;
                updateScrollBar();
            }
        }

        void zoom (double factor, double around)
        {
            const auto beat = xToBeat (around);
            beatWidth = juce::jlimit (1.0, 400.0, beatWidth * factor);
            scrollX = beat * beatWidth - around + axisWidth + margin;
            updateScrollBar();
        }

        void updateScrollBar()
        {
            const auto* clip = getClip();
            const auto view = (double) juce::jmax (1, getArea().getWidth());
            const auto end = juce::jmax (song::getLength (session.getSong()), clip != nullptr ? clip->startBeat + clip->length : 0.0) + 16.0;
            const auto wide = juce::jmax (view, end * beatWidth + 2.0 * margin);
            scrollX = juce::jlimit (0.0, wide - view, scrollX);
            bar.setRangeLimits (0.0, wide, juce::dontSendNotification);
            bar.setCurrentRange (scrollX, view, juce::dontSendNotification);
            repaint();
        }

        void scrollBarMoved (juce::ScrollBar*, double start) override
        {
            scrollX = start;
            repaint();
        }

        void engineWillStop() override
        {
            action = Action::none;
            hovered = held = {};
        }

        void songChanged() override
        {
            axisLabels.clear();

            if (getPoint (hovered.point) == nullptr)
                hovered = {};

            if (getClip() == nullptr && action != Action::pan)
                action = Action::none;

            updateScrollBar();
        }

        void selectionChanged() override
        {
            if (std::exchange (shownClip, session.getCurveClip()) != session.getCurveClip())
            {
                hovered = held = {};
                action = Action::none;
                axisLabels.clear();
                showClip();
            }

            repaint();
        }

        void playheadMoved() override
        {
            const auto x = getClip() != nullptr && session.isSongMode() ? juce::roundToInt (beatToX (session.getPosition())) : -1;

            if (const auto old = std::exchange (playheadX, x); old != x)
                for (auto each : { old, x })
                    repaint (each - 1, rulerHeight, 3, getHeight());
        }

        struct Toolbar : public juce::Component
        {
            explicit Toolbar (CurvePanel& p) : owner (p)     { setInterceptsMouseClicks (false, true); }

            void resized() override
            {
                auto r = getLocalBounds().withSizeKeepingCentre (getWidth(), 28);
                const auto snapWidth = owner.snapButton.getIdealWidth();

                for (auto* b : { &owner.zoomIn, &owner.zoomOut })
                {
                    b->setVisible (getWidth() > 72);
                    b->setBounds (r.removeFromRight (30).reduced (1, 0));
                }

                owner.snapButton.setVisible (getWidth() > snapWidth + 76);
                r.removeFromRight (6);
                owner.snapButton.setBounds (r.removeFromRight (snapWidth));
            }

            CurvePanel& owner;
        };

        Session& session;
        std::function<void (juce::PopupMenu)> showMenu;
        juce::ScrollBar bar { false };
        SnapButton snapButton { 1.0 };
        KeyButton zoomOut { theme::Icon::zoomOut, "Zoom ut (Ctrl + hjul)" }, zoomIn { theme::Icon::zoomIn, "Zoom inn (Ctrl + hjul)" };
        Toolbar toolbar { *this };
        double beatWidth = 17.5, scrollX = 0.0, panStart = 0.0;

        // The drag that is going on
        song::Point before;
        double lengthBefore = 0.0, room = 0.0;
        juce::Point<double> grabbed;                ///< from the mouse to the point, in beats and value
        bool hasMovedX = false, hasMovedY = false, canExtend = false;

        std::vector<juce::String> axisLabels;
        Action action = Action::none;
        Part hovered, held;
        int shownClip = 0, playheadX = -1;
        bool needsFit = true;
    };
}

std::unique_ptr<Panel> createCurvePanel (Session& s, std::function<void (juce::PopupMenu)> showMenu)
{
    return std::make_unique<CurvePanel> (s, std::move (showMenu));
}
}
