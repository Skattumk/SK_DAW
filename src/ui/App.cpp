// SPDX-License-Identifier: AGPL-3.0-only
#include "Panels.h"

namespace ui
{
namespace
{
    const std::pair<const char*, const char*> presets[] {
        { "Standard", "(row 0.145 (tabs 0 browser) 0.855 (column 0.55 (tabs 0 playlist) 0.45 (row 0.54 (tabs 0 channels notes) 0.46 (tabs 0 mixer))))" },
        { "Komponere", "(row 0.145 (tabs 0 browser) 0.855 (column 0.36 (tabs 0 playlist) 0.64 (row 0.46 (tabs 0 channels) 0.54 (tabs 0 notes))))" },
        { "Mikse", "(column 0.38 (tabs 0 playlist notes) 0.62 (row 0.46 (tabs 0 channels) 0.54 (tabs 0 mixer)))" },
        { "Bare playlist", "(tabs 0 playlist channels notes mixer)" } };

    const std::pair<const char*, juce::uint32> accents[] { { "Oransje", 0xffff8a3c }, { "Blå", 0xff4f8dff }, { "Grønn", 0xff2fc6a0 }, { "Hvit", 0xffefece4 } };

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

    /** Everything inside the main window. */
    class MainComponent : public juce::Component
    {
    public:
        MainComponent (te::Engine& e, juce::PropertiesFile& f)
            : engine (e), settings (f), session (e), transport (session), dock (makePanels())
        {
            setWantsKeyboardFocus (true);
            addAndMakeVisible (transport);
            addAndMakeVisible (dock.getMainArea());

            transport.addMenu ("Rediger", [this] { return makeEditMenu(); });
            transport.addMenu ("Vis", [this] { return makeViewMenu(); });
            transport.addMenu ("Oppsett", [this] { return makeLayoutMenu(); });
            transport.addMenu ("Lyd", [this] { return makeAudioMenu(); });

            dock.onKey = [this] (const juce::KeyPress& k) { return handleKey (k); };
            dock.setLocked (settings.getBoolValue ("layoutLocked"));
            applyStoredLayout();
            dock.onLayoutChange = [this]
            {
                settings.setValue ("layout", juce::String (dock.getLayout().toText()));
                settings.setValue ("layoutLocked", dock.isLocked());
            };
        }

        /** The dialog uses the engine, so it must be gone before the engine is, for example when Windows logs off. */
        ~MainComponent() override   { audioDialog.deleteAndZero(); }

        DockManager& getDock()      { return dock; }
        Session& getSession()       { return session; }

        void paint (juce::Graphics& g) override     { g.fillAll (theme::gap); }

        void resized() override
        {
            auto r = getLocalBounds();
            transport.setBounds (r.removeFromTop (60));
            r.removeFromTop (1);
            dock.getMainArea().setBounds (r);
        }

        bool applyPreset (const juce::String& name)
        {
            for (auto& p : presets)
                if (name == p.first)
                    return applyLayoutText ("skdaw-layout 1\nmain " + std::string (p.second));

            return false;
        }

    private:
        std::vector<PanelType> makePanels()
        {
            using dock::Zone;
            return {
                { "playlist", "Playlist", "F5", { {}, Zone::top, 0.55 }, { 1000, 520 }, [this] { return createPlaylistPanel (session); } },
                { "channels", "Kanaler", "F6", { "playlist", Zone::bottom, 0.45 }, { 700, 540 },
                  [this] { return createChannelPanel (session, [this] { dock.show ("notes"); }); } },
                { "notes", "Noter", "F7", { "channels", Zone::centre, 0.5 }, { 900, 560 }, [this] { return createNotesPanel (session); } },
                { "mixer", "Mixer", "F9", { "channels", Zone::right, 0.46 }, { 480, 560 }, [this] { return createMixerPanel (session); } },
                { "browser", "Bibliotek", "Alt+F8", { {}, Zone::left, 0.15 }, { 300, 620 }, [this] { return createBrowserPanel (session, settings); } } };
        }

        //==============================================================================
        bool applyLayoutText (const std::string& text)
        {
            auto layout = dock::Layout::fromText (text, dock.getPanelIds());

            if (layout)
                dock.setLayout (std::move (*layout));

            return layout.has_value();
        }

        void applyStoredLayout()
        {
            // A damaged settings file must never stop the app from starting.
            if (! applyLayoutText (settings.getValue ("layout").toStdString()))
                applyPreset ("Standard");
        }

        std::unique_ptr<juce::XmlElement> getSavedLayouts() const
        {
            auto xml = settings.getXmlValue ("savedLayouts");
            return xml != nullptr ? std::move (xml) : std::make_unique<juce::XmlElement> ("LAYOUTS");
        }

        void saveLayout (const juce::String& name)
        {
            auto xml = getSavedLayouts();

            if (auto* old = xml->getChildByAttribute ("name", name))
                xml->removeChildElement (old, true);

            auto* e = xml->createNewChildElement ("LAYOUT");
            e->setAttribute ("name", name);
            e->setAttribute ("text", juce::String (dock.getLayout().toText()));
            settings.setValue ("savedLayouts", xml.get());
        }

