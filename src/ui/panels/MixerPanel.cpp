// SPDX-License-Identifier: AGPL-3.0-only
#include "ui/Actions.h"
#include "ui/EditTools.h"
#include "ui/HintBar.h"
#include "ui/Effects.h"
#include "ui/Panels.h"

namespace ui
{
namespace
{
    constexpr int stripWidth = 56, scaleWidth = 30, stripTop = 92, stripBottom = 62;

    /** Half a fader cap: the scale and the meters cover exactly the distance the cap can travel. */
    constexpr int faderMargin = 20;

    /** What there is room for in a strip this high. A low mixer drops the fader first, then the pan knob. */
    constexpr bool showsFader (int height)      { return height >= stripTop + stripBottom + 2 * faderMargin + 40; }
    constexpr bool showsPan (int height)        { return height >= 134; }
    constexpr bool showsValue (int height)      { return height >= 98; }

    /** One strip. The last one is the master, which has no solo. */
    class Strip : public juce::Component
    {
    public:
        Strip (Session& s, int i) : session (s), index (i), isMaster (i == s.getMasterIndex())
        {
            addAndMakeVisible (fader);
            fader.setSliderStyle (juce::Slider::LinearVertical);
            fader.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
            fader.setNormalisableRange ({ -90.0, 6.0,
                                          [] (double, double, double p) { return theme::positionToDb (p); },
                                          [] (double, double, double v) { return theme::dbToPosition (v); } });
            fader.textFromValueFunction = [] (double v) { return theme::describeDb (v) + " dB"; };
            fader.setDoubleClickReturnValue (true, 0.0);
            fader.setSliderSnapsToMousePosition (false);
            fader.setPopupDisplayEnabled (false, false, nullptr);
            fader.setMouseDragSensitivity (250);        // the normal value, for Ctrl and Shift
            fader.target = song::Target { isMaster ? song::Target::Kind::masterVolume : song::Target::Kind::insertVolume, isMaster ? 0 : index, {} };
            pan.target = song::Target { song::Target::Kind::insertPan, index, {} };
            pan.setTypedInPercent();
            fader.onShownValueChange = [this] { repaint (0, getHeight() - 60, getWidth(), 30); };
            fader.onValueChange = [this]
            {
                if (isMaster)
                    session.change ([v = fader.getValue()] (song::Song& s) { s.masterDb = v; });
                else
                    change ([v = fader.getValue()] (song::Insert& in) { in.volumeDb = v; });

                repaint();
            };

            addAndMakeVisible (pan);
            pan.textFromValueFunction = describePan;
            pan.onValueChange = [this] { change ([v = pan.getValue()] (song::Insert& in) { in.pan = v; }); };

            addChildComponent (mute);
            addChildComponent (solo);
            mute.setVisible (! isMaster);
            solo.setVisible (! isMaster);
            mute.setTooltip ("Mute");
            solo.setTooltip ("Solo");
            mute.onClick = [this] { change ([] (song::Insert& in) { in.mute = ! in.mute; }); };
            solo.onClick = [this] { change ([] (song::Insert& in) { in.solo = ! in.solo; }); };
            update();
        }

        void update()
        {
            if (isMaster)
            {
                fader.setValue (session.getSong().masterDb, juce::dontSendNotification);
            }
            else
            {
                const auto& in = getInsert();
                fader.setValue (in.volumeDb, juce::dontSendNotification);
                pan.setValue (in.pan, juce::dontSendNotification);
                mute.setToggleState (in.mute, juce::dontSendNotification);
                solo.setToggleState (in.solo, juce::dontSendNotification);
            }

            pan.getProperties().set ("lit", index == session.getInsert());
            setHint (*this, describe());
            repaint();
        }

        void updateMeter()
        {
            const std::array<float, 2> now { session.getLevel (index, 0), session.getLevel (index, 1) };

            if (std::exchange (shown, now) != now)
                repaint (meter.expanded (1));
        }

        void resized() override
        {
            auto r = getLocalBounds();
            pan.setBounds (r.getCentreX() - 15, 48, 30, 30);
            const auto body = r.withTrimmedTop (stripTop).withTrimmedBottom (stripBottom);
            meter = { 9, body.getY() + faderMargin, 11, body.getHeight() - 2 * faderMargin };
            fader.setBounds (20, body.getY(), stripWidth - 20, body.getHeight());
            mute.setBounds (r.getCentreX() - 21, r.getBottom() - 30, 20, 18);
            solo.setBounds (r.getCentreX() + 2, r.getBottom() - 30, 20, 18);
            fader.setVisible (showsFader (getHeight()));
            pan.setVisible (! isMaster && showsPan (getHeight()));
        }

