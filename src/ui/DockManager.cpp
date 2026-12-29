// SPDX-License-Identifier: AGPL-3.0-only
#include "DockManager.h"

namespace ui
{
namespace
{
    constexpr int headerHeight = 42, seam = 1, minPanelWidth = 150, minPanelHeight = 90, edgeBand = 14;

    juce::Rectangle<int> toRectangle (dock::Bounds b)       { return { b.x, b.y, b.w, b.h }; }
    dock::Bounds toBounds (juce::Rectangle<int> r)          { return { r.getX(), r.getY(), r.getWidth(), r.getHeight() }; }
}

/** What is being dragged, and where it would land. */
struct DockManager::Drag
{
    struct Target
    {
        DockArea* area = nullptr;
        int node = 0;
        dock::Zone zone = dock::Zone::centre;
        int tabIndex = -1;
    };

    /** The name that follows the mouse. */
    struct Ghost : public juce::Component
    {
        explicit Ghost (juce::String n) : name (std::move (n))
        {
            setSize (theme::textWidth (theme::font (13.0f, true), name) + 28, 30);
            setInterceptsMouseClicks (false, false);
            setAlwaysOnTop (true);
            addToDesktop (juce::ComponentPeer::windowIsTemporary | juce::ComponentPeer::windowIgnoresMouseClicks
                            | juce::ComponentPeer::windowIgnoresKeyPresses);
        }

        void paint (juce::Graphics& g) override
        {
            g.fillAll (juce::Colour (0xff36373b));
            g.setColour (theme::accent());
            g.drawRect (getLocalBounds());
            g.setColour (theme::text);
            g.setFont (theme::font (13.0f, true));
            g.drawText (name, getLocalBounds(), juce::Justification::centred);
        }

        juce::String name;
    };

    std::string panel;
    std::optional<Target> target;
    std::unique_ptr<Ghost> ghost;
    FloatingWindow* movingWindow = nullptr;
    bool onlyMove = false;          ///< moves the window, and never docks it
    juce::Point<int> grabOffset, position;
    juce::Rectangle<int> startBounds;
};

//==============================================================================
/** A small flat button in a header. */
class HeaderButton : public juce::Button
{
public:
    HeaderButton (theme::Icon i, const juce::String& tip) : Button (tip), icon (i)
    {
        setTooltip (tip);
        setWantsKeyboardFocus (false);
    }

    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        if (over || down)
        {
            g.setColour (juce::Colours::white.withAlpha (down ? 0.10f : 0.06f));
            g.fillRoundedRectangle (getLocalBounds().toFloat(), 4.0f);
        }

        theme::drawIcon (g, icon, getLocalBounds().toFloat().withSizeKeepingCentre (16.0f, 16.0f), over ? theme::text : theme::textDim);
    }

private:
    theme::Icon icon;
};

//==============================================================================
/** One group of tabs: a header, and the panel that is in front. */
class GroupView : public juce::Component
{
public:
    GroupView (DockManager& m, DockArea& a, const dock::Node& n)
        : manager (m), area (a), nodeId (n.id), panels (n.panels), active (n.active)
    {
        setComponentID (getActivePanel());      // for the tests
        addAndMakeVisible (menuButton);
        addAndMakeVisible (closeButton);
        menuButton.onClick = [this] { showMenu (panels[(size_t) active]); };
        closeButton.onClick = [this] { manager.close (panels[(size_t) active]); };

        auto& panel = manager.getPanel (panels[(size_t) active]);
        addAndMakeVisible (panel);
        toolbar = panel.getToolbar();

        if (toolbar != nullptr)
            addAndMakeVisible (toolbar);
    }

    int getNodeId() const                                       { return nodeId; }
    const std::vector<std::string>& getPanels() const           { return panels; }
    const std::string& getActivePanel() const                   { return panels[(size_t) active]; }

    /** Where a dropped tab would be inserted. */
    int getTabIndexAt (int x) const
    {
        for (int i = 0; i < (int) panels.size(); ++i)
            if (x < getTabBounds (i).getCentreX())
                return i;

        return (int) panels.size();
    }

