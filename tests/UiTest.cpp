// SPDX-License-Identifier: AGPL-3.0-only
/*  Windows, tabs and dragging, with real windows and simulated mouse events. */
#include "SessionRig.h"
#include "song/SongEdits.h"
#include "song/SongFile.h"
#include "ui/MainComponent.h"

using namespace test;
using juce::Point;

namespace
{
    struct DummyPanel : ui::Panel
    {
        juce::Component* getToolbar() override      { return nullptr; }
    };

    juce::ModifierKeys left (bool ctrl = false)
    {
        return juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier | (ctrl ? juce::ModifierKeys::ctrlModifier : 0));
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
            if (auto* question = juce::ModalComponentManager::getInstance()->getModalComponent (0))
                question->exitModalState (number);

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
        ui::TransportBar bar (session);

        for (auto* name : { "Fil", "Rediger", "Legg til", "Vis", "Oppsett", "Valg", "Hjelp" })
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
        Rig rig;
        testDragging (rig);
        testWindows (rig);
        testRandomInput (rig);
    }

    {
        te::Engine engine ("SkDawUiTest", nullptr, std::make_unique<ScanningBehaviour>());
        testTransport (engine);
        testPiano (engine);
        testPreviewWithoutDevice (engine);
        testMainWindow (engine);
        testRecoveryQuestion (engine);
    }

    juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
    return finish();
}
