// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "Controls.h"
#include "DockManager.h"

namespace ui
{
    std::unique_ptr<Panel> createPlaylistPanel (Session&);
    std::unique_ptr<Panel> createChannelPanel (Session&, std::function<void()> openNotes);
    std::unique_ptr<Panel> createNotesPanel (Session&);
    std::unique_ptr<Panel> createMixerPanel (Session&);
    std::unique_ptr<Panel> createBrowserPanel (Session&, juce::PropertiesFile&);

    /** The bar at the top of the main window. */
    class TransportBar : public juce::Component,
                         private Session::Listener
    {
    public:
        explicit TransportBar (Session&);
        ~TransportBar() override;

        /** Menus from the left. Each one is built when it is opened. */
        void addMenu (const juce::String& name, std::function<juce::PopupMenu()> build);

        void paint (juce::Graphics&) override;
        void resized() override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;
        void mouseMove (const juce::MouseEvent&) override;

    private:
        void songChanged() override;
        void selectionChanged() override;
        void playheadMoved() override;

        Session& session;
        std::vector<std::unique_ptr<KeyButton>> menus;
        std::unique_ptr<KeyButton> stopButton, playButton, loopButton;
        KeyButton patternMode { "Pattern", KeyButton::Style::flat }, songMode { theme::utf8 ("Låt"), KeyButton::Style::flat };
        Knob master { session, "Hovedvolum", -60.0, 6.0, 0.0, false };
        juce::Rectangle<int> display, tempoArea, meterArea, modeArea;
        double tempoAtDragStart = 0.0;
        juce::String shownPosition;
        int shownCpu = 0;
        bool showCpu = true;
    };

    /** Bar, beat and sixteenth, counted from 1. */
    juce::String describePosition (double beat);

    /** Draws a level the way every meter does: fine segments, amber above -6 dB, red above 0. */
    void drawMeter (juce::Graphics&, juce::Rectangle<int>, float db, bool vertical);
}