    void resized() override
    {
        auto r = getLocalBounds();
        auto header = r.removeFromTop (headerHeight);
        manager.getPanel (getActivePanel()).setBounds (r);

        header.removeFromRight (6);
        closeButton.setBounds (header.removeFromRight (26).withSizeKeepingCentre (26, 26));
        menuButton.setBounds (header.removeFromRight (26).withSizeKeepingCentre (26, 26));

        if (toolbar != nullptr)
            toolbar->setBounds (header.withTrimmedLeft (getTabBounds ((int) panels.size() - 1).getRight() + 6).withTrimmedRight (4));
    }

    void paint (juce::Graphics& g) override
    {
        theme::drawSatin (g, getLocalBounds());

        for (int i = 0; i < (int) panels.size(); ++i)
        {
            const auto tab = getTabBounds (i);
            const bool front = i == active;
            g.setFont (theme::font (14.0f, true));
            const bool active = front && panels[(size_t) i] == manager.getActiveId();
            g.setColour (active ? juce::Colours::white : front ? theme::textSoft : i == hovered ? theme::textSoft : theme::textDim);
            g.drawText (manager.getName (panels[(size_t) i]), tab, juce::Justification::centred, false);

            // One panel is a title. Several are tabs, and the one in front is marked.
            if (front && panels.size() > 1)
            {
                g.setColour (active ? theme::accent() : theme::textDim);
                g.fillRect (tab.reduced (8, 0).withTop (headerHeight - 2).withHeight (2));
            }
        }
    }

    void mouseMove (const juce::MouseEvent& e) override     { setHovered (getTabAt (e.getPosition())); }
    void mouseExit (const juce::MouseEvent&) override       { setHovered (-1); }

    void mouseDown (const juce::MouseEvent& e) override
    {
        pressed = -1;
        manager.dragCancelled = false;

        if (e.y >= headerHeight)
            return;

        const auto tab = getTabAt (e.getPosition());

        if (e.mods.isPopupMenu())
            return showMenu (panels[(size_t) (tab >= 0 ? tab : active)]);

        if (e.mods.isMiddleButtonDown())
        {
            if (tab >= 0)
                manager.close (panels[(size_t) tab]);

            return;
        }

        // The empty part of the header belongs to the panel in front.
        pressed = tab >= 0 ? tab : active;
        pressedTab = tab >= 0;
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (pressed < 0 || manager.isLocked() || manager.dragCancelled)
            return;

        if (manager.drag == nullptr && e.getDistanceFromDragStart() > 6)
            manager.startDrag (panels[(size_t) pressed], *this, e.getMouseDownScreenPosition(), ! pressedTab);

        if (manager.drag != nullptr)
            manager.moveDrag (e.getScreenPosition(), e.mods.isCtrlDown());
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        const auto tab = std::exchange (pressed, -1);

        // Changing tab replaces this view, so it waits until it is clear that this was not a drag.
        if (manager.drag != nullptr)
            manager.endDrag (true);
        else if (tab >= 0 && tab != active && ! manager.dragCancelled)
            manager.show (panels[(size_t) tab]);
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (e.y < headerHeight && ! e.mods.isPopupMenu())
            manager.toggleMaximised (panels[(size_t) juce::jmax (0, getTabAt (e.getPosition()) >= 0 ? getTabAt (e.getPosition()) : active)]);
    }

private:
    juce::Rectangle<int> getTabBounds (int index) const
    {
        int x = 6, w = 0;

        for (int i = 0; i <= index; ++i)
        {
            x += w;
            w = theme::textWidth (theme::font (14.0f, true), manager.getName (panels[(size_t) i])) + 18;
        }

        return { x, 0, w, headerHeight };
    }

    int getTabAt (juce::Point<int> p) const
    {
        for (int i = 0; i < (int) panels.size(); ++i)
            if (getTabBounds (i).contains (p))
                return i;

        return -1;
    }

    void setHovered (int tab)
    {
        if (std::exchange (hovered, tab) != tab)
            repaint (getLocalBounds().removeFromTop (headerHeight));
    }

