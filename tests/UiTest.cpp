// SPDX-License-Identifier: AGPL-3.0-only
/*  Windows, tabs and dragging, with real windows and simulated mouse events. */
#include "SessionRig.h"
#include "song/SongEdits.h"
#include "song/SongFile.h"
#include "ui/HintBar.h"
#include "ui/Actions.h"
#include "ui/MainComponent.h"
#include "ui/StartupLogo.h"

using namespace test;
using juce::Point;

namespace
{
    void testStartupLogo()
    {
        ui::StartupLogo logo;
        logo.show();
        check ("The startup logo has its own temporary window", logo.isShowing() && logo.getPeer() != nullptr
               && (logo.getPeer()->getStyleFlags() & juce::ComponentPeer::windowIsTemporary) != 0);

        const auto picture = logo.createComponentSnapshot (logo.getLocalBounds());
        const auto pixel = [&] (int x, int y) { return picture.getPixelAt (picture.getWidth() * x / 16, picture.getHeight() * y / 16); };
        check ("The cat and the gap above its tail are visible", pixel (0, 0).isTransparent()
               && pixel (5, 6).getBrightness() > 0.8f && pixel (6, 11).getBrightness() < 0.3f && pixel (6, 13).getBrightness() > 0.8f);

        // On Linux, JUCE shares the picture with the X server, and must not free it before the server has it. This asks for an
        // answer, so that the server has caught up.
        juce::Desktop::getMousePosition();
        logo.hide();
        check ("The startup window is gone", ! logo.isShowing() && ! logo.isOnDesktop());
    }

    struct DummyPanel : ui::Panel
    {
        juce::Component* getToolbar() override      { return nullptr; }
    };

