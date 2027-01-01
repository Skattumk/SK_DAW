// SPDX-License-Identifier: AGPL-3.0-only
#include "MainComponent.h"
#include "Actions.h"
#include "Dialogs.h"
#include "EditTools.h"

namespace ui
{
namespace
{
    const std::pair<const char*, const char*> presets[] {
        { "Default", "(row 0.145 (tabs 0 browser) 0.855 (column 0.58 (tabs 0 playlist notes) 0.42 (row 0.54 (tabs 0 channels) 0.46 (tabs 0 mixer))))" },
        { "Compose", "(row 0.145 (tabs 0 browser) 0.855 (column 0.36 (tabs 0 playlist) 0.64 (row 0.46 (tabs 0 channels) 0.54 (tabs 0 notes))))" },
        { "Mix", "(column 0.38 (tabs 0 playlist notes) 0.62 (row 0.46 (tabs 0 channels) 0.54 (tabs 0 mixer)))" },
        { "Playlist only", "(tabs 0 playlist channels notes mixer)" } };

    /** The default until 2027, with the piano roll in a corner. Those who never changed it get the new one. */
    const char* const oldDefault = "(row 0.145 (tabs 0 browser) 0.855 (column 0.55 (tabs 0 playlist) 0.45 (row 0.54 (tabs 0 channels notes) 0.46 (tabs 0 mixer))))";

    const std::pair<const char*, juce::uint32> accents[] { { "Orange", 0xffff8a3c }, { "Blue", 0xff4f8dff }, { "Green", 0xff2fc6a0 }, { "White", 0xffefece4 } };

    const char* const projectFiles = "*.skdaw";

