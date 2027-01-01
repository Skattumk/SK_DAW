// SPDX-License-Identifier: AGPL-3.0-only
#include "ui/Actions.h"
#include "ui/EditTools.h"
#include "ui/HintBar.h"
#include "ui/Panels.h"
#include "ui/PatternChooser.h"

namespace ui
{
namespace
{
    constexpr int rowHeight = 36, nameWidth = 104, knobWidth = 34, insertWidth = 40, footer = 44, top = 20;

    class Rows : public juce::Component,
                 public juce::DragAndDropTarget,
                 public juce::FileDragAndDropTarget,
                 private Session::Listener
    {
    public:
        Rows (Session& s, PluginWindows& w, std::function<void()> open, std::function<void()> search)
            : session (s), windows (w), openNotes (std::move (open)), searchPlugins (std::move (search))
        {
            addAndMakeVisible (addButton);
            addButton.icon = theme::Icon::plus;
            addButton.onClick = [this]
            {
                createMenu ([this] (const std::string& sound, const juce::String& name) { actions::addChannel (session, sound, name); },
                            [this] (const juce::PluginDescription& d) { addPlugin (d); })
                    .showMenuAsync (juce::PopupMenu::Options().withTargetComponent (addButton).withDeletionCheck (*this));
            };
            setHint (*this, theme::utf8 ("Click a step to turn it on or off  ·  Right-click a name for more  ·  Double-click a name to open the piano roll or the plugin"));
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
                pans[i]->setBounds (area.getX(), getRowY ((int) i) + 3, 30, 30);
                volumes[i]->setBounds (area.getX() + knobWidth, getRowY ((int) i) + 3, 30, 30);
            }

            if (showKnobs)
                area.removeFromLeft (knobWidth * 2 + 4);

            area.removeFromRight (insertWidth);
            steps = area;
            const auto groups = juce::jmax (1, getNumSteps() / 4);
            stepWidth = juce::jlimit (8.0f, 30.0f, (float) (steps.getWidth() - (groups - 1) * groupGap) / (float) getNumSteps());
            addButton.setBounds (10, getRowY ((int) pans.size()) + 12, juce::jmin (getWidth() - 20, addButton.getIdealWidth()), 26);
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

                g.drawText ("Mixer", getWidth() - 14 - insertWidth, 0, insertWidth, top, juce::Justification::centredRight, false);
            }

            for (int i = 0; i < (int) song.channels.size(); ++i)
                if (clip.intersects (juce::Rectangle<int> (0, getRowY (i), getWidth(), rowHeight)))
                    drawRow (g, i, song.channels[(size_t) i]);

            if (dropLine >= 0 || dropRow == (int) song.channels.size())
            {
                g.setColour (theme::accent());
                g.fillRect (4, getRowY (dropLine >= 0 ? dropLine : dropRow) - 1, getWidth() - 8, 2);
            }

            for (int i = 0; i < getNumSteps(); ++i)
            {
                g.setColour (i == playingStep ? theme::accent() : juce::Colour (i % 4 == 0 ? 0xff5c5d62 : 0xff3a3b3f));
                g.fillEllipse (juce::Rectangle<float> (4.0f, 4.0f).withCentre ({ getStepBounds (0, i).getCentreX(), (float) getRowY ((int) song.channels.size()) + 6.0f }));
            }
        }

        void mouseMove (const juce::MouseEvent& e) override     { setHovered (getRowAt (e.y)); }
        void mouseExit (const juce::MouseEvent&) override       { setHovered (-1); }

        void mouseDoubleClick (const juce::MouseEvent& e) override
        {
            const auto row = getRowAt (e.y);

            if (row < 0 || e.x < 34 || e.x >= 14 + nameWidth || e.mods.isPopupMenu())
                return;

            if (const auto& instrument = session.getSong().channels[(size_t) row].instrument)
                windows.show (instrument->id);
            else
                openNotes();
        }

