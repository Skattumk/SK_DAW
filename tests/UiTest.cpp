// SPDX-License-Identifier: AGPL-3.0-only
/*  Windows, tabs and dragging, with real windows and simulated mouse events. */
#include "TestUtils.h"
#include "ui/DockManager.h"
#include "ui/Panels.h"

using namespace test;
using juce::Point;

namespace
{
    void pump (int ms = 40)       { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }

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

            for (auto* p : ids)
                if (const auto* group = rig.manager.getLayout().findGroup (p); group != nullptr && group->panels[(size_t) group->active] == p
                                                                                 && rig.manager.getMaximised().empty() && rig.findGroup (p) == nullptr)
                    problem = "step " + juce::String (i) + ": " + p + " is open, but not shown";
        }

        check ("1500 random actions leave a valid layout that is shown", problem.isEmpty(), problem);
        check ("... and the drags among them reached the windows", rig.numDragMoves > 1000, juce::String (rig.numDragMoves) + " movements");
    }

    void testPiano (te::Engine& engine)
    {
        std::cout << "\nPiano" << std::endl;
        ui::Session session (engine);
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
        ui::Session session (engine);
        const auto start = juce::Time::getMillisecondCounterHiRes();

        for (int i = 0; i < 5; ++i)
            session.preview ("kick");

        const auto taken = juce::Time::getMillisecondCounterHiRes() - start;
        check ("Listening to sounds never waits for a sound card", taken < 500.0, juce::String (taken, 1) + " ms");
    }

    void testTransport (te::Engine& engine)
    {
        std::cout << "\nTransport" << std::endl;
        ui::Session session (engine);
        ui::TransportBar bar (session);

        for (auto* name : { "Rediger", "Vis", "Oppsett", "Lyd" })
            bar.addMenu (name, [] { return juce::PopupMenu(); });

        juce::String overlap;

        for (int width = 860; width <= 2000; width += 10)
        {
            bar.setSize (width, 60);

            for (auto* a : bar.getChildren())
                for (auto* b : bar.getChildren())
                    if (a != b && a->getBounds().intersects (b->getBounds()))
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

int main()
{
    juce::ScopedJuceInitialiser_GUI init;
    theme::Look look;
    juce::LookAndFeel::setDefaultLookAndFeel (&look);

    {
        Rig rig;
        testDragging (rig);
        testWindows (rig);
        testRandomInput (rig);
    }

    {
        te::Engine engine ("SkDawUiTest", nullptr, std::make_unique<Behaviour>());
        testTransport (engine);
        testPiano (engine);
        testPreviewWithoutDevice (engine);
    }

    juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
    return finish();
}