    juce::File getDefaultFolder()
    {
        return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("SK_DAW");
    }
}

MainComponent::MainComponent (te::Engine& e, juce::PropertiesFile& f)
    : engine (e), settings (f), library (e, f), session (e, library),
      project (session, f, f.getFile().getParentDirectory()), windows (session, f, *this),
      recorder (session, f), typing (session), transport (session, recorder, typing), dock (makePanels())
{
    setWantsKeyboardFocus (true);
    addAndMakeVisible (transport);
    addAndMakeVisible (dock.getMainArea());
    addAndMakeVisible (hints);

    transport.addMenu ("File", [this] { return makeFileMenu(); });
    transport.addMenu ("Edit", [this] { return makeEditMenu(); });
    transport.addMenu ("Add", [this] { return makeAddMenu(); });
    transport.addMenu ("View", [this] { return makeViewMenu(); });
    transport.addMenu ("Layout", [this] { return makeLayoutMenu(); });
    transport.addMenu ("Options", [this] { return makeOptionsMenu(); });
    transport.addMenu ("Help", [this] { return makeHelpMenu(); });

    // Beside the project once it has a place, so that they can be moved together.
    recorder.getFolder = [this] { return project.getFile() == juce::File() ? getDefaultFolder().getChildFile ("Recordings") : project.getFile().getSiblingFile ("Recordings"); };
    recorder.onProblem = [this] (const juce::String& text) { dialogs::showMessage (this, "Recording", text); };

    session.onEditCurve = [this] { dock.show ("curve"); };
    dock.onKey = [this] (const juce::KeyPress& k) { return handleKey (k); };
    windows.onKey = dock.onKey;
    dock.onKeyUp = [this] { typing.update(); };
    session.getLiveInput().updateDevices (settings);
    midiDevices = juce::MidiDeviceListConnection::make ([this] { session.getLiveInput().updateDevices (settings); });
    dock.setLocked (settings.getBoolValue ("layoutLocked"));
    applyStoredLayout();
    dock.activate ("playlist");
    dock.onLayoutChange = [this]
    {
        settings.setValue ("layout", juce::String (dock.getLayout().toText()));
        settings.setValue ("layoutLocked", dock.isLocked());
    };
}

MainComponent::~MainComponent()
{
    dialogs::closeAll();
    audioDialog.deleteAndZero();
    windows.closeAll();

    // A message box that is still fading out must be gone before JUCE closes its connection to the screen.
    juce::Desktop::getInstance().getAnimator().cancelAllAnimations (false);
}

void MainComponent::paint (juce::Graphics& g)       { g.fillAll (theme::gap); }

void MainComponent::resized()
{
    auto r = getLocalBounds();
    transport.setBounds (r.removeFromTop (60));
    r.removeFromTop (1);
    hints.setBounds (r.removeFromBottom (24));
    r.removeFromBottom (1);
    dock.getMainArea().setBounds (r);
}

std::vector<PanelType> MainComponent::makePanels()
{
    using dock::Zone;
    const auto search = [this] { dialogs::searchForPlugins (this, session); };
    return {
        { "playlist", "Playlist", "F5", { {}, Zone::top, 0.55 }, { 1000, 520 }, [this] { return createPlaylistPanel (session, [this] { openPattern(); }); } },
        { "channels", "Channels", "F6", { "playlist", Zone::bottom, 0.45 }, { 720, 540 },
          [this, search] { return createChannelPanel (session, windows, [this] { dock.show ("notes"); }, search); } },
        { "notes", "Piano roll", "F7", { "playlist", Zone::centre, 0.5 }, { 900, 560 }, [this] { return createNotesPanel (session); } },
        { "curve", "Automation", "", { "notes", Zone::centre, 0.5 }, { 900, 420 }, [this] { return createCurvePanel (session); } },
        { "mixer", "Mixer", "F9", { "channels", Zone::right, 0.46 }, { 640, 560 }, [this, search] { return createMixerPanel (session, windows, search); } },
        { "browser", "Browser", "Alt+F8", { {}, Zone::left, 0.15 }, { 300, 620 }, [this, search] { return createBrowserPanel (session, windows, settings, search); } } };
}

/** Steps are shown in the channel rack, and everything else in the notes. */
void MainComponent::openPattern()
{
    const auto& pattern = session.getSong().patterns[(size_t) session.getPattern()];
    const auto& notes = pattern.notesByChannel;

    // Only a wheel, for notes that are somewhere else
    if (! pattern.wheels.empty() && std::all_of (notes.begin(), notes.end(), [] (auto& entry) { return entry.second.empty(); }))
    {
        if (pattern.wheels.lower_bound ({ session.getChannel(), song::Wheel::bend }) == pattern.wheels.end()
             || pattern.wheels.lower_bound ({ session.getChannel(), song::Wheel::bend })->first.first != session.getChannel())
            session.selectChannel (pattern.wheels.begin()->first.first);

        return dock.show ("notes");
    }

    const auto& channels = session.getSong().channels;
    const bool onlySteps = std::all_of (notes.begin(), notes.end(), [&] (auto& entry)
    {
        const auto pitch = channels[(size_t) entry.first].stepPitch;
        return std::all_of (entry.second.begin(), entry.second.end(), [pitch] (auto& n) { return song::isStep (n, pitch); });
    });
    dock.show (onlySteps ? "channels" : "notes");
}

//==============================================================================
void MainComponent::start (const juce::File& file)
{
    project.onChange = [this] { triggerAsyncUpdate(); };

    if (const auto recovery = project.findRecovery())
    {
        const auto name = recovery->original == juce::File() ? theme::utf8 ("a project that was never saved") : recovery->original.getFileNameWithoutExtension();
        project.startNew();
        isAskingAboutRecovery = true;
        juce::AlertWindow::showAsync (juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::NoIcon).withTitle (theme::utf8 ("SK_DAW did not close properly"))
                                          .withMessage (theme::utf8 ("A recovery copy of ") + name + " from "
                                                         + recovery->time.formatted (theme::utf8 ("%d %b at %H:%M")) + theme::utf8 (" is available. Do you want to restore it? You can also find it later under File > Show backups."))
                                          .withButton ("Restore", 1).withButton ("Not now", 2).withAssociatedComponent (this),
                                      [safe = SafePointer<MainComponent> (this), file] (int answer)
                                      {
                                          if (safe == nullptr)
                                              return;

                                          safe->isAskingAboutRecovery = false;

                                          if (answer == 1)
                                          {
                                              safe->report (safe->project.recover());
                                              return;
                                          }

                                          // Also when the question was closed without an answer. The copy can still be opened from the backups.
                                          safe->project.setRecoveryAside();

                                          if (file.existsAsFile())
                                              safe->open (file);
                                      });
    }
    else if (file.existsAsFile())
    {
        open (file);
    }
    else if (settings.getBoolValue ("hasStarted"))
    {
        project.startNew();
    }
    else
    {
        project.startDemo();        // the first time there should be something to hear
    }

