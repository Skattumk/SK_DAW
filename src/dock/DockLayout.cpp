// SPDX-License-Identifier: AGPL-3.0-only
#include "DockLayout.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <locale>
#include <set>
#include <sstream>
#include <utility>

namespace dock
{
namespace
{
    using Kind = Node::Kind;

    constexpr int maxDepth = 24, maxWindows = 32;
    constexpr size_t maxTextLength = 64 * 1024;

    Node* findNodeIn (Node& n, int id)
    {
        if (n.id == id)
            return &n;

        for (auto& child : n.children)
            if (auto* found = findNodeIn (child, id))
                return found;

        return nullptr;
    }

    Node* findGroupIn (Node& n, const std::string& panel)
    {
        if (! n.isSplit())
            return std::find (n.panels.begin(), n.panels.end(), panel) != n.panels.end() ? &n : nullptr;

        for (auto& child : n.children)
            if (auto* found = findGroupIn (child, panel))
                return found;

        return nullptr;
    }

    Node* findParentIn (Node& n, int childId)
    {
        for (auto& child : n.children)
        {
            if (child.id == childId)
                return &n;

            if (auto* found = findParentIn (child, childId))
                return found;
        }

        return nullptr;
    }

    size_t indexOfChild (const Node& parent, int childId)
    {
        size_t i = 0;

        while (i < parent.children.size() && parent.children[i].id != childId)
            ++i;

        return i;
    }

    const std::string* firstPanel (const Node& n)
    {
        if (! n.isSplit())
            return n.panels.empty() ? nullptr : &n.panels[(size_t) std::clamp (n.active, 0, (int) n.panels.size() - 1)];

        for (auto& child : n.children)
            if (auto* p = firstPanel (child))
                return p;

        return nullptr;
    }

    int countPanelsIn (const Node& n)
    {
        int total = (int) n.panels.size();

        for (auto& child : n.children)
            total += countPanelsIn (child);

        return total;
    }

    void normaliseShares (Node& n)
    {
        double sum = 0.0;

        for (auto s : n.shares)
            sum += s;

        // Leaving good shares alone keeps stored text the same after it has been read back.
        if (std::abs (sum - 1.0) < 1.0e-9)
            return;

        for (auto& s : n.shares)
            s = sum > 0.0 ? s / sum : 1.0 / (double) n.shares.size();
    }

