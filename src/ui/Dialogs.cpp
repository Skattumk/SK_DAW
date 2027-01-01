// SPDX-License-Identifier: AGPL-3.0-only
#include "Dialogs.h"

namespace ui::dialogs
{
namespace
{
    /** Windows that are still open. They use the engine, so they must not outlive it. */
    std::vector<juce::Component::SafePointer<juce::Component>>& getOpen()
    {
        static std::vector<juce::Component::SafePointer<juce::Component>> open;
        return open;
    }

    void remember (juce::Component* window)
    {
        std::erase_if (getOpen(), [] (auto& w) { return w == nullptr; });
        getOpen().emplace_back (window);
    }

    /** A window with a bar and a button to stop. The work decides when it is done. */
    class ProgressWindow : public juce::AlertWindow,
                           private juce::Timer
    {
    public:
        ProgressWindow (juce::Component* owner, const juce::String& title) : AlertWindow (title, {}, juce::MessageBoxIconType::NoIcon, owner)
        {
            addProgressBarComponent (progress);
            addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
            enterModalState (true, nullptr, true);
            remember (this);
            startTimerHz (15);
        }

    protected:
        virtual void update() = 0;
        double progress = 0.0;

    private:
        void timerCallback() override       { update(); }
    };

    class ExportWindow : public ProgressWindow
    {
    public:
        ExportWindow (juce::Component* owner, Session& session, const Export::Options& options)
            : ProgressWindow (owner, theme::utf8 ("Exporting ") + options.file.getFileName())
        {
            work = std::make_unique<Export> (session, options, [this, ownerSafe = juce::Component::SafePointer<juce::Component> (owner), file = options.file] (juce::Result result)
            {
                // This may delete the window, so nothing of it is used after.
                const auto parent = ownerSafe;
                const auto target = file;
                exitModalState (0);

                if (result.failed())
                    return showMessage (parent, "Export failed", result.getErrorMessage());

                juce::AlertWindow::showAsync (juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::NoIcon).withTitle ("Export complete").withMessage (target.getFullPathName())
                                                  .withButton ("OK", 1).withButton ("Show in folder", 2).withAssociatedComponent (parent),
                                              [target] (int answer) { if (answer == 2) target.revealToUser(); });
            });
        }

    private:
        void update() override      { progress = work->getProgress(); }
        std::unique_ptr<Export> work;
    };

    class SearchWindow : public ProgressWindow
    {
    public:
        SearchWindow (juce::Component* o, Session& s) : ProgressWindow (o, theme::utf8 ("Scanning for VST3 plugins")), owner (o), session (s)
        {
            setMessage (theme::utf8 ("Each plugin is tested in a separate process, so a faulty plugin cannot crash SK_DAW."));
            auto& library = session.getPluginLibrary();
            library.onSearchDone = [this] { done(); };
            library.startSearch();
        }

        ~SearchWindow() override
        {
            auto& library = session.getPluginLibrary();
            library.onSearchDone = nullptr;
            library.stopSearch();
        }

    private:
        void update() override
        {
            const auto p = session.getPluginLibrary().getProgress();
            progress = p.done;
            setMessage (p.file.isEmpty() ? theme::utf8 ("Searching folders…") : p.file);
        }

        void done()
        {
            const auto result = session.getPluginLibrary().getProgress();
            const auto parent = owner;
            session.retryMissingPlugins();
            const auto numInstruments = (int) session.getPluginLibrary().getInstruments().size(), numEffects = (int) session.getPluginLibrary().getEffects().size();
            auto text = numInstruments + numEffects == 0
                          ? theme::utf8 ("No VST3 plugins found.\n\nThey are usually installed in C:\\Program Files\\Common Files\\VST3. If yours are elsewhere, add the folder under "
                                         "Options > Plugin folders. Older VST2 plugins (.dll) are not supported.")
                          : juce::String (numInstruments) + (numInstruments == 1 ? " instrument" : " instruments") + " and " + juce::String (numEffects)
                                + (numEffects == 1 ? " effect" : " effects") + theme::utf8 (" ready to use.\n\nAdd instruments with Add channel, and effects in the mixer.");

            if (! result.failed.isEmpty())
                text += theme::utf8 ("\n\nCould not be opened: ") + result.failed.joinIntoString (", ", 0, 12) + (result.failed.size() > 12 ? theme::utf8 ("…") : juce::String());

            exitModalState (0);
            showMessage (parent, theme::utf8 ("Scan complete"), text);
        }