    settings.setValue ("hasStarted", true);
    triggerAsyncUpdate();
}

void MainComponent::handleAsyncUpdate()
{
    if (onTitleChange != nullptr)
        onTitleChange (project.getName() + (project.isModified() ? "*" : "") + " - SK_DAW");
}

/** Goes on when there is nothing to lose, or when the user has decided. */
void MainComponent::saveChangesThen (std::function<void()> next)
{
    actions::finishNaming();

    // What is being recorded is not in the song yet.
    if (recorder.isBusy())
        recorder.stop();

    if (! project.isModified())
        return next();

    dialogs::askToSave (this, project.getName(), [safe = SafePointer<MainComponent> (this), next = std::move (next)] (dialogs::SaveAnswer answer)
    {
        if (safe == nullptr || answer == dialogs::SaveAnswer::cancel)
            return;

        if (answer == dialogs::SaveAnswer::save)
            return safe->save (next);

        safe->project.discardRecovery();
        next();
    });
}

void MainComponent::quitWhenReady()
{
    saveChangesThen ([this]
    {
        // As long as the question about it is open, it is the only copy of something.
        if (! isAskingAboutRecovery)
            project.discardRecovery();

        if (onQuit != nullptr)
            onQuit();
    });
}

void MainComponent::open (const juce::File& file)
{
    if (! report (project.open (file)))
        return;

    if (const auto missing = project.getMissing(); ! missing.isEmpty())
        dialogs::showMessage (this, "Missing items", theme::utf8 ("The project is open, but these items were not found on this computer:\n\n") + missing.joinIntoString ("\n", 0, 14)
                                                     + theme::utf8 ("\n\nSaving the project keeps all references to them."));
}

bool MainComponent::report (const juce::Result& result)
{
    if (result.failed())
        dialogs::showMessage (this, "Something went wrong", result.getErrorMessage());

    return result.wasOk();
}

void MainComponent::chooseAndOpen()
{
    saveChangesThen ([this]
    {
        const auto start = project.getFile() == juce::File() ? getDefaultFolder() : project.getFile().getParentDirectory();
        chooser = std::make_unique<juce::FileChooser> (theme::utf8 ("Open project"), start, projectFiles);
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [safe = SafePointer<MainComponent> (this)] (const juce::FileChooser& c)
        {
            if (safe != nullptr && c.getResult() != juce::File())
                safe->open (c.getResult());
        });
    });
}

void MainComponent::save (std::function<void()> next)
{
    actions::finishNaming();

    if (project.getFile() == juce::File())
        return saveAs (std::move (next));

    if (report (project.save (project.getFile())) && next != nullptr)
        next();
}

void MainComponent::saveAs (std::function<void()> next)
{
    getDefaultFolder().createDirectory();
    const auto start = project.getFile() == juce::File() ? getDefaultFolder().getChildFile (theme::utf8 ("New song") + Project::extension) : project.getFile();
    chooser = std::make_unique<juce::FileChooser> ("Save project", start, projectFiles);
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                          [safe = SafePointer<MainComponent> (this), next = std::move (next)] (const juce::FileChooser& c)
    {
        if (safe == nullptr || c.getResult() == juce::File())
            return;

        if (safe->report (safe->project.save (c.getResult().withFileExtension (Project::extension))) && next != nullptr)
            next();
    });
}

void MainComponent::saveNewVersion()
{
    if (project.getFile() == juce::File())
        saveAs();
    else
        report (project.save (project.getNextVersion()));
}

bool MainComponent::isInterestedInFileDrag (const juce::StringArray& files)
{
    return files.size() == 1 && files[0].endsWithIgnoreCase (Project::extension);
}