    /** Removes empty groups and splits with one child, and merges a row inside a row. */
    void tidyNode (Node& n)
    {
        if (! n.isSplit())
        {
            n.active = n.panels.empty() ? 0 : std::clamp (n.active, 0, (int) n.panels.size() - 1);
            return;
        }

        std::vector<Node> children;
        std::vector<double> shares;

        for (size_t i = 0; i < n.children.size(); ++i)
        {
            auto& child = n.children[i];
            tidyNode (child);

            if (! child.isSplit() && child.panels.empty())
                continue;

            if (child.kind == n.kind)
            {
                for (size_t j = 0; j < child.children.size(); ++j)
                {
                    shares.push_back (n.shares[i] * child.shares[j]);
                    children.push_back (std::move (child.children[j]));
                }

                continue;
            }

            shares.push_back (n.shares[i]);
            children.push_back (std::move (child));
        }

        n.children = std::move (children);
        n.shares = std::move (shares);

        if (n.children.empty())
        {
            const auto id = n.id;
            n = {};
            n.id = id;
        }
        else if (n.children.size() == 1)
        {
            auto only = std::move (n.children.front());
            n = std::move (only);
        }
        else
        {
            normaliseShares (n);
        }
    }
}

//==============================================================================
Layout::Layout()
{
    Window main;
    main.root.id = nextId++;
    windows.push_back (std::move (main));
}

const Window* Layout::findWindow (int windowId) const
{
    for (auto& w : windows)
        if (w.id == windowId)
            return &w;

    return nullptr;
}

const Node* Layout::findNode (int nodeId) const
{
    for (auto& w : windows)
        if (auto* found = findNodeIn (const_cast<Node&> (w.root), nodeId))
            return found;

    return nullptr;
}

const Node* Layout::findGroup (const std::string& panel) const
{
    for (auto& w : windows)
        if (auto* found = findGroupIn (const_cast<Node&> (w.root), panel))
            return found;

    return nullptr;
}

int Layout::getWindowOf (const std::string& panel) const
{
    for (auto& w : windows)
        if (findGroupIn (const_cast<Node&> (w.root), panel) != nullptr)
            return w.id;

    return -1;
}

int Layout::countPanels (int windowId) const
{
    auto* w = findWindow (windowId);
    return w != nullptr ? countPanelsIn (w->root) : 0;
}

Node Layout::makeGroup (const std::string& panel)
{
    Node n;
    n.id = nextId++;
    n.panels.push_back (panel);
    return n;
}

//==============================================================================
bool Layout::remove (const std::string& panel)
{
    for (auto& w : windows)
    {
        if (auto* group = findGroupIn (w.root, panel))
        {
            const auto it = std::find (group->panels.begin(), group->panels.end(), panel);
            const auto index = (int) (it - group->panels.begin());
            group->panels.erase (it);

            if (index < group->active)
                --group->active;

            return true;
        }
    }

    return false;
}

void Layout::tidy()
{
    for (auto& w : windows)
        tidyNode (w.root);

    std::erase_if (windows, [] (const Window& w) { return w.id != 0 && countPanelsIn (w.root) == 0; });
}

void Layout::insert (const std::string& panel, int targetNode, Zone zone, int tabIndex, double share, bool shareOfAll)
{
    Node* target = nullptr;
    Node* root = nullptr;

    for (auto& w : windows)
        if (target = findNodeIn (w.root, targetNode); target != nullptr)
        {
            root = &w.root;
            break;
        }

    if (target == nullptr)
        root = target = &windows.front().root;

    // The empty main window takes the panel whatever the zone is.
    if (! target->isSplit() && target->panels.empty())
        zone = Zone::centre;

    if (zone == Zone::centre)
    {
        while (target->isSplit())
            target = &target->children.front();

        const auto count = (int) target->panels.size();
        const auto index = tabIndex < 0 ? count : std::min (tabIndex, count);
        target->panels.insert (target->panels.begin() + index, panel);
        target->active = index;
        return;
    }

    share = std::clamp (share, 0.05, 0.95);
    const auto kind = zone == Zone::left || zone == Zone::right ? Kind::row : Kind::column;
    const bool before = zone == Zone::left || zone == Zone::top;
    auto fresh = makeGroup (panel);

    if (auto* parent = findParentIn (*root, target->id); parent != nullptr && parent->kind == kind)
    {
        const auto i = indexOfChild (*parent, target->id);
        double given = 0.0;

        if (shareOfAll)
        {
            for (auto& s : parent->shares)
                s *= 1.0 - share;

            given = share;
        }
        else
        {
            given = parent->shares[i] * share;
            parent->shares[i] -= given;
        }

        const auto at = (std::ptrdiff_t) (before ? i : i + 1);
        parent->children.insert (parent->children.begin() + at, std::move (fresh));
        parent->shares.insert (parent->shares.begin() + at, given);
        return;
    }

    if (target->kind == kind)
    {
        for (auto& s : target->shares)
            s *= 1.0 - share;

        const auto at = (std::ptrdiff_t) (before ? 0 : target->children.size());
        target->children.insert (target->children.begin() + at, std::move (fresh));
        target->shares.insert (target->shares.begin() + at, share);
        return;
    }

    Node split;
    split.id = nextId++;
    split.kind = kind;
    auto old = std::move (*target);

    if (before)
    {
        split.children.push_back (std::move (fresh));
        split.children.push_back (std::move (old));
        split.shares = { share, 1.0 - share };
    }
    else
    {
        split.children.push_back (std::move (old));
        split.children.push_back (std::move (fresh));
        split.shares = { 1.0 - share, share };
    }

    *target = std::move (split);
}

//==============================================================================
void Layout::dock (const std::string& panel, int targetNode, Zone zone, int tabIndex)
{
    if (auto* group = findGroup (panel); group != nullptr && group->id == targetNode)
    {
        // Splitting a group with itself changes nothing.
        if (group->panels.size() == 1)
            return;

        // Taking the tab out moves the ones after it one step to the left.
        const auto old = (int) (std::find (group->panels.begin(), group->panels.end(), panel) - group->panels.begin());

        if (zone == Zone::centre && tabIndex > old)
            --tabIndex;
    }

    const auto* target = findNode (targetNode);
    const bool isEdgeOfWindow = target != nullptr && target->isSplit();

    remove (panel);
    closedPlaces.erase (panel);

    // Insert before tidying, so that the target still exists.
    insert (panel, targetNode, zone, tabIndex, isEdgeOfWindow ? 0.25 : 0.5, isEdgeOfWindow);
    tidy();
}

int Layout::undock (const std::string& panel, Bounds bounds)
{
    if (const auto id = getWindowOf (panel); id > 0 && countPanels (id) == 1)
    {
        setWindowBounds (id, bounds);
        return id;
    }

    remove (panel);
    closedPlaces.erase (panel);
    tidy();

    int id = 1;

    while (findWindow (id) != nullptr)
        ++id;

    Window w;
    w.id = id;
    w.root = makeGroup (panel);
    w.bounds = bounds;
    windows.push_back (std::move (w));
    return id;
}

Layout::Place Layout::describePlace (const std::string& panel) const
{
    Place place;
    const auto* group = findGroup (panel);

    if (group == nullptr)
        return place;

    const auto* window = findWindow (getWindowOf (panel));
    place.inOwnWindow = window->id != 0;
    place.windowBounds = window->bounds;

    if (group->panels.size() > 1)
    {
        const auto index = (int) (std::find (group->panels.begin(), group->panels.end(), panel) - group->panels.begin());
        place.node = group->id;
        place.zone = Zone::centre;
        place.tabIndex = index;
        place.neighbour = group->panels[index == 0 ? 1 : 0];
        return place;
    }

    const auto* parent = findParentIn (const_cast<Node&> (window->root), group->id);

    if (parent == nullptr)
    {
        place.floating = window->id != 0;
        place.bounds = window->bounds;
        place.node = window->root.id;
        place.zone = Zone::centre;
        return place;
    }

    const auto i = indexOfChild (*parent, group->id);
    const auto& neighbour = parent->children[i == 0 ? 1 : i - 1];
    const bool isRow = parent->kind == Kind::row;
    place.node = neighbour.id;
    place.zone = i == 0 ? (isRow ? Zone::left : Zone::top) : (isRow ? Zone::right : Zone::bottom);
    place.share = parent->shares[i];

    if (auto* p = firstPanel (neighbour))
        place.neighbour = *p;

    return place;
}

void Layout::close (const std::string& panel)
{
    if (! isOpen (panel))
        return;

    auto place = describePlace (panel);
    place.before = windows;
    remove (panel);
    tidy();
    place.after = toText();
    closedPlaces[panel] = std::move (place);
}

void Layout::show (const std::string& panel, const Home& home)
{
    for (auto& w : windows)
        if (auto* group = findGroupIn (w.root, panel))
        {
            group->active = (int) (std::find (group->panels.begin(), group->panels.end(), panel) - group->panels.begin());
            return;
        }

    Place place;

    if (auto it = closedPlaces.find (panel); it != closedPlaces.end())
    {
        place = it->second;

        // Nothing has moved since it was closed, so everything can go back exactly as it was.
        if (place.after == toText())
        {
            windows = std::move (place.before);
            closedPlaces.erase (panel);
            return;
        }

        if (place.floating)
        {
            // Two panels that shared a window can come back one by one. One window never hides another completely.
            for (auto& w : windows)
                if (w.id != 0 && w.bounds == place.bounds)
                {
                    closedPlaces.erase (panel);
                    insert (panel, w.root.id, Zone::centre, -1, 0.5, false);
                    return;
                }

            undock (panel, place.bounds);
            return;
        }
    }
    else
    {
        place.neighbour = home.neighbour;
        place.zone = home.zone;
        place.share = home.share;
    }

    auto target = findNode (place.node) != nullptr ? place.node : 0;

    if (target == 0)
        if (auto* group = findGroup (place.neighbour))
            target = group->id;

    // The rest of its window has been closed too, so it opens the window again.
    if (target == 0 && place.inOwnWindow)
    {
        undock (panel, place.windowBounds);
        return;
    }

    closedPlaces.erase (panel);
    insert (panel, target, place.zone, place.tabIndex, place.share, true);
    tidy();
}

void Layout::moveDivider (int splitNode, int index, double delta, double minShare)
{
    for (auto& w : windows)
    {
        auto* n = findNodeIn (w.root, splitNode);

        if (n == nullptr || ! n->isSplit() || index < 0 || index + 1 >= (int) n->shares.size() || ! std::isfinite (delta))
            continue;

        auto& a = n->shares[(size_t) index];
        auto& b = n->shares[(size_t) index + 1];
        const auto total = a + b;
        const auto smallest = std::min (minShare, total / 2.0);
        a = std::clamp (a + delta, smallest, total - smallest);
        b = total - a;
        return;
    }
}

void Layout::setWindowBounds (int windowId, Bounds bounds)
{
    for (auto& w : windows)
        if (w.id == windowId)
            w.bounds = bounds;
}

//==============================================================================
bool Layout::isValid (std::string* why) const
{
    std::set<std::string> seenPanels;
    std::set<int> seenIds, seenWindows;
    std::string problem;

    const std::function<void (const Node&, bool, int)> visit = [&] (const Node& n, bool mayBeEmpty, int depth)
    {
        if (! seenIds.insert (n.id).second || n.id <= 0)
            problem = "two nodes share an id";

        if (depth > maxDepth)
            problem = "too deep";

        if (! n.isSplit())
        {
            if (! n.children.empty() || ! n.shares.empty())
                problem = "a tab group has children";
            else if (n.panels.empty() ? ! mayBeEmpty : (n.active < 0 || n.active >= (int) n.panels.size()))
                problem = "a tab group is empty or has no active tab";

            for (auto& p : n.panels)
                if (! seenPanels.insert (p).second)
                    problem = "the panel " + p + " is in two places";

            return;
        }

        if (! n.panels.empty() || n.children.size() < 2 || n.children.size() != n.shares.size())
            problem = "a split has the wrong contents";

        double sum = 0.0;

        for (auto s : n.shares)
        {
            sum += s;

            if (! (s > 0.0 && s <= 1.0))
                problem = "a share is out of range";
        }

        if (std::abs (sum - 1.0) > 1.0e-6)
            problem = "the shares do not add up";

        for (auto& child : n.children)
        {
            if (child.kind == n.kind)
                problem = "a split holds a split of the same kind";

            visit (child, false, depth + 1);
        }
    };

    if (windows.empty() || windows.front().id != 0)
        problem = "the main window is missing";

    for (auto& w : windows)
    {
        if (! seenWindows.insert (w.id).second)
            problem = "two windows share an id";

        visit (w.root, w.id == 0, 0);
    }

    if (why != nullptr)
        *why = problem;

    return problem.empty();
}

//==============================================================================
namespace
{
    void write (std::ostream& out, const Node& n)
    {
        if (! n.isSplit())
        {
            out << "(tabs " << n.active;

            for (auto& p : n.panels)
                out << ' ' << p;

            out << ')';
            return;
        }

        out << (n.kind == Kind::row ? "(row" : "(column");

        for (size_t i = 0; i < n.children.size(); ++i)
        {
            out << ' ' << n.shares[i] << ' ';
            write (out, n.children[i]);
        }

        out << ')';
    }

