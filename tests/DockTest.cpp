// SPDX-License-Identifier: AGPL-3.0-only
/*  The window layout model: docking, tabs, floating windows, closing and reopening, and stored text.

    The random test does thousands of moves and checks every rule after each one, because the
    awkward cases (a target that disappears when the panel leaves it) are easy to miss by hand.
*/
#include "dock/DockLayout.h"

#include <algorithm>
#include <cmath>
#include <cctype>
#include <functional>
#include <iostream>
#include <random>

using namespace dock;

namespace
{
    int failures = 0;

    void check (const std::string& name, bool ok, const std::string& detail = {})
    {
        std::cout << (ok ? "PASS  " : "FAIL  ") << name << (detail.empty() ? "" : "  (" + detail + ")") << std::endl;
        failures += ok ? 0 : 1;
    }

    const std::vector<std::string> panels { "playlist", "channels", "notes", "mixer", "browser", "effects" };

    Layout read (const std::string& text)
    {
        auto layout = Layout::fromText (text, panels);

        if (! layout)
        {
            check ("The test's own layout can be read", false, text);
            return {};
        }

        return *layout;
    }

    const std::string standard = "skdaw-layout 1\nmain (row 0.2 (tabs 0 browser) 0.8 (column 0.6 (tabs 0 playlist) "
                                 "0.4 (row 0.5 (tabs 0 channels notes) 0.5 (tabs 0 mixer))))\n";

    /** The layout as text, without the sizes. */
    std::string shape (const Layout& l)
    {
        std::string out;
        const auto text = l.toText();

        for (size_t i = 0; i < text.size(); ++i)
            if (! (std::isdigit ((unsigned char) text[i]) || text[i] == '.' || text[i] == '-'))
                out += text[i];

        return out;
    }

    int groupOf (const Layout& l, const std::string& panel)     { return l.findGroup (panel)->id; }

    void testDocking()
    {
        auto l = read (standard);
        l.dock ("mixer", groupOf (l, "playlist"), Zone::right);
        check ("Docking to the right splits the target", shape (l).find ("(row  (tabs  playlist)  (tabs  mixer))") != std::string::npos, l.toText());
        check ("The row that lost a panel is gone", shape (l).find ("(tabs  channels notes))") != std::string::npos, l.toText());

        l = read (standard);
        l.dock ("mixer", groupOf (l, "channels"), Zone::centre, 0);
        const auto* g = l.findGroup ("mixer");
        check ("Dropping in the middle stacks as a tab, at the chosen place, and shows it",
               g->panels == std::vector<std::string> { "mixer", "channels", "notes" } && g->active == 0);

        l.dock ("mixer", g->id, Zone::centre, 3);
        g = l.findGroup ("mixer");
        check ("A tab can be moved within its group", g->panels == std::vector<std::string> { "channels", "notes", "mixer" } && g->active == 2);

        l = read (standard);
        const auto before = l.toText();
        l.dock ("mixer", groupOf (l, "mixer"), Zone::left);
        check ("Splitting a panel with itself changes nothing", l.toText() == before);

        l.dock ("effects", l.getWindows().front().root.id, Zone::right);
        check ("Docking at the edge of the window takes a quarter",
               std::abs (l.getWindows().front().root.shares.back() - 0.25) < 1.0e-9 && l.getWindows().front().root.children.size() == 3, l.toText());

        // The target is a row with two panels. Moving one of them out makes the row itself disappear.
        l = read ("skdaw-layout 1\nmain (column 0.5 (tabs 0 playlist) 0.5 (row 0.5 (tabs 0 channels) 0.5 (tabs 0 mixer)))\n");
        const auto row = l.getWindows().front().root.children[1].id;
        l.dock ("mixer", row, Zone::bottom);
        std::string why;
        check ("The target may disappear when the panel leaves it", l.isValid (&why) && l.isOpen ("mixer"), why + l.toText());
    }