        void paint (juce::Graphics& g) override
        {
            const bool selected = index == session.getInsert();
            const auto r = getLocalBounds();

            if (selected)
            {
                g.setGradientFill (juce::ColourGradient::vertical (juce::Colour (0xff37383c), 0.0f, juce::Colour (0xff2d2e31), (float) getHeight()));
                g.fillRect (r);
            }

            g.setColour (juce::Colours::black.withAlpha (0.28f));
            g.fillRect (r.withLeft (r.getRight() - 1));

            const auto chip = isMaster ? theme::textSoft : theme::tone (index).chip;
            g.setColour (chip);
            g.fillRect (r.withHeight (3));

            // One dot for each effect, so that it shows where they are.
            const auto numEffects = juce::jmin (6, (int) song::getEffects (session.getSong(), index).size());

            for (int i = 0; i < numEffects && showsPan (getHeight()); ++i)
            {
                g.setColour (theme::textDim);
                g.fillEllipse (juce::Rectangle<float> (3.0f, 3.0f).withCentre ({ (float) r.getCentreX() + ((float) i - (float) (numEffects - 1) / 2.0f) * 6.0f, 44.5f }));
            }

            g.setColour (selected ? theme::textSoft : theme::textDim);
            g.setFont (theme::font (12.0f));
            g.drawText (isMaster ? juce::String ("Out") : juce::String (index + 1), r.withY (8).withHeight (16), juce::Justification::centred, false);
            const bool isNamed = isMaster || ! getInsert().name.empty();
            g.setColour (! isNamed ? theme::textDim : selected ? juce::Colours::white : theme::text);
            g.setFont (theme::font (12.0f, isNamed));
            g.drawFittedText (isMaster ? juce::String ("Master") : juce::String::fromUTF8 (song::getInsertName (session.getSong(), index).c_str()), r.withY (25).withHeight (16).reduced (2, 0),
                              juce::Justification::centred, 1, 0.8f);

            if (showsFader (getHeight()))
            {
                theme::drawWell (g, meter.expanded (1, 2).toFloat(), 2.0f);

                for (int side = 0; side < 2; ++side)
                    drawMeter (g, { meter.getX() + 1 + side * 5, meter.getY(), 4, meter.getHeight() }, shown[(size_t) side], true);
            }

            if (! showsValue (getHeight()))
                return;

            g.setColour (theme::textSoft);
            g.setFont (theme::font (12.0f));
            g.drawText (theme::describeDb (fader.getShownValue()), r.withY (r.getBottom() - 54).withHeight (18), juce::Justification::centred, false);
        }

        void mouseDown (const juce::MouseEvent& e) override
        {
            session.selectInsert (index);

            if (! e.mods.isPopupMenu())
                return;

            juce::PopupMenu menu;

            if (! isMaster)
                menu.addItem (theme::utf8 ("Rename…"), [this] { actions::renameInsert (session, index, this); });

            menu.addItem ("New mixer track", [this] { actions::addInsert (session); });

            if (! isMaster)
                menu.addItem ("Delete mixer track", session.getMasterIndex() > 1, false, [this] { actions::removeInsert (session); });

            menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition().withDeletionCheck (*this));
        }

        void mouseDoubleClick (const juce::MouseEvent& e) override
        {
            if (e.y < 44)
                actions::renameInsert (session, index, this);
        }

    private:
        /** Its name, and what plays through it. */
        juce::String describe() const
        {
            if (isMaster)
                return theme::utf8 ("Master  ·  Everything plays through here");

            const auto& s = session.getSong();
            juce::StringArray sources;

            for (auto& c : s.channels)
                if (c.insert == index)
                    sources.add (juce::String::fromUTF8 (c.name.c_str()));

            for (auto& a : s.audio)
                if (a.insert == index)
                    sources.add (juce::String::fromUTF8 (a.name.c_str()));

            return juce::String::fromUTF8 (song::getInsertName (s, index).c_str()) + theme::utf8 ("  ·  ")
                     + (sources.isEmpty() ? juce::String ("Nothing is routed here. Select a channel and press Ctrl+L") : sources.joinIntoString (", ", 0, 8))
                     + theme::utf8 ("  ·  Double-click the name to rename");
        }