        juce::Component::SafePointer<juce::Component> owner;
        Session& session;
    };

    juce::DialogWindow* showDialog (juce::Component* owner, const juce::String& title, juce::Component* content)
    {
        juce::DialogWindow::LaunchOptions options;
        options.content.setOwned (content);
        options.dialogTitle = title;
        options.dialogBackgroundColour = theme::satinBottom;
        options.componentToCentreAround = owner;
        options.useNativeTitleBar = true;
        options.resizable = false;
        auto* window = options.launchAsync();
        remember (window);
        return window;
    }

    /** Headings and rows of text, for the list of shortcuts. */
    class ShortcutList : public juce::Component
    {
    public:
        ShortcutList()
        {
            int y = 14;

            for (auto& [key, name] : getRows())
                y += *key == 0 ? 34 : 24;

            setSize (520, y + 12);
        }

        void paint (juce::Graphics& g) override
        {
            g.fillAll (theme::satinBottom);
            int y = 14;

            for (auto& [key, name] : getRows())
            {
                if (*key == 0)
                {
                    g.setColour (theme::textDim);
                    g.setFont (theme::font (12.0f, true));
                    g.drawText (theme::utf8 (name), 20, y + 8, 480, 22, juce::Justification::centredLeft);
                    y += 34;
                    continue;
                }

                g.setColour (theme::text);
                g.setFont (theme::font (13.0f, true));
                g.drawText (theme::utf8 (key), 20, y, 190, 22, juce::Justification::centredLeft);
                g.setFont (theme::font (13.0f));
                g.setColour (theme::textSoft);
                g.drawText (theme::utf8 (name), 214, y, 296, 22, juce::Justification::centredLeft);
                y += 24;
            }
        }