    void testWindows()
    {
        auto l = read (standard);
        const auto id = l.undock ("mixer", { 10, 20, 300, 200 });
        check ("A panel gets a window of its own", id > 0 && l.getWindowOf ("mixer") == id && l.getWindows().size() == 2);

        l.dock ("effects", groupOf (l, "mixer"), Zone::bottom);
        check ("Panels can be docked inside that window", l.countPanels (id) == 2);

        l.dock ("mixer", groupOf (l, "playlist"), Zone::centre);
        l.dock ("effects", groupOf (l, "playlist"), Zone::centre);
        check ("The window goes away with its last panel", l.getWindows().size() == 1);

        l.undock ("notes", { 1, 2, 3, 4 });
        l.close ("notes");
        l.show ("notes");
        check ("A closed window comes back where it was", l.findWindow (l.getWindowOf ("notes"))->bounds == Bounds { 1, 2, 3, 4 });

        for (auto& p : panels)
            l.close (p);

        check ("Everything can be closed", l.isValid() && l.countPanels (0) == 0 && l.getWindows().size() == 1);
        l.show ("mixer", { "playlist", Zone::left, 0.3 });
        check ("The first panel fills the empty window", l.countPanels (0) == 1 && l.isValid());
    }

    void testClosing()
    {
        for (auto& p : panels)
        {
            auto l = read (standard);

            if (! l.isOpen (p))
                continue;

            const auto before = l;
            l.close (p);
            check (p + " closes", ! l.isOpen (p) && l.isValid());
            l.show (p);
            check (p + " comes back to the same place", shape (l) == shape (before), l.toText());

            double worst = 0.0;
            const std::function<void (const Node&, const Node&)> compare = [&] (const Node& a, const Node& b)
            {
                for (size_t i = 0; i < std::min (a.shares.size(), b.shares.size()); ++i)
                {
                    worst = std::max (worst, std::abs (a.shares[i] - b.shares[i]));
                    compare (a.children[i], b.children[i]);
                }
            };
            compare (before.getWindows().front().root, l.getWindows().front().root);
            check (p + " gets its old size", worst < 1.0e-9);
        }

        // Other panels have moved since, so the old layout cannot simply be put back.
        auto l = read (standard);
        l.close ("mixer");
        l.moveDivider (l.getWindows().front().root.id, 0, 0.1);
        l.show ("mixer");
        check ("A panel returns next to its old neighbour when the rest has changed",
               shape (l) == shape (read (standard)) && std::abs (l.getWindows().front().root.shares[0] - 0.3) < 1.0e-9, l.toText());

        // A window with two panels, closed one by one and opened again in the same order.
        l = read ("skdaw-layout 1\nmain (tabs 0 playlist)\nwindow 900 50 500 400 (tabs 0 mixer notes)");
        l.close ("mixer");
        l.close ("notes");
        l.show ("mixer");
        const auto* window = l.findWindow (l.getWindowOf ("mixer"));
        check ("A panel from a closed window opens that window again", window != nullptr && window->id != 0 && window->bounds == Bounds { 900, 50, 500, 400 }, l.toText());
        l.show ("notes");
        check ("... and the other one joins it", l.findGroup ("notes") == l.findGroup ("mixer") && l.isValid(), l.toText());
    }

    void testText()
    {
        auto l = read (standard);
        l.undock ("mixer", { -50, 20, 300, 200 });
        const auto copy = Layout::fromText (l.toText(), panels);
        check ("Stored text gives the same layout", copy.has_value() && copy->toText() == l.toText());

        const std::string damaged[] {
            "", "nonsense", "skdaw-layout 2\nmain (tabs 0 mixer)", "skdaw-layout 1\n", "skdaw-layout 1\nmain (tabs 0 mixer",
            "skdaw-layout 1\nmain (tabs 0 mixer mixer)", "skdaw-layout 1\nmain (tabs 0 unknown)", "skdaw-layout 1\nmain (tabs x mixer)",
            "skdaw-layout 1\nmain (row nan (tabs 0 mixer) 0.5 (tabs 0 notes))", "skdaw-layout 1\nmain (row -1 (tabs 0 mixer) 2 (tabs 0 notes))",
            "skdaw-layout 1\nmain (row 0.5 (tabs 0 mixer) 0.5)", "skdaw-layout 1\nmain (tabs 0 mixer)\nwindow 0 0 -5 10 (tabs 0 notes)",
            "skdaw-layout 1\nmain (tabs 0 mixer)\nwindow 0 0 1e99 10 (tabs 0 notes)", "skdaw-layout 1\nmain (tabs 0 mixer) extra",
            "skdaw-layout 1\nmain " + std::string (5000, '('), std::string (100000, 'a') };

        int accepted = 0;

        for (auto& text : damaged)
            accepted += Layout::fromText (text, panels).has_value() ? 1 : 0;

        check ("Damaged text is refused", accepted == 0, std::to_string (accepted) + " accepted");

        // Cut and change a good text at random. Whatever is accepted must still follow every rule.
        std::mt19937 random (7);
        int broken = 0, kept = 0;

        for (int i = 0; i < 20000; ++i)
        {
            auto text = l.toText();

            for (int n = (int) (random() % 3) + 1; --n >= 0;)
            {
                const auto at = random() % text.size();

                switch (random() % 3)
                {
                    case 0: text.erase (at, random() % 12); break;
                    case 1: text[at] = "() 019.-abtx\n"[random() % 13]; break;
                    default: text.insert (at, text.substr (random() % text.size(), random() % 20)); break;
                }

                if (text.empty())
                    text = " ";
            }

            if (auto parsed = Layout::fromText (text, panels))
            {
                ++kept;
                broken += parsed->isValid() ? 0 : 1;
            }
        }

        check ("Randomly damaged text never gives a broken layout", broken == 0, std::to_string (kept) + " of 20000 accepted");
    }