    void showMenu (const std::string& panel)
    {
        // The chosen action runs a moment later, when this view may have been replaced. The manager stays.
        auto& m = manager;
        const bool ownWindow = m.getLayout().getWindowOf (panel) != 0;
        juce::PopupMenu menu;
        menu.addItem (manager.getMaximised() == panel ? theme::utf8 ("Gjenopprett") : theme::utf8 ("Maksimer"),
                      [&m, panel] { m.toggleMaximised (panel); });

        if (ownWindow)
            menu.addItem (theme::utf8 ("Flytt til hovedvinduet"), [&m, panel] { m.moveToMainWindow (panel); });

        if (! ownWindow || manager.getLayout().countPanels (manager.getLayout().getWindowOf (panel)) > 1)
            menu.addItem (theme::utf8 ("Løsne til eget vindu"), [&m, panel] { m.moveToOwnWindow (panel); });

        menu.addSeparator();
        menu.addItem (theme::utf8 ("Lås oppsettet"), true, manager.isLocked(), [&m] { m.setLocked (! m.isLocked()); });
        menu.addItem (theme::utf8 ("Lukk"), [&m, panel] { m.close (panel); });
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (menuButton).withDeletionCheck (*this));
    }

    DockManager& manager;
    [[maybe_unused]] DockArea& area;
    const int nodeId;
    const std::vector<std::string> panels;
    const int active;
    int hovered = -1, pressed = -1;
    bool pressedTab = false;
    juce::Component::SafePointer<juce::Component> toolbar;
    HeaderButton menuButton { theme::Icon::more, "Vindusmeny" }, closeButton { theme::Icon::close, "Lukk" };
};

//==============================================================================
/** The line between two parts. The visible line is thin, the part that can be grabbed is wider. */
class Divider : public juce::Component
{
public:
    Divider (DockManager& m, int split, int i, bool row) : manager (m), splitNode (split), index (i), isRow (row)
    {
        setMouseCursor (isRow ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::UpDownResizeCursor);
    }

    void paint (juce::Graphics& g) override
    {
        if (! isMouseOverOrDragging() || manager.isLocked())
            return;

        g.setColour (theme::accent());
        g.fillRect (isRow ? getLocalBounds().withSizeKeepingCentre (2, getHeight()) : getLocalBounds().withSizeKeepingCentre (getWidth(), 2));
    }

    void mouseEnter (const juce::MouseEvent&) override      { repaint(); }
    void mouseExit (const juce::MouseEvent&) override       { repaint(); }
    void mouseDown (const juce::MouseEvent&) override       { last = 0; }
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

    DockManager& manager;
    const int splitNode, index;
    const bool isRow;
    int length = 1;         ///< of the whole split, in pixels

private:
    int last = 0;
};

//==============================================================================
/** Shows the contents of one window of the layout. */
class DockArea : public juce::Component
{
public:
    DockArea (DockManager& m, int window) : manager (m), windowId (window)
    {
        setWantsKeyboardFocus (true);
        addChildComponent (preview);
        preview.setInterceptsMouseClicks (false, false);
    }

    int getWindowId() const     { return windowId; }

    void rebuild()
    {
        groups.clear();
        dividers.clear();

        if (auto* window = manager.layout.findWindow (windowId); window != nullptr && manager.layout.countPanels (windowId) > 0)
            create (window->root);

        for (auto& d : dividers)
            addAndMakeVisible (*d);

        preview.toFront (false);
        resized();
        repaint();
    }

    void resized() override
    {
        auto* window = manager.layout.findWindow (windowId);

        if (window == nullptr || groups.empty())
            return;

        // A maximised panel covers the rest, which stays as it was underneath.
        GroupView* big = nullptr;

        for (auto& g : groups)
            if (! manager.maximised.empty() && std::find (g->getPanels().begin(), g->getPanels().end(), manager.maximised) != g->getPanels().end())
                big = g.get();

        for (auto& g : groups)
            g->setVisible (big == nullptr || g.get() == big);

        for (auto& d : dividers)
            d->setVisible (big == nullptr);

        if (big != nullptr)
            big->setBounds (getLocalBounds());
        else
            place (window->root, getLocalBounds());
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (theme::gap);

        if (groups.empty())
        {
            g.setColour (theme::textDim);
            g.setFont (theme::font (14.0f));
            g.drawFittedText (theme::utf8 ("Ingen vinduer er åpne.\nÅpne dem fra Vis-menyen, eller velg et oppsett."), getLocalBounds(),
                              juce::Justification::centred, 2);
        }
    }