void MainComponent::filesDropped (const juce::StringArray& files, int, int)
{
    saveChangesThen ([this, file = juce::File (files[0])] { open (file); });
}

//==============================================================================
bool MainComponent::applyPreset (const juce::String& name)
{
    for (auto& p : presets)
        if (name == p.first)
            return applyLayoutText ("skdaw-layout 1\nmain " + std::string (p.second));

    return false;
}

bool MainComponent::applyLayoutText (const std::string& text)
{
    auto layout = dock::Layout::fromText (text, dock.getPanelIds());

    if (layout)
        dock.setLayout (std::move (*layout));

    return layout.has_value();
}

void MainComponent::applyStoredLayout()
{
    const auto text = settings.getValue ("layout").toStdString();
    const auto old = dock::Layout::fromText (std::string ("skdaw-layout 1\nmain ") + oldDefault, dock.getPanelIds());

    // A damaged settings file must never stop the app from starting.
    // Which tab was in front does not count as a change.
    const auto asDefault = juce::String (text).replace ("(tabs 1 channels notes)", "(tabs 0 channels notes)").toStdString();

    if ((old && old->toText() == asDefault) || ! applyLayoutText (text))
        applyPreset ("Default");
}

std::unique_ptr<juce::XmlElement> MainComponent::getSavedLayouts() const
{
    auto xml = settings.getXmlValue ("savedLayouts");
    return xml != nullptr ? std::move (xml) : std::make_unique<juce::XmlElement> ("LAYOUTS");
}

void MainComponent::saveLayout (const juce::String& name)
{
    auto xml = getSavedLayouts();

    if (auto* old = xml->getChildByAttribute ("name", name))
        xml->removeChildElement (old, true);

    auto* e = xml->createNewChildElement ("LAYOUT");
    e->setAttribute ("name", name);
    e->setAttribute ("text", juce::String (dock.getLayout().toText()));
    settings.setValue ("savedLayouts", xml.get());
}

//==============================================================================
namespace
{
    void add (juce::PopupMenu& menu, const juce::String& name, const char* key, bool enabled, std::function<void()> f)
    {
        juce::PopupMenu::Item item (name);
        item.shortcutKeyDescription = key;
        item.isEnabled = enabled;
        item.action = std::move (f);
        menu.addItem (std::move (item));
    }
}

juce::PopupMenu MainComponent::makeFileMenu()
{
    juce::PopupMenu menu, recent;
    int number = 0;

    for (auto& file : project.getRecentFiles())
    {
        ++number;
        add (recent, file.getFileNameWithoutExtension(), "", file.existsAsFile(), [this, file] { saveChangesThen ([this, file] { open (file); }); });
    }

    add (menu, "New project", "", true, [this] { saveChangesThen ([this] { project.startNew(); }); });
    add (menu, theme::utf8 ("Open…"), "Ctrl+O", true, [this] { chooseAndOpen(); });
    menu.addSubMenu (theme::utf8 ("Open recent"), recent, number > 0);
    add (menu, theme::utf8 ("Open demo song"), "", true, [this] { saveChangesThen ([this] { project.startDemo(); }); });
    menu.addSeparator();
    add (menu, "Save", "Ctrl+S", true, [this] { save(); });
    add (menu, theme::utf8 ("Save as…"), "Ctrl+Shift+S", true, [this] { saveAs(); });
    add (menu, "Save new version", "Ctrl+N", true, [this] { saveNewVersion(); });
    add (menu, "Show backups", "", project.getBackupFolder().isDirectory(), [this] { project.getBackupFolder().revealToUser(); });
    menu.addSeparator();
    add (menu, theme::utf8 ("Export WAV…"), "Ctrl+R", true, [this] { dialogs::exportWav (this, session, project.getName()); });
    menu.addSeparator();
    add (menu, "Exit", "Alt+F4", true, [this] { quitWhenReady(); });
    return menu;
}

