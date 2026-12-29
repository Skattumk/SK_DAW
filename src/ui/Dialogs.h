// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "Export.h"
#include "Project.h"

namespace ui::dialogs
{
    void showMessage (juce::Component* owner, const juce::String& title, const juce::String& text);

    enum class SaveAnswer { save, discard, cancel };
    void askToSave (juce::Component* owner, const juce::String& name, std::function<void (SaveAnswer)>);

    /** Asks how and where, and exports in the background with a window that shows how far it is. */
    void exportWav (juce::Component* owner, Session&, const juce::String& name);

    /** Looks for VST3 plugins, and tells what it found. */
    void searchForPlugins (juce::Component* owner, Session&);

    void showPluginFolders (juce::Component* owner, PluginLibrary&);
    void showShortcuts (juce::Component* owner);
    void showAbout (juce::Component* owner);

    /** Closes everything these functions have opened. Before the engine goes away. */
    void closeAll();
}