    /** Finds where a panel dropped at a point would go, and what it would cover. */
    std::optional<std::pair<DockManager::Drag::Target, juce::Rectangle<int>>> findTarget (juce::Point<int> p, const std::string& panel)
    {
        using Target = DockManager::Drag::Target;
        auto* window = manager.layout.findWindow (windowId);

        if (window == nullptr || ! getLocalBounds().contains (p))
            return {};

        if (groups.empty())
            return std::pair { Target { this, window->root.id, dock::Zone::centre, -1 }, getLocalBounds() };

        // Close to the edge of the window: along the whole side, not only beside the nearest panel.
        if (window->root.isSplit() && manager.maximised.empty())
        {
            const auto zone = p.x < edgeBand ? dock::Zone::left : p.x >= getWidth() - edgeBand ? dock::Zone::right
                                : p.y < edgeBand ? dock::Zone::top : p.y >= getHeight() - edgeBand ? dock::Zone::bottom : dock::Zone::centre;

            if (zone != dock::Zone::centre)
                return std::pair { Target { this, window->root.id, zone, -1 }, toRectangle (dock::previewOf (zone, toBounds (getLocalBounds()), 0.25)) };
        }

        for (auto& g : groups)
        {
            if (! g->isVisible() || ! g->getBounds().contains (p))
                continue;

            if (g->getPanels().size() == 1 && g->getPanels().front() == panel)
                return {};

            const auto local = p - g->getPosition();

            if (local.y < headerHeight)
                return std::pair { Target { this, g->getNodeId(), dock::Zone::centre, g->getTabIndexAt (local.x) }, g->getBounds() };

            const auto zone = dock::zoneAt (local.x, local.y - headerHeight, g->getWidth(), g->getHeight() - headerHeight);
            return std::pair { Target { this, g->getNodeId(), zone, -1 }, toRectangle (dock::previewOf (zone, toBounds (g->getBounds()))) };
        }

        return {};
    }

    void showPreview (std::optional<juce::Rectangle<int>> r)
    {
        preview.setVisible (r.has_value());

        if (r)
            preview.setBounds (*r);
    }

    DockManager& manager;

private:
    struct Preview : public juce::Component
    {
        void paint (juce::Graphics& g) override
        {
            g.fillAll (theme::accent().withAlpha (0.20f));
            g.setColour (theme::accent());
            g.drawRect (getLocalBounds(), 2);
        }
    };

    void create (const dock::Node& n)
    {
        if (! n.isSplit())
        {
            groups.push_back (std::make_unique<GroupView> (manager, *this, n));
            addAndMakeVisible (*groups.back());
            return;
        }

        for (size_t i = 0; i < n.children.size(); ++i)
        {
            create (n.children[i]);

            if (i + 1 < n.children.size())
                dividers.push_back (std::make_unique<Divider> (manager, n.id, (int) i, n.kind == dock::Node::Kind::row));
        }
    }

    void place (const dock::Node& n, juce::Rectangle<int> r)
    {
        if (! n.isSplit())
        {
            for (auto& g : groups)
                if (g->getNodeId() == n.id)
                    g->setBounds (r);

            return;
        }

        const bool isRow = n.kind == dock::Node::Kind::row;
        const auto count = (int) n.children.size();
        const auto total = (isRow ? r.getWidth() : r.getHeight()) - seam * (count - 1);
        double used = 0.0;
        int start = 0;

        for (int i = 0; i < count; ++i)
        {
            // Rounding the edges, not the sizes, leaves no gap at the end.
            used += n.shares[(size_t) i];
            const auto end = i + 1 == count ? total : juce::roundToInt (used * total);
            const auto offset = start + i * seam;
            place (n.children[(size_t) i], isRow ? juce::Rectangle<int> (r.getX() + offset, r.getY(), end - start, r.getHeight())
                                                 : juce::Rectangle<int> (r.getX(), r.getY() + offset, r.getWidth(), end - start));
            start = end;

            for (auto& d : dividers)
                if (d->splitNode == n.id && d->index == i)
                {
                    const auto line = start + i * seam;
                    d->length = juce::jmax (1, total);
                    d->setBounds (isRow ? juce::Rectangle<int> (r.getX() + line - 3, r.getY(), 7, r.getHeight())
                                        : juce::Rectangle<int> (r.getX(), r.getY() + line - 3, r.getWidth(), 7));
                }
        }
    }

    const int windowId;
    std::vector<std::unique_ptr<GroupView>> groups;
    std::vector<std::unique_ptr<Divider>> dividers;
    Preview preview;
};