    private:
        static const std::vector<std::pair<const char*, const char*>>& getRows()
        {
            static const std::vector<std::pair<const char*, const char*>> rows {
                { "", "PROJECT" }, { "Ctrl+O", "Open" }, { "Ctrl+S", "Save" }, { "Ctrl+Shift+S", "Save as" }, { "Ctrl+N", "Save new version" }, { "Ctrl+R", "Export WAV" },
                { "Alt+1 to 9", "Open recent project" }, { "Ctrl+Z", "Undo" }, { "Ctrl+Y", "Redo" },
                { "", "PLAYBACK" }, { "Space", "Play / stop" }, { "Ctrl+Space", "Play / pause" }, { "L", "Switch between pattern and song mode" }, { "* and /", "Next / previous bar" },
                { "", "WINDOWS" }, { "F5", "Playlist" }, { "F6", "Channels" }, { "F7", "Piano roll" }, { "F9", "Mixer" }, { "Alt+F8", "Browser" }, { "F8", "Add instrument or effect" },
                { "F10", "Audio settings" }, { "Enter", "Maximize / restore playlist" }, { "Shift+Space", "Maximize / restore the panel under the mouse" }, { "Tab", "Next panel" }, { "Esc", "Close window" },
                { "F12", "Close / reopen all windows" }, { "Ctrl+Shift+H", "Default layout" },
                { "", "PLAYING AND RECORDING" }, { "R", "Arm recording" }, { "Right-click Record", "Choose source and input" }, { "Ctrl+M", "Metronome" }, { "Ctrl+T", "Typing keyboard to piano" },
                { "", "PATTERNS" }, { "1 to 9", "Select pattern" }, { "+ and -", "Next / previous" }, { "F4", "Next empty pattern, and name it" }, { "Ctrl+F4", "Next empty pattern" }, { "Shift+F4", "First empty pattern" },
                { "F2", "Rename" }, { "Ctrl+Shift+C", "Clone" }, { "Ctrl+Shift+Del", "Delete" },
                { "", "CHANNELS" }, { "Up / Down", "Select channel" }, { "Alt+Up / Down", "Move channel" }, { "1 to 0", "Mute channel 1 to 10" }, { "Ctrl+1 to 0", "Solo channel 1 to 10" },
                { "Ctrl+C / X / V", "Copy, cut and paste steps" }, { "Ctrl+Shift+arrows", "Shift steps" }, { "Alt+C", "Clone channel" }, { "Alt+Del", "Delete channel" },
                { "", "PIANO ROLL AND PLAYLIST" }, { "P, B, D, T, E", "Draw, paint, delete, mute, select" }, { "C", "Slice notes and clips" }, { "Drag an edge", "Resize" }, { "Ctrl+drag", "Select" }, { "Shift+drag", "Drag a copy" }, { "Right-click", "Delete" },
                { "Alt while dragging", "Ignore snap" }, { "Ctrl+A / Ctrl+D", "Select all / deselect" }, { "Ctrl+C / X / V", "Copy, cut and paste" }, { "Ctrl+B", "Duplicate selection" }, { "Ctrl+U", "Make clips unique" },
                { "Arrow on a clip", "Clip menu" }, { "Right-click a track", "Insert, move and delete tracks" }, { "Shift+arrows", "Move selection" }, { "Ctrl+Up / Down", "Transpose by an octave" }, { "Shift+Q", "Quantize" }, { "Ctrl+G", "Glue notes" },
                { "Alt+M / Alt+Shift+M", "Mute / unmute" }, { "Page Up / Page Down", "Zoom" }, { "Ctrl+wheel", "Zoom at the mouse" }, { "Shift+1 to 5", "Zoom presets, all, and selection" },
                { "Middle button", "Pan the view" }, { "Alt+wheel on a note", "Adjust velocity" }, { "Velocity menu below the notes", "Switch to pitch bend or mod wheel" }, { "Right-click below the notes", "Reset the wheel" },
                { "", "AUTOMATION" }, { "Right-click a control", "Create automation clip, or enter a value" }, { "Click in the curve", "Add a point" }, { "Drag the ring on a line", "Bend it. Right-click to straighten" }, { "Right-click a point", "Delete it, or hold its value" }, { "Double-click a point", "Enter a value" },
                { "", "MIXER AND BROWSER" }, { "Left / Right", "Select mixer track" }, { "S / M", "Solo / mute" }, { "Ctrl+L", "Route the selected channel here" }, { "Ctrl+F", "Search the browser" },
                { "Shift+Up / Down", "Browse and preview sounds" }, { "Enter", "Use the sound in the selected channel" }, { "Double-click", "Add as new channel, or as effect" } };
            return rows;
        }
    };
}

//==============================================================================
void showMessage (juce::Component* owner, const juce::String& title, const juce::String& text)
{
    juce::AlertWindow::showAsync (juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::NoIcon).withTitle (title).withMessage (text).withButton ("OK", 0).withAssociatedComponent (owner),
                                  [] (int) {});         // with a nullptr, JUCE would stop here until it is closed
}

void askToSave (juce::Component* owner, const juce::String& name, std::function<void (SaveAnswer)> use)
{
    juce::AlertWindow::showAsync (juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::NoIcon).withTitle (theme::utf8 ("Save changes to ") + name + "?")
                                      .withMessage (theme::utf8 ("Your changes will be lost if you don't save them."))
                                      .withButton ("Save", 1).withButton ("Don't save", 2).withButton ("Cancel", 0).withAssociatedComponent (owner),
                                  [use = std::move (use)] (int answer) { use (answer == 1 ? SaveAnswer::save : answer == 2 ? SaveAnswer::discard : SaveAnswer::cancel); });
}

