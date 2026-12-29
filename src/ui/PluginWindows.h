// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "Session.h"

namespace ui
{
    /** The windows of effects and VST3 plugins. They float above the main window, and remember where they were. */
    class PluginWindows : private Session::Listener
    {
    public:
        PluginWindows (Session&, juce::PropertiesFile&, juce::Component& mainArea);
        ~PluginWindows() override;

        /** Opens a window, or brings it to the front. Says why if the plugin is not running. */
        void show (int pluginId);
        void toggle (int pluginId);
        void closeAll();
        bool isOpen (int pluginId) const        { return windows.count (pluginId) > 0; }

        /** Shortcuts work in these windows too, unless the plugin takes the key. */
        std::function<bool (const juce::KeyPress&)> onKey;

    private:
        class Window;

        void songChanged() override;
        void engineWillStop() override          { closeAll(); }
        void close (int pluginId);

        Session& session;
        juce::PropertiesFile& settings;
        juce::Component& mainArea;
        std::map<int, std::unique_ptr<Window>> windows;
    };
}