void Divider::mouseDrag (const juce::MouseEvent& e)
{
    if (manager.isLocked())
        return;

    // Follow the mouse in the parent, because the divider itself moves along.
    const auto parentEvent = e.getEventRelativeTo (getParentComponent());
    const auto distance = isRow ? parentEvent.x - parentEvent.getMouseDownX() : parentEvent.y - parentEvent.getMouseDownY();
    const auto* node = manager.layout.findNode (splitNode);

    if (node == nullptr || index + 1 >= (int) node->shares.size() || distance == last)
        return;

    const auto before = node->shares[(size_t) index];
    const auto smallest = (double) (isRow ? minPanelWidth : minPanelHeight) / length;
    manager.layout.moveDivider (splitNode, index, (double) (distance - last) / length, smallest);

    // Only the part that was really moved counts, so that the line waits for the mouse at the limit.
    last += juce::roundToInt ((manager.layout.findNode (splitNode)->shares[(size_t) index] - before) * length);
    getParentComponent()->resized();
}

void Divider::mouseUp (const juce::MouseEvent& e)
{
    if (e.mouseWasDraggedSinceMouseDown() && manager.onLayoutChange != nullptr)
        manager.onLayoutChange();
}

//==============================================================================
/** A window outside the main one. The header of the panel is also its title bar. */
class FloatingWindow : public juce::ResizableWindow,
                       public juce::DragAndDropContainer       // for sounds from the library
{
public:
    FloatingWindow (DockManager& m, int window)
        : ResizableWindow ("SK_DAW", theme::gap, false), manager (m), id (window), area (m, window)
    {
        setUsingNativeTitleBar (false);
        setOpaque (true);
        setResizable (true, false);
        setResizeLimits (minPanelWidth + 60, minPanelHeight + headerHeight, 10000, 10000);
        setContentNonOwned (&area, false);
        addKeyListener (&manager);

        // Stays above the main window and is minimised with it, but keeps its place when the main window moves:
        // it may well be on another screen. The property is ours, see patches/juce-owned-windows-stay.patch.
        getProperties().set ("staysWhenOwnerMoves", true);
        setAssociatedComponent (&m.getMainArea());
        TopLevelWindow::addToDesktop();
    }

    ~FloatingWindow() override
    {
        ready = false;
        removeKeyListener (&manager);
        clearContentComponent();
    }

    int getDesktopWindowStyleFlags() const override
    {
        return juce::ComponentPeer::windowHasDropShadow | juce::ComponentPeer::windowIsResizable;
    }

    juce::BorderSize<int> getBorderThickness() const override                   { return juce::BorderSize<int> (isMaximised() ? 0 : 4); }
    juce::BorderSize<int> getContentComponentBorder() const override            { return getBorderThickness(); }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (theme::satinBottom);
        g.setColour (juce::Colour (isActiveWindow() ? 0xff6a6b71 : 0xff4b4c51));
        g.drawRect (getLocalBounds());
    }

    void update (juce::Rectangle<int> bounds)
    {
        juce::StringArray names;

        for (auto& panel : manager.getPanelIds())
            if (manager.layout.getWindowOf (panel) == id)
                names.add (manager.getName (panel));

        setName (names.joinIntoString (", ") + " - SK_DAW");
        ready = false;

        if (! isMaximised())
            setBounds (manager.keepOnScreen (bounds.withSize (juce::jmax (minPanelWidth + 60, bounds.getWidth()),
                                                              juce::jmax (minPanelHeight + headerHeight, bounds.getHeight()))));

        area.rebuild();
        ready = true;
    }

    void moved() override
    {
        ResizableWindow::moved();
        tellManager();
    }

    void resized() override
    {
        ResizableWindow::resized();
        tellManager();
    }

    void activeWindowStatusChanged() override
    {
        ResizableWindow::activeWindowStatusChanged();
        repaint();
    }

    void userTriedToCloseWindow() override      { manager.closeWindow (id); }

    bool isMaximised() const                    { return ! normalBounds.isEmpty(); }

    /** Done with plain bounds, because the system's own way behaves differently for windows without a title bar. */
    void toggleMaximised()
    {
        if (isMaximised())
            return restore (normalBounds.getPosition());

        if (auto* display = juce::Desktop::getInstance().getDisplays().getDisplayForRect (getScreenBounds()))
        {
            normalBounds = getBounds();
            setBounds (display->userBounds.toNearestInt());
        }
    }

    void restore (juce::Point<int> position)
    {
        const auto size = std::exchange (normalBounds, {});
        setBounds (size.withPosition (position));
    }

    int getNormalWidth() const                  { return isMaximised() ? normalBounds.getWidth() : getWidth(); }

    DockManager& manager;
    const int id;
    DockArea area;

