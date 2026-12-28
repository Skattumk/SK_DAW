// SPDX-License-Identifier: AGPL-3.0-only
#include "Pages.h"

#include <iostream>

namespace
{
    class MainContent : public juce::Component
    {
    public:
        explicit MainContent (te::Engine& engine)
        {
            pages[0] = createPatternPage (engine);
            pages[1] = createTimelinePage();
            const juce::String names[] { "Pattern-test", "Tegnetest" };

            for (int i = 0; i < 2; ++i)
            {
                addChildComponent (*pages[i]);
                addAndMakeVisible (tabs[i]);
                tabs[i].setButtonText (names[i]);
                tabs[i].onClick = [this, i] { show (i); };
            }

            setSize (1100, 760);
            show (0);
        }

        void show (int page)
        {
            for (int i = 0; i < 2; ++i)
            {
                pages[i]->setVisible (i == page);
                tabs[i].setToggleState (i == page, juce::dontSendNotification);
            }
        }

        void paint (juce::Graphics& g) override     { g.fillAll (theme::panel); }

        void resized() override
        {
            auto area = getLocalBounds();
            auto top = area.removeFromTop (44).reduced (16, 7);

            for (auto& tab : tabs)
            {
                tab.setBounds (top.removeFromLeft (120));
                top.removeFromLeft (6);
            }

            for (auto& page : pages)
                page->setBounds (area);
        }

    private:
        std::unique_ptr<juce::Component> pages[2];
        juce::TextButton tabs[2];
    };

    class MainWindow : public juce::DocumentWindow
    {
    public:
        MainWindow (const juce::String& name, std::unique_ptr<juce::Component> content)
            : DocumentWindow (name, theme::panel, allButtons)
        {
            setUsingNativeTitleBar (true);
            setContentOwned (content.release(), true);
            setResizable (true, true);
            setResizeLimits (900, 640, 10000, 10000);
            centreWithSize (getWidth(), getHeight());
            setVisible (true);
        }

        void closeButtonPressed() override      { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }
    };

    class App : public juce::JUCEApplication
    {
    public:
        const juce::String getApplicationName() override        { return "DawPrototype"; }
        const juce::String getApplicationVersion() override     { return "0.0.1"; }
        bool moreThanOneInstanceAllowed() override              { return true; }

        void initialise (const juce::String& commandLine) override
        {
            lookAndFeel.setColourScheme (juce::LookAndFeel_V4::getMidnightColourScheme());
            lookAndFeel.setColour (juce::TextButton::buttonColourId, theme::panel.brighter (0.15f));
            lookAndFeel.setColour (juce::TextButton::buttonOnColourId, theme::accent.darker (0.7f));
            lookAndFeel.setColour (juce::Slider::trackColourId, theme::accent.darker (0.3f));
            lookAndFeel.setColour (juce::Slider::thumbColourId, theme::accent);
            juce::LookAndFeel::setDefaultLookAndFeel (&lookAndFeel);

            engine = std::make_unique<te::Engine> (getApplicationName());
            engine->getDeviceManager().initialise (0, 2);

            // --benchmark runs the drawing test alone, prints the report and exits.
            if (commandLine.contains ("--benchmark"))
            {
                auto page = createTimelinePage ([this] (juce::String report)
                                                {
                                                    std::cout << report << std::endl;
                                                    quit();
                                                }, true);
                page->setSize (1600, 900);
                window = std::make_unique<MainWindow> (getApplicationName(), std::move (page));
                return;
            }

            window = std::make_unique<MainWindow> (getApplicationName(), std::make_unique<MainContent> (*engine));
        }

        void shutdown() override
        {
            window = nullptr;
            engine = nullptr;
            juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
        }

        void systemRequestedQuit() override     { quit(); }

    private:
        juce::LookAndFeel_V4 lookAndFeel;
        std::unique_ptr<te::Engine> engine;
        std::unique_ptr<MainWindow> window;
    };
}

START_JUCE_APPLICATION (App)