    void testDividers()
    {
        auto l = read (standard);
        const auto root = l.getWindows().front().root.id;
        l.moveDivider (root, 0, 0.1);
        check ("A divider moves", std::abs (l.getWindows().front().root.shares[0] - 0.3) < 1.0e-9);
        l.moveDivider (root, 0, -5.0, 0.1);
        check ("A divider stops at the smallest size", std::abs (l.getWindows().front().root.shares[0] - 0.1) < 1.0e-9);
        l.moveDivider (root, 7, 0.1);
        l.moveDivider (9999, 0, 0.1);
        l.moveDivider (root, 0, std::nan (""));
        check ("Dividers that do not exist are ignored", l.isValid());
    }

    void testRandomMoves()
    {
        std::mt19937 random (42);
        auto l = read (standard);
        std::string why;
        int bad = 0;

        for (int i = 0; i < 50000 && bad == 0; ++i)
        {
            const auto& panel = panels[random() % panels.size()];
            std::vector<int> nodes;
            const std::function<void (const Node&)> collect = [&] (const Node& n)
            {
                nodes.push_back (n.id);

                for (auto& child : n.children)
                    collect (child);
            };

            for (auto& w : l.getWindows())
                collect (w.root);

            const auto node = nodes[random() % nodes.size()];
            const auto wasOpen = l.isOpen (panel);
            bool shouldBeOpen = true;

            switch (random() % 6)
            {
                case 0: l.undock (panel, { (int) (random() % 100), 0, 200, 200 }); break;
                case 1: l.close (panel); shouldBeOpen = false; break;
                case 2: l.show (panel, { "playlist", Zone::right, 0.3 }); break;
                case 3: l.moveDivider (node, (int) (random() % 3), (double) (random() % 200) / 100.0 - 1.0); shouldBeOpen = wasOpen; break;
                default: l.dock (panel, node, (Zone) (random() % 5), (int) (random() % 5) - 1); break;
            }

            const auto copy = Layout::fromText (l.toText(), panels);

            if (! l.isValid (&why) || l.isOpen (panel) != shouldBeOpen || ! copy || copy->toText() != l.toText())
            {
                ++bad;
                why += " after move " + std::to_string (i) + "\n" + l.toText();
            }
        }

        check ("50000 random moves keep every rule", bad == 0, why);
    }

    void testZones()
    {
        check ("Drop zones", zoneAt (5, 50, 100, 100) == Zone::left && zoneAt (95, 50, 100, 100) == Zone::right
                                && zoneAt (50, 5, 100, 100) == Zone::top && zoneAt (50, 95, 100, 100) == Zone::bottom
                                && zoneAt (50, 50, 100, 100) == Zone::centre && zoneAt (0, 0, 0, 0) == Zone::centre);
        check ("Drop previews", previewOf (Zone::right, { 10, 20, 100, 50 }) == Bounds { 60, 20, 50, 50 }
                                && previewOf (Zone::bottom, { 10, 20, 100, 50 }) == Bounds { 10, 45, 100, 25 });
    }
}

int main()
{
    testDocking();
    testWindows();
    testClosing();
    testText();
    testDividers();
    testRandomMoves();
    testZones();
    std::cout << (failures == 0 ? "All tests passed." : std::to_string (failures) + " failed.") << std::endl;
    return failures == 0 ? 0 : 1;
}