private:
    void tellManager()
    {
        if (ready && ! isMaximised() && isShowing())
            manager.windowMoved (id, getBounds());
    }

    bool ready = false;
    juce::Rectangle<int> normalBounds;      ///< the place to go back to, or empty when not maximised
};

//==============================================================================
DockManager::DockManager (std::vector<PanelType> t)
    : types (std::move (t)), mainArea (std::make_unique<DockArea> (*this, 0))
{
    juce::Desktop::getInstance().addGlobalMouseListener (this);
}

DockManager::~DockManager()
{
    juce::Desktop::getInstance().removeGlobalMouseListener (this);
    cancelPendingUpdate();
    drag = nullptr;
    floating.clear();
    mainArea = nullptr;     // before the panels it shows
}

juce::Component& DockManager::getMainArea()     { return *mainArea; }

const PanelType& DockManager::getType (const std::string& id) const
{
    return *std::find_if (types.begin(), types.end(), [&] (auto& t) { return t.id == id; });
}

std::vector<std::string> DockManager::getPanelIds() const
{
    std::vector<std::string> ids;

    for (auto& t : types)
        ids.push_back (t.id);

    return ids;
}

Panel& DockManager::getPanel (const std::string& id)
{
    auto& panel = panels[id];

    if (panel == nullptr)
        panel = getType (id).create();

    return *panel;
}

//==============================================================================
void DockManager::changed()
{
    // A click on a button must not delete the button while it is being handled, so the views change a moment later.
    triggerAsyncUpdate();

    if (onLayoutChange != nullptr)
        onLayoutChange();
}

void DockManager::handleAsyncUpdate()
{
    // The views that take part in a drag are about to be replaced.
    if (drag != nullptr)
        endDrag (false);

    for (auto& entry : panels)
    {
        // Take every panel out first. Whoever shows it next adds it again.
        if (auto* toolbar = entry.second->getToolbar())
            if (auto* parent = toolbar->getParentComponent())
                parent->removeChildComponent (toolbar);

        if (auto* parent = entry.second->getParentComponent())
            parent->removeChildComponent (entry.second.get());
    }

    std::erase_if (floating, [this] (auto& f) { return layout.findWindow (f.first) == nullptr; });

    if (! maximised.empty() && layout.getWindowOf (maximised) != 0)
        maximised.clear();

    mainArea->rebuild();

    for (auto& window : layout.getWindows())
    {
        if (window.id == 0)
            continue;

        auto& view = floating[window.id];

        if (view == nullptr)
            view = std::make_unique<FloatingWindow> (*this, window.id);

        view->update (toRectangle (window.bounds));
        view->setVisible (true);
    }
}

void DockManager::setLayout (dock::Layout l)
{
    maximised.clear();
    layout = std::move (l);
    changed();
}

void DockManager::show (const std::string& id)
{
    // A maximised panel would hide the one that is asked for, unless they are tabs in the same place.
    if (! maximised.empty() && maximised != id)
        maximised = layout.isOpen (id) && layout.findGroup (id) == layout.findGroup (maximised) ? id : std::string();

    layout.show (id, getType (id).home);
    activate (id);
    changed();

    if (auto it = floating.find (layout.getWindowOf (id)); it != floating.end())
        it->second->toFront (true);
}

void DockManager::close (const std::string& id)
{
    if (maximised == id)
        maximised.clear();

    layout.close (id);
    changed();
}

void DockManager::toggle (const std::string& id)
{
    const auto* group = layout.findGroup (id);

    // Behind another tab counts as hidden: the first press brings it forward.
    if (group != nullptr && group->panels[(size_t) group->active] == id && (maximised.empty() || maximised == id))
        close (id);
    else
        show (id);
}

