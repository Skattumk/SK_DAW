// SPDX-License-Identifier: AGPL-3.0-only
#include "ui/Panels.h"
#include "ui/Actions.h"
#include "ui/EditTools.h"
#include "ui/HintBar.h"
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

    /** The shapes of the sound files in the playlist. They are read in the background. */
    class Waveforms : private juce::ChangeListener
    {
    public:
        Waveforms (Session& s, std::function<void()> changed) : session (s), onChange (std::move (changed)) {}
        ~Waveforms() override       { clear(); }

        /** nullptr if the file is not there, or cannot be read. */
        juce::AudioThumbnail* get (const std::string& sound)
        {
            auto& entry = shapes[sound];

            // Not on every paint: the file can be on a slow disk. It can also come back, or be exported again.
            if (const auto now = juce::Time::getMillisecondCounter(); entry.lastLook == 0 || now - entry.lastLook > 3000)
            {
                entry.lastLook = juce::jmax ((juce::uint32) 1, now);
                const auto file = session.getSoundFile (sound);
                const auto time = file.existsAsFile() ? file.getLastModificationTime() : juce::Time();

                if (std::exchange (entry.time, time) != time)
                {
                    remove (entry);

                    // The length is checked here too, because a thumbnail would believe anything.
                    if (time != juce::Time() && session.getSeconds (sound) > 0.0)
                    {
                        entry.shape = std::make_unique<juce::AudioThumbnail> (256, session.getFormats(), cache);
                        entry.shape->addChangeListener (this);
                        entry.shape->setSource (new juce::FileInputSource (file, true));
                    }
                }
            }

            return entry.shape.get();
        }

        void clear()
        {
            for (auto& entry : shapes)
                remove (entry.second);

            shapes.clear();
        }

    private:
        struct Entry
        {
            std::unique_ptr<juce::AudioThumbnail> shape;
            juce::Time time;
            juce::uint32 lastLook = 0;
        };

        void remove (Entry& entry)
        {
            if (entry.shape != nullptr)
                entry.shape->removeChangeListener (this);

            entry.shape = nullptr;
        }

        void changeListenerCallback (juce::ChangeBroadcaster*) override     { onChange(); }

        Session& session;
        std::function<void()> onChange;
        juce::AudioThumbnailCache cache { 64 };
        std::map<std::string, Entry> shapes;
    };

    /** Volume, pan and mixer track of a sound file in the playlist. */
    class AudioSettings : public juce::Component
    {
    public:
        AudioSettings (Session& s, int audioIndex) : session (s), audio (audioIndex)
        {
            pan.setTypedInPercent();
            const auto& a = session.getSong().audio[(size_t) audio];
            volume.setNormalisableRange (knobVolumeRange());
            volume.setValue (a.volumeDb, juce::dontSendNotification);
            volume.textFromValueFunction = [] (double v) { return theme::describeDb (v) + " dB"; };
            volume.onValueChange = [this] { change ([v = volume.getValue()] (song::Audio& x) { x.volumeDb = v; }); };
            pan.setValue (a.pan, juce::dontSendNotification);
            pan.getProperties().set ("bipolar", true);
            pan.onValueChange = [this] { change ([v = pan.getValue()] (song::Audio& x) { x.pan = v; }); };

            for (int i = 0; i < (int) session.getSong().inserts.size(); ++i)
                insert.addItem (juce::String::fromUTF8 (song::getInsertName (session.getSong(), i).c_str()) + " ", i + 1);

            insert.setSelectedItemIndex (a.insert, juce::dontSendNotification);
            insert.onChange = [this] { change ([i = insert.getSelectedItemIndex()] (song::Audio& x) { x.insert = juce::jmax (0, i); }); };

            for (juce::Component* c : { (juce::Component*) &volume, (juce::Component*) &pan, (juce::Component*) &insert })
                addAndMakeVisible (c);

            for (auto* k : { &volume, &pan })
                k->getProperties().set ("lit", true);

            setSize (250, 104);
        }

        void resized() override
        {
            volume.setBounds (16, 26, 46, 46);
            pan.setBounds (78, 26, 46, 46);
            insert.setBounds (140, 34, 96, 28);
        }

        void paint (juce::Graphics& g) override
        {
            g.setFont (theme::font (12.0f));
            g.setColour (theme::textDim);
            g.drawText ("Volume", 8, 6, 62, 16, juce::Justification::centred);
            g.drawText ("Pan", 70, 6, 62, 16, juce::Justification::centred);
            g.drawText ("Mixer track", 140, 6, 96, 16, juce::Justification::centredLeft);
            g.setColour (theme::text);
            g.drawText (volume.textFromValueFunction (volume.getValue()), 8, 76, 62, 16, juce::Justification::centred);
        }

    private:
        void change (const std::function<void (song::Audio&)>& f)
        {
            session.change ([&] (song::Song& s)
            {
                if (audio < (int) s.audio.size())
                    f (s.audio[(size_t) audio]);
            });
            repaint();
        }

        Session& session;
        const int audio;
        Knob volume { session, "Volume", -60.0, 6.0, 0.0, false }, pan { session, "Pan", -1.0, 1.0, 0.0, true };
        juce::ComboBox insert;
    };

    class PlaylistPanel : public Panel,
                          public juce::DragAndDropTarget,
                          public juce::FileDragAndDropTarget,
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

            setHint (*this, theme::utf8 ("Click to place the pattern  ·  Right-click to delete  ·  Drag an edge to resize  ·  Shift+drag to copy  ·  Ctrl+drag to select  ·  Double-click a clip to edit it"));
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
                g.drawText (juce::String::fromUTF8 (song::getTrackName (song, i).c_str()), 14, y, headerWidth - 70, laneHeight, juce::Justification::centredLeft);
            }
        }

        void mouseMove (const juce::MouseEvent& e) override
        {
            const auto* p = findPlacement (e.getPosition());
            using Cursor = juce::MouseCursor;
            showSlice (p != nullptr && tools.get() == Tool::slice ? p : nullptr, e);
            setMouseCursor (p == nullptr || tools.get() == Tool::remove ? Cursor::NormalCursor
                             : tools.get() == Tool::slice ? Cursor::IBeamCursor
                             : canTrim() && getEdgeAt (*p, e.x) != Edge::none ? Cursor::LeftRightResizeCursor
                             : isOnMenu (*p, e.getPosition()) ? Cursor::PointingHandCursor : Cursor::DraggingHandCursor);
        }

        void mouseExit (const juce::MouseEvent& e) override     { showSlice (nullptr, e); }

        void mouseDown (const juce::MouseEvent& e) override
        {
            action = Action::none;
            isStill = false;

            if (e.x < headerWidth)
            {
                if (const auto lane = getLaneAt (e.y); lane >= 0 && e.mods.isPopupMenu())
                {
                    juce::PopupMenu menu;
                    const auto count = (int) session.getSong().tracks.size();
                    const auto edit = [this] (std::function<void (song::Song&)> f) { return [this, f = std::move (f)] { session.change (f); }; };
                    menu.addItem (theme::utf8 ("Rename…"), [this, lane] { actions::renameTrack (session, lane, this); });
                    menu.addSeparator();
                    menu.addItem ("Insert track above", edit ([lane] (song::Song& s) { song::insertTrack (s, lane); }));
                    menu.addItem ("Insert track below", edit ([lane] (song::Song& s) { song::insertTrack (s, lane + 1); }));
                    menu.addItem ("Move up", lane > 0, false, edit ([lane] (song::Song& s) { song::moveTrack (s, lane, lane - 1); }));
                    menu.addItem ("Move down", lane + 1 < count, false, edit ([lane] (song::Song& s) { song::moveTrack (s, lane, lane + 1); }));
                    menu.addSeparator();
                    menu.addItem ("Delete track and its clips", count > 1, false, edit ([lane] (song::Song& s) { song::removeTrack (s, lane); }));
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

            if (clip != nullptr && ! e.mods.isAnyModifierKeyDown() && isOnMenu (*clip, e.getPosition()))
                return showClipMenu (*clip);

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

            if (tools.get() == Tool::slice)
            {
                if (clip != nullptr)
                    session.change ([id = clip->id, at = getSliceBeat (*clip, e)] (song::Song& s) { song::sliceClip (s, id, at); });

                showSlice (nullptr, e);
                return;
            }

            session.beginGesture();

            if (tools.get() == Tool::mute)
            {
                action = Action::mute;
                muteTo = clip == nullptr || ! clip->mute;
                return muteAt (e.getPosition());
            }

            if (clip != nullptr)
            {
                heldId = clip->id;
                const auto edge = canTrim() && ! e.mods.isShiftDown() ? getEdgeAt (*clip, e.x) : Edge::none;

                if (clip->kind == song::Placement::Kind::pattern)
                    session.selectPattern (clip->item);

                if (selected.count (heldId) == 0)
                    selected = tools.get() == Tool::select ? song::Ids { heldId } : song::Ids();

                moving = selected.empty() ? song::Ids { heldId } : selected;

                // A click is not a drag. A clip that has been put in its place by hand must not jump to the grid.
                isStill = true;
                leavesCopies = e.mods.isShiftDown();
                startMoving (beat, lane);

                if (edge != Edge::none)
                    action = edge == Edge::start ? Action::trimStart : Action::trimEnd;

                return;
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

            if (isStill && (action == Action::move || action == Action::trimStart || action == Action::trimEnd))
            {
                if (e.getDistanceFromDragStart() < 4)
                    return;

                isStill = false;

                if (std::exchange (leavesCopies, false))
                {
                    leaveCopies();
                    original = session.getSong().playlist;
                }
            }

            switch (action)
            {
                case Action::pan:
                    scrollX = panStart.x - e.getDistanceFromDragStartX();
                    scrollY = panStart.y - e.getDistanceFromDragStartY();
                    updateScrollBars();
                    userHasScrolled();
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
                        const auto next = last->startBeat + song::getLength (session.getSong(), *last);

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

                    // A clip that is off the grid stays as far off it.
                    const auto isOnGrid = std::abs (snapButton.round (held->startBeat, {}) - held->startBeat) < 0.001;
                    const auto distance = isOnGrid ? snapped (held->startBeat + beat - grabBeat, e.mods) - held->startBeat : snapButton.round (beat - grabBeat, e.mods);
                    session.change ([&, this] (song::Song& s)
                    {
                        putBack (s);
                        song::moveClips (s.playlist, moving, distance, lane - grabLane, (int) s.tracks.size());
                    });
                    break;
                }

                case Action::trimStart:
                case Action::trimEnd:
                {
                    const auto held = std::find_if (original.begin(), original.end(), [this] (auto& p) { return p.id == heldId; });

                    if (held == original.end())
                        break;

                    session.change ([&, this] (song::Song& s)
                    {
                        putBack (s);
                        const bool isEnd = action == Action::trimEnd;
                        const auto start = held->startBeat, end = start + song::getLength (s, *held);
                        const auto step = getFineStep (isEnd ? beat - start : end - beat, e.mods);
                        const auto to = step > 0.0 ? std::round (beat / step) * step : beat;
                        song::trimClips (s, moving, isEnd ? 0.0 : to - start, isEnd ? to - end : 0.0, step);
                    });
                    break;
                }

                case Action::none:      break;
            }
        }

        void mouseUp (const juce::MouseEvent& e) override
        {
            if (action == Action::move || action == Action::trimStart || action == Action::trimEnd || action == Action::erase || action == Action::loop || action == Action::mute || action == Action::paint)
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
                if (clip->kind == song::Placement::Kind::audio)
                    return showAudioSettings (*clip);

                if (clip->kind == song::Placement::Kind::automation)
                    return session.editCurve (clip->id);

                session.selectPattern (clip->item);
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
            userHasScrolled();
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
            add ("Select all clips", "Ctrl+A", true, [this] { handleKey (juce::KeyPress ('a', ctrl, 0)); });
            add ("Copy clips", "Ctrl+C", any, [this] { handleKey (juce::KeyPress ('c', ctrl, 0)); });
            add ("Paste clips", "Ctrl+V", true, [this] { handleKey (juce::KeyPress ('v', ctrl, 0)); });
            add ("Duplicate clips", "Ctrl+B", any, [this] { handleKey (juce::KeyPress ('b', ctrl, 0)); });
            add (theme::utf8 ("Make clips unique"), "Ctrl+U", any, [this] { makeUnique(); });
        }

    private:
        enum class Action { none, move, erase, loop, seek, pan, select, mute, paint, trimStart, trimEnd };
        enum class Edge { none, start, end };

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

        bool canTrim() const        { return tools.get() == Tool::draw || tools.get() == Tool::paint || tools.get() == Tool::select; }

        Edge getEdgeAt (const song::Placement& p, int x) const
        {
            // A narrow clip can be made longer, and moved with the rest of it.
            const auto b = getBounds (p);
            const bool isNarrow = b.getWidth() < 24.0f;
            return ! isNarrow && (float) x < b.getX() + 6.0f ? Edge::start
                    : (float) x >= b.getRight() - (isNarrow ? b.getWidth() / 3.0f : 6.0f) ? Edge::end : Edge::none;
        }

        bool isOnMenu (const song::Placement& p, juce::Point<int> at) const
        {
            const auto b = getBounds (p);
            return hasMenu (b) && ! isRepeat (p) && getMenuArea (b).withTrimmedLeft (4.0f).contains (at.toFloat());
        }

        /** The grid, or a finer one when something is shorter than its steps. 0 is no grid. */
        double getFineStep (double length, const juce::ModifierKeys& mods) const
        {
            auto step = mods.isAltDown() ? 0.0 : snapButton.get();

            while (step > length && step > song::shortestClip)
                step /= 4.0;

            return step;
        }

        /** On the grid, but always inside the clip. */
        double getSliceBeat (const song::Placement& p, const juce::MouseEvent& e) const
        {
            const auto beat = xToBeat (e.x), end = p.startBeat + song::getLength (session.getSong(), p);

            for (auto step = getFineStep (end - p.startBeat, e.mods); step >= song::shortestClip / 4.0; step /= 4.0)
                if (const auto at = std::round (beat / step) * step; at > p.startBeat + 0.01 && at < end - 0.01)
                    return at;

            return beat;
        }

        /** Where the clip would be divided. */
        void showSlice (const song::Placement* p, const juce::MouseEvent& e)
        {
            const auto line = p != nullptr ? juce::Rectangle<int> (juce::roundToInt (beatToX (getSliceBeat (*p, e))), getLaneY (p->track) + 1, 1, laneHeight - 3) : juce::Rectangle<int>();

            if (const auto old = std::exchange (sliceLine, line); old != line)
                for (auto& r : { old, line })
                    repaint (r.expanded (1));
        }

        static bool hasMenu (juce::Rectangle<float> b)                              { return b.getWidth() > 44.0f; }
        static juce::Rectangle<float> getMenuArea (juce::Rectangle<float> b)        { return { b.getX() + 2.0f, b.getY(), 14.0f, 15.0f }; }

        void showClipMenu (const song::Placement& p)
        {
            juce::PopupMenu menu;
            const auto item = p.item, id = p.id;
            const auto ids = selected.count (id) > 0 ? selected : song::Ids { id };
            const bool isAudio = p.kind == song::Placement::Kind::audio;

            if (isAudio)
            {
                menu.addItem (theme::utf8 ("Volume, pan and routing…"), [this, id] { if (const auto* q = findId (id)) showAudioSettings (*q); });
                menu.addItem (theme::utf8 ("Rename…"), [this, item] { if (item < (int) session.getSong().audio.size()) actions::renameAudio (session, item, this); });
                juce::PopupMenu tempo;
                actions::addTempoItems (tempo, session, id, this);
                menu.addSubMenu ("Tempo and length", tempo);
                menu.addItem ("Show file", [this, item] { if (item < (int) session.getSong().audio.size()) session.getSoundFile (session.getSong().audio[(size_t) item].sound).revealToUser(); });
            }
            else if (p.kind == song::Placement::Kind::automation)
            {
                menu.addItem ("Edit curve", [this, id] { if (findId (id) != nullptr) session.editCurve (id); });
                menu.addItem (theme::utf8 ("Rename…"), [this, item] { if (item < (int) session.getSong().automation.size()) actions::renameAutomation (session, item, this); });
            }
            else
            {
                session.selectPattern (item);
                menu.addItem ("Edit pattern", [this, item] { session.selectPattern (item); openPattern(); });
                menu.addItem (theme::utf8 ("Rename pattern…"), [this, item] { session.selectPattern (item); actions::renamePattern (session, this); });
            }

            menu.addSeparator();
            menu.addItem (theme::utf8 ("Make unique"), [this, ids] { selected = ids; makeUnique(); });
            menu.addItem ("Mute", true, p.mute, [this, ids, on = ! p.mute]
            {
                session.change ([&] (song::Song& s) { for (auto& q : s.playlist) q.mute = ids.count (q.id) > 0 ? on : q.mute; });
            });
            menu.addItem ("Delete", [this, ids] { session.change ([&] (song::Song& s) { song::removeClips (s.playlist, ids); }); });
            menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition().withDeletionCheck (*this));
        }

        void showAudioSettings (const song::Placement& p)
        {
            juce::CallOutBox::launchAsynchronously (std::make_unique<AudioSettings> (session, p.item), localAreaToGlobal (getBounds (p).getSmallestIntegerContainer().getIntersection (getLocalBounds())), nullptr);
        }

        //==============================================================================
        // Sounds from the library or from Explorer

        bool isInterestedInDragSource (const SourceDetails& d) override
        {
            const auto text = d.description.toString();
            return text.startsWith ("sound:") && ! Session::isSynth (text.fromFirstOccurrenceOf (":", false, false).toStdString());
        }

        void itemDragMove (const SourceDetails& d) override     { showDrop (d.localPosition); }
        void itemDragExit (const SourceDetails&) override       { showDrop ({ -1, -1 }); }

        void itemDropped (const SourceDetails& d) override
        {
            const auto text = d.description.toString().fromFirstOccurrenceOf (":", false, false);
            drop ({ { text.upToFirstOccurrenceOf ("\n", false, false).toStdString(), text.fromFirstOccurrenceOf ("\n", false, false) } }, d.localPosition);
        }

        bool isInterestedInFileDrag (const juce::StringArray& files) override
        {
            return std::any_of (files.begin(), files.end(), [] (auto& f) { return Session::isSoundFile (juce::File (f)); });
        }

        void fileDragMove (const juce::StringArray&, int x, int y) override     { showDrop ({ x, y }); }
        void fileDragExit (const juce::StringArray&) override                   { showDrop ({ -1, -1 }); }

        void filesDropped (const juce::StringArray& files, int x, int y) override
        {
            std::vector<std::pair<std::string, juce::String>> sounds;

            for (auto& f : files)
                if (Session::isSoundFile (juce::File (f)))
                    sounds.emplace_back (juce::File (f).getFullPathName().toStdString(), juce::File (f).getFileNameWithoutExtension());

            drop (sounds, { x, y });
        }

        /** Below each other, from the track under the mouse. */
        void drop (const std::vector<std::pair<std::string, juce::String>>& sounds, juce::Point<int> at)
        {
            showDrop ({ -1, -1 });
            auto lane = getLaneAt (at.y);
            const auto beat = snapButton.floor (xToBeat (at.x), {});
            juce::StringArray failed;
            session.beginGesture();

            for (auto& [sound, name] : sounds)
            {
                if (actions::addAudio (session, sound, name, beat, lane < 0 ? song::getFreeTrack (session.getSong()) : lane) == 0)
                    failed.add (name);
                else if (lane >= 0)
                    ++lane;
            }

            session.endGesture();

            if (! failed.isEmpty())
                juce::AlertWindow::showAsync (juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::NoIcon).withTitle ("Cannot read audio")
                                                  .withMessage (failed.joinIntoString ("\n", 0, 12)).withButton ("OK", 0).withAssociatedComponent (this), [] (int) {});
        }

        /** Where a sound will land. */
        void showDrop (juce::Point<int> at)
        {
            if (std::exchange (dropAt, at) != at)
                repaint();
        }

        void startMoving (double beat, int lane)
        {
            action = Action::move;
            original = session.getSong().playlist;
            grabBeat = beat;
            grabLane = lane;
        }

        /** What is dragged goes back to where it was at first. The rest stays as it is, because a recording can have ended in the meantime. */
        void putBack (song::Song& s) const
        {
            for (auto& p : s.playlist)
                if (moving.count (p.id) > 0)
                    if (const auto it = std::find_if (original.begin(), original.end(), [&p] (auto& q) { return q.id == p.id; }); it != original.end())
                        p = *it;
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

        void copy()         { clipboard = song::copy (session.getSong(), selected); }

        void paste()
        {
            if (! clipboard.clips.empty())
                session.change ([this] (song::Song& s) { selected = song::pasteClips (s, clipboard); });
        }

        juce::Rectangle<float> getBounds (const song::Placement& p) const
        {
            const auto length = song::getLength (session.getSong(), p);
            const auto x = std::round (beatToX (p.startBeat)), end = std::round (beatToX (p.startBeat + length));

            // Something is always left to take hold of.
            return { (float) x + 1.0f, (float) getLaneY (p.track) + 1.0f, juce::jmax (4.0f, (float) (end - x) - 1.0f), (float) laneHeight - 3.0f };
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

        /** There is always room for more. A recording can go on past the end of the song. */
        double getEndBeat() const
        {
            const auto end = juce::jmax (song::getLength (session.getSong()), session.isPlaying() ? session.getPosition() : 0.0, session.liveClip ? session.liveClip->endBeat : 0.0);
            return juce::jmax (64.0, std::ceil (end / 4.0) * 4.0 + 32.0);
        }

        void zoomCentre (double factor)     { zoom (factor, (double) lanes.getWidth() / 2.0); }
        void setZoom (double width)         { zoomCentre (width / beatWidth); }

        void showRange (double from, double to)
        {
            beatWidth = juce::jlimit (3.0, 160.0, (lanes.getWidth() - leftGap - 12) / juce::jmax (1.0, to - from));
            scrollX = from * beatWidth;
            updateScrollBars();
            userHasScrolled();
        }

        void showLane (int lane)
        {
            const auto top = (double) lane * laneHeight, height = (double) (lanes.getHeight() - rulerHeight);
            scrollY = juce::jlimit (juce::jmin (top, top + laneHeight - height), top, scrollY);
            updateScrollBars();
        }

        void showSelection()
        {
            double from = song::maxSongBeats, to = 0.0;

            for (auto& p : session.getSong().playlist)
                if (selected.count (p.id) > 0)
                {
                    from = juce::jmin (from, p.startBeat);
                    to = juce::jmax (to, p.startBeat + song::getLength (session.getSong(), p));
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
            userHasScrolled();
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
            userHasScrolled();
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

            if (session.liveClip)
                drawLiveClip (g, *session.liveClip);
            else if (song.playlist.empty())
            {
                g.setColour (theme::textDim);
                g.setFont (theme::font (14.0f));
                g.drawText ("Click to place " + juce::String::fromUTF8 (song.patterns[(size_t) session.getPattern()].name.c_str()) + ", or drag in sounds from the browser",
                            area.withTrimmedTop (rulerHeight), juce::Justification::centred, true);
            }

            if (const auto lane = getLaneAt (dropAt.y); lane >= 0 && dropAt.x >= headerWidth)
            {
                g.setColour (theme::accent());
                g.fillRect (juce::roundToInt (beatToX (snapButton.floor (xToBeat (dropAt.x), {}))), getLaneY (lane), 2, laneHeight);
            }

            g.setColour (juce::Colours::white);
            g.fillRect (sliceLine);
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

        std::pair<const std::string*, int> getLooks (const song::Placement& p) const
        {
            const auto& song = session.getSong();
            const auto item = (size_t) p.item;

            switch (p.kind)
            {
                case song::Placement::Kind::audio:          return { &song.audio[item].name, song.audio[item].colour };
                case song::Placement::Kind::automation:     return { &song.automation[item].name, song.automation[item].colour };
                case song::Placement::Kind::pattern:        break;
            }

            return { &song.patterns[item].name, song.patterns[item].colour };
        }

        /** One corner for every three pixels is enough at this size. */
        void drawCurve (juce::Graphics& g, const song::Placement& p, juce::Rectangle<float> area, const theme::Tone& tone) const
        {
            const auto& points = session.getSong().automation[(size_t) p.item].points;
            const auto shown = area.getIntersection (g.getClipBounds().toFloat().expanded (4.0f, 0.0f));

            if (shown.isEmpty())
                return;

            const auto toY = [&] (float x) { return area.getBottom() - (float) song::getValue (points, p.offset + (x - area.getX()) / beatWidth) * area.getHeight(); };
            juce::Path line;
            line.startNewSubPath (shown.getX(), toY (shown.getX()));

            for (auto x = shown.getX() + 3.0f; x < shown.getRight(); x += 3.0f)
                line.lineTo (x, toY (x));

            line.lineTo (shown.getRight(), toY (shown.getRight()));
            auto fill = line;
            fill.lineTo (shown.getRight(), area.getBottom());
            fill.lineTo (shown.getX(), area.getBottom());
            fill.closeSubPath();
            g.setColour (tone.strip.withAlpha (0.5f));
            g.fillPath (fill);
            g.setColour (tone.ink);
            g.strokePath (line, juce::PathStrokeType (1.4f));
        }

        void drawClip (juce::Graphics& g, const song::Placement& p, juce::Rectangle<float> b)
        {
            const auto& song = session.getSong();
            const auto [name, colour] = getLooks (p);
            const auto& tone = theme::tone (colour);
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
                auto title = b.withHeight (15.0f);
                title.setRight (juce::jmin (title.getRight(), (float) lanes.getRight()));       // so that what is at the right shows on a long clip too

                // The tempo in the file, and the one it is played at
                if (p.kind == song::Placement::Kind::audio)
                    if (const auto& audio = song.audio[(size_t) p.item]; std::abs (song::getSpeed (song, audio) - 1.0) > 5.0e-4 && title.getWidth() > 150.0f)
                    {
                        // Until there is a copy, it has the wrong pitch, and that should not be a riddle.
                        const auto state = session.getCopyState (p.id);
                        using State = stretcher::Copy::State;
                        const auto text = state == State::waiting ? theme::utf8 ("stretching…") : state == State::failed ? "cannot stretch"
                                                                                               : actions::describeTempo (audio.bpm) + theme::utf8 (" → ") + actions::describeTempo (song.bpm);
                        g.setFont (theme::font (11.0f));
                        g.drawText (text, title.removeFromRight (state == State::failed ? 100.0f : 74.0f).withTrimmedRight (6.0f), juce::Justification::centredRight, false);
                    }

                g.setFont (theme::font (12.0f, true));
                g.drawText (juce::String::fromUTF8 (name->c_str()), title.withTrimmedLeft (hasMenu (b) ? 16.0f : 6.0f).withTrimmedRight (2.0f), juce::Justification::centredLeft, false);

                if (hasMenu (b))
                    theme::drawIcon (g, theme::Icon::down, getMenuArea (b).reduced (1.0f, 1.5f), tone.name.withMultipliedAlpha (0.7f * alpha));
            }

            const auto inside = b.withTrimmedTop (18.0f).withTrimmedBottom (4.0f).reduced (2.0f, 0.0f);
            const auto ink = tone.ink.withMultipliedAlpha (0.82f * alpha);

            if (p.kind == song::Placement::Kind::audio)
                drawWaveform (g, p, b.withTrimmedTop (16.0f).withTrimmedBottom (2.0f), ink);
            else if (p.kind == song::Placement::Kind::automation)
                drawCurve (g, p, b.withTrimmedTop (17.0f).withTrimmedBottom (3.0f), tone);
            else
                drawNotes (g, song.patterns[(size_t) p.item], p.offset, song::getLength (song, p), inside, ink);

            if (selected.count (p.id) > 0)
            {
                g.setColour (theme::accent());
                g.drawRoundedRectangle (b.reduced (0.75f), 3.0f, 1.5f);
            }
        }

        juce::Rectangle<float> getBounds (const Session::LiveClip& c) const
        {
            const auto x = (float) beatToX (c.startBeat), end = (float) beatToX (c.endBeat);
            return { x + 1.0f, (float) getLaneY (c.track) + 1.0f, juce::jmax (1.0f, end - x - 1.0f), (float) laneHeight - 3.0f };
        }

        /** Sound on its way in, in red until it is a clip. */
        void drawLiveClip (juce::Graphics& g, const Session::LiveClip& c)
        {
            const auto b = getBounds (c);
            const auto shown = b.getIntersection (g.getClipBounds().toFloat().expanded (2.0f, 0.0f));

            if (shown.isEmpty())
                return;

            g.setColour (theme::recordRed.darker (1.6f));
            g.fillRoundedRectangle (b, 3.0f);
            juce::Graphics::ScopedSaveState state (g);
            g.reduceClipRegion (shown.getSmallestIntegerContainer());
            g.setColour (theme::recordRed.darker (0.6f));
            g.fillRect (b.withHeight (15.0f));
            g.setColour (juce::Colours::white);
            g.setFont (theme::font (12.0f, true));
            g.drawText ("Recording", b.withHeight (15.0f).withTrimmedLeft (6.0f), juce::Justification::centredLeft, false);

            // One column for each pixel, with the loudest of what is in it.
            const auto area = b.withTrimmedTop (16.0f).withTrimmedBottom (2.0f);
            const auto first = std::lower_bound (c.peaks.begin(), c.peaks.end(), xToBeat ((int) shown.getX() - 1), [] (auto& p, double beat) { return p.first < beat; });
            int column = std::numeric_limits<int>::min();
            float peak = 0.0f;
            const auto drawColumn = [&]
            {
                const auto h = juce::jmax (1.0f, area.getHeight() * juce::jmin (1.0f, peak));
                g.fillRect ((float) column, area.getCentreY() - h / 2.0f, 1.0f, h);
            };
            g.setColour (theme::recordRed.brighter (0.8f));

            for (auto it = first; it != c.peaks.end(); ++it)
            {
                const auto x = (int) beatToX (it->first);

                if (x != column)
                {
                    if (column > std::numeric_limits<int>::min())
                        drawColumn();

                    if ((float) x > shown.getRight() + 1.0f)
                        return;

                    column = x;
                    peak = 0.0f;
                }

                peak = juce::jmax (peak, it->second);
            }
        }

        /** The same pattern right before this one, on the same lane, already shows the name. */
        bool isRepeat (const song::Placement& p) const
        {
            const auto& song = session.getSong();
            return std::any_of (song.playlist.begin(), song.playlist.end(), [&] (auto& q)
            {
                return q.track == p.track && q.kind == p.kind && q.item == p.item
                        && std::abs (q.startBeat + song::getLength (song, q) - p.startBeat) < 0.001;
            });
        }

        void drawWaveform (juce::Graphics& g, const song::Placement& p, juce::Rectangle<float> area, juce::Colour ink)
        {
            const auto& song = session.getSong();
            const auto& sound = song.audio[(size_t) p.item].sound;
            auto* shape = waveforms.get (sound);

            if (shape == nullptr)
            {
                g.setColour (ink);
                g.setFont (theme::font (12.0f));
                g.drawText ("File missing", area.reduced (6.0f, 0.0f), juce::Justification::centredLeft, false);
                return;
            }

            // Only the part that shows, so that a long recording is quick to draw when zoomed in.
            const auto shown = area.getIntersection (g.getClipBounds().toFloat());

            if (shown.isEmpty())
                return;

            const auto seconds = song::fromBeats (song, p, song::getLength (song, p)), perPixel = seconds / area.getWidth();
            const auto from = p.offset + (shown.getX() - area.getX()) * perPixel;
            g.setColour (ink);
            shape->drawChannels (g, shown.getSmallestIntegerContainer(), from, from + shown.getWidth() * perPixel, 0.95f);
        }

        /** For a clip without notes. In the others, the notes say enough. */
        static void drawWheels (juce::Graphics& g, const song::Pattern& pattern, double offset, double length, juce::Rectangle<float> area, juce::Colour ink)
        {
            area.reduce (0.0f, 2.0f);
            g.setColour (ink);

            for (auto& [key, moves] : pattern.wheels)
            {
                const bool isBend = key.second == song::Wheel::bend;
                const auto toY = [&] (double v) { return isBend ? area.getCentreY() - (float) v * area.getHeight() / 2.0f : area.getBottom() - (float) v * area.getHeight(); };
                auto y = toY (song::getWheel (moves, offset));
                juce::Path line;
                line.startNewSubPath (area.getX(), y);

                for (auto& m : moves)
                    if (m.beat > offset && m.beat < offset + length)
                    {
                        const auto x = area.getX() + (float) ((m.beat - offset) / length) * area.getWidth();
                        line.lineTo (x, y);
                        y = toY (m.value);
                        line.lineTo (x, y);
                    }

                line.lineTo (area.getRight(), y);
                g.strokePath (line, juce::PathStrokeType (1.2f));
            }
        }

        /** From `offset` in the pattern, and as many beats as the clip is long. */
        static void drawNotes (juce::Graphics& g, const song::Pattern& pattern, double offset, double length, juce::Rectangle<float> area, juce::Colour ink)
        {
            // Drums get one row per channel, a melody one row per pitch.
            std::vector<int> rows;
            const bool melodic = pattern.notesByChannel.size() == 1;

            for (auto& [channel, notes] : pattern.notesByChannel)
                for (auto& n : notes)
                    rows.push_back (melodic ? -n.pitch : channel);

            if (rows.empty())
                return drawWheels (g, pattern, offset, length, area, ink);

            const auto [low, high] = std::minmax_element (rows.begin(), rows.end());
            const auto count = *high - *low;
            const auto rowHeight = juce::jmin (4.0f, (area.getHeight() - 2.0f) / (float) juce::jmax (1, count));
            const auto top = area.getCentreY() - (rowHeight * (float) count + 2.0f) / 2.0f;

            for (auto& [channel, notes] : pattern.notesByChannel)
                for (auto& n : notes)
                {
                    const auto row = (melodic ? -n.pitch : channel) - *low;

                    if (n.startBeat < offset || n.startBeat >= offset + length)
                        continue;

                    const auto x = area.getX() + (float) ((n.startBeat - offset) / length) * area.getWidth();
                    const auto w = juce::jmax (1.5f, (float) (n.lengthBeats / length) * area.getWidth() - 1.5f);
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
            clipboard = {};
            waveforms.clear();
        }

        void copiesChanged() override       { lanes.repaint(); repaint(); }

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

        bool isPlayheadShown() const
        {
            const auto x = beatToX (session.getPosition()) - headerWidth;
            return x >= 0.0 && x < lanes.getWidth();
        }

        /** Turns the page when the playhead leaves it, and goes back when it stops. */
        void followPlayhead()
        {
            const bool isPlaying = session.isPlaying() && session.isSongMode();

            if (isPlayheadShown())
            {
                follows = true;
            }
            else if (follows && action == Action::none && (isPlaying || wasPlaying))
            {
                const auto before = std::exchange (scrollX, juce::jmax (0.0, session.getPosition()) * beatWidth);

                if (scrollX != before)
                    updateScrollBars();
            }

            wasPlaying = isPlaying;
        }

        /** Whoever has scrolled away to work somewhere else is left alone. */
        void userHasScrolled()      { follows = isPlayheadShown(); }

        void playheadMoved() override
        {
            followPlayhead();
            placePlayhead();

            // The first free track may be further down.
            if (session.liveClip && shownLiveClip.isEmpty())
                showLane (session.liveClip->track);

            // What has come since the last time. All of it when it begins or ends.
            const auto now = session.liveClip ? getBounds (*session.liveClip) : juce::Rectangle<float>();
            const auto fresh = now.getX() == shownLiveClip.getX() ? now.withLeft (juce::jmax (now.getX(), shownLiveClip.getRight() - 12.0f)) : now.getUnion (shownLiveClip);

            if (! fresh.isEmpty() && ! (now == shownLiveClip))
                repaint (fresh.getSmallestIntegerContainer().expanded (2).getIntersection (lanes.getBounds()));

            shownLiveClip = now;
        }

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
        Waveforms waveforms { session, [this] { repaint(); } };
        juce::Point<int> dropAt { -1, -1 };
        juce::Rectangle<int> sliceLine;
        juce::Rectangle<float> shownLiveClip;
        bool follows = true, wasPlaying = false;
        juce::ScrollBar horizontal { false }, vertical { true };
        std::vector<std::unique_ptr<SmallKey>> mutes, solos;
        PatternChooser chooser { session };
        ToolButtons tools { Tool::draw, Tool::paint, Tool::remove, Tool::mute, Tool::slice, Tool::select };
        SnapButton snapButton { 4.0 };
        KeyButton zoomOut { theme::Icon::zoomOut, "Zoom out (Ctrl+wheel)" }, zoomIn { theme::Icon::zoomIn, "Zoom in (Ctrl+wheel)" };
        Toolbar toolbar { *this };

        double beatWidth = 17.5, scrollX = 0.0, scrollY = 0.0;
        Action action = Action::none;
        int heldId = 0, grabLane = 0;
        bool muteTo = true, isStill = false, leavesCopies = false;
        Marquee marquee;
        song::Ids selected, selectedBefore, moving;
        std::vector<song::Placement> original;
        song::Clipboard clipboard;
        double grabBeat = 0.0, loopFrom = 0.0;
        juce::Point<double> panStart;
    };
}

std::unique_ptr<Panel> createPlaylistPanel (Session& s, std::function<void()> openPattern)
{
    return std::make_unique<PlaylistPanel> (s, std::move (openPattern));
}
}