        const song::Insert& getInsert() const       { return session.getSong().inserts[(size_t) index]; }

        void change (const std::function<void (song::Insert&)>& f)
        {
            session.change ([&] (song::Song& s) { f (s.inserts[(size_t) index]); });
        }

        Session& session;
        const int index;
        const bool isMaster;
        Knob fader { session, "Volume", -90.0, 6.0, 0.0, false };
        Knob pan { session, "Pan", -1.0, 1.0, 0.0, true };
        SmallKey mute { "M", false }, solo { "S", true };
        juce::Rectangle<int> meter;
        std::array<float, 2> shown { -100.0f, -100.0f };
    };

    /** The effects of the selected insert, from the top down. */
    class EffectList : public juce::Component,
                       public juce::DragAndDropTarget,
                       private Session::Listener
    {
    public:
        EffectList (Session& s, PluginWindows& w, std::function<void()> search) : session (s), windows (w), searchPlugins (std::move (search))
        {
            session.addListener (this);
        }

        ~EffectList() override      { session.removeListener (this); }

        void paint (juce::Graphics& g) override
        {
            const auto insert = session.getInsert();
            const auto& list = getList();
            g.setColour (theme::textDim);
            g.setFont (theme::font (12.0f, true));
            g.drawText ("Effects - " + (insert < session.getMasterIndex() ? juce::String::fromUTF8 (song::getInsertName (session.getSong(), insert).c_str()) : juce::String ("Master")),
                        getLocalBounds().withHeight (top - 4).withTrimmedLeft (4), juce::Justification::centredLeft);

            theme::drawWell (g, getLocalBounds().withTrimmedTop (top).toFloat().reduced (1.0f), 4.0f);

            for (int i = 0; i <= (int) list.size() && getRow (i).getBottom() <= getHeight(); ++i)
            {
                const auto row = getRow (i);

                if (i == (int) list.size())
                {
                    theme::drawIcon (g, theme::Icon::plus, row.withWidth (row.getHeight()).reduced (6).toFloat(), hovered == i ? theme::text : theme::textDim);
                    g.setColour (hovered == i || isDropping ? theme::text : theme::textDim);
                    g.setFont (theme::font (13.0f));
                    g.drawText ("Add effect", row.withTrimmedLeft (row.getHeight() + 2), juce::Justification::centredLeft);
                    break;
                }

                const auto& p = list[(size_t) i];
                const bool runs = session.getPlugin (p.id) != nullptr;
                theme::drawKey (g, row.toFloat().reduced (1.0f), 3.0f, windows.isOpen (p.id) ? theme::KeyLook::sunk : hovered == i ? theme::KeyLook::hover : theme::KeyLook::up);

                const auto led = juce::Rectangle<float> (6.0f, 6.0f).withCentre ({ (float) row.getX() + 15.0f, (float) row.getCentreY() });
                g.setColour (juce::Colour (0xff111214));
                g.fillEllipse (led.expanded (1.5f));
                g.setColour (p.on && runs ? theme::accent() : theme::ledOff);
                g.fillEllipse (led);

                g.setColour (! runs ? theme::recordRed.brighter (0.4f) : p.on ? theme::text : theme::textDim);
                g.setFont (theme::font (13.0f, true));
                g.drawText (getName (p) + (runs ? juce::String() : juce::String (" (missing)")), row.withTrimmedLeft (28).withTrimmedRight (26), juce::Justification::centredLeft);
                theme::drawIcon (g, theme::Icon::more, row.withLeft (row.getRight() - 26).reduced (5).toFloat(), theme::textDim);
            }

            if (isDropping)
            {
                g.setColour (theme::accent());
                g.drawRect (getLocalBounds().withTrimmedTop (top), 1);
            }
        }

        void mouseMove (const juce::MouseEvent& e) override     { setHovered (getRowAt (e.y)); }
        void mouseExit (const juce::MouseEvent&) override       { setHovered (-1); }

        void mouseDown (const juce::MouseEvent& e) override
        {
            const auto i = getRowAt (e.y);
            const auto& list = getList();

            if (i < 0)
                return;

            if (i == (int) list.size())
                return showAddMenu();

            const auto id = list[(size_t) i].id;

            if (e.mods.isPopupMenu() || e.x > getWidth() - 28)
                return showItemMenu (i);

            if (e.x < 26)
                return session.change ([id] (song::Song& s) { if (auto* p = song::findPlugin (s, id)) p->on = ! p->on; });

            windows.toggle (id);
            repaint();
        }

        bool isInterestedInDragSource (const SourceDetails& d) override       { return d.description.toString().startsWith ("effect:") || d.description.toString().startsWith ("own:"); }
        void itemDragEnter (const SourceDetails&) override                  { isDropping = true; repaint(); }
        void itemDragExit (const SourceDetails&) override                   { isDropping = false; repaint(); }

        void itemDropped (const SourceDetails& d) override
        {
            isDropping = false;
            const auto text = d.description.toString(), value = text.fromFirstOccurrenceOf (":", false, false);

            if (text.startsWith ("own:"))
                return add (value.toRawUTF8());

            for (auto& plugin : session.getPluginLibrary().getEffects())
                if (plugin.createIdentifierString() == value)
                    return add (plugin);
        }

    private:
        static constexpr int top = 26, rowHeight = 28;

        const std::vector<song::Plugin>& getList() const        { return song::getEffects (session.getSong(), session.getInsert()); }
        juce::Rectangle<int> getRow (int i) const               { return { 4, top + 4 + i * rowHeight, getWidth() - 8, rowHeight - 2 }; }

        int getRowAt (int y) const
        {
            const auto i = (y - top - 4) / rowHeight;
            return y >= top + 4 && i <= (int) getList().size() ? i : -1;
        }

        static juce::String getName (const song::Plugin& p)
        {
            const auto* own = effects::find (p.type);
            return own != nullptr ? theme::utf8 (own->name) : juce::String::fromUTF8 ((p.name.empty() ? p.type : p.name).c_str());
        }

        template <typename What>
        void add (const What& what)
        {
            windows.show (actions::addEffect (session, session.getInsert(), what));
            repaint();
        }

        void showAddMenu()
        {
            juce::PopupMenu menu;

            for (auto& e : effects::getAll())
                menu.addItem (theme::utf8 (e.name), [this, type = e.type] { add (type); });

            menu.addSeparator();
            actions::addPlugins (menu, "VST3 effects", session.getPluginLibrary().getEffects(), [this] (const juce::PluginDescription& d) { add (d); }, searchPlugins);
            menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition().withDeletionCheck (*this));
        }