juce::PopupMenu MainComponent::makeEditMenu()
{
    juce::PopupMenu menu;
    using actions::Pattern;
    add (menu, "Undo", "Ctrl+Z", session.canUndo(), [this] { session.undo(); });
    add (menu, theme::utf8 ("Redo"), "Ctrl+Y", session.canRedo(), [this] { session.redo(); });
    menu.addSeparator();

    if (auto* panel = dock.getActivePanel())
    {
        const auto before = menu.getNumItems();
        panel->addToEditMenu (menu);

        if (menu.getNumItems() > before)
            menu.addSeparator();
    }

    add (menu, "New pattern", "Ctrl+F4", true, [this] { actions::goToEmptyPattern (session, Pattern::nextEmpty); });
    add (menu, theme::utf8 ("Rename pattern…"), "F2", true, [this] { actions::renamePattern (session, this); });
    add (menu, "Clone pattern", "Ctrl+Shift+C", true, [this] { actions::clonePattern (session); });
    add (menu, "Delete pattern", "Ctrl+Shift+Del", true, [this] { actions::removePattern (session); });
    return menu;
}

juce::PopupMenu MainComponent::makeAddMenu()
{
    const auto search = [this] { dialogs::searchForPlugins (this, session); };
    auto menu = actions::createSoundMenu (session, [this] (const std::string& sound, const juce::String& name) { actions::addChannel (session, sound, name); },
                                          [this] (const juce::PluginDescription& d)
                                          {
                                              actions::addChannel (session, d);

                                              if (const auto& instrument = session.getSong().channels.back().instrument)
                                                  windows.show (instrument->id);
                                          }, search);
    menu.addSeparator();
    actions::addPlugins (menu, "VST3 effects", library.getEffects(), [this] (const juce::PluginDescription& d)
    {
        windows.show (actions::addEffect (session, session.getInsert(), d));
    }, search);
    menu.addItem ("Mixer track", [this] { actions::addInsert (session); });
    return menu;
}

juce::PopupMenu MainComponent::makeViewMenu()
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
    menu.addSubMenu (theme::utf8 ("Open in new window"), windows, windows.getNumItems() > 0);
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
        sizes.addItem (juce::String (percent) + "%", true, percent == settings.getIntValue ("uiSize", 100), [this, percent] { setInterfaceSize (percent); });

    menu.addSubMenu ("Accent color", colours);
    menu.addSubMenu (theme::utf8 ("Interface size"), sizes);
    return menu;
}