        void mouseDown (const juce::MouseEvent& e) override
        {
            const auto row = getRowAt (e.y);
            namePressed = -1;

            if (row < 0)
                return;

            session.selectChannel (row);

            if (e.x < 14 + nameWidth)
            {
                if (e.x < 34)
                {
                    const bool solo = e.mods.isPopupMenu() || e.mods.isCtrlDown();
                    return session.change ([row, solo] (song::Song& s)
                    {
                        auto& c = s.channels[(size_t) row];

                        if (solo)
                            c.solo = ! c.solo;
                        else
                            c.mute = ! c.mute;
                    });
                }

                if (e.mods.isPopupMenu())
                    return showChannelMenu();

                namePressed = row;
                dropLine = -1;

                // A key is held down, so that long sounds stop when the mouse is let go.
                return session.playNote (row, getStepPitch (row));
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
            // A name that is dragged up or down takes the channel along.
            if (namePressed >= 0 && (dropLine >= 0 || std::abs (e.getDistanceFromDragStartY()) > 8))
            {
                dropLine = juce::jlimit (0, (int) session.getSong().channels.size(), (e.y - top + rowHeight / 2) / rowHeight);
                return repaint();
            }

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

            if (const auto row = std::exchange (namePressed, -1); row >= 0)
            {
                session.stopNote();

                if (const auto line = std::exchange (dropLine, -1); line >= 0 && line != row && line != row + 1)
                    actions::moveChannel (session, row, line > row ? line - 1 : line);

                repaint();
            }
        }

        //==============================================================================
        // Sounds from the library or from Explorer. On a row they replace its sound, below the rows they get a new channel.
        bool isInterestedInDragSource (const SourceDetails& d) override       { return d.description.toString().startsWith ("sound:") || d.description.toString().startsWith ("instrument:"); }
        void itemDragMove (const SourceDetails& d) override                 { setDropRow (d.localPosition.y); }
        void itemDragEnter (const SourceDetails& d) override                { setDropRow (d.localPosition.y); }
        void itemDragExit (const SourceDetails&) override                   { setDropRow (-1000); }

        void itemDropped (const SourceDetails& d) override
        {
            const auto text = d.description.toString();
            const auto row = getRowAt (d.localPosition.y);
            setDropRow (-1000);

            if (text.startsWith ("sound:"))
                return dropSound (row, text.fromFirstOccurrenceOf (":", false, false).upToFirstOccurrenceOf ("\n", false, false), text.fromFirstOccurrenceOf ("\n", false, false));

            for (auto& plugin : session.getPluginLibrary().getInstruments())
                if (plugin.createIdentifierString() == text.fromFirstOccurrenceOf (":", false, false))
                    return row < 0 ? addPlugin (plugin) : actions::replaceSound (session, row, plugin);
        }

        bool isInterestedInFileDrag (const juce::StringArray& files) override   { return std::any_of (files.begin(), files.end(), isSoundFile); }
        void fileDragMove (const juce::StringArray&, int, int y) override       { setDropRow (y); }
        void fileDragExit (const juce::StringArray&) override                   { setDropRow (-1000); }

        void filesDropped (const juce::StringArray& files, int, int y) override
        {
            auto row = getRowAt (y);
            setDropRow (-1000);

            for (auto& f : files)
                if (isSoundFile (f))
                {
                    dropSound (row, f, juce::File (f).getFileNameWithoutExtension());
                    row = -1;       // one replaces, the rest are new
                }
        }

        //==============================================================================
        bool handleKey (const juce::KeyPress& k)
        {
            using juce::KeyPress;
            const auto channel = session.getChannel(), pattern = session.getPattern();
            const auto rotate = [&] (int by)
            {
                session.change ([&] (song::Song& s) { song::rotateSteps (s.patterns[(size_t) pattern], channel, by); });
                return true;
            };

            if (isKey (k, KeyPress::upKey))                     return session.selectChannel (channel - 1), true;
            if (isKey (k, KeyPress::downKey))                   return session.selectChannel (channel + 1), true;
            if (isKey (k, KeyPress::upKey, alt))                return actions::moveChannel (session, channel, channel - 1), true;
            if (isKey (k, KeyPress::downKey, alt))              return actions::moveChannel (session, channel, channel + 1), true;
            if (isKey (k, 'c', alt))                            return actions::cloneChannel (session), true;
            if (isKey (k, KeyPress::deleteKey, alt))            return actions::removeChannel (session), true;
            if (isKey (k, KeyPress::leftKey, ctrl | shift))     return rotate (-1);
            if (isKey (k, KeyPress::rightKey, ctrl | shift))    return rotate (1);
            if (isKey (k, 'c', ctrl))                           return copySteps(), true;
            if (isKey (k, 'x', ctrl))                           return copySteps(), setNotes ({}), true;
            if (isKey (k, 'v', ctrl))                           return clipboard ? (pasteSteps(), true) : true;
            if (isKey (k, KeyPress::deleteKey))                 return setNotes ({}), true;

            // 1 to 9 and 0 are the first ten channels.
            for (int i = 0; i < 10 && i < (int) session.getSong().channels.size(); ++i)
                for (auto key : { '0' + (i + 1) % 10, KeyPress::numberPad0 + (i + 1) % 10 })
                {
                    if (isKey (k, key))
                        return session.change ([i] (song::Song& s) { s.channels[(size_t) i].mute = ! s.channels[(size_t) i].mute; }), true;

                    if (isKey (k, key, ctrl))
                        return session.change ([i] (song::Song& s) { s.channels[(size_t) i].solo = ! s.channels[(size_t) i].solo; }), true;
                }

            return false;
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
            return { (float) steps.getX() + (float) step * stepWidth + (float) (step / 4 * groupGap), (float) getRowY (row) + 4.0f, stepWidth, 28.0f };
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

        int getStepPitch (int row) const        { return session.getSong().channels[(size_t) row].stepPitch; }

        bool isStepRow (int row) const
        {
            const auto* notes = getNotes (row);
            return notes == nullptr || std::all_of (notes->begin(), notes->end(), [pitch = getStepPitch (row)] (auto& n) { return song::isStep (n, pitch); });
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
                    notes.push_back ({ step * 0.25, 0.25, s.channels[(size_t) row].stepPitch, 100 });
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

        juce::PopupMenu createMenu (actions::ChooseSound sound, actions::ChoosePlugin plugin)
        {
            return actions::createSoundMenu (session, std::move (sound), std::move (plugin), searchPlugins);
        }

        /** A new plugin opens at once, because it makes no sound of its own before a preset is chosen in many of them. */
        void addPlugin (const juce::PluginDescription& d)
        {
            actions::addChannel (session, d);

            if (const auto& instrument = session.getSong().channels.back().instrument)
                windows.show (instrument->id);
        }

        static bool isSoundFile (const juce::String& path)      { return Session::isSoundFile (juce::File (path)); }

        void dropSound (int row, const juce::String& sound, const juce::String& name)
        {
            if (row < 0)
                actions::addChannel (session, sound.toStdString(), name);
            else
                actions::replaceSound (session, row, sound.toStdString(), name);
        }

        void setDropRow (int y)
        {
            const auto row = y < -100 ? -1 : getRowAt (y) >= 0 ? getRowAt (y) : (int) session.getSong().channels.size();

            if (std::exchange (dropRow, row) != row)
                repaint();
        }

        void setHovered (int row)
        {
            if (std::exchange (hoveredRow, row) != row)
                repaint();
        }

        void copySteps()
        {
            const auto* notes = getNotes (session.getChannel());
            clipboard = notes != nullptr ? *notes : std::vector<song::Note>();
            clipboardPitch = getStepPitch (session.getChannel());
        }

        void pasteSteps()
        {
            // Steps are steps on another channel too. A melody stays as it is.
            auto notes = clipboard.value_or (std::vector<song::Note>());

            if (std::all_of (notes.begin(), notes.end(), [this] (auto& n) { return song::isStep (n, clipboardPitch); }))
                for (auto& n : notes)
                    n.pitch = getStepPitch (session.getChannel());

            setNotes (notes);
        }

        void setNotes (const std::vector<song::Note>& notes)
        {
            session.change ([&, this] (song::Song& s)
            {
                auto& p = s.patterns[(size_t) session.getPattern()];

                if (notes.empty())
                    p.notesByChannel.erase (session.getChannel());
                else
                    p.notesByChannel[session.getChannel()] = notes;

                song::growToFit (p);
            });
        }

        void showChannelMenu()
        {
            const auto row = session.getChannel();
            const auto& c = session.getSong().channels[(size_t) row];
            juce::PopupMenu menu, fill;

            const auto add = [&menu] (const juce::String& name, const char* key, bool enabled, std::function<void()> f)
            {
                juce::PopupMenu::Item item (name);
                item.shortcutKeyDescription = key;
                item.isEnabled = enabled;
                item.action = std::move (f);
                menu.addItem (std::move (item));
            };

            if (c.instrument)
            {
                add (theme::utf8 ("Open plugin"), "", true, [this, id = c.instrument->id] { windows.show (id); });
                actions::addAutomationMenu (menu, session, c.instrument->id);
            }

            add (theme::utf8 ("Open piano roll"), "F7", true, openNotes);
            menu.addSubMenu ("Replace sound", createMenu ([this, row] (const std::string& sound, const juce::String& name) { actions::replaceSound (session, row, sound, name); },
                                                    [this, row] (const juce::PluginDescription& d)
                                                    {
                                                        actions::replaceSound (session, row, d);

                                                        if (const auto& instrument = session.getSong().channels[(size_t) row].instrument)
                                                            windows.show (instrument->id);
                                                    }));
            add (theme::utf8 ("Rename…"), "", true, [this, row] { actions::renameChannel (session, row, this); });
            menu.addSeparator();

            for (auto every : { 2, 4, 8 })
                fill.addItem ("Every " + juce::String (every) + " steps", [this, every] { actions::fillSteps (session, every); });

            menu.addSubMenu ("Fill steps", fill);
            add ("Copy steps", "Ctrl+C", getNotes (row) != nullptr, [this] { copySteps(); });
            add ("Paste steps", "Ctrl+V", clipboard.has_value(), [this] { pasteSteps(); });
            menu.addSeparator();
            add ("Clone", "Alt+C", true, [this] { actions::cloneChannel (session); });
            add ("Move up", "Alt+Up", row > 0, [this, row] { actions::moveChannel (session, row, row - 1); });
            add ("Move down", "Alt+Down", row + 1 < (int) session.getSong().channels.size(), [this, row] { actions::moveChannel (session, row, row + 1); });
            add ("Delete", "Alt+Del", session.getSong().channels.size() > 1, [this] { actions::removeChannel (session); });
            menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition().withDeletionCheck (*this));
        }

        void chooseInsert (int row)
        {
            juce::PopupMenu menu;
            const auto& song = session.getSong();

            for (int i = 0; i < (int) song.inserts.size(); ++i)
                menu.addItem ((song.inserts[(size_t) i].name.empty() ? juce::String() : juce::String (i + 1) + "  ") + juce::String::fromUTF8 (song::getInsertName (song, i).c_str()), true,
                              song.channels[(size_t) row].insert == i,
                              [this, row, i] { session.change ([row, i] (song::Song& s) { s.channels[(size_t) row].insert = i; }); });

            menu.addSeparator();
            menu.addItem ("New mixer track", [this, row]
            {
                session.change ([row] (song::Song& s)
                {
                    s.inserts.push_back ({ s.channels[(size_t) row].name });
                    s.channels[(size_t) row].insert = (int) s.inserts.size() - 1;
                });
            });
            menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition().withDeletionCheck (*this));
        }

        void drawRow (juce::Graphics& g, int row, const song::Channel& channel)
        {
            const auto y = getRowY (row);
            const bool selected = row == session.getChannel(), heard = song::isHeard (session.getSong().channels, row);

            if (selected || row == hoveredRow || row == dropRow)
            {
                g.setColour (row == dropRow ? theme::accent().withAlpha (0.18f) : juce::Colours::white.withAlpha (selected ? 0.05f : 0.022f));
                g.fillRect (0, y, getWidth(), rowHeight);
            }

            if (selected)
            {
                g.setColour (theme::accent());
                g.fillRect (0, y, 2, rowHeight);
            }

            const auto led = juce::Rectangle<float> (6.0f, 6.0f).withCentre ({ 18.0f, (float) y + (float) rowHeight / 2.0f });
            g.setColour (juce::Colour (0xff111214));
            g.fillEllipse (led.expanded (1.5f));
            g.setColour (heard ? theme::accent() : theme::ledOff);
            g.fillEllipse (led);

            if (channel.solo)
            {
                g.setColour (theme::accent());
                g.drawEllipse (led.expanded (3.5f), 1.2f);
            }

            g.setColour (heard ? theme::text : theme::textDim);
            g.setFont (theme::font (13.0f, true));
            g.drawText (juce::String::fromUTF8 (channel.name.c_str()), 30, y, nameWidth - 20, rowHeight, juce::Justification::centredLeft);

            if (! heard)
                g.beginTransparencyLayer (0.5f);

            if (isStepRow (row))
            {
                for (int i = 0; i < getNumSteps(); ++i)
                {
                    const auto* note = findStep (row, i);
                    const auto level = note == nullptr ? 0.0f : showVelocity ? (float) note->velocity / 127.0f : 1.0f;
                    theme::drawStep (g, getStepBounds (row, i), level, i == playingStep && heard, i / 4 % 2 == 1);
                }
            }
            else
            {
                drawNotes (g, row);
            }

            // A key, because a click opens the list of mixer tracks.
            const auto key = juce::Rectangle<float> ((float) getWidth() - 12.0f - 28.0f, (float) y + 8.0f, 28.0f, 20.0f);
            theme::drawKey (g, key, 3.0f, row == hoveredRow ? theme::KeyLook::hover : theme::KeyLook::up);
            g.setColour (theme::text);
            g.setFont (theme::font (12.0f, true));
            g.drawText (juce::String (channel.insert + 1), key, juce::Justification::centred, false);

            if (! heard)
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

        /** Another song comes. What is being dragged is not in it. */
        void engineWillStop() override
        {
            dragRow = velocityStep = namePressed = dropLine = -1;
        }

        void songChanged() override
        {
            const auto& channels = session.getSong().channels;

            while (pans.size() < channels.size())
            {
                const auto i = pans.size();
                pans.push_back (std::make_unique<Knob> (session, "Pan", -1.0, 1.0, 0.0, true));
                volumes.push_back (std::make_unique<Knob> (session, "Volume", -60.0, 6.0, 0.0, false));
                volumes[i]->setNormalisableRange (knobVolumeRange());
                pans[i]->textFromValueFunction = describePan;
                pans[i]->setTypedInPercent();
                pans[i]->target = song::Target { song::Target::Kind::channelPan, (int) i, {} };
                volumes[i]->target = song::Target { song::Target::Kind::channelVolume, (int) i, {} };
                volumes[i]->textFromValueFunction = [] (double v) { return theme::describeDb (v) + " dB"; };
                pans[i]->onValueChange = [this, i] { session.change ([this, i] (song::Song& s) { s.channels[i].pan = pans[i]->getValue(); }); };
                volumes[i]->onValueChange = [this, i] { session.change ([this, i] (song::Song& s) { s.channels[i].volumeDb = volumes[i]->getValue(); }); };
                addAndMakeVisible (*pans[i]);
                addAndMakeVisible (*volumes[i]);
            }

            pans.resize (channels.size());
            volumes.resize (channels.size());

            for (size_t i = 0; i < channels.size(); ++i)
            {
                const bool heard = song::isHeard (channels, (int) i);
                pans[i]->setValue (channels[i].pan, juce::dontSendNotification);
                volumes[i]->setValue (channels[i].volumeDb, juce::dontSendNotification);
                pans[i]->setAlpha (heard ? 1.0f : 0.5f);
                volumes[i]->setAlpha (heard ? 1.0f : 0.5f);
            }

            if (onHeightChange != nullptr && std::exchange (shownRows, channels.size()) != channels.size())
                onHeightChange();

            resized();
            repaint();
        }

        void selectionChanged() override
        {
            for (int i = 0; i < (int) pans.size(); ++i)
                for (auto* knob : { pans[(size_t) i].get(), volumes[(size_t) i].get() })
                    knob->getProperties().set ("lit", i == session.getChannel());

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
        PluginWindows& windows;
        std::function<void()> openNotes, searchPlugins;
        KeyButton addButton { "Add channel", KeyButton::Style::flat };
        std::optional<std::vector<song::Note>> clipboard;
        int clipboardPitch = 60;
        size_t shownRows = 0;
        int hoveredRow = -1, dropRow = -1, dropLine = -1, namePressed = -1;

    public:
        std::function<void()> onHeightChange;

    private:
        std::vector<std::unique_ptr<Knob>> pans, volumes;
        juce::Rectangle<int> steps;
        float stepWidth = 24.0f;
        bool showKnobs = true, showVelocity = false, adding = false;
        int playingStep = -1, dragRow = -1, velocityStep = -1, shownChannel = 0;
    };

    class ChannelPanel : public Panel
    {
    public:
        ChannelPanel (Session& s, PluginWindows& w, std::function<void()> openNotes, std::function<void()> search)
            : rows (s, w, std::move (openNotes), std::move (search)), chooser (s)
        {
            rows.onHeightChange = [this] { resized(); };
            view.setViewedComponent (&rows, false);
            view.setScrollBarsShown (true, false);
            view.setWantsKeyboardFocus (false);         // it would scroll with the arrow keys
            addAndMakeVisible (view);

            toolbar.addAndMakeVisible (chooser);
            toolbar.addAndMakeVisible (velocity);
            velocity.icon = theme::Icon::velocity;
            velocity.setTooltip (theme::utf8 ("Show step velocity. Drag a step up or down to adjust it."));
            velocity.onClick = [this]
            {
                velocity.setToggleState (! velocity.getToggleState(), juce::dontSendNotification);
                rows.setShowVelocity (velocity.getToggleState());
            };
        }

        juce::Component* getToolbar() override                  { return &toolbar; }
        bool handleKey (const juce::KeyPress& k) override       { return rows.handleKey (k); }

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

std::unique_ptr<Panel> createChannelPanel (Session& s, PluginWindows& w, std::function<void()> openNotes, std::function<void()> search)
{
    return std::make_unique<ChannelPanel> (s, w, std::move (openNotes), std::move (search));
}
}
