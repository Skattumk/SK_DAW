// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "Theme.h"
#include "dock/DockLayout.h"

namespace ui
{
    /** The contents of one dockable window. */
    class Panel : public juce::Component
    {
    public:
        /** Controls that sit in the header, to the right of the name. */
        virtual juce::Component* getToolbar()       { return nullptr; }

        /** Shortcuts for the panel that was used last. Return true if the key was used. */
        virtual bool handleKey (const juce::KeyPress&)      { return false; }

        /** What this panel has for the edit menu, while it is the one that was used last. */
        virtual void addToEditMenu (juce::PopupMenu&)       {}
    };

    struct PanelType
    {
        std::string id;
        juce::String name;
        juce::String shortcut;
        dock::Home home;
        juce::Point<int> floatingSize;
        std::function<std::unique_ptr<Panel>()> create;
    };

    class DockArea;
    class FloatingWindow;

    /** Shows a dock::Layout: headers with tabs, dividers, and windows of their own.

        Every panel exists once and is moved between places, so it keeps its state when it is
        dragged, closed or put in another window.
    */
    class DockManager : public juce::KeyListener,
                        private juce::AsyncUpdater,
                        private juce::MouseListener
    {
    public:
        explicit DockManager (std::vector<PanelType>);
        ~DockManager() override;

        /** Called after every change the user makes, so that the layout can be stored. */
        std::function<void()> onLayoutChange;

        /** Shortcuts work in every window. Return true if the key was used. */
        std::function<bool (const juce::KeyPress&)> onKey;

        juce::Component& getMainArea();
        const std::vector<PanelType>& getPanelTypes() const         { return types; }
        const PanelType& getType (const std::string& id) const;
        std::vector<std::string> getPanelIds() const;
        juce::String getName (const std::string& id) const          { return getType (id).name; }

        const dock::Layout& getLayout() const                       { return layout; }
        void setLayout (dock::Layout);

        bool isOpen (const std::string& id) const                   { return layout.isOpen (id); }
        void show (const std::string& id);
        void close (const std::string& id);
        void toggle (const std::string& id);
        void moveToOwnWindow (const std::string& id);
        void moveToMainWindow (const std::string& id);
        void toggleMaximised (const std::string& id);
        void maximiseUnderMouse();
        const std::string& getMaximised() const                     { return maximised; }

        /** While locked, nothing can be dragged or resized by accident. */
        bool isLocked() const                                       { return locked; }
        void setLocked (bool);

        void repaintEverything();

        /** The panel that was clicked or opened last. It gets the shortcuts first. nullptr if it is closed. */
        Panel* getActivePanel();
        const std::string& getActiveId() const                      { return activePanel; }
        void activate (const std::string& id);

        /** Brings the next panel to the front. */
        void activateNext();

        bool keyPressed (const juce::KeyPress&, juce::Component*) override;
        bool keyStateChanged (bool isKeyDown, juce::Component*) override;

        std::function<void()> onKeyUp;

    private:
        friend class DockArea;
        friend class GroupView;
        friend class Divider;
        friend class FloatingWindow;

        struct Drag;

        Panel& getPanel (const std::string& id);
        void changed();
        void handleAsyncUpdate() override;
        void mouseDown (const juce::MouseEvent&) override;
        void windowMoved (int windowId, juce::Rectangle<int>);
        void closeWindow (int windowId);

        void startDrag (const std::string& panel, juce::Component& source, juce::Point<int> screenPosition, bool byEmptyHeader);
        void moveDrag (juce::Point<int> screenPosition, bool avoidDocking);
        void endDrag (bool apply);
        juce::Rectangle<int> keepOnScreen (juce::Rectangle<int>) const;

        std::vector<PanelType> types;
        std::map<std::string, std::unique_ptr<Panel>> panels;
        dock::Layout layout;
        std::unique_ptr<DockArea> mainArea;
        std::map<int, std::unique_ptr<FloatingWindow>> floating;
        std::unique_ptr<Drag> drag;
        std::string maximised, activePanel;
        bool locked = false;
        bool dragCancelled = false;     ///< until the mouse button is let go

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DockManager)
    };
}