        void askForLayoutName()
        {
            nameDialog = std::make_unique<juce::AlertWindow> ("Lagre oppsett", theme::utf8 ("Gi oppsettet et navn. Et navn som finnes fra før, blir erstattet."),
                                                              juce::MessageBoxIconType::NoIcon, this);
            nameDialog->addTextEditor ("name", "Mitt oppsett");
            nameDialog->addButton ("Lagre", 1, juce::KeyPress (juce::KeyPress::returnKey));
            nameDialog->addButton ("Avbryt", 0, juce::KeyPress (juce::KeyPress::escapeKey));
            nameDialog->enterModalState (true, juce::ModalCallbackFunction::create ([this] (int result)
            {
                const auto name = nameDialog->getTextEditorContents ("name").trim().substring (0, 60);

                if (result == 1 && name.isNotEmpty())
                    saveLayout (name);

                nameDialog = nullptr;
            }));

            // Ready to type a new name at once.
            if (auto* editor = nameDialog->getTextEditor ("name"))
            {
                editor->grabKeyboardFocus();
                editor->selectAll();
            }
        }

        //==============================================================================
        juce::PopupMenu makeEditMenu()
        {
            juce::PopupMenu menu;
            const auto add = [&] (const juce::String& name, const char* key, bool enabled, std::function<void()> f)
            {
                juce::PopupMenu::Item item (name);
                item.shortcutKeyDescription = key;
                item.isEnabled = enabled;
                item.action = std::move (f);
                menu.addItem (std::move (item));
            };
            add ("Angre", "Ctrl+Z", session.canUndo(), [this] { session.undo(); });
            add (theme::utf8 ("Gjør om"), "Ctrl+Y", session.canRedo(), [this] { session.redo(); });
            menu.addSeparator();
            add ("Nytt pattern", "", true, [this] { addPattern(); });
            return menu;
        }

        void addPattern()
        {
            session.change ([] (song::Song& s)
            {
                const auto number = (int) s.patterns.size() + 1;
                s.patterns.push_back ({ "Pattern " + std::to_string (number), 4.0, {}, number - 1 });
            });
            session.selectPattern ((int) session.getSong().patterns.size() - 1);
        }

        juce::PopupMenu makeViewMenu()
        {
            juce::PopupMenu menu, windows, colours, sizes;

            for (auto& type : dock.getPanelTypes())
            {
                juce::PopupMenu::Item item (type.name);
                item.isTicked = dock.isOpen (type.id);
                item.shortcutKeyDescription = type.shortcut;
                item.action = [this, id = type.id] { dock.toggle (id); };
                menu.addItem (std::move (item));

                if (dock.getLayout().getWindowOf (type.id) <= 0)
                    windows.addItem (type.name, [this, id = type.id] { dock.moveToOwnWindow (id); });
            }

            menu.addSeparator();
            menu.addSubMenu (theme::utf8 ("Åpne i eget vindu"), windows, windows.getNumItems() > 0);
            menu.addSeparator();

            for (auto& a : accents)
            {
                const juce::Colour c (a.second);
                juce::PopupMenu::Item item (theme::utf8 (a.first));
                item.isTicked = c == theme::accent();
                item.colour = c;
                item.action = [this, c] { setAccent (c); };
                colours.addItem (std::move (item));
            }

            for (auto percent : { 80, 90, 100, 110, 125, 150 })
                sizes.addItem (juce::String (percent) + " %", true, percent == settings.getIntValue ("uiSize", 100), [this, percent] { setSize (percent); });

            menu.addSubMenu ("Aksentfarge", colours);
            menu.addSubMenu (theme::utf8 ("Størrelse"), sizes);
            return menu;
        }

        juce::PopupMenu makeLayoutMenu()
        {
            juce::PopupMenu menu, remove;

            for (auto& p : presets)
                menu.addItem (p.first, [this, name = juce::String (p.first)] { applyPreset (name); });

            menu.addItem ("Mixer i eget vindu", [this]
            {
                applyPreset ("Standard");
                dock.moveToOwnWindow ("mixer");
            });

            const auto saved = getSavedLayouts();

            if (saved->getNumChildElements() > 0)
                menu.addSeparator();

            for (auto* e : saved->getChildIterator())
            {
                const auto name = e->getStringAttribute ("name");
                menu.addItem (name, [this, text = e->getStringAttribute ("text").toStdString()] { applyLayoutText (text); });
                remove.addItem (name, [this, name]
                {
                    auto xml = getSavedLayouts();
                    xml->removeChildElement (xml->getChildByAttribute ("name", name), true);
                    settings.setValue ("savedLayouts", xml.get());
                });
            }

            menu.addSeparator();
            menu.addItem (theme::utf8 ("Lagre oppsettet som …"), [this] { askForLayoutName(); });
            menu.addSubMenu ("Slett et oppsett", remove, remove.getNumItems() > 0);
            menu.addSeparator();
            menu.addItem (theme::utf8 ("Lås oppsettet"), true, dock.isLocked(), [this] { dock.setLocked (! dock.isLocked()); });
            return menu;
        }