void exportWav (juce::Component* owner, Session& session, const juce::String& name)
{
    auto* window = new juce::AlertWindow (session.isSongMode() ? theme::utf8 ("Export song as WAV") : theme::utf8 ("Export pattern as WAV"),
                                          theme::utf8 ("The Pattern/Song switch in the toolbar decides what is exported."), juce::MessageBoxIconType::NoIcon, owner);
    window->addComboBox ("rate", { "44.1 kHz", "48 kHz", "96 kHz" }, "Sample rate");
    window->addComboBox ("bits", { "16-bit", "24-bit", "32-bit float" }, "Bit depth");
    window->addComboBox ("end", { theme::utf8 ("Leave remainder"), theme::utf8 ("Cut at last bar"), theme::utf8 ("Wrap remainder (seamless loop)") }, "Tail");
    window->getComboBoxComponent ("bits")->setSelectedItemIndex (1);
    window->addButton (theme::utf8 ("Choose file…"), 1, juce::KeyPress (juce::KeyPress::returnKey));
    window->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    window->enterModalState (true, juce::ModalCallbackFunction::create ([window, &session, name, owner = juce::Component::SafePointer<juce::Component> (owner)] (int answer)
    {
        if (answer != 1 || owner == nullptr)
            return;

        Export::Options options;
        const double rates[] { 44100.0, 48000.0, 96000.0 };
        const int bits[] { 16, 24, 32 };
        const Export::End ends[] { Export::End::tail, Export::End::cut, Export::End::loop };
        options.sampleRate = rates[juce::jlimit (0, 2, window->getComboBoxComponent ("rate")->getSelectedItemIndex())];
        options.bitDepth = bits[juce::jlimit (0, 2, window->getComboBoxComponent ("bits")->getSelectedItemIndex())];
        options.end = ends[juce::jlimit (0, 2, window->getComboBoxComponent ("end")->getSelectedItemIndex())];

        auto chooser = std::make_shared<juce::FileChooser> ("Export to", juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile (juce::File::createLegalFileName (name) + ".wav"), "*.wav");
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                              [chooser, options, &session, owner] (const juce::FileChooser& c) mutable
        {
            if (c.getResult() == juce::File() || owner == nullptr)
                return;

            options.file = c.getResult().withFileExtension ("wav");
            new ExportWindow (owner, session, options);         // deletes itself when it is done
        });
    }), true);
    remember (window);
}

void searchForPlugins (juce::Component* owner, Session& session)
{
    if (! session.getPluginLibrary().isSearching())
        new SearchWindow (owner, session);                      // deletes itself when it is done
}

void showPluginFolders (juce::Component* owner, PluginLibrary& library)
{
    auto* window = new juce::AlertWindow ("Plugin folders", theme::utf8 ("The standard VST3 folder is always included. Enter additional folders below, one per line, then choose Scan for VST3 plugins."),
                                          juce::MessageBoxIconType::NoIcon, owner);
    auto* editor = new juce::TextEditor();
    editor->setMultiLine (true, false);
    editor->setReturnKeyStartsNewLine (true);
    editor->setSize (460, 110);
    editor->setText (library.getFolders().joinIntoString ("\n"), false);
    window->addCustomComponent (editor);
    window->addButton ("Save", 1);
    window->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    window->enterModalState (true, juce::ModalCallbackFunction::create ([editor = std::shared_ptr<juce::TextEditor> (editor), &library] (int answer)
    {
        if (answer == 1)
            library.setFolders (juce::StringArray::fromLines (editor->getText()));
    }), true);
    remember (window);
}

void showShortcuts (juce::Component* owner)
{
    auto* view = new juce::Viewport();
    view->setViewedComponent (new ShortcutList(), true);
    view->setScrollBarsShown (true, false);
    view->setSize (536, 620);
    showDialog (owner, "Keyboard shortcuts", view);
}

void showAbout (juce::Component* owner)
{
    showMessage (owner, "SK_DAW " + juce::String (SKDAW_VERSION),
                 theme::utf8 ("A free, open source digital audio workstation.\n\nLicense: AGPL-3.0. You may use, modify and share it freely, including for commercial music. It comes with no warranty.\n"
                              "Source code: github.com/Skattumk/SK_DAW\n\nBuilt with JUCE (AGPL-3.0), Tracktion Engine (GPL-3.0) and the Geist typeface (SIL Open Font License 1.1).\n"
                              "VST is a trademark of Steinberg Media Technologies GmbH."));
}

void closeAll()
{
    for (auto& w : std::exchange (getOpen(), {}))
        w.deleteAndZero();
}
}