void DockManager::moveToOwnWindow (const std::string& id)
{
    const auto size = getType (id).floatingSize;
    auto centre = mainArea->getScreenBounds().getCentre();

    // Several new windows should not hide each other completely.
    centre += juce::Point<int> (26, 26) * (int) (layout.getWindows().size() - 1);

    if (maximised == id)
        maximised.clear();

    layout.undock (id, toBounds (keepOnScreen (juce::Rectangle<int> (size.x, size.y).withCentre (centre))));
    changed();
}

void DockManager::moveToMainWindow (const std::string& id)
{
    const auto& home = getType (id).home;
    const auto* neighbour = layout.findGroup (home.neighbour);
    const bool useNeighbour = neighbour != nullptr && layout.getWindowOf (home.neighbour) == 0;
    maximised.clear();
    layout.dock (id, useNeighbour ? neighbour->id : layout.getWindows().front().root.id, home.zone);
    changed();
}

void DockManager::toggleMaximised (const std::string& id)
{
    const auto window = layout.getWindowOf (id);

    if (auto it = floating.find (window); it != floating.end())
        return it->second->toggleMaximised();

    if (window != 0)
        return;

    layout.show (id);
    maximised = maximised == id ? std::string() : id;
    changed();
}

void DockManager::maximiseUnderMouse()
{
    for (auto* c = juce::Desktop::getInstance().getMainMouseSource().getComponentUnderMouse(); c != nullptr; c = c->getParentComponent())
        if (auto* group = dynamic_cast<GroupView*> (c))
            return toggleMaximised (group->getActivePanel());
}

void DockManager::setLocked (bool shouldBeLocked)
{
    locked = shouldBeLocked;

    if (onLayoutChange != nullptr)
        onLayoutChange();
}

void DockManager::closeWindow (int windowId)
{
    for (auto& id : getPanelIds())
        if (layout.getWindowOf (id) == windowId)
            layout.close (id);

    changed();
}

void DockManager::windowMoved (int windowId, juce::Rectangle<int> bounds)
{
    layout.setWindowBounds (windowId, toBounds (bounds));

    if (onLayoutChange != nullptr)
        onLayoutChange();
}

void DockManager::mouseDown (const juce::MouseEvent& e)
{
    for (auto* c = e.eventComponent; c != nullptr; c = c->getParentComponent())
        if (auto* group = dynamic_cast<GroupView*> (c))
            return activate (group->getActivePanel());
}

void DockManager::activate (const std::string& id)
{
    if (std::exchange (activePanel, id) != id)
        repaintEverything();
}

Panel* DockManager::getActivePanel()
{
    const auto* group = layout.findGroup (activePanel);
    return group != nullptr && group->panels[(size_t) group->active] == activePanel ? &getPanel (activePanel) : nullptr;
}

void DockManager::activateNext()
{
    const auto ids = getPanelIds();
    const auto now = std::find (ids.begin(), ids.end(), activePanel) - ids.begin();

    for (size_t i = 1; i <= ids.size(); ++i)
        if (const auto& id = ids[((size_t) now + i) % ids.size()]; layout.isOpen (id))
            return show (id);
}

void DockManager::repaintEverything()
{
    mainArea->repaint();

    for (auto& f : floating)
        f.second->repaint();
}

juce::Rectangle<int> DockManager::keepOnScreen (juce::Rectangle<int> r) const
{
    const auto& displays = juce::Desktop::getInstance().getDisplays();

    // Enough of the header must be visible to grab it. A screen may have been unplugged since last time.
    const auto header = r.withHeight (headerHeight).reduced (30, 8);

    for (auto& d : displays.displays)
        if (d.userBounds.intersects (header.toFloat()))
            return r;

    if (auto* d = displays.getDisplayForRect (r))
        return r.constrainedWithin (d->userBounds.toNearestInt());

    return r;
}

//==============================================================================
void DockManager::startDrag (const std::string& panel, juce::Component& source, juce::Point<int> position, bool byEmptyHeader)
{
    drag = std::make_unique<Drag>();
    drag->panel = panel;
    drag->position = position;

    // The only panel in its window takes the whole window along. The empty part of the header is a title bar:
    // it always takes the window, and never docks it, so that windows can lie freely on top of the main one.
    const auto window = layout.getWindowOf (panel);

    if (auto it = floating.find (window); it != floating.end() && (byEmptyHeader || layout.countPanels (window) == 1))
    {
        drag->onlyMove = byEmptyHeader;
        auto& moving = *it->second;

        // A maximised window lets go, and ends up with the mouse at the same part of its header.
        if (moving.isMaximised())
        {
            const auto x = juce::roundToInt ((position.x - moving.getX()) * moving.getNormalWidth() / (double) moving.getWidth());
            moving.restore ({ position.x - x, moving.getY() });
        }

        drag->movingWindow = &moving;
        drag->startBounds = moving.getBounds();
        drag->grabOffset = position - drag->startBounds.getPosition();
        return;
    }

    drag->startBounds = source.getScreenBounds();
    drag->ghost = std::make_unique<Drag::Ghost> (getName (panel));
}