    juce::ModifierKeys left (bool ctrl = false)
    {
        return juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier | (ctrl ? juce::ModifierKeys::ctrlModifier : 0));
    }

    /** Twelve seconds of silence with a click now and then. */
    juce::File writeSound (const juce::File& file)
    {
        juce::AudioBuffer<float> sound (1, 44100 * 12);
        sound.clear();

        for (int i = 0; i < sound.getNumSamples(); i += 11025)
            sound.setSample (0, i, 0.8f);

        juce::WavAudioFormat format;
        std::unique_ptr<juce::OutputStream> stream (file.createOutputStream());
        format.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (44100.0).withNumChannels (1).withBitsPerSample (16))->writeFromAudioSampleBuffer (sound, 0, sound.getNumSamples());
        return file;
    }

    struct Rig
    {
        Rig()
        {
            main.setUsingNativeTitleBar (true);
            manager.getMainArea().setSize (700, 480);
            main.setContentNonOwned (&manager.getMainArea(), true);
            main.setTopLeftPosition (40, 60);
            main.addKeyListener (&manager);     // as the app does
            main.setVisible (true);
            main.toFront (true);
            use ("main (column 0.5 (tabs 0 a) 0.5 (row 0.5 (tabs 0 b c) 0.5 (tabs 0 d)))");
        }

        ~Rig()
        {
            main.removeKeyListener (&manager);
            main.clearContentComponent();
        }

        void use (const std::string& windows)
        {
            auto layout = dock::Layout::fromText ("skdaw-layout 1\n" + windows, manager.getPanelIds());
            check ("The test layout is valid", layout.has_value());

            if (layout)
                manager.setLayout (std::move (*layout));

            pump();
        }

        std::string getText() const         { return manager.getLayout().toText(); }

        static juce::Component* findIn (juce::Component& c, const juce::String& id)
        {
            if (c.getComponentID() == id && c.isShowing())
                return &c;

            for (auto* child : c.getChildren())
                if (auto* found = findIn (*child, id))
                    return found;

            return nullptr;
        }

        /** The tab group that has this panel in front, in any window. */
        static juce::Component* findGroup (const juce::String& panel)
        {
            for (int i = 0; i < juce::Desktop::getInstance().getNumComponents(); ++i)
                if (auto* found = findIn (*juce::Desktop::getInstance().getComponent (i), panel))
                    return found;

            return nullptr;
        }

        /** The screen position of a point in the group that holds a panel, also when another tab is in front. */
        Point<int> at (const std::string& panel, int x, int y) const
        {
            const auto* node = manager.getLayout().findGroup (panel);
            auto* group = node == nullptr ? nullptr : findGroup (node->panels[(size_t) node->active]);
            jassert (group != nullptr);
            return group == nullptr ? Point<int>() : group->localPointToGlobal (Point<int> (x, y));
        }

        void mouse (Point<int> screen, juce::ModifierKeys mods)
        {
            // The window that was pressed gets everything until the button is let go.
            if (! pressedWindow || ! mods.isAnyMouseButtonDown())
                if (auto* c = juce::Desktop::getInstance().findComponentAt (screen); c != nullptr && ! pressedWindow)
                    target = c->getTopLevelComponent();

            if (target == nullptr || target->getPeer() == nullptr)
                return;

            numDragMoves += pressedWindow && mods.isAnyMouseButtonDown() ? 1 : 0;
            pressedWindow = mods.isAnyMouseButtonDown();
            juce::ModifierKeys::currentModifiers = mods;
            time += 20;
            target->getPeer()->handleMouseEvent (juce::MouseInputSource::InputSourceType::mouse, target->getLocalPoint (nullptr, screen).toFloat(), mods,
                                                 juce::MouseInputSource::defaultPressure, juce::MouseInputSource::defaultOrientation, time);
        }

        void press (Point<int> p, bool ctrl = false)        { time += 2000; mouse (p, {}); mouse (p, left (ctrl)); }
        void release (Point<int> p)                         { mouse (p, {}); pump(); }

        void move (Point<int> from, Point<int> to, bool ctrl = false)
        {
            for (int i = 1; i <= 8; ++i)
                mouse (from + (to - from) * i / 8, left (ctrl));
        }

        /** Messages are not handled in the middle, so that the real mouse cannot interfere. */
        void drag (Point<int> from, Point<int> to, bool ctrl = false)
        {
            press (from, ctrl);
            move (from, to, ctrl);
            release (to);
        }

        ui::DockManager manager { makeTypes() };
        juce::DocumentWindow main { "UiTest", juce::Colours::black, juce::DocumentWindow::allButtons };
        juce::Component::SafePointer<juce::Component> target;
        bool pressedWindow = false;
        int numDragMoves = 0;       ///< events that reached one of our windows with the button down
        juce::int64 time = juce::Time::currentTimeMillis();

        static std::vector<ui::PanelType> makeTypes()
        {
            std::vector<ui::PanelType> types;

            for (auto* id : { "a", "b", "c", "d" })
                types.push_back ({ id, juce::String (id).toUpperCase(), {}, {}, { 320, 240 }, [] { return std::make_unique<DummyPanel>(); } });

            return types;
        }
    };

    int windowOf (const Rig& rig, const char* panel)      { return rig.manager.getLayout().getWindowOf (panel); }

    void testDragging (Rig& rig)
    {
        std::cout << "\nDragging" << std::endl;
        auto& layout = rig.manager.getLayout();

        // On Windows the mouse only reaches a window that no other program covers.
        rig.mouse (rig.at ("d", 15, 20), {});
        check ("The mouse reaches the test window", rig.target == &rig.main);

        if (rig.target != &rig.main)
            return;

        rig.drag (rig.at ("d", 15, 20), rig.at ("b", 150, 120));
        check ("A tab dropped in the middle becomes a tab there", layout.findGroup ("d") == layout.findGroup ("b") && layout.countPanels (0) == 4);

        rig.drag (rig.at ("d", 75, 20), rig.at ("a", 10, 120));
        check ("A tab dropped at an edge splits", layout.findGroup ("d") != layout.findGroup ("a") && layout.isValid(), rig.getText());

        const auto before = rig.getText();
        const auto start = rig.at ("a", 15, 20), over = rig.at ("b", 150, 120);
        rig.press (start);
        rig.move (start, over);
        rig.target->getPeer()->handleKeyPress (juce::KeyPress (juce::KeyPress::escapeKey));
        rig.mouse (over + Point<int> (2, 2), left());
        rig.release (over + Point<int> (4, 4));
        check ("Esc cancels, also when the mouse moves on", rig.getText() == before, rig.getText());

        rig.drag (rig.at ("a", 15, 20), rig.at ("b", 150, 120), true);
        check ("Ctrl gives a window of its own instead of docking", windowOf (rig, "a") > 0);

        const auto position = rig.findGroup ("a")->getScreenPosition();
        const auto grab = rig.at ("a", 150, 20);
        rig.drag (grab, grab + Point<int> (30, 40));
        check ("The empty part of the header moves the window", rig.findGroup ("a")->getScreenPosition() == position + Point<int> (30, 40)
                                                                  && windowOf (rig, "a") > 0);

        const auto tab = rig.at ("a", 15, 20);
        rig.drag (tab, rig.main.getContentComponent()->localPointToGlobal (Point<int> (3, 200)));
        check ("The tab docks it again", windowOf (rig, "a") == 0);

        rig.manager.setLocked (true);
        const auto locked = rig.getText();
        rig.drag (rig.at ("a", 15, 20), rig.at ("b", 150, 120));
        check ("Nothing can be dragged while the layout is locked", rig.getText() == locked);
        rig.manager.setLocked (false);
    }

    void testWindows (Rig& rig)
    {
        std::cout << "\nWindows" << std::endl;
        rig.use ("main (row 0.5 (tabs 0 a) 0.5 (tabs 0 b))\nwindow 300 200 320 240 (tabs 0 c d)");
        auto* window = rig.findGroup ("c")->getTopLevelComponent();
        const auto bounds = window->getBounds();
        rig.main.setTopLeftPosition (rig.main.getPosition() + Point<int> (60, 30));
        pump (300);
        check ("A floating window stays when the main window moves", window->getBounds() == bounds, bounds.toString() + " to " + window->getBounds().toString());
        rig.main.setTopLeftPosition (40, 60);
        pump (300);

        auto* top = dynamic_cast<juce::TopLevelWindow*> (window);
        check ("... but belongs to it", top != nullptr && top->getAssociatedComponent() == &rig.manager.getMainArea());

        // Without our property JUCE moves a window along with its owner. If it stops doing that, the patch can go.
        {
            juce::DocumentWindow other ("Other", juce::Colours::black, 0, false);
            other.setBounds (350, 250, 200, 150);
            other.setAssociatedComponent (&rig.manager.getMainArea());
            other.addToDesktop();
            other.setVisible (true);
            pump (300);
            const auto start = other.getPosition();
            rig.main.setTopLeftPosition (rig.main.getPosition() + Point<int> (60, 30));
            pump (300);
            check ("Another window that belongs to it moves along", other.getPosition() != start, start.toString() + " to " + other.getPosition().toString());
            rig.main.setTopLeftPosition (40, 60);
            pump (300);
        }

        rig.manager.toggleMaximised ("c");
        pump();
        const auto large = rig.findGroup ("c")->getTopLevelComponent()->getBounds();
        rig.manager.toggleMaximised ("c");
        pump();
        check ("A floating window can be maximised and restored", large.getWidth() > bounds.getWidth() && rig.findGroup ("c")->getTopLevelComponent()->getBounds() == bounds);

        rig.use ("main (column 0.5 (tabs 0 a) 0.5 (tabs 0 b c))\nwindow 300 200 320 240 (tabs 0 d)");
        rig.manager.toggleMaximised ("b");
        pump();
        rig.manager.show ("c");
        pump();
        check ("Another tab in a maximised group is maximised too", rig.manager.getMaximised() == "c" && rig.findGroup ("a") == nullptr);
        rig.manager.moveToMainWindow ("d");
        pump();
        check ("A window that comes back is not hidden behind a maximised one", rig.findGroup ("d") != nullptr);

        rig.use ("main (tabs 0 a)\nwindow 300 200 1 1 (tabs 0 b)");
        window = rig.findGroup ("b")->getTopLevelComponent();
        check ("A stored window is never too small to use", window->getWidth() >= 200 && window->getHeight() >= 120, window->getBounds().toString());
    }

    /** Whatever the user does, every open panel is in the layout once, and shown in the window it belongs to. */
    void testRandomInput (Rig& rig)
    {
        std::cout << "\nRandom input" << std::endl;
        juce::Random random (7);
        rig.numDragMoves = 0;
        const char* ids[] { "a", "b", "c", "d" };
        juce::String problem;

        for (int i = 0; i < 1500 && problem.isEmpty(); ++i)
        {
            const std::string id = ids[random.nextInt (4)];
            const auto anywhere = [&] { return Point<int> (random.nextInt (900), random.nextInt (650)); };

            switch (random.nextInt (9))
            {
                case 0:     rig.manager.toggle (id); break;
                case 1:     rig.manager.toggleMaximised (id); break;
                case 2:     rig.manager.moveToOwnWindow (id); break;
                case 3:     if (rig.manager.isOpen (id)) rig.manager.moveToMainWindow (id); break;
                default:
                    if (auto* group = rig.findGroup (id))
                        rig.drag (group->localPointToGlobal (Point<int> (random.nextInt (juce::jmax (1, group->getWidth())), random.nextInt (50))), anywhere(),
                                  random.nextInt (4) == 0);
            }

            pump (2);
            std::string why;

            if (! rig.manager.getLayout().isValid (&why))
                problem = "step " + juce::String (i) + ": " + why;

            // The windows follow the layout a moment later. On a busy computer that can take more than the pause above.
            for (auto* p : ids)
                if (const auto* group = rig.manager.getLayout().findGroup (p); group != nullptr && group->panels[(size_t) group->active] == p
                                                                                 && rig.manager.getMaximised().empty() && ! waitFor ([&] { return rig.findGroup (p) != nullptr; }, 1000))
                    problem = "step " + juce::String (i) + ": " + p + " is open, but not shown";
        }

        check ("1500 random actions leave a valid layout that is shown", problem.isEmpty(), problem);
        check ("... and the drags among them reached the windows", rig.numDragMoves > 1000, juce::String (rig.numDragMoves) + " movements");
    }

    /** Those who had the old default get the new one, and nobody loses a layout of their own. */
    void testOldLayout (te::Engine& engine)
    {
        std::cout << "\nOld layouts" << std::endl;
        const auto open = [&] (const juce::String& main)
        {
            TemporaryFolder data;
            juce::PropertiesFile settings (data.getChildFile ("test.settings"), SessionRig::getOptions());
            const auto stored = dock::Layout::fromText (("skdaw-layout 1\nmain " + main).toStdString(), { "playlist", "channels", "notes", "curve", "mixer", "browser" });
            settings.setValue ("layout", juce::String (stored->toText()));
            ui::MainComponent window (engine, settings);
            return juce::String (window.getDock().getLayout().toText()).contains ("playlist notes");
        };
        const juce::String old = "(row 0.145 (tabs 0 browser) 0.855 (column 0.55 (tabs 0 playlist) 0.45 (row 0.54 (tabs 0 channels notes) 0.46 (tabs 0 mixer))))";
        check ("The old default becomes the new one", open (old) && open (old.replace ("tabs 0 channels", "tabs 1 channels")));
        check ("A layout of their own stays", ! open (old.replace ("0.55", "0.6").replace ("0.45", "0.4")));
    }

    /** The whole window, with the panels, the menus and all shortcuts that open no file dialog. */
    void testMainWindow (te::Engine& engine)
    {
        std::cout << "\nMain window" << std::endl;
        TemporaryFolder data;
        juce::PropertiesFile settings (data.getChildFile ("test.settings"), SessionRig::getOptions());
        juce::DocumentWindow window ("SK_DAW", juce::Colours::black, juce::DocumentWindow::allButtons);
        ui::MainComponent main (engine, settings);
        main.setSize (900, 640);
        window.setUsingNativeTitleBar (true);
        window.setContentNonOwned (&main, true);
        window.setTopLeftPosition (30, 60);
        window.setVisible (true);
        window.addKeyListener (&main.getDock());        // as the app does
        window.toFront (true);
        main.start ({});
        pump (100);
        auto& session = main.getSession();
        check ("The demo song is there the first time", song::getLength (session.getSong()) > 0.0 && ! main.getProject().isModified());

        // Straight to the window, so that neither the real mouse nor other windows matter.
        auto time = juce::Time::currentTimeMillis();
        const auto mouse = [&] (Point<int> p, juce::ModifierKeys mods)
        {
            juce::ModifierKeys::currentModifiers = mods;
            window.getPeer()->handleMouseEvent (juce::MouseInputSource::InputSourceType::mouse, window.getLocalPoint (&main, p).toFloat(), mods,
                                                juce::MouseInputSource::defaultPressure, juce::MouseInputSource::defaultOrientation, time += 15);
        };
        const auto click = [&] (Point<int> p)
        {
            time += 2000;
            mouse (p, {});
            mouse (p, left());
            mouse (p, {});
            pump (5);
        };

        /** To whatever has the focus, and then up through the window, like a real key. */
        const auto key = [&] (juce::KeyPress k)
        {
            window.getPeer()->handleKeyPress (k);
            pump (5);
        };
        const auto findList = [&]() -> juce::ListBox*
        {
            std::function<juce::ListBox* (juce::Component&)> find = [&] (juce::Component& c) -> juce::ListBox*
            {
                if (auto* list = dynamic_cast<juce::ListBox*> (&c))
                    return list;

                for (auto* child : c.getChildren())
                    if (auto* found = find (*child))
                        return found;

                return nullptr;
            };
            return find (main);
        };
        const auto closeMenus = []
        {
            juce::PopupMenu::dismissAllActiveMenus();
            juce::ModalComponentManager::getInstance()->cancelAllModalComponents();
        };

        using K = juce::KeyPress;
        constexpr int ctrl = juce::ModifierKeys::ctrlModifier, shift = juce::ModifierKeys::shiftModifier, alt = juce::ModifierKeys::altModifier;
        const std::pair<int, int> keys[] {
            { K::F5Key, 0 }, { K::F6Key, 0 }, { K::F7Key, 0 }, { K::F8Key, alt }, { K::F9Key, 0 }, { K::F12Key, 0 }, { K::tabKey, 0 }, { K::returnKey, 0 }, { 'h', ctrl | shift },
            { K::spaceKey, shift }, { K::escapeKey, 0 }, { 'l', 0 }, { 'z', ctrl }, { 'z', ctrl }, { 'y', ctrl },
            { K::F4Key, ctrl }, { K::F4Key, shift }, { K::F4Key, 0 }, { K::F2Key, 0 }, { 'c', ctrl | shift }, { K::deleteKey, ctrl | shift }, { '1', 0 }, { '2', 0 }, { '5', 0 }, { '9', 0 }, { '0', 0 },
            { '1', ctrl }, { '4', ctrl }, { K::upKey, 0 }, { K::downKey, 0 }, { K::upKey, alt }, { K::downKey, alt }, { K::leftKey, 0 }, { K::rightKey, 0 }, { K::leftKey, ctrl | shift },
            { K::rightKey, ctrl | shift }, { 'c', alt }, { K::deleteKey, alt }, { 'p', 0 }, { 'b', 0 }, { 'd', 0 }, { 't', 0 }, { 'c', 0 }, { 'e', 0 }, { 'a', ctrl }, { 'a', ctrl }, { 'd', ctrl },
            { 'c', ctrl }, { 'x', ctrl }, { 'v', ctrl }, { 'v', ctrl }, { 'b', ctrl }, { K::deleteKey, 0 }, { K::leftKey, shift }, { K::rightKey, shift }, { K::upKey, shift }, { K::downKey, shift },
            { K::leftKey, alt }, { K::rightKey, alt }, { K::upKey, ctrl }, { K::downKey, ctrl }, { 'q', shift }, { 'g', ctrl }, { 'm', alt }, { 'm', alt | shift }, { K::pageUpKey, 0 }, { K::pageDownKey, 0 },
            { '1', shift }, { '4', shift }, { '5', shift }, { 's', 0 }, { 'm', 0 }, { 'l', ctrl }, { 'f', ctrl } };

        // The library has the focus after a click, and must leave the shortcuts to its panel.
        if (auto* list = findList())
        {
            click (main.getLocalPoint (list, Point<int> (60, list->getRowHeight() * 3 / 2)));
            const auto row = list->getSelectedRow();
            key (K (K::downKey, shift, 0));
            check ("Shift and an arrow go through the library", row == 1 && list->getSelectedRow() == 2, juce::String (row) + " to " + juce::String (list->getSelectedRow()));
            const auto before = session.getSong();
            key (K (K::returnKey));
            check ("Enter uses the sound in the selected channel", session.getSong().channels.size() == before.channels.size() && ! (session.getSong().channels == before.channels));
            session.undo();
            const auto position = session.getPosition();
            key (K (0, 0, '*'));
            check ("* goes to the next bar", session.getPosition() > position + 3.9, juce::String (session.getPosition()));
            key (K (0, 0, '/'));
            check ("/ goes back", std::abs (session.getPosition() - position) < 0.01);
        }

        // A panel that is too small for its rows can be scrolled, but the arrows still choose a channel.
        main.getDock().show ("channels");
        pump();
        main.getDock().activate ("channels");
        session.selectChannel (0);

        if (auto* group = Rig::findIn (main, "channels"))
        {
            click (main.getLocalPoint (group, Point<int> (60, 78)));
            const auto channel = session.getChannel();
            key (K (K::downKey));
            check ("The arrows choose a channel, also after a click", session.getChannel() == channel + 1, juce::String (channel) + " to " + juce::String (session.getChannel()));
        }

        // What is held with the mouse stays what it is, whatever keys are pressed.
        {
            const auto before = session.getSong();
            const auto pattern = session.getPattern();
            juce::ModifierKeys::currentModifiers = left();

            for (auto k : { K ('6', 0, '6'), K (K::deleteKey, ctrl | shift, 0), K ('z', ctrl, 0), K (K::F4Key) })
                main.handleKey (k);

            juce::ModifierKeys::currentModifiers = {};
            check ("Keys do not change the song in the middle of a drag", session.getSong() == before && session.getPattern() == pattern);
        }

        // Audio among the rest, long and short.
        const auto sound = writeSound (data.getChildFile ("sound.wav")).getFullPathName().toStdString();

        for (int i = 0; i < 6; ++i)
            ui::actions::addAudio (session, sound, "Sound", i * 6.0, i);

        for (auto kind : { song::Target::Kind::masterVolume, song::Target::Kind::insertPan, song::Target::Kind::channelVolume })
            session.editCurve (ui::actions::addAutomation (session, { kind, 0, {} }));

        juce::Random random (11);
        juce::String problem;
        std::set<std::pair<int, int>> used;
        size_t largest = 0;

        for (int i = 0; i < 6000 && problem.isEmpty(); ++i)
        {
            const auto anywhere = [&] { return Point<int> (random.nextInt (main.getWidth()), random.nextInt (main.getHeight())); };

            if (random.nextInt (5) < 2)
            {
                const auto key = keys[random.nextInt ((int) std::size (keys))];

                if (main.handleKey (K (key.first, key.second, key.second == 0 && key.first < 128 ? (juce::juce_wchar) key.first : 0)))
                    used.insert (key);
            }
            else
            {
                const int buttons[] { juce::ModifierKeys::leftButtonModifier, juce::ModifierKeys::leftButtonModifier, juce::ModifierKeys::leftButtonModifier,
                                      juce::ModifierKeys::rightButtonModifier, juce::ModifierKeys::middleButtonModifier };
                const int modifiers[] { 0, 0, 0, ctrl, shift, alt };
                const auto mods = juce::ModifierKeys (buttons[random.nextInt (5)] | modifiers[random.nextInt (6)]);
                const auto from = anywhere(), to = random.nextInt (3) == 0 ? from : from + Point<int> (random.nextInt (300) - 150, random.nextInt (200) - 100);
                time += random.nextInt (4) == 0 ? 20 : 2000;            // sometimes a double click
                mouse (from, {});

                const auto what = random.nextInt (60);

                for (int step = 0; step <= 4; ++step)
                {
                    mouse (from + (to - from) * step / 4, mods);

                    // In the middle of a drag: a key, or another song because the app was started again with a file.
                    if (step == 2 && what < 8)
                        main.handleKey (K (what < 4 ? 'z' : '3', what < 4 ? ctrl : 0, 0));
                    else if (step == 2 && what == 8)
                        session.openSong (ui::createDemoSong());
                }

                mouse (to, {});
            }

            closeMenus();

            if (i % 8 == 0)
                pump (1);

            largest = std::max (largest, session.getSong().playlist.size());

            if (std::string why; ! song::isValid (session.getSong(), &why))
                problem = "step " + juce::String (i) + ": " + why;
            else if (session.getPattern() >= (int) session.getSong().patterns.size() || session.getChannel() >= (int) session.getSong().channels.size()
                      || session.getInsert() > session.getMasterIndex())
                problem = "step " + juce::String (i) + ": something is selected that does not exist";
            else if (! main.getDock().getLayout().isValid())
                problem = "step " + juce::String (i) + ": the layout is not valid";
        }

        check ("6000 random clicks, drags and keys leave a valid song", problem.isEmpty(), problem);
        check ("... and most keys did something", used.size() > std::size (keys) * 2 / 3, juce::String ((int) used.size()) + " of " + juce::String ((int) std::size (keys)));
        check ("... and the playlist was used", largest > 10, juce::String ((int) largest) + " clips");

        // What was made can be stored and read again.
        const auto file = data.getChildFile ("random.skdaw");
        const auto song = session.getSong();
        const auto saved = main.getProject().save (file), opened = main.getProject().open (file);
        check ("The result can be saved and opened", saved.wasOk() && opened.wasOk() && song::toText (session.getSong()) == song::toText (song),
               saved.getErrorMessage() + opened.getErrorMessage());
        juce::ModifierKeys::currentModifiers = {};
        window.removeKeyListener (&main.getDock());
        window.clearContentComponent();
    }

    /** The question after a crash. Whatever happens to it, the only copy of the user's work must not be lost. */
    void testRecoveryQuestion (te::Engine& engine)
    {
        std::cout << "\nAfter a crash" << std::endl;
        TemporaryFolder data;
        juce::PropertiesFile settings (data.getChildFile ("test.settings"), SessionRig::getOptions());
        const auto copy = data.getChildFile ("Recovery.skdaw");
        song::Song lost;

        const auto start = [&]
        {
            auto main = std::make_unique<ui::MainComponent> (engine, settings);
            main->setSize (900, 640);
            main->start ({});
            pump (50);
            return main;
        };
        const auto answer = [] (int number)
        {
            // On a machine that is busy, the question can take a while to come up, and so can what the answer does.
            auto& modal = *juce::ModalComponentManager::getInstance();

            if (waitFor ([&] { return modal.getNumModalComponents() > 0; }, 5000))
                modal.getModalComponent (0)->exitModalState (number);

            waitFor ([&] { return modal.getNumModalComponents() == 0; }, 5000);
            pump (100);
        };

        {
            auto main = start();
            main->getSession().change ([] (song::Song& s) { s.bpm = 87.0; });
            lost = main->getSession().getSong();
            main->getProject().writeRecovery();
        }

        const auto text = copy.loadFileAsString();
        check ("The app left a copy", text.isNotEmpty());

        {
            auto main = start();
            bool quit = false;
            main->onQuit = [&] { quit = true; };
            check ("It asks about the copy at the next start", juce::ModalComponentManager::getInstance()->getNumModalComponents() == 1);
            main->quitWhenReady();
            check ("Quitting without an answer keeps it", quit && copy.loadFileAsString() == text);
            answer (0);
            const auto backups = data.getChildFile ("Backup").findChildFiles (juce::File::findFiles, false, "*.skdaw");
            check ("Closing the question moves it to the backups", ! copy.exists() && backups.size() == 1 && backups[0].loadFileAsString() == text);
        }

        copy.replaceWithText (text);

        {
            auto main = start();
            answer (1);
            check ("Yes brings the song back, and it is not saved yet", main->getSession().getSong() == lost && main->getProject().isModified());
        }

        juce::Desktop::getInstance().getAnimator().cancelAllAnimations (false);
    }

    void testRecoveryOnProjectChange (te::Engine& engine)
    {
        std::cout << "\nRecovery during project changes" << std::endl;
        TemporaryFolder data;
        juce::PropertiesFile settings (data.getChildFile ("test.settings"), SessionRig::getOptions());
        ui::MainComponent main (engine, settings);
        main.setSize (900, 640);
        main.start ({});
        pump (50);
        auto& project = main.getProject();
        auto& session = main.getSession();
        const auto file = data.getChildFile ("song.skdaw");
        const auto copy = data.getChildFile ("Recovery.skdaw");
        check ("The project is saved", project.save (file).wasOk());
        session.change ([] (song::Song& s) { s.bpm = 97.0; });
        project.writeRecovery();
        const auto savedCopy = copy.loadFileAsString();
        check ("There is a recovery copy", savedCopy.isNotEmpty());
        const auto answer = [] (int number)
        {
            auto& modal = *juce::ModalComponentManager::getInstance();
            const bool appeared = waitFor ([&] { return modal.getNumModalComponents() > 0; }, 5000);
            check ("The expected question or message appears", appeared);
            if (appeared)
                modal.getModalComponent (0)->exitModalState (number);
            pump (100);
        };

        main.openWhenReady (data.getChildFile ("missing.skdaw"));
        answer (2);
        check ("Discard followed by a failed open keeps the old recovery", project.isModified()
               && project.getFile() == file && copy.loadFileAsString() == savedCopy);
        answer (0); // the error message

        main.openWhenReady (file);
        answer (0);
        check ("Cancel keeps the recovery copy", copy.loadFileAsString() == savedCopy && project.isModified());

        main.openWhenReady (file);
        answer (2);
        check ("A successful open clears the old recovery copy", ! copy.exists() && ! project.isModified());

        // A copy failure belongs in the hint line, without stopping a successful save.
        const auto backup = project.getBackupFolder();
        check ("The backup folder is blocked", backup.replaceWithText ("occupied"));
        session.change ([] (song::Song& s) { s.bpm = 98.0; });
        check ("The project can still be saved", project.save (file).wasOk());
        pump (100);

        const auto warning = [&] () -> juce::String
        {
            for (auto* child : main.getChildren())
                if (auto* label = dynamic_cast<juce::Label*> (child->findChildWithID ("projectCopyWarning")); label != nullptr && label->isVisible())
                    return label->getText();
            return {};
        };
        check ("A backup failure is shown without a dialog", warning().containsIgnoreCase ("backup")
               && juce::ModalComponentManager::getInstance()->getNumModalComponents() == 0);

        check ("The backup folder is unblocked", backup.deleteFile());
        session.change ([] (song::Song& s) { s.bpm = 99.0; });
        check ("A later save succeeds", project.save (file).wasOk());
        pump (100);
        check ("A successful backup clears the warning", warning().isEmpty());

        const auto obstacle = copy.getChildFile ("obstacle");
        check ("The recovery path is blocked", copy.createDirectory().wasOk() && obstacle.replaceWithText ("occupied"));
        session.change ([] (song::Song& s) { s.bpm = 100.0; });
        project.writeRecovery();
        pump (100);
        check ("A recovery failure is shown without a dialog", warning().containsIgnoreCase ("recovery")
               && juce::ModalComponentManager::getInstance()->getNumModalComponents() == 0);
        check ("The recovery path is unblocked", obstacle.deleteFile() && copy.deleteFile());
        project.writeRecovery();
        pump (100);
        check ("A successful recovery clears the warning", warning().isEmpty() && copy.existsAsFile());
    }

    void testPiano (te::Engine& engine)
    {
        std::cout << "\nPiano" << std::endl;
        SessionRig sessionRig (engine);
        auto& session = sessionRig.session;
        auto panel = ui::createNotesPanel (session);
        panel->setSize (600, 400);

        // Straight to the panel, so that neither the real mouse nor other windows matter.
        auto source = juce::Desktop::getInstance().getMainMouseSource();
        const auto now = juce::Time::getCurrentTime();
        const auto event = [&] (juce::Point<float> p, bool down)
        {
            return juce::MouseEvent (source, p, down ? left() : juce::ModifierKeys(), 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, panel.get(), panel.get(), now, { 20.0f, 200.0f }, now, 1, false);
        };
        const auto notes = session.getSong();
        panel->mouseDown (event ({ 20.0f, 200.0f }, true));
        check ("A key sounds while it is held", session.isNotePlaying());
        panel->mouseDrag (event ({ 70.0f, 260.0f }, true));
        check ("... and the next one when the mouse slides", session.isNotePlaying());
        panel->mouseUp (event ({ 70.0f, 260.0f }, false));
        check ("... until it is let go", ! session.isNotePlaying());
        check ("The keys change nothing in the song", session.getSong() == notes && ! session.canUndo());

        panel->mouseDown (event ({ 300.0f, 200.0f }, true));
        check ("Drawing a note plays it", session.isNotePlaying() && session.getSong() != notes);
        panel->mouseUp (event ({ 300.0f, 200.0f }, false));
        check ("... and one undo removes it", ! session.isNotePlaying() && (session.undo(), session.getSong() == notes));
    }

    /** Names and values are written where they are, and a turn of the wheel is one step to undo. */
    void testNamesAndKnobs (te::Engine& engine)
    {
        std::cout << "\nNames and knobs" << std::endl;
        SessionRig sessionRig (engine);
        auto& session = sessionRig.session;
        session.openSong (song::createEmptySong());
        const auto pump = [] { juce::MessageManager::getInstance()->runDispatchLoopUntil (50); };
        auto window = std::make_unique<juce::Component>();
        window->setSize (400, 300);
        window->addToDesktop (0);
        window->setVisible (true);
        const auto getBox = [&] { return window->getNumChildComponents() > 0 ? dynamic_cast<juce::TextEditor*> (window->getChildComponent (window->getNumChildComponents() - 1)->getChildComponent (0)) : nullptr; };

        ui::actions::renameInsert (session, 2, window.get());
        check ("A name is written in a small field inside the window", getBox() != nullptr && window->getLocalBounds().contains (getBox()->getParentComponent()->getBounds()));
        getBox()->setText ("Drums", false);
        getBox()->onReturnKey();
        pump();
        check ("Enter takes it", song::getInsertName (session.getSong(), 2) == "Drums" && getBox() == nullptr);

        ui::actions::renameInsert (session, 2, window.get());
        getBox()->setText ("Nothing", false);
        getBox()->onEscapeKey();
        pump();
        check ("Esc leaves it as it was", song::getInsertName (session.getSong(), 2) == "Drums" && getBox() == nullptr);

        ui::actions::renameInsert (session, 2, window.get());
        getBox()->setText ("Bus", false);
        getBox()->onFocusLost();
        pump();
        check ("A click somewhere else takes it too", song::getInsertName (session.getSong(), 2) == "Bus" && getBox() == nullptr);
        ui::actions::renameInsert (session, 2, window.get());
        getBox()->setText ("", false);
        ui::actions::finishNaming();        // as when the song is saved
        pump();
        check ("A mixer track can lose its name again", song::getInsertName (session.getSong(), 2) == "Insert 3" && getBox() == nullptr);
        ui::actions::renameInsert (session, 2, window.get());       // is still open when the window goes

        {
            ui::Knob knob (session, "Volume", -60.0, 6.0, 0.0, false);
            knob.setSize (30, 30);
            knob.onValueChange = [&] { session.change ([&] (song::Song& s) { s.masterDb = knob.getValue(); }); };
            auto source = juce::Desktop::getInstance().getMainMouseSource();
            auto now = juce::Time::getCurrentTime();        // JUCE takes two at the same time for one
            const auto event = [&] (float y) { now += juce::RelativeTime::milliseconds (5); return juce::MouseEvent (source, { 10.0f, y }, {}, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &knob, &knob, now, { 10.0f, y }, now, 0, false); };
            const juce::MouseWheelDetails up { 0.0f, 0.2f, false, false, false };
            knob.setValue (-40.0, juce::sendNotificationSync);
            knob.mouseEnter (event (5.0f));
            knob.mouseWheelMove (event (5.0f), up);
            const auto before = session.getSong();
            check ("A knob that was scrolled under the mouse leaves the wheel alone", knob.getValue() == -40.0);

            for (int i = 0; i < 5; ++i)
                knob.mouseWheelMove (event (8.0f), up);

            const auto turned = session.getSong();
            check ("One that the mouse was moved to follows it", turned.masterDb > before.masterDb);
            session.undo();
            check ("... and all of it is one step to undo", session.getSong() == before);
            session.redo();
            knob.setValue (session.getSong().masterDb, juce::dontSendNotification);
            knob.mouseWheelMove (event (8.0f), up);
            session.undo();
            check ("After an undo, a new turn is a step of its own", session.getSong() == turned);

            knob.textFromValueFunction = [] (double v) { return theme::describeDb (v) + " dB"; };
            knob.setValue (-3.0, juce::dontSendNotification);
            check ("The line at the bottom shows what it is, and its value", ui::HintBar::find (&knob) == "Volume: " + theme::describeDb (-3.0) + " dB", ui::HintBar::find (&knob));
        }

        window.reset();
        pump();
        check ("A field goes with its window", true);
    }

    /** The lane under the notes, with the wheels of a keyboard */
    void testWheelLane (te::Engine& engine)
    {
        std::cout << "\nWheels under the notes" << std::endl;
        SessionRig sessionRig (engine);
        auto& session = sessionRig.session;
        session.openSong (song::createEmptySong());
        juce::PopupMenu menu;
        auto panel = ui::createNotesPanel (session, [&] (juce::PopupMenu m) { menu = std::move (m); });
        panel->setSize (78 + 12 + 802, 500);           // one bar is 800 pixels, and the lane is 64 high with 6 above and below
        const auto at = [] (double beat, double height) { return juce::Point<float> ((float) (78.0 + beat * 200.0), (float) (500.0 - 12.0 - 6.0 - height * 52.0)); };
        auto source = juce::Desktop::getInstance().getMainMouseSource();
        const auto now = juce::Time::getCurrentTime();
        const auto event = [&] (juce::Point<float> p, juce::ModifierKeys mods) { return juce::MouseEvent (source, p, mods, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, panel.get(), panel.get(), now, p, now, 1, true); };
        const auto drag = [&] (std::vector<juce::Point<float>> way, juce::ModifierKeys mods = left())
        {
            panel->mouseDown (event (way.front(), mods));

            for (auto& p : way)
                panel->mouseDrag (event (p, mods));

            panel->mouseUp (event (way.back(), {}));
        };
        const auto choose = [&] (const juce::String& item)
        {
            menu = {};
            drag ({ { 30.0f, 460.0f } });

            for (juce::PopupMenu::MenuItemIterator it (menu); it.next();)
                if (it.getItem().text == item && it.getItem().isEnabled && it.getItem().action != nullptr)
                    return it.getItem().action(), true;

            return false;
        };
        const auto getAt = [&] (song::Wheel w, double beat) { return song::getWheel (session.getSong().patterns[0], session.getChannel(), w, beat); };
        constexpr auto bend = song::Wheel::bend, modulation = song::Wheel::modulation;
        const auto before = session.getSong();
        const juce::ModifierKeys right (juce::ModifierKeys::rightButtonModifier);

        check ("The lane has a menu, with nothing to remove yet", choose ("Pitch bend") && ! choose ("Fjern pitch bend"));
        drag ({ at (1.0, 0.5), at (1.5, 0.75), at (2.0, 1.0) });
        check ("A bend is drawn from the middle", std::abs (getAt (bend, 1.5) - 0.5) < 0.05 && getAt (bend, 2.0) > 0.95 && getAt (bend, 2.1) == 0.0 && getAt (bend, 0.9) == 0.0, juce::String (getAt (bend, 1.5), 2));
        drag ({ at (1.6, 0.0), at (1.4, 0.0) }, right);
        check ("The right button puts it at rest", getAt (bend, 1.5) == 0.0 && getAt (bend, 1.3) > 0.2 && getAt (bend, 1.7) > 0.6);
        session.undo();
        session.undo();
        check ("Each stroke is one step to undo", session.getSong() == before);
        drag ({ at (3.0, 0.2), at (4.5, 0.2) });
        check ("A stroke past the end does not make the pattern longer", session.getSong().patterns[0].lengthBeats == 4.0 && getAt (bend, 3.9) < -0.5);
        check ("The other wheel has a lane of its own", choose ("Mod wheel"));
        drag ({ at (0.0, 1.0), at (1.0, 1.0) });
        check ("... from the bottom", getAt (modulation, 0.5) == 1.0 && getAt (bend, 0.5) == 0.0 && getAt (modulation, 1.5) == 0.0);
        check ("A dot shows which ones are used", choose (juce::String::fromUTF8 ("Pitch bend •")));
        const auto picture = panel->createComponentSnapshot (panel->getLocalBounds());
        const auto countBright = [&] (double beat, double height)
        {
            // In a small square, because a curve has soft edges
            const auto p = at (beat, height).toInt();
            int n = 0;

            for (int x = -3; x <= 3; ++x)
                for (int y = -3; y <= 3; ++y)
                    n += picture.getPixelAt (p.x + x, p.y + y).getBrightness() > 0.45f;

            return n;
        };
        check ("Both can be removed", choose ("Clear pitch bend") && choose ("Clear mod wheel") && session.getSong() == before);
        check ("... and it is drawn", countBright (3.5, 0.2) > 5 && countBright (3.5, 0.8) == 0 && countBright (0.6, 0.5) > 5 && countBright (0.6, 0.2) == 0,
               juce::String (countBright (3.5, 0.2)) + ", " + juce::String (countBright (3.5, 0.8)) + ", " + juce::String (countBright (0.6, 0.5)) + ", " + juce::String (countBright (0.6, 0.2)));
        check ("The velocities are still there", choose ("Velocity"));

        // A pattern with nothing but a wheel, and then back to the first one
        const auto getShown = [&]
        {
            drag ({ { 30.0f, 460.0f } });

            for (juce::PopupMenu::MenuItemIterator it (menu); it.next();)
                if (it.getItem().isTicked)
                    return it.getItem().text;

            return juce::String();
        };
        session.change ([&] (song::Song& s) { s.patterns.push_back ({ "Wheel", 4.0 }); s.patterns.back().wheels[{ 0, modulation }] = { { 1.0, 0.5 } }; });
        session.selectPattern (1);
        check ("A pattern with only a wheel shows it", getShown().startsWith ("Mod wheel"), getShown());
        session.selectPattern (0);
        check ("... and the others go on as before", getShown() == "Velocity", getShown());
    }

    void testPlaylist (te::Engine& engine)
    {
        std::cout << "\nPlaylist" << std::endl;
        SessionRig sessionRig (engine);
        TemporaryFolder folder;
        auto& session = sessionRig.session;
        auto empty = song::createEmptySong();
        empty.bpm = 120.0;
        session.openSong (empty);
        bool isOpened = false;
        auto panel = ui::createPlaylistPanel (session, [&] { isOpened = true; });
        panel->setSize (1200, 400);
        const auto file = writeSound (folder.getChildFile ("vokal.wav"));

        // A bar is 70 pixels, and the first one starts at 158. A lane is 46 pixels, from 38.
        const auto at = [] (double beat, int lane) { return juce::Point<float> ((float) (158.0 + beat * 17.5), (float) (38 + lane * 46 + 30)); };
        auto source = juce::Desktop::getInstance().getMainMouseSource();
        const auto now = juce::Time::getCurrentTime();
        const auto event = [&] (juce::Point<float> p, juce::Point<float> from, juce::ModifierKeys mods)
        {
            return juce::MouseEvent (source, p, mods, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, panel.get(), panel.get(), now, from, now, 1, p != from);
        };
        const auto drag = [&] (juce::Point<float> from, juce::Point<float> to, juce::ModifierKeys mods = left())
        {
            panel->mouseDown (event (from, from, mods));
            panel->mouseDrag (event ((from + to) / 2.0f, from, mods));
            panel->mouseDrag (event (to, from, mods));
            panel->mouseUp (event (to, from, {}));
        };
        const auto& song = session.getSong();
        auto& drop = dynamic_cast<juce::FileDragAndDropTarget&> (*panel);
        check ("Sound files can be dropped, and other files not", drop.isInterestedInFileDrag ({ file.getFullPathName() }) && ! drop.isInterestedInFileDrag ({ "/x/song.txt" }));
        drop.filesDropped ({ file.getFullPathName() }, (int) at (4.7, 1).x, (int) at (4.7, 1).y);
        check ("Only what can be opened again tomorrow", ! drop.isInterestedInFileDrag ({ "/x/song.wma" }));
        check ("A dropped file becomes an audio clip on the grid", song.playlist.size() == 1 && song.playlist[0].kind == song::Placement::Kind::audio && song.playlist[0].startBeat == 4.0
                                                                    && song.playlist[0].track == 1 && song::getLength (song, song.playlist[0]) == 24.0 && song.audio[0].name == "vokal");
        check ("... on a mixer track of its own", song.inserts[(size_t) song.audio[0].insert].name == "Audio" && std::none_of (song.channels.begin(), song.channels.end(), [&] (auto& c) { return c.insert == song.audio[0].insert; }));

        // The shape is read in the background. There is a click every half beat, and nothing in between.
        std::set<juce::uint32> colours;
        const auto isDrawn = [&]
        {
            const auto image = panel->createComponentSnapshot (panel->getLocalBounds());
            colours.clear();

            for (int x = 260; x < 300; ++x)
                colours.insert (image.getPixelAt (x, 38 + 46 + 23).getARGB());

            return colours.size() > 1;
        };
        check ("Its shape is drawn", waitFor (isDrawn, 3000));

        drag (at (4.0, 1) + juce::Point<float> (3.0f, 0.0f), at (8.3, 1));
        check ("Dragging the left edge cuts the start off", song.playlist[0].startBeat == 8.0 && song.playlist[0].offset == 2.0 && song::getLength (song, song.playlist[0]) == 20.0);
        drag (at (28.0, 1) - juce::Point<float> (3.0f, 0.0f), at (20.2, 1));
        check ("... and the right edge the end", song.playlist[0].startBeat == 8.0 && song::getLength (song, song.playlist[0]) == 12.0);
        session.undo();
        check ("Each is one step to undo", song::getLength (song, song.playlist[0]) == 20.0 && song.playlist[0].offset == 2.0);
        session.redo();

        drag (at (12.0, 1), at (16.0, 2));
        check ("The middle moves it", song.playlist[0].startBeat == 12.0 && song.playlist[0].track == 2 && song.playlist[0].offset == 2.0);

        panel->handleKey (juce::KeyPress ('c'));
        drag (at (16.4, 2), at (16.4, 2));
        check ("The slice tool divides it at the grid", song.playlist.size() == 2 && song.playlist[1].startBeat == 16.0 && song.playlist[1].offset == 4.0 && song.audio.size() == 1);
        panel->handleKey (juce::KeyPress ('p'));

        // Patterns are cut in the same way.
        drag (at (0.5, 0), at (0.5, 0));
        const auto pattern = std::find_if (song.playlist.begin(), song.playlist.end(), [] (auto& p) { return p.kind == song::Placement::Kind::pattern; }) - song.playlist.begin();
        drag (at (4.0, 0) - juce::Point<float> (3.0f, 0.0f), at (2.0, 0), juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::altModifier));
        check ("A pattern can be made shorter too, off the grid with Alt", std::abs (song::getLength (song, song.playlist[(size_t) pattern]) - 2.0) < 0.2 && song.patterns[0].lengthBeats == 4.0,
               juce::String (song::getLength (song, song.playlist[(size_t) pattern])));

        panel->mouseDoubleClick (event (at (13.0, 2), at (13.0, 2), left()));
        check ("A double click on audio does not open a pattern", ! isOpened);
        juce::ModalComponentManager::getInstance()->cancelAllModalComponents();
        pump (50);
        panel->mouseDoubleClick (event (at (1.0, 0), at (1.0, 0), left()));
        check ("... but one on a pattern does", isOpened);

        drag (at (13.0, 2), at (13.0, 2), juce::ModifierKeys (juce::ModifierKeys::rightButtonModifier));
        drag (at (17.0, 2), at (17.0, 2), juce::ModifierKeys (juce::ModifierKeys::rightButtonModifier));
        check ("A right click deletes audio", song.playlist.size() == 1 && song.playlist[0].kind == song::Placement::Kind::pattern);
        check ("The file in the project does not have it any more", session.getSongForFile().audio.empty());
        session.undo();
        check ("... and undo brings it back", song.playlist.size() == 2 && song.audio.size() == 1);

        // The menu for tempo and length
        session.openSong (empty);
        session.change ([] (song::Song& s) { s.bpm = 120.0; });
        ui::actions::addAudio (session, file.getFullPathName().toStdString(), "vokal", 0.0, 0);
        const auto choose = [&] (const juce::String& text)
        {
            juce::PopupMenu menu;
            ui::actions::addTempoItems (menu, session, song.playlist[0].id, panel.get());

            for (juce::PopupMenu::MenuItemIterator it (menu, true); it.next();)
                if (it.getItem().text == text && it.getItem().isEnabled && it.getItem().action != nullptr)
                {
                    it.getItem().action();
                    return true;
                }

            return false;
        };
        const auto natural = song::getLength (song);
        check ("Audio without a known tempo is as it was", song.audio[0].bpm == 0.0 && ! choose (theme::utf8 ("Preserve pitch")));
        check ("It can follow the tempo from now on", choose (theme::utf8 ("Follow song tempo")) && song.audio[0].bpm == 120.0 && std::abs (song::getLength (song) - natural) < 1.0e-9);
        session.change ([] (song::Song& s) { s.bpm = 60.0; });
        check ("... and then it lasts as many beats", std::abs (song::getLength (song) - natural) < 1.0e-9);
        check ("It can be stretched to a number of bars", choose ("8 bars") && std::abs (song::getLength (song) - 32.0) < 1.0e-9 && choose (theme::utf8 ("Half length")) && std::abs (song::getLength (song) - 16.0) < 1.0e-9);
        check ("... and go along like a record", choose (theme::utf8 ("Preserve pitch")) && ! song.audio[0].keepsPitch);
        const auto parse = [] (const char* text) { return ui::actions::parseTempo (theme::utf8 (text)); };
        check ("A tempo can be written in many ways", parse ("128") == 128.0 && parse ("ca 128") == 128.0 && parse ("92,5 bpm") == 92.5 && parse (" 174.25") == 174.25
                                                        && parse ("") == 0.0 && parse ("fort") == 0.0 && parse ("5") == 0.0 && parse ("99999") == 0.0);
        check ("Then it can be as it was again", choose (theme::utf8 ("Follow song tempo")) && song.audio[0].bpm == 0.0);

        // Small movements, and clips that are off the grid
        session.openSong (empty);
        ui::actions::addAudio (session, file.getFullPathName().toStdString(), "vokal", 4.12, 1);
        const auto placed = song.playlist[0];
        drag (at (10.0, 1), at (10.0, 1).translated (2.0f, 1.0f));
        drag (at (28.12, 1).translated (-3.0f, 0.0f), at (28.12, 1).translated (-5.0f, 0.0f));
        check ("A click that shakes a little changes nothing", song.playlist[0] == placed);
        drag (at (10.0, 1), at (14.2, 1));
        check ("A clip that is off the grid stays as far off it", std::abs (song.playlist[0].startBeat - 8.12) < 1.0e-6, juce::String (song.playlist[0].startBeat));

        // One bar, on a grid of one bar
        session.openSong (empty);
        drag (at (0.5, 0), at (0.5, 0));
        drag (at (4.0, 0).translated (-3.0f, 0.0f), at (2.2, 0));
        check ("A clip of one bar can be made shorter, on a finer grid", song::getLength (song, song.playlist[0]) == 2.0, juce::String (song::getLength (song, song.playlist[0])));
        drag (at (2.0, 0).translated (-3.0f, 0.0f), at (-3.0, 0));
        const auto tiny = song::getLength (song, song.playlist[0]);
        drag (at (0.0, 0).translated (4.0f, 0.0f), at (4.3, 0));
        check ("... and a tiny one can be pulled out again", tiny < 0.3 && song::getLength (song, song.playlist[0]) == 4.0, juce::String (tiny) + " to " + juce::String (song::getLength (song, song.playlist[0])));
        panel->handleKey (juce::KeyPress ('c'));
        drag (at (1.9, 0), at (1.9, 0));
        check ("... and divided", song.playlist.size() == 2 && song.playlist[1].startBeat == 2.0);
        panel->handleKey (juce::KeyPress ('p'));

        // Several files at once, more than there are tracks for, and one that is not a sound
        session.openSong (empty);
        const auto wrong = folder.getChildFile ("wrong.wav");
        wrong.replaceWithText ("hello");
        const auto numTracks = (int) song.tracks.size();
        panel->setSize (1200, 38 + 46 * (numTracks + 1) + 12);
        drop.filesDropped ({ file.getFullPathName(), wrong.getFullPathName(), file.getFullPathName(), "/x/song.wma" }, (int) at (0.0, 0).x, (int) at (0.0, numTracks - 1).y);
        check ("Several files are put below each other, with a new track when it is needed", song.playlist.size() == 2 && song.playlist[0].track == numTracks - 1 && song.playlist[1].track == numTracks && (int) song.tracks.size() == numTracks + 1);
        session.undo();
        check ("... as one step to undo", session.getSong() == empty);
        pump (50);
        juce::ModalComponentManager::getInstance()->cancelAllModalComponents();
        pump (50);
        panel->setSize (1200, 400);

        // The page follows a playhead that leaves it, but not when the user has scrolled away.
        ui::actions::addAudio (session, file.getFullPathName().toStdString(), "vokal", 200.0, 0);
        session.setSongMode (true);
        const auto isShown = [&]
        {
            // Only the playhead is white from the ruler down to the bottom.
            const auto image = panel->createComponentSnapshot (panel->getLocalBounds());
            const auto isWhite = [&] (int x) { return image.getPixelAt (x, 200) == juce::Colours::white && image.getPixelAt (x, 380) == juce::Colours::white; };

            for (int x = 158; x < 1180; ++x)
                if (isWhite (x))
                    return true;

            return false;
        };
        session.play();
        pump (100);
        const bool atFirst = isShown();
        session.setPosition (100.0);
        pump (150);
        check ("The page follows the playhead", atFirst && isShown());
        juce::MouseWheelDetails wheel {};
        wheel.deltaX = 10.0f;
        panel->mouseWheelMove (event (at (4.0, 0), at (4.0, 0), {}), wheel);
        session.setPosition (100.0);        // without a sound card it does not stay there by itself
        pump (150);
        check ("... but not someone who scrolls away from it", ! isShown());
        session.stop();
        session.openSong (empty);

        // A clip that is recorded, further down and further to the right
        session.liveClip = ui::Session::LiveClip { 15, 100.0, 300.0, { { 100.0, 0.5f }, { 200.0, 0.8f }, { 299.0, 1.0f } } };
        pump (100);
        const auto image = panel->createComponentSnapshot (panel->getLocalBounds());
        bool isRed = false;

        for (int y = 40; y < 380 && ! isRed; ++y)
            for (int x = 160; x < 1180 && ! isRed; ++x)
                isRed = image.getPixelAt (x, y) == theme::recordRed.darker (0.6f);

        check ("A recording further down is scrolled to, but not one further to the right", ! isRed);
        session.liveClip->startBeat = 20.0;
        pump (100);
        const auto later = panel->createComponentSnapshot (panel->getLocalBounds());

        for (int y = 40; y < 380 && ! isRed; ++y)
            for (int x = 160; x < 1180 && ! isRed; ++x)
                isRed = later.getPixelAt (x, y) == theme::recordRed.darker (0.6f);

        check ("... and is drawn in red", isRed);
        session.liveClip.reset();
        panel = nullptr;
        pump (50);
    }

    /** Steps that are copied from a bass, which is played low, to a drum */
    void testCopiedSteps (te::Engine& engine)
    {
        std::cout << "\nCopied steps" << std::endl;
        SessionRig rig (engine);
        auto& session = rig.session;
        juce::Component mainArea;
        ui::PluginWindows windows (session, rig.settings, mainArea);
        const auto panel = ui::createChannelPanel (session, windows, [] {}, [] {});
        panel->setBounds (0, 0, 800, 400);
        const auto press = [&] (int key) { return panel->handleKey (juce::KeyPress (key, juce::ModifierKeys::ctrlModifier, 0)); };
        const auto notes = [&] (int channel) { return session.getSong().patterns[(size_t) session.getPattern()].notesByChannel.at (channel); };
        const auto isAll = [] (const std::vector<song::Note>& row, int pitch) { return ! row.empty() && std::all_of (row.begin(), row.end(), [pitch] (auto& n) { return n.pitch == pitch; }); };

        ui::actions::addChannel (session, "synth:bass", "Bass");
        const auto bass = session.getChannel();
        ui::actions::fillSteps (session, 4);
        const auto low = isAll (notes (bass), 36);
        press ('c');
        ui::actions::addChannel (session, "synth:keys", "Keys");
        const auto keys = session.getChannel();
        press ('v');
        check ("Steps from a bass are steps on another channel", low && isAll (notes (keys), 60) && notes (keys).size() == notes (bass).size());
        press ('c');
        session.selectChannel (bass);
        press ('v');
        check ("... and the other way round", isAll (notes (bass), 36));

        session.change ([&] (song::Song& s) { s.patterns[(size_t) session.getPattern()].notesByChannel[bass] = { { 0.0, 1.5, 40, 100 }, { 2.0, 0.25, 36, 100 } }; });
        press ('c');
        session.selectChannel (keys);
        press ('v');
        check ("A melody keeps its notes", notes (keys) == notes (bass));
    }

    void testCurve (te::Engine& engine)
    {
        std::cout << "\nCurve editor" << std::endl;
        SessionRig sessionRig (engine);
        auto& session = sessionRig.session;
        session.openSong (song::createEmptySong());
        juce::PopupMenu menu;
        auto panel = ui::createCurvePanel (session, [&] (juce::PopupMenu m) { menu = std::move (m); });
        panel->setSize (76 + 20 + 800, 24 + 12 + 20 + 200);        // the curve is 800 by 200 pixels
        int wanted = 0;
        session.onEditCurve = [&] { ++wanted; };
        const auto clip = ui::actions::addAutomation (session, { song::Target::Kind::channelVolume, 0, {} });
        session.editCurve (clip);
        check ("The editor is asked for", wanted == 1 && session.isAutomated ({ song::Target::Kind::channelVolume, 0, {} }) && ! session.isAutomated ({ song::Target::Kind::channelVolume, 1, {} }));

        // 16 beats of 50 pixels
        const auto at = [] (double beat, double value) { return juce::Point<float> ((float) (86.0 + beat * 50.0), (float) (24.0 + 10.0 + (1.0 - value) * 200.0)); };
        auto source = juce::Desktop::getInstance().getMainMouseSource();
        const auto now = juce::Time::getCurrentTime();
        const auto event = [&] (juce::Point<float> p, juce::Point<float> from, juce::ModifierKeys mods)
        {
            return juce::MouseEvent (source, p, mods, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, panel.get(), panel.get(), now, from, now, 1, p != from);
        };
        const auto drag = [&] (juce::Point<float> from, juce::Point<float> to, juce::ModifierKeys mods = left())
        {
            panel->mouseDown (event (from, from, mods));
            panel->mouseDrag (event (to, from, mods));
            panel->mouseUp (event (to, from, {}));
        };
        const auto points = [&]() -> const std::vector<song::Point>& { return session.getSong().automation[0].points; };
        const auto normal = song::toFader (session.getSong().channels[0].volumeDb);
        check ("A new curve is flat, and as long as the song", points().size() == 2 && points()[0].value == normal && points()[1].value == normal && points()[1].beat == 16.0);

        drag (at (4.1, 0.2), at (6.2, 0.5));
        check ("A click makes a point, which can be dragged on, on the grid", points().size() == 3 && points()[1].beat == 6.0 && std::abs (points()[1].value - 0.5) < 0.01,
               juce::String (points()[1].beat) + ", " + juce::String (points()[1].value));
        drag (at (6.0, 0.5), at (7.4, 1.0), juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::altModifier));
        check ("Alt is free from the grid", points().size() == 3 && std::abs (points()[1].beat - 7.4) < 0.02 && points()[1].value > 0.99);

        const auto middle = at (3.7, song::getValue (points(), 3.7));
        drag (middle, middle.translated (0.0f, 50.0f));
        check ("The handle bends the line the way it is dragged", points().size() == 3 && std::abs (points()[0].bend - 0.5) < 0.01 && song::getValue (points(), 3.7) < (normal + 1.0) / 2.0, juce::String (points()[0].bend));
        const auto bent = at (3.7, song::getValue (points(), 3.7));
        drag (bent, bent, juce::ModifierKeys (juce::ModifierKeys::rightButtonModifier));
        check ("... and a right click makes it straight again", points()[0].bend == 0.0);

        const auto grabbed = at (7.4, 1.0).translated (2.0f, 4.0f);
        drag (grabbed, grabbed.translated (2.0f, 100.0f));
        check ("Another value does not move a point in time, or make it jump to the mouse", std::abs (points()[1].beat - 7.4) < 0.02 && std::abs (points()[1].value - 0.5) < 0.01,
               juce::String (points()[1].beat) + ", " + juce::String (points()[1].value));
        drag (at (7.4, 0.5), at (9.1, 0.5));
        check ("... and another time does not change the value", points()[1].beat == 9.0 && std::abs (points()[1].value - 0.5) < 0.01);

        drag (at (12.0, 0.3), at (12.0, 0.3), juce::ModifierKeys (juce::ModifierKeys::rightButtonModifier));
        check ("A right click makes a point too", points().size() == 4 && points()[2].beat == 12.0);
        const auto length = [&] { return session.getSong().playlist[0].length; };
        check ("The clip is as long as before", length() == 16.0);
        panel->mouseWheelMove (event (at (0.0, 0.5), at (0.0, 0.5), juce::ModifierKeys (juce::ModifierKeys::ctrlModifier)), { 0.0f, -1.0f, false, false, false });
        const auto wide = 50.0 / 1.6;
        const auto zoomed = [&] (double beat, double value) { return juce::Point<float> ((float) (86.0 + beat * wide), at (beat, value).y); };
        drag (zoomed (20.0, 0.7), zoomed (20.0, 0.7));
        check ("A point after the end of the clip makes it longer", points().size() == 5 && points()[4].beat == 20.0 && length() == 20.0, juce::String (length()));
        drag (zoomed (20.0, 0.7), zoomed (18.0, 0.7));
        check ("... and it keeps its length when that point goes back", points()[4].beat == 18.0 && length() == 20.0);

        const auto choose = [&] (juce::Point<float> where, const char* item)
        {
            menu = {};
            drag (where, where, juce::ModifierKeys (juce::ModifierKeys::rightButtonModifier));

            for (juce::PopupMenu::MenuItemIterator it (menu); it.next();)
                if (it.getItem().text == item && it.getItem().isEnabled && it.getItem().action != nullptr)
                    return it.getItem().action(), true;

            return false;
        };
        check ("The menu of a point makes a step, and a line again", choose (zoomed (9.0, 0.5), "Hold value until next point") && points()[1].bend == song::hold && song::getValue (points(), 11.9) == points()[1].value
                                                                       && choose (zoomed (9.0, 0.5), "Line to next point") && points()[1].bend == 0.0);
        check ("... and deletes the point", choose (zoomed (9.0, 0.5), "Delete point") && points().size() == 4 && points()[1].beat == 12.0);
        check ("The last point has no line to change", ! choose (zoomed (18.0, 0.7), "Hold value until next point"));

        // The next clip for the same knob
        session.change ([] (song::Song& s) { s.playlist.push_back (s.playlist[0]); s.playlist[1].id = 99; s.playlist[1].startBeat = 21.0; });
        drag (zoomed (23.0, 0.7), zoomed (23.0, 0.7));
        check ("A clip never gets longer than to the next one for the same knob", length() == 21.0 && points().size() == 5, juce::String (length()));

        while (points().size() > 1)
            if (const auto size = points().size(); ! choose (zoomed (points()[0].beat, points()[0].value), "Delete point") || points().size() != size - 1)
                break;

        check ("The last one stays", points().size() == 1 && ! choose (zoomed (points()[0].beat, points()[0].value), "Delete point"), juce::String ((int) points().size()));

        for (int i = 0; i < 19; ++i)
            session.undo();

        check ("Each was one step to undo", session.getSong().automation.empty() && session.getSong().playlist.empty());
        const auto image = panel->createComponentSnapshot (panel->getLocalBounds());
        check ("Without a clip there is only a text", image.isValid());
        panel = nullptr;
    }

    /** There is no sound card in this test. Waiting for one would freeze the window. */
    void testPreviewWithoutDevice (te::Engine& engine)
    {
        SessionRig sessionRig (engine);
        auto& session = sessionRig.session;
        const auto start = juce::Time::getMillisecondCounterHiRes();

        for (int i = 0; i < 5; ++i)
            session.preview ("kick");

        const auto taken = juce::Time::getMillisecondCounterHiRes() - start;
        check ("Listening to sounds never waits for a sound card", taken < 500.0, juce::String (taken, 1) + " ms");
    }

    void testTransport (te::Engine& engine)
    {
        std::cout << "\nTransport" << std::endl;
        SessionRig sessionRig (engine);
        auto& session = sessionRig.session;
        ui::Recorder recorder (session, sessionRig.settings);
        ui::TypingKeyboard typing (session);
        ui::TransportBar bar (session, recorder, typing);

        for (auto* name : { "File", "Edit", "Add", "View", "Layout", "Options", "Help" })
            bar.addMenu (name, [] { return juce::PopupMenu(); });

        juce::String overlap;

        for (int width = 860; width <= 2000; width += 10)
        {
            bar.setSize (width, 60);

            for (auto* a : bar.getChildren())
                for (auto* b : bar.getChildren())
                    if (a != b && a->isVisible() && b->isVisible() && a->getBounds().intersects (b->getBounds()))
                        overlap = "at " + juce::String (width);
        }

        check ("Nothing overlaps in any width", overlap.isEmpty(), overlap);

        juce::String wrong;

        for (auto bpm : { 60.0, 97.0, 124.0, 173.3 })
        {
            session.change ([bpm] (song::Song& s) { s.bpm = bpm; });

            for (int beat = 0; beat < 128; ++beat)
            {
                session.setPosition (beat);
                const auto wanted = juce::String (beat / 4 + 1) + "." + juce::String (beat % 4 + 1) + ".1";

                if (const auto shown = ui::describePosition (session.getPosition()); shown != wanted)
                    wrong = shown + " instead of " + wanted + " at " + juce::String (bpm) + " bpm";
            }
        }

        check ("The position is right on every whole beat", wrong.isEmpty(), wrong);
    }
}

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI init;

    if (isPluginSearch (juce::StringArray (argv + 1, argc - 1)))
        return 0;

    theme::Look look;
    juce::LookAndFeel::setDefaultLookAndFeel (&look);

    {
        testStartupLogo();
        Rig rig;
        testDragging (rig);
        testWindows (rig);
        testRandomInput (rig);
    }

    {
        te::Engine engine ("SkDawUiTest", nullptr, std::make_unique<ScanningBehaviour>());
        testTransport (engine);
        testPiano (engine);
        testNamesAndKnobs (engine);
        testWheelLane (engine);
        testPlaylist (engine);
        testCopiedSteps (engine);
        testCurve (engine);
        testPreviewWithoutDevice (engine);
        testOldLayout (engine);
        testMainWindow (engine);
        testRecoveryQuestion (engine);
        testRecoveryOnProjectChange (engine);
    }

    juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
    return finish();
}
