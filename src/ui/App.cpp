// SPDX-License-Identifier: AGPL-3.0-only
#include "MainComponent.h"
#include "StartupLogo.h"

namespace ui
{
namespace
{
    juce::PropertiesFile::Options settingsOptions()
    {
        juce::PropertiesFile::Options o;
        o.applicationName = "SK_DAW";
        o.folderName = "SK_DAW";
        o.filenameSuffix = ".settings";
        o.osxLibrarySubFolder = "Application Support";
        o.millisecondsBeforeSaving = 1500;
        return o;
    }

    /** VST3 plugins are searched for in another process. That process is this app with a special command line. */
    struct EngineBehaviour : public SongEngineBehaviour
    {
        bool canScanPluginsOutOfProcess() override                                  { return true; }
        std::optional<std::chrono::milliseconds> getPluginScanTimeout() override    { return std::chrono::seconds (60); }
    };

    class MainWindow : public juce::DocumentWindow
    {
    public:
        MainWindow (te::Engine& e, juce::PropertiesFile& f)
            : DocumentWindow ("SK_DAW", theme::gap, allButtons), settings (f)
        {
            setUsingNativeTitleBar (true);
            auto content = std::make_unique<MainComponent> (e, f);
            main = content.get();
            main->onTitleChange = [this] (const juce::String& title) { setName (title); };
            main->onQuit = [] { juce::JUCEApplicationBase::quit(); };

            // The first time, as large as in the design if the screen has room for it.
            juce::Rectangle<int> screen (1536, 900);

            if (auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
                screen = display->userBounds.toNearestInt().reduced (20, 40);

            content->juce::Component::setSize (juce::jmin (1536, screen.getWidth()), juce::jmin (900, screen.getHeight()));
            setContentOwned (content.release(), true);
            addKeyListener (&main->getDock());
            setResizable (true, true);
            setResizeLimits (860, 480, 20000, 20000);

            if (const auto state = settings.getValue ("window"); state.isEmpty() || ! restoreWindowStateFromString (state))
                centreAroundComponent (nullptr, getWidth(), getHeight());

            setVisible (true);
            main->grabKeyboardFocus();
        }

        ~MainWindow() override
        {
            settings.setValue ("window", getWindowStateAsString());
            removeKeyListener (&main->getDock());
        }

        void closeButtonPressed() override      { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }

        MainComponent* main = nullptr;

    private:
        juce::PropertiesFile& settings;
    };

    class App : public juce::JUCEApplication
    {
    public:
        const juce::String getApplicationName() override        { return "SK_DAW"; }
        const juce::String getApplicationVersion() override     { return SKDAW_VERSION; }
        // The search for plugins needs a second process. Two ordinary ones would write over each other's settings and recovery copy.
        bool moreThanOneInstanceAllowed() override              { return getCommandLineParameters().contains ("PluginScan") || getCommandLineParameters().contains ("--snapshot"); }

        void anotherInstanceStarted (const juce::String& commandLine) override
        {
            if (window == nullptr)
                return;

            window->toFront (true);

            if (const auto file = getFile (commandLine); file.existsAsFile())
                window->main->openWhenReady (file);
        }

        void initialise (const juce::String& commandLine) override
        {
            if (te::PluginManager::startChildProcessPluginScan (commandLine))
                return;

            settings = std::make_unique<juce::PropertiesFile> (settingsOptions());
            const auto stored = juce::Colour::fromString (settings->getValue ("accent", "ffff8a3c"));
            theme::setAccent (stored);
            look = std::make_unique<theme::Look>();
            juce::LookAndFeel::setDefaultLookAndFeel (look.get());
            juce::Desktop::getInstance().setGlobalScaleFactor ((float) juce::jlimit (50, 200, settings->getIntValue ("uiSize", 100)) / 100.0f);

            const juce::ArgumentList args ("", commandLine);
            StartupLogo logo;
            if (! args.containsOption ("--snapshot"))
                logo.show();

            engine = std::make_unique<te::Engine> (getApplicationName(), std::make_unique<te::UIBehaviour>(), std::make_unique<EngineBehaviour>());
            engine->getDeviceManager().initialise (0, 2);

            // Finding the devices interrupts all sound. Left alone, the engine does it four seconds later, when the user
            // may already be playing something.
            engine->getDeviceManager().dispatchPendingUpdates();
            engine->getDeviceManager().rescanMidiDeviceList();

            window = std::make_unique<MainWindow> (*engine, *settings);
            logo.hide();

            // For development: draws the main window to a file and quits.
            if (args.containsOption ("--snapshot"))
            {
                const juce::File file (juce::File::getCurrentWorkingDirectory().getChildFile (args.getValueForOption ("--snapshot")));

                window->main->getProject().startDemo();

                if (const auto layout = args.getValueForOption ("--layout"); layout.isNotEmpty())
                    window->main->applyPreset (layout);

                juce::Timer::callAfterDelay (1200, [this, file]
                {
                    const auto image = window->main->createComponentSnapshot (window->main->getLocalBounds(), true, 2.0f);
                    file.deleteFile();

                    if (juce::FileOutputStream out (file); out.openedOk())
                        juce::PNGImageFormat().writeImageToStream (image, out);

                    quit();
                });
            }
            else
            {
                window->main->start (getFile (commandLine));
            }
        }

        void shutdown() override
        {
            window = nullptr;
            engine = nullptr;

            if (settings != nullptr)
                settings->saveIfNeeded();

            juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
            look = nullptr;
        }

        void systemRequestedQuit() override
        {
            if (window == nullptr)
                quit();
            else
                window->main->quitWhenReady();
        }

    private:
        /** A project the user double-clicked in Explorer. */
        static juce::File getFile (const juce::String& commandLine)
        {
            const auto path = commandLine.trim().unquoted();
            return juce::File::isAbsolutePath (path) ? juce::File (path) : juce::File();
        }

        std::unique_ptr<juce::PropertiesFile> settings;
        std::unique_ptr<theme::Look> look;
        std::unique_ptr<te::Engine> engine;
        std::unique_ptr<MainWindow> window;
    };
}
}

START_JUCE_APPLICATION (ui::App)
