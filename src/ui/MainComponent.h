// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "HintBar.h"
#include "Panels.h"
#include "Project.h"

namespace ui
{
    /** Everything inside the main window, with the menus and the shortcuts. */
    class MainComponent : public juce::Component,
                          public juce::DragAndDropContainer,
                          public juce::FileDragAndDropTarget,
                          private juce::AsyncUpdater
    {
    public:
        MainComponent (te::Engine&, juce::PropertiesFile&);
        ~MainComponent() override;

        /** Opens the file, a copy left by a crash, or something to begin with. */
        void start (const juce::File&);

        /** Another copy of the app was started with this file. */
        void openWhenReady (const juce::File& file)     { saveChangesThen ([this, file] { open (file); }); }

        void quitWhenReady();
        bool applyPreset (const juce::String& name);
        bool handleKey (const juce::KeyPress&);

        DockManager& getDock()                          { return dock; }
        Session& getSession()                           { return session; }
        Project& getProject()                           { return project; }

        std::function<void (const juce::String&)> onTitleChange;
        std::function<void()> onQuit;           ///< everything is saved, or thrown away on purpose

        void paint (juce::Graphics&) override;
        void resized() override;
        bool isInterestedInFileDrag (const juce::StringArray&) override;
        void filesDropped (const juce::StringArray&, int, int) override;

    private:
        std::vector<PanelType> makePanels();
        void openPattern();
        void handleAsyncUpdate() override;

        void saveChangesThen (std::function<void()> next);
        void open (const juce::File&);
        void chooseAndOpen();
        void save (std::function<void()> next = {});
        void saveAs (std::function<void()> next = {});
        void saveNewVersion();
        bool report (const juce::Result&);

        bool applyLayoutText (const std::string&);
        void applyStoredLayout();
        std::unique_ptr<juce::XmlElement> getSavedLayouts() const;
        void saveLayout (const juce::String& name);
        void toggleAllWindows();

        juce::PopupMenu makeFileMenu();
        juce::PopupMenu makeEditMenu();
        juce::PopupMenu makeAddMenu();
        juce::PopupMenu makeViewMenu();
        juce::PopupMenu makeLayoutMenu();
        juce::PopupMenu makeOptionsMenu();
        juce::PopupMenu makeHelpMenu();

        void showAudioSettings();
        void setAccent (juce::Colour);
        void setInterfaceSize (int percent);
        void moveBars (int);

        te::Engine& engine;
        juce::PropertiesFile& settings;
        PluginLibrary library;
        Session session;
        Project project;
        PluginWindows windows;
        Recorder recorder;
        TypingKeyboard typing;
        juce::MidiDeviceListConnection midiDevices;
        TransportBar transport;
        DockManager dock;
        std::string layoutBeforeClosing;
        bool isAskingAboutRecovery = false;
        std::unique_ptr<juce::FileChooser> chooser;
        juce::Component::SafePointer<juce::DialogWindow> audioDialog;
        HintBar hints { engine };
        juce::TooltipWindow tooltips { nullptr, 900 };

        // Last, so that it stops before anything it uses is gone
        juce::VBlankAttachment screen { this, [this] { session.tickWithScreen(); hints.update(); } };
    };
}