        juce::PopupMenu makeAudioMenu()
        {
            juce::PopupMenu menu;
            menu.addItem (theme::utf8 ("Lydenhet …"), [this]
            {
                auto selector = std::make_unique<juce::AudioDeviceSelectorComponent> (engine.getDeviceManager().deviceManager, 0, 2, 2, 2, false, false, true, false);
                selector->setSize (480, 340);
                juce::DialogWindow::LaunchOptions options;
                options.content.setOwned (selector.release());
                options.dialogTitle = "Lydenhet";
                options.dialogBackgroundColour = theme::satinBottom;
                options.useNativeTitleBar = true;
                options.resizable = false;
                audioDialog = options.launchAsync();
            });
            return menu;
        }

        //==============================================================================
        void setAccent (juce::Colour c)
        {
            theme::setAccent (c);
            settings.setValue ("accent", c.toString());

            if (auto* look = dynamic_cast<theme::Look*> (&juce::LookAndFeel::getDefaultLookAndFeel()))
                look->refresh();

            transport.repaint();
            dock.repaintEverything();
        }

        void setSize (int percent)
        {
            settings.setValue ("uiSize", percent);
            juce::Desktop::getInstance().setGlobalScaleFactor ((float) percent / 100.0f);
        }

        using juce::Component::setSize;

        bool handleKey (const juce::KeyPress& k)
        {
            using juce::KeyPress;
            using juce::ModifierKeys;
            const std::pair<KeyPress, const char*> panelKeys[] { { KeyPress (KeyPress::F5Key), "playlist" }, { KeyPress (KeyPress::F6Key), "channels" },
                                                                 { KeyPress (KeyPress::F7Key), "notes" }, { KeyPress (KeyPress::F9Key), "mixer" },
                                                                 { KeyPress (KeyPress::F8Key, ModifierKeys::altModifier, 0), "browser" } };

            for (auto& p : panelKeys)
                if (k == p.first)
                    return dock.toggle (p.second), true;

            if (k == KeyPress (KeyPress::spaceKey))                                         return session.togglePlay(), true;
            if (k == KeyPress (KeyPress::spaceKey, ModifierKeys::shiftModifier, 0))         return dock.maximiseUnderMouse(), true;
            if (k == KeyPress ('z', ModifierKeys::commandModifier, 0))                      return session.undo(), true;
            if (k == KeyPress ('y', ModifierKeys::commandModifier, 0)
                 || k == KeyPress ('z', ModifierKeys::commandModifier | ModifierKeys::shiftModifier, 0))   return session.redo(), true;
            if (k == KeyPress ('l'))                                                        return session.setSongMode (! session.isSongMode()), true;

            return false;
        }

        te::Engine& engine;
        juce::PropertiesFile& settings;
        Session session;
        TransportBar transport;
        DockManager dock;
        std::unique_ptr<juce::AlertWindow> nameDialog;
        juce::Component::SafePointer<juce::DialogWindow> audioDialog;
        juce::TooltipWindow tooltips { nullptr, 600 };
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
        bool moreThanOneInstanceAllowed() override              { return true; }

        void initialise (const juce::String& commandLine) override
        {
            settings = std::make_unique<juce::PropertiesFile> (settingsOptions());
            const auto stored = juce::Colour::fromString (settings->getValue ("accent", "ffff8a3c"));
            theme::setAccent (stored);
            look = std::make_unique<theme::Look>();
            juce::LookAndFeel::setDefaultLookAndFeel (look.get());
            juce::Desktop::getInstance().setGlobalScaleFactor ((float) juce::jlimit (50, 200, settings->getIntValue ("uiSize", 100)) / 100.0f);

            engine = std::make_unique<te::Engine> (getApplicationName());
            engine->getDeviceManager().initialise (0, 2);

            // Finding the devices interrupts all sound. Left alone, the engine does it four seconds later, when the user
            // may already be playing something.
            engine->getDeviceManager().dispatchPendingUpdates();
            engine->getDeviceManager().rescanMidiDeviceList();

            window = std::make_unique<MainWindow> (*engine, *settings);

            // For development: draws the main window to a file and quits.
            if (const auto args = juce::ArgumentList ("", commandLine); args.containsOption ("--snapshot"))
            {
                const juce::File file (juce::File::getCurrentWorkingDirectory().getChildFile (args.getValueForOption ("--snapshot")));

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

        void systemRequestedQuit() override     { quit(); }

    private:
        std::unique_ptr<juce::PropertiesFile> settings;
        std::unique_ptr<theme::Look> look;
        std::unique_ptr<te::Engine> engine;
        std::unique_ptr<MainWindow> window;
    };
}
}

START_JUCE_APPLICATION (ui::App)