juce::PopupMenu MainComponent::makeLayoutMenu()
{
    juce::PopupMenu menu, remove;

    for (auto& p : presets)
        menu.addItem (p.first, [this, name = juce::String (p.first)] { applyPreset (name); });

    menu.addItem ("Mixer in separate window", [this]
    {
        applyPreset ("Default");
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
    menu.addItem (theme::utf8 ("Save layout as…"), [this]
    {
        actions::askForName (this, "Save layout", "My layout", [this] (juce::String name) { saveLayout (name.substring (0, 60)); });
    });
    menu.addSubMenu ("Delete layout", remove, remove.getNumItems() > 0);
    menu.addSeparator();
    menu.addItem (theme::utf8 ("Lock layout"), true, dock.isLocked(), [this] { dock.setLocked (! dock.isLocked()); });
    return menu;
}

juce::PopupMenu MainComponent::makeOptionsMenu()
{
    juce::PopupMenu menu;
    add (menu, theme::utf8 ("Audio settings…"), "F10", true, [this] { showAudioSettings(); });

    // All of them play the selected channel.
    juce::PopupMenu midi;

    for (auto& d : juce::MidiInput::getAvailableDevices())
        midi.addItem (d.name, true, LiveInput::isDeviceOn (settings, d.identifier), [this, id = d.identifier]
        {
            LiveInput::setDeviceOn (settings, id, ! LiveInput::isDeviceOn (settings, id));
            session.getLiveInput().updateDevices (settings);
        });

    if (midi.getNumItems() == 0)
        midi.addItem ("No devices connected", false, false, nullptr);

    menu.addSubMenu ("MIDI keyboards", midi);
    menu.addSeparator();
    add (menu, theme::utf8 ("Scan for VST3 plugins…"), "", true, [this] { dialogs::searchForPlugins (this, session); });
    add (menu, theme::utf8 ("Plugin folders…"), "", true, [this] { dialogs::showPluginFolders (this, library); });
    return menu;
}

juce::PopupMenu MainComponent::makeHelpMenu()
{
    juce::PopupMenu menu;
    add (menu, "Keyboard shortcuts", "F1", true, [this] { dialogs::showShortcuts (this); });
    add (menu, "About SK_DAW", "", true, [this] { dialogs::showAbout (this); });
    return menu;
}

void MainComponent::showAudioSettings()
{
    if (audioDialog != nullptr)
        return audioDialog->toFront (true);

    auto selector = std::make_unique<juce::AudioDeviceSelectorComponent> (engine.getDeviceManager().deviceManager, 0, 2, 2, 2, false, false, true, false);
    selector->setSize (480, 400);
    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned (selector.release());
    options.dialogTitle = "Audio settings";
    options.dialogBackgroundColour = theme::satinBottom;
    options.useNativeTitleBar = true;
    options.resizable = false;
    audioDialog = options.launchAsync();
}

//==============================================================================
void MainComponent::setAccent (juce::Colour c)
{
    theme::setAccent (c);
    settings.setValue ("accent", c.toString());

    if (auto* look = dynamic_cast<theme::Look*> (&juce::LookAndFeel::getDefaultLookAndFeel()))
        look->refresh();

    transport.repaint();
    dock.repaintEverything();
}

void MainComponent::setInterfaceSize (int percent)
{
    settings.setValue ("uiSize", percent);
    juce::Desktop::getInstance().setGlobalScaleFactor ((float) percent / 100.0f);
}

/** The keys are those of FL Studio wherever the same thing exists here. The panel that was used last is asked first,
    because a key can mean something else there. Dialogs::showShortcuts lists them for the user. */
bool MainComponent::handleKey (const juce::KeyPress& k)
{
    using juce::KeyPress;
    using actions::Pattern;

    // In the middle of a drag, a key must not change what is being dragged. Only playback can be started and stopped.
    if ((session.isInGesture() || juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown())
         && ! isKey (k, KeyPress::spaceKey) && ! isKey (k, KeyPress::spaceKey, ctrl))
        return true;

    // While the keyboard is a piano, its letters and digits are nothing else.
    if (typing.handleKey (k))
        return true;

    if (auto* panel = dock.getActivePanel(); panel != nullptr && panel->handleKey (k))
        return true;

    const std::pair<int, const char*> panelKeys[] { { KeyPress::F5Key, "playlist" }, { KeyPress::F6Key, "channels" }, { KeyPress::F7Key, "notes" }, { KeyPress::F9Key, "mixer" } };

    for (auto& p : panelKeys)
        if (isKey (k, p.first))
            return dock.toggle (p.second), true;

    if (isKey (k, KeyPress::F8Key, alt))                                    return dock.toggle ("browser"), true;
    if (isKey (k, KeyPress::F8Key))                                         return makeAddMenu().showMenuAsync (juce::PopupMenu::Options().withMousePosition()), true;
    if (isKey (k, KeyPress::F1Key))                                         return dialogs::showShortcuts (this), true;
    if (isKey (k, KeyPress::F10Key))                                        return showAudioSettings(), true;
    if (isKey (k, KeyPress::F12Key))                                        return toggleAllWindows(), true;
    if (isKey (k, KeyPress::tabKey))                                        return dock.activateNext(), true;
    if (isKey (k, KeyPress::returnKey))                                     return dock.isOpen ("playlist") && dock.getMaximised() == "playlist" ? (dock.toggleMaximised ("playlist"), true)
                                                                                                                                              : (dock.show ("playlist"), dock.toggleMaximised ("playlist"), true);
    if (isKey (k, 'h', ctrl | shift))                                       return applyPreset ("Default"), true;
    if (isKey (k, KeyPress::spaceKey, shift))                               return dock.maximiseUnderMouse(), true;

    if (isKey (k, KeyPress::escapeKey))
    {
        if (dock.getActivePanel() != nullptr)
            dock.close (dock.getActiveId());

        return true;
    }

    // Files
    if (isKey (k, 'o', ctrl))                                               return chooseAndOpen(), true;
    if (isKey (k, 's', ctrl))                                               return save(), true;
    if (isKey (k, 's', ctrl | shift))                                       return saveAs(), true;
    if (isKey (k, 'n', ctrl))                                               return saveNewVersion(), true;
    if (isKey (k, 'r', ctrl))                                               return dialogs::exportWav (this, session, project.getName()), true;

    for (int i = 0; i < 10; ++i)
        if (isKey (k, '0' + (i + 1) % 10, alt))
        {
            if (const auto recent = project.getRecentFiles(); i < (int) recent.size())
                saveChangesThen ([this, file = recent[(size_t) i]] { open (file); });

            return true;
        }

    // Playback
    if (isKey (k, KeyPress::spaceKey))                                      return session.isPlayWanted() ? recorder.stop() : recorder.play(), true;
    if (isKey (k, KeyPress::spaceKey, ctrl))                                return recorder.togglePlay(), true;
    if (isKey (k, 'r'))                                                     return transport.toggleRecord(), true;
    if (isKey (k, 'm', ctrl))                                               return session.setMetronome (! session.hasMetronome()), true;
    if (isKey (k, 't', ctrl))                                               return typing.setOn (! typing.isOn()), true;
    if (isKey (k, 'l'))                                                     return session.setSongMode (! session.isSongMode()), true;
    if (k.getTextCharacter() == '*')                                        return moveBars (1), true;       // Windows has no key codes for these two
    if (k.getTextCharacter() == '/')                                        return moveBars (-1), true;

    // Undo. In FL Studio the plain key only goes one step back and forward again. Here it goes on, as in other programs.
    if (isKey (k, 'z', ctrl) || isKey (k, 'z', ctrl | alt))                 return session.undo(), true;
    if (isKey (k, 'y', ctrl) || isKey (k, 'z', ctrl | shift))               return session.redo(), true;

    // Patterns
    const auto numPatterns = (int) session.getSong().patterns.size();

    if (isKey (k, KeyPress::F4Key, ctrl))                                   return actions::goToEmptyPattern (session, Pattern::nextEmpty), true;
    if (isKey (k, KeyPress::F4Key, shift))                                  return actions::goToEmptyPattern (session, Pattern::firstEmpty), true;
    if (isKey (k, KeyPress::F4Key))                                         return actions::goToEmptyPattern (session, Pattern::nextEmpty), actions::renamePattern (session, this), true;
    if (isKey (k, KeyPress::F2Key))                                         return actions::renamePattern (session, this), true;
    if (isKey (k, 'c', ctrl | shift))                                       return actions::clonePattern (session), true;
    if (isKey (k, KeyPress::deleteKey, ctrl | shift))                       return actions::removePattern (session), true;
    if (k.getTextCharacter() == '+' || isKey (k, KeyPress::numberPadAdd))   return session.selectPattern ((session.getPattern() + 1) % numPatterns), true;
    if (k.getTextCharacter() == '-' || isKey (k, KeyPress::numberPadSubtract))
        return session.selectPattern ((session.getPattern() + numPatterns - 1) % numPatterns), true;

    for (int i = 0; i < 9; ++i)
        if (isKey (k, '1' + i) || isKey (k, KeyPress::numberPad1 + i))
            return session.selectPattern (i), true;

    return false;
}

void MainComponent::moveBars (int bars)
{
    const auto bar = std::floor (session.getPosition() / song::beatsPerBar + 0.01);
    session.setPosition ((bar + bars) * song::beatsPerBar);
}

/** Closes every window, and opens the same ones again the next time. */
void MainComponent::toggleAllWindows()
{
    const auto text = dock.getLayout().toText();
    windows.closeAll();

    if (std::any_of (dock.getPanelTypes().begin(), dock.getPanelTypes().end(), [this] (auto& t) { return dock.isOpen (t.id); }))
    {
        layoutBeforeClosing = text;

        for (auto& type : dock.getPanelTypes())
            if (dock.isOpen (type.id))
                dock.close (type.id);
    }
    else if (! applyLayoutText (layoutBeforeClosing))
    {
        applyPreset ("Default");
    }
}
}