        void showItemMenu (int i)
        {
            const auto& list = getList();
            const auto id = list[(size_t) i].id;
            juce::PopupMenu menu;
            menu.addItem (theme::utf8 ("Open"), [this, id] { windows.show (id); });
            menu.addSeparator();
            menu.addItem ("Move up", i > 0, false, [this, id] { actions::moveEffect (session, id, -1); });
            menu.addItem ("Move down", i + 1 < (int) list.size(), false, [this, id] { actions::moveEffect (session, id, 1); });
            menu.addSeparator();
            actions::addAutomationMenu (menu, session, id);
            menu.addItem ("Delete", [this, id] { actions::removeEffect (session, id); });
            menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition().withDeletionCheck (*this));
        }

        void setHovered (int i)
        {
            if (std::exchange (hovered, i) != i)
                repaint();
        }

        void songChanged() override             { repaint(); }
        void selectionChanged() override        { repaint(); }

        Session& session;
        PluginWindows& windows;
        std::function<void()> searchPlugins;
        int hovered = -1;
        bool isDropping = false;
    };

    class MixerPanel : public Panel,
                       private Session::Listener
    {
    public:
        MixerPanel (Session& s, PluginWindows& w, std::function<void()> search) : session (s), effectList (s, w, std::move (search))
        {
            addAndMakeVisible (effectList);
            view.setViewedComponent (&content, false);
            view.setScrollBarsShown (false, true);
            view.setWantsKeyboardFocus (false);         // it would scroll with the arrow keys
            addButton.onClick = [this] { actions::addInsert (session); };
            content.addAndMakeVisible (addButton);
            addAndMakeVisible (view);

            createStrips();
            session.addListener (this);
        }

        bool handleKey (const juce::KeyPress& k) override
        {
            const auto insert = session.getInsert();

            if (isKey (k, juce::KeyPress::leftKey))     return session.selectInsert (insert - 1), true;
            if (isKey (k, juce::KeyPress::rightKey))    return session.selectInsert (insert + 1), true;
            if (isKey (k, juce::KeyPress::F2Key))       return actions::renameInsert (session, insert, strips[(size_t) insert].get()), true;

            if (insert < session.getMasterIndex() && (isKey (k, 's') || isKey (k, 'm')))
                return session.change ([&] (song::Song& s)
                {
                    auto& i = s.inserts[(size_t) insert];
                    (isKey (k, 's') ? i.solo : i.mute) ^= true;
                }), true;

            // Links the selected channel to the selected track.
            if (isKey (k, 'l', ctrl) && insert < session.getMasterIndex())
                return session.change ([&] (song::Song& s) { s.channels[(size_t) session.getChannel()].insert = insert; }), true;

            return false;
        }

        ~MixerPanel() override      { session.removeListener (this); }

        void resized() override
        {
            // The master keeps its place on the right while the others scroll.
            auto r = getLocalBounds().withTrimmedLeft (8 + scaleWidth).withTrimmedRight (8);

            // The effects get what the strips do not need. When there is too little room, the strips scroll instead.
            const auto listWidth = juce::jlimit (170, 260, r.getWidth() - session.getMasterIndex() * stripWidth - addWidth - stripWidth - 24);
            effectList.setVisible (r.getWidth() > listWidth + 4 * stripWidth && getHeight() > 90);

            if (effectList.isVisible())
                effectList.setBounds (r.removeFromRight (listWidth).withTrimmedTop (2).withTrimmedBottom (8));
            const auto count = session.getMasterIndex();
            const auto needed = count * stripWidth + addWidth;
            const bool scrolls = needed > r.getWidth() - stripWidth - 9;
            const auto height = r.getHeight() - (scrolls ? view.getScrollBarThickness() : 0);
            const auto viewWidth = juce::jmax (0, juce::jmin (needed, r.getWidth() - stripWidth - 9));

            view.setBounds (r.removeFromLeft (viewWidth));
            content.setSize (needed, height);

            for (int i = 0; i < count; ++i)
                strips[(size_t) i]->setBounds (i * stripWidth, 0, stripWidth, height);

            addButton.setBounds (count * stripWidth + 4, 8, addWidth - 8, 28);
            strips.back()->setBounds (r.getX() + 9, 0, stripWidth, height);
        }

        void paint (juce::Graphics& g) override
        {
            if (! showsFader (strips.back()->getHeight()))
                return;

            g.setColour (theme::textDim);
            g.setFont (theme::font (12.0f));
            const auto body = strips.back()->getLocalBounds().withTrimmedTop (stripTop + faderMargin).withTrimmedBottom (stripBottom + faderMargin);

            for (auto db : { 6, 0, -6, -12, -24, -48 })
                g.drawText ((db > 0 ? "+" : db < 0 ? theme::utf8 ("−") : juce::String()) + juce::String (std::abs (db)), 4,
                            body.getBottom() - juce::roundToInt (theme::dbToPosition (db) * body.getHeight()) - 8, scaleWidth, 16,
                            juce::Justification::centredRight, false);
        }

    private:
        void createStrips()
        {
            strips.clear();

            for (int i = 0; i <= session.getMasterIndex(); ++i)
            {
                strips.push_back (std::make_unique<Strip> (session, i));
                (i < session.getMasterIndex() ? (juce::Component&) content : *this).addAndMakeVisible (*strips.back());
            }
        }

        void songChanged() override
        {
            if ((int) strips.size() == session.getMasterIndex() + 1)
            {
                for (auto& s : strips)
                    s->update();

                return;
            }

            createStrips();
            resized();
            repaint();
        }

        void selectionChanged() override
        {
            for (auto& s : strips)
                s->update();

            // Keep the selected strip in view.
            if (const auto i = session.getInsert(); i < session.getMasterIndex())
            {
                const auto area = view.getViewArea();

                if (i * stripWidth < area.getX())
                    view.setViewPosition (i * stripWidth, 0);
                else if ((i + 1) * stripWidth > area.getRight())
                    view.setViewPosition ((i + 1) * stripWidth - area.getWidth(), 0);
            }
        }

        void playheadMoved() override       { if (isShowing()) for (auto& s : strips) s->updateMeter(); }

        Session& session;
        EffectList effectList;
        static constexpr int addWidth = 36;
        juce::Component content;
        KeyButton addButton { theme::Icon::plus, "Add mixer track" };
        juce::Viewport view;
        std::vector<std::unique_ptr<Strip>> strips;
    };
}

std::unique_ptr<Panel> createMixerPanel (Session& s, PluginWindows& w, std::function<void()> searchPlugins)
{
    return std::make_unique<MixerPanel> (s, w, std::move (searchPlugins));
}
}