void DockManager::moveDrag (juce::Point<int> position, bool avoidDocking)
{
    drag->position = position;

    if (drag->movingWindow != nullptr)
        drag->movingWindow->setTopLeftPosition (position - drag->grabOffset);

    if (drag->ghost != nullptr)
    {
        drag->ghost->setTopLeftPosition (position + juce::Point<int> (14, 12));
        drag->ghost->setVisible (true);
    }

    std::vector<DockArea*> areas;

    for (auto& f : floating)
        if (f.second.get() != drag->movingWindow)
            areas.push_back (&f.second->area);

    // The window in front comes first. Desktop lists them from back to front.
    auto& desktop = juce::Desktop::getInstance();
    const auto depth = [&] (DockArea* a)
    {
        for (int i = desktop.getNumComponents(); --i >= 0;)
            if (desktop.getComponent (i) == a->getTopLevelComponent())
                return i;

        return -1;
    };
    std::sort (areas.begin(), areas.end(), [&] (auto* a, auto* b) { return depth (a) > depth (b); });
    areas.push_back (mainArea.get());

    std::optional<std::pair<Drag::Target, juce::Rectangle<int>>> found;
    DockArea* under = nullptr;

    if (! avoidDocking && ! drag->onlyMove)
        for (auto* a : areas)
            if (a->isShowing() && a->getScreenBounds().contains (position))
            {
                under = a;
                found = a->findTarget (a->getLocalPoint (nullptr, position), drag->panel);
                break;
            }

    for (auto* a : areas)
        a->showPreview (found && a == under ? std::optional (found->second) : std::nullopt);

    drag->target = found ? std::optional (found->first) : std::nullopt;

    // The moving window lies on top of the place it is about to go to.
    if (drag->movingWindow != nullptr)
        drag->movingWindow->setAlpha (found ? 0.55f : 1.0f);
}

void DockManager::endDrag (bool apply)
{
    auto finished = std::move (drag);

    if (finished->movingWindow != nullptr)
        finished->movingWindow->setAlpha (1.0f);

    mainArea->showPreview ({});

    for (auto& f : floating)
        f.second->area.showPreview ({});

    if (! apply)
    {
        dragCancelled = true;

        if (finished->movingWindow != nullptr)
            finished->movingWindow->setBounds (finished->startBounds);

        return;
    }

    if (finished->target)
    {
        maximised.clear();
        layout.dock (finished->panel, finished->target->node, finished->target->zone, finished->target->tabIndex);
        return changed();
    }

    if (finished->movingWindow != nullptr)
        return;

    // Dropped on itself: nothing to do. Dropped anywhere else: a window of its own, under the mouse.
    if (finished->startBounds.contains (finished->position) && ! juce::ModifierKeys::currentModifiers.isCtrlDown())
        return;

    const auto size = getType (finished->panel).floatingSize;
    maximised.clear();
    juce::Rectangle<int> bounds (finished->position.x - 60, finished->position.y - headerHeight / 2, size.x, size.y);

    if (auto* display = juce::Desktop::getInstance().getDisplays().getDisplayForPoint (finished->position.toFloat()))
        bounds = bounds.constrainedWithin (display->userBounds.toNearestInt());

    layout.undock (finished->panel, toBounds (bounds));
    changed();
}

bool DockManager::keyPressed (const juce::KeyPress& key, juce::Component*)
{
    if (drag != nullptr && key == juce::KeyPress::escapeKey)
    {
        endDrag (false);
        return true;
    }

    return onKey != nullptr && onKey (key);
}

bool DockManager::keyStateChanged (bool isKeyDown, juce::Component*)
{
    if (! isKeyDown && onKeyUp != nullptr)
        onKeyUp();

    return false;
}
}
