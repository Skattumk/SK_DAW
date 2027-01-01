// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "Controls.h"
#include "DockManager.h"
#include "PluginWindows.h"
#include "Recorder.h"
#include "TypingKeyboard.h"

namespace ui
{
    std::unique_ptr<Panel> createPlaylistPanel (Session&, std::function<void()> openPattern);
    std::unique_ptr<Panel> createChannelPanel (Session&, PluginWindows&, std::function<void()> openNotes, std::function<void()> searchPlugins);
    std::unique_ptr<Panel> createNotesPanel (Session&, std::function<void (juce::PopupMenu)> showMenu = {});      ///< a test can take the menu itself
    std::unique_ptr<Panel> createCurvePanel (Session&, std::function<void (juce::PopupMenu)> showMenu = {});      ///< a test can take the menu itself
    std::unique_ptr<Panel> createMixerPanel (Session&, PluginWindows&, std::function<void()> searchPlugins);
    std::unique_ptr<Panel> createBrowserPanel (Session&, PluginWindows&, juce::PropertiesFile&, std::function<void()> searchPlugins);

    /** The bar at the top of the main window. */
    class TransportBar : public juce::Component,
                         private Session::Listener
    {
    public:
        TransportBar (Session&, Recorder&, TypingKeyboard&);
        ~TransportBar() override;

        /** Menus from the left. Each one is built when it is opened. */
        void addMenu (const juce::String& name, std::function<juce::PopupMenu()> build);

        /** Asks what to record the first time. */
        void toggleRecord();

        void paint (juce::Graphics&) override;
        void resized() override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;
        void mouseDoubleClick (const juce::MouseEvent&) override;
        void mouseMove (const juce::MouseEvent&) override;

    private:
        void songChanged() override;
        void selectionChanged() override;
        void playheadMoved() override;

        void updateButtons();
        void showRecordMenu();
        void showTypingMenu();

        Session& session;
        Recorder& recorder;
        TypingKeyboard& typing;
        std::vector<std::unique_ptr<KeyButton>> menus;
        std::vector<std::pair<juce::String, std::function<juce::PopupMenu()>>> builders;
        KeyButton allMenus { "Menu", KeyButton::Style::flat };
        std::unique_ptr<KeyButton> stopButton, playButton, recordButton, loopButton, metronomeButton, typingButton;
        KeyButton patternMode { "Pattern", KeyButton::Style::flat }, songMode { theme::utf8 ("Song"), KeyButton::Style::flat };
        Knob master { session, "Master volume", -60.0, 6.0, 0.0, false };
        juce::Rectangle<int> display, tempoArea, meterArea, modeArea;
        double tempoAtDragStart = 0.0;
        juce::String shownPosition;
        int shownCpu = 0;
        bool showCpu = true, isUnbounded = false;
    };

    /** Bar, beat and sixteenth, counted from 1. */
    juce::String describePosition (double beat);

    /** Draws a level the way every meter does: fine segments, amber above -6 dB, red above 0. */
    void drawMeter (juce::Graphics&, juce::Rectangle<int>, float db, bool vertical);
}
