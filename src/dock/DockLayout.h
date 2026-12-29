// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include <map>
#include <optional>
#include <string>
#include <vector>

/** Where every panel sits: docked side by side, stacked as tabs, or in windows of their own.

    This is only the model. It knows nothing about JUCE, so it can be tested without a screen.
*/
namespace dock
{
    enum class Zone { centre, left, right, top, bottom };

    struct Bounds
    {
        int x = 0, y = 0, w = 0, h = 0;
        bool operator== (const Bounds&) const = default;
    };

    /** Either a group of tabs, or a row or column of smaller nodes. */
    struct Node
    {
        enum class Kind { tabs, row, column };

        int id = 0;
        Kind kind = Kind::tabs;

        // For tabs
        std::vector<std::string> panels;
        int active = 0;

        // For rows and columns. The shares add up to 1.
        std::vector<Node> children;
        std::vector<double> shares;

        bool isSplit() const            { return kind != Kind::tabs; }
    };

    /** Window 0 is the main window. It always exists and may be empty. */
    struct Window
    {
        int id = 0;
        Node root;
        Bounds bounds;
    };

    /** Where a panel goes the first time it is opened, if it has no earlier place to return to. */
    struct Home
    {
        std::string neighbour;      ///< empty for the edge of the main window
        Zone zone = Zone::right;
        double share = 0.25;
    };

    class Layout
    {
    public:
        Layout();

        const std::vector<Window>& getWindows() const   { return windows; }
        const Window* findWindow (int windowId) const;
        const Node* findNode (int nodeId) const;

        /** The tab group that holds the panel, or nullptr if the panel is closed. */
        const Node* findGroup (const std::string& panel) const;
        bool isOpen (const std::string& panel) const    { return findGroup (panel) != nullptr; }
        int getWindowOf (const std::string& panel) const;       ///< -1 if closed
        int countPanels (int windowId) const;

        /** Moves (or opens) a panel next to a node, or into a tab group with Zone::centre.
            If the node disappears because the panel left it, the panel goes to the main window. */
        void dock (const std::string& panel, int targetNode, Zone, int tabIndex = -1);

        /** Moves (or opens) a panel into a window of its own. Returns the window's id. */
        int undock (const std::string& panel, Bounds);

        /** Closes a panel and remembers where it was. */
        void close (const std::string& panel);

        /** Brings a panel to the front, opening it where it was last if it is closed. */
        void show (const std::string& panel, const Home& home = {});

        /** Moves the line after child `index`. Neither side becomes smaller than minShare. */
        void moveDivider (int splitNode, int index, double delta, double minShare = 0.05);

        void setWindowBounds (int windowId, Bounds);

        /** True if every rule of the model holds. `why` explains the first one that does not. */
        bool isValid (std::string* why = nullptr) const;

        /** Text that can be stored. Reading it back is strict: nullopt for anything damaged,
            too large, or naming a panel that is not in `known`. */
        std::string toText() const;
        static std::optional<Layout> fromText (const std::string&, const std::vector<std::string>& known);

    private:
        struct Place
        {
            bool floating = false;
            Bounds bounds;
            bool inOwnWindow = false;       // as a part of a floating window with more panels in it
            Bounds windowBounds;
            int node = 0;
            std::string neighbour;
            Zone zone = Zone::right;
            int tabIndex = -1;
            double share = 0.25;

            std::vector<Window> before;     // the whole layout before the panel was closed
            std::string after;              // and as text just after
        };

        Node makeGroup (const std::string& panel);
        Place describePlace (const std::string& panel) const;
        bool remove (const std::string& panel);
        void insert (const std::string& panel, int targetNode, Zone, int tabIndex, double share, bool shareOfAll);
        void tidy();

        std::vector<Window> windows;
        std::map<std::string, Place> closedPlaces;
        int nextId = 1;
    };

    /** The drop zone for a point inside a w x h area. The middle means "stack as a tab". */
    Zone zoneAt (int x, int y, int w, int h);

    /** The part of an area that a panel would take if it was dropped in a zone. */
    Bounds previewOf (Zone, Bounds area, double share = 0.5);
}