    struct Reader
    {
        std::vector<std::string> tokens;
        size_t position = 0;
        const std::vector<std::string>& known;
        std::set<std::string> used;
        int& nextId;

        bool atEnd() const              { return position >= tokens.size(); }
        std::string next()              { return atEnd() ? std::string() : tokens[position++]; }
        bool take (const char* t)       { return ! atEnd() && tokens[position] == t ? (++position, true) : false; }

        std::optional<double> number()
        {
            std::istringstream in (next());
            in.imbue (std::locale::classic());
            double v = 0.0;

            if (! (in >> v) || ! in.eof() || ! std::isfinite (v))
                return {};

            return v;
        }

        std::optional<int> integer (int low, int high)
        {
            const auto v = number();

            if (! v || *v < low || *v > high || *v != std::floor (*v))
                return {};

            return (int) *v;
        }

        std::optional<Node> node (int depth)
        {
            if (depth > maxDepth || ! take ("("))
                return {};

            Node n;
            n.id = nextId++;
            const auto kind = next();

            if (kind == "tabs")
            {
                const auto active = integer (0, 1000);

                if (! active)
                    return {};

                while (! atEnd() && ! take (")"))
                {
                    const auto panel = next();

                    if (std::find (known.begin(), known.end(), panel) == known.end() || ! used.insert (panel).second)
                        return {};

                    n.panels.push_back (panel);
                }

                n.active = *active;
                return tokens[position - 1] == ")" ? std::optional (n) : std::nullopt;
            }

            if (kind != "row" && kind != "column")
                return {};

            n.kind = kind == "row" ? Kind::row : Kind::column;

            while (! take (")"))
            {
                const auto share = number();

                if (! share || *share <= 0.0 || *share > 1.0)
                    return {};

                auto child = node (depth + 1);

                if (! child)
                    return {};

                n.shares.push_back (*share);
                n.children.push_back (std::move (*child));
            }

            return n;
        }
    };
}

std::string Layout::toText() const
{
    std::ostringstream out;
    out.imbue (std::locale::classic());
    out.precision (12);
    out << "skdaw-layout 1\n";

    for (auto& w : windows)
    {
        if (w.id == 0)
            out << "main ";
        else
            out << "window " << w.bounds.x << ' ' << w.bounds.y << ' ' << w.bounds.w << ' ' << w.bounds.h << ' ';

        write (out, w.root);
        out << '\n';
    }

    return out.str();
}

std::optional<Layout> Layout::fromText (const std::string& text, const std::vector<std::string>& known)
{
    if (text.size() > maxTextLength)
        return {};

    std::vector<std::string> tokens;
    std::string word;

    for (const char c : text)
    {
        const bool bracket = c == '(' || c == ')', space = c == ' ' || c == '\n' || c == '\r' || c == '\t';

        if ((bracket || space) && ! word.empty())
            tokens.push_back (std::exchange (word, {}));

        if (bracket)
            tokens.emplace_back (1, c);
        else if (! space)
            word += c;
    }

    if (! word.empty())
        tokens.push_back (word);

    Layout result;
    Reader reader { std::move (tokens), 0, known, {}, result.nextId };

    if (! reader.take ("skdaw-layout") || ! reader.take ("1") || ! reader.take ("main"))
        return {};

    auto main = reader.node (0);

    if (! main)
        return {};

    result.windows.front().root = std::move (*main);

    while (! reader.atEnd())
    {
        if (! reader.take ("window") || (int) result.windows.size() >= maxWindows)
            return {};

        Window w;
        w.id = (int) result.windows.size();
        const auto x = reader.integer (-100000, 100000), y = reader.integer (-100000, 100000),
                   width = reader.integer (1, 100000), height = reader.integer (1, 100000);

        if (! x || ! y || ! width || ! height)
            return {};

        w.bounds = { *x, *y, *width, *height };
        auto root = reader.node (0);

        if (! root)
            return {};

        w.root = std::move (*root);
        result.windows.push_back (std::move (w));
    }

    result.tidy();
    return result.isValid() ? std::optional (std::move (result)) : std::nullopt;
}

//==============================================================================
Zone zoneAt (int x, int y, int w, int h)
{
    if (w <= 0 || h <= 0)
        return Zone::centre;

    // How far in from each side, as a part of the size. The nearest side wins, if it is near enough.
    const auto fx = (double) x / w, fy = (double) y / h;
    const std::pair<double, Zone> sides[] { { fx, Zone::left }, { 1.0 - fx, Zone::right },
                                            { fy, Zone::top }, { 1.0 - fy, Zone::bottom } };
    const auto nearest = *std::min_element (std::begin (sides), std::end (sides),
                                            [] (auto& a, auto& b) { return a.first < b.first; });
    return nearest.first < 0.28 ? nearest.second : Zone::centre;
}

Bounds previewOf (Zone zone, Bounds a, double share)
{
    const auto w = (int) std::lround (a.w * share), h = (int) std::lround (a.h * share);

    switch (zone)
    {
        case Zone::left:    return { a.x, a.y, w, a.h };
        case Zone::right:   return { a.x + a.w - w, a.y, w, a.h };
        case Zone::top:     return { a.x, a.y, a.w, h };
        case Zone::bottom:  return { a.x, a.y + a.h - h, a.w, h };
        case Zone::centre:  break;
    }

    return a;
}
}
