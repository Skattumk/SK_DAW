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
            addButton ("Avbryt", 0, juce::KeyPress (juce::KeyPress::escapeKey));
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
            : ProgressWindow (owner, theme::utf8 ("Eksporterer ") + options.file.getFileName())
        {
            work = std::make_unique<Export> (session, options, [this, ownerSafe = juce::Component::SafePointer<juce::Component> (owner), file = options.file] (juce::Result result)
            {
                // This may delete the window, so nothing of it is used after.
                const auto parent = ownerSafe;
                const auto target = file;
                exitModalState (0);

                if (result.failed())
                    return showMessage (parent, "Eksporten gikk ikke", result.getErrorMessage());

                juce::AlertWindow::showAsync (juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::NoIcon).withTitle ("Ferdig").withMessage (target.getFullPathName())
                                                  .withButton ("OK", 1).withButton ("Vis i mappen", 2).withAssociatedComponent (parent),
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
        SearchWindow (juce::Component* o, Session& s) : ProgressWindow (o, theme::utf8 ("Søker etter VST3-plugins")), owner (o), session (s)
        {
            setMessage (theme::utf8 ("Hver plugin prøves i en egen prosess, så en som krasjer ikke tar med seg SK_DAW."));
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
            setMessage (p.file.isEmpty() ? theme::utf8 ("Leter i mappene …") : p.file);
        }

        void done()
        {
            const auto result = session.getPluginLibrary().getProgress();
            const auto parent = owner;
            session.retryMissingPlugins();
            const auto numInstruments = (int) session.getPluginLibrary().getInstruments().size(), numEffects = (int) session.getPluginLibrary().getEffects().size();
            auto text = numInstruments + numEffects == 0
                          ? theme::utf8 ("Fant ingen VST3-plugins.\n\nDe ligger vanligvis i C:\\Program Files\\Common Files\\VST3. Ligger dine et annet sted, legg til mappen under "
                                         "Valg > Mapper med plugins. Eldre VST2-plugins (.dll) støttes ikke.")
                          : juce::String (numInstruments) + (numInstruments == 1 ? " instrument" : " instrumenter") + " og " + juce::String (numEffects)
                                + (numEffects == 1 ? " effekt" : " effekter") + theme::utf8 (" er klare til bruk.\n\nInstrumenter legges til med Legg til kanal, og effekter i mixeren.");

            if (! result.failed.isEmpty())
                text += theme::utf8 ("\n\nDisse kunne ikke åpnes: ") + result.failed.joinIntoString (", ", 0, 12) + (result.failed.size() > 12 ? theme::utf8 (" …") : juce::String());

            exitModalState (0);
            showMessage (parent, theme::utf8 ("Søket er ferdig"), text);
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
                { "", "PROSJEKT" }, { "Ctrl+O", "Åpne" }, { "Ctrl+S", "Lagre" }, { "Ctrl+Shift+S", "Lagre som" }, { "Ctrl+N", "Lagre ny versjon" }, { "Ctrl+R", "Eksporter WAV" },
                { "Alt+1 til 9", "Åpne nylig prosjekt" }, { "Ctrl+Z", "Angre" }, { "Ctrl+Y", "Gjør om" },
                { "", "AVSPILLING" }, { "Mellomrom", "Start og stopp" }, { "Ctrl+mellomrom", "Start og pause" }, { "L", "Bytt mellom pattern og låt" }, { "* og /", "Neste og forrige takt" },
                { "", "VINDUER" }, { "F5", "Playlist" }, { "F6", "Kanaler" }, { "F7", "Noter" }, { "F9", "Mixer" }, { "Alt+F8", "Bibliotek" }, { "F8", "Legg til instrument eller effekt" },
                { "F10", "Lydenhet" }, { "Enter", "Stor playlist, og tilbake" }, { "Shift+mellomrom", "Stort vindu under musen, og tilbake" }, { "Tab", "Neste vindu" }, { "Esc", "Lukk vinduet" },
                { "F12", "Lukk alle vinduer, og åpne dem igjen" }, { "Ctrl+Shift+H", "Standardoppsettet" },
                { "", "SPILLE OG TA OPP" }, { "R", "Ta opp noter eller lyd, neste gang du starter" }, { "Høyreklikk på opptak", "Velg hva og hvorfra" }, { "Ctrl+M", "Metronom" }, { "Ctrl+T", "Spill på tastaturet, fra Z og fra Q" },
                { "", "PATTERNS" }, { "1 til 9", "Velg pattern" }, { "+ og -", "Neste og forrige" }, { "F4", "Neste tomme, med navn" }, { "Ctrl+F4", "Neste tomme" }, { "Shift+F4", "Første tomme" },
                { "F2", "Gi nytt navn" }, { "Ctrl+Shift+C", "Klon" }, { "Ctrl+Shift+Del", "Slett" },
                { "", "KANALER" }, { "Opp og ned", "Velg kanal" }, { "Alt+opp og ned", "Flytt kanal" }, { "1 til 0", "Demp kanal 1 til 10" }, { "Ctrl+1 til 0", "Solo kanal 1 til 10" },
                { "Ctrl+C, X og V", "Kopier, klipp ut og lim inn steps" }, { "Ctrl+Shift+piler", "Flytt steps" }, { "Alt+C", "Klon kanal" }, { "Alt+Del", "Slett kanal" },
                { "", "NOTER OG PLAYLIST" }, { "P, B, D, T, E", "Tegn, mal, slett, demp, marker" }, { "C", "Del noter og klipp" }, { "Dra i kanten", "Gjør kortere eller lengre" }, { "Ctrl+dra", "Marker" }, { "Shift+dra", "Dra en kopi" }, { "Høyreklikk", "Slett" },
                { "Alt mens du drar", "Slipp fri fra rutenettet" }, { "Ctrl+A og Ctrl+D", "Marker alt, marker ingenting" }, { "Ctrl+C, X og V", "Kopier, klipp ut og lim inn" }, { "Ctrl+B", "Gjenta det som er markert" }, { "Ctrl+U", "Gjør klipp uavhengige av de andre" },
                { "Pilen på et klipp", "Navn, demp og mer" }, { "Høyreklikk på et spor", "Nytt spor, flytt og slett" }, { "Shift+piler", "Flytt det som er markert" }, { "Ctrl+opp og ned", "Flytt noter en oktav" }, { "Shift+Q", "Fest til rutenettet" }, { "Ctrl+G", "Lim sammen noter" },
                { "Alt+M og Alt+Shift+M", "Demp og ikke demp" }, { "Page Up og Page Down", "Zoom" }, { "Ctrl+hjul", "Zoom ved musen" }, { "Shift+1 til 5", "Faste zoomnivåer, alt, og det markerte" },
                { "Midtknapp", "Flytt utsnittet" }, { "Alt+hjul på en note", "Endre velocity" }, { "Velocity under notene", "Bytt til pitch bend eller mod-hjul" }, { "Høyreklikk under notene", "Sett hjulet i ro" },
                { "", "AUTOMATION" }, { "Høyreklikk på en knott", "Lag automation-klipp, eller skriv inn en verdi" }, { "Klikk i kurven", "Nytt punkt, også med høyre knapp" }, { "Dra i ringen på en linje", "Bøy den. Høyreklikk retter den ut" }, { "Høyreklikk på et punkt", "Slett det, eller hold verdien til neste" }, { "Dobbeltklikk på et punkt", "Skriv inn en verdi" },
                { "", "MIXER OG BIBLIOTEK" }, { "Venstre og høyre", "Velg mixer-spor" }, { "S og M", "Solo og demp" }, { "Ctrl+L", "Koble valgt kanal hit" }, { "Ctrl+F", "Søk i biblioteket" },
                { "Shift+opp og ned", "Bla gjennom lyder og hør dem" }, { "Enter", "Bruk lyden i valgt kanal" }, { "Dobbeltklikk", "Legg til som ny kanal, eller som effekt" } };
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
    juce::AlertWindow::showAsync (juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::NoIcon).withTitle (theme::utf8 ("Lagre endringene i ") + name + "?")
                                      .withMessage (theme::utf8 ("Det du har gjort siden sist, blir borte hvis du ikke lagrer."))
                                      .withButton ("Lagre", 1).withButton ("Ikke lagre", 2).withButton ("Avbryt", 0).withAssociatedComponent (owner),
                                  [use = std::move (use)] (int answer) { use (answer == 1 ? SaveAnswer::save : answer == 2 ? SaveAnswer::discard : SaveAnswer::cancel); });
}

void exportWav (juce::Component* owner, Session& session, const juce::String& name)
{
    auto* window = new juce::AlertWindow (session.isSongMode() ? theme::utf8 ("Eksporter låten som WAV") : theme::utf8 ("Eksporter patternet som WAV"),
                                          theme::utf8 ("Pattern- eller låt-modus øverst bestemmer hva som blir med."), juce::MessageBoxIconType::NoIcon, owner);
    window->addComboBox ("rate", { "44,1 kHz", "48 kHz", "96 kHz" }, "Samplerate");
    window->addComboBox ("bits", { "16 bit", "24 bit", "32 bit flyttall" }, "Bitdybde");
    window->addComboBox ("end", { theme::utf8 ("La lyden dø ut"), theme::utf8 ("Kutt på siste takt"), theme::utf8 ("Lag en loop uten skjøt") }, "Slutten");
    window->getComboBoxComponent ("bits")->setSelectedItemIndex (1);
    window->addButton (theme::utf8 ("Velg fil …"), 1, juce::KeyPress (juce::KeyPress::returnKey));
    window->addButton ("Avbryt", 0, juce::KeyPress (juce::KeyPress::escapeKey));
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

        auto chooser = std::make_shared<juce::FileChooser> ("Eksporter til", juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile (juce::File::createLegalFileName (name) + ".wav"), "*.wav");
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
    auto* window = new juce::AlertWindow ("Mapper med plugins", theme::utf8 ("Den vanlige VST3-mappen er alltid med. Skriv inn andre mapper her, én på hver linje. Velg så Søk etter VST3-plugins."),
                                          juce::MessageBoxIconType::NoIcon, owner);
    auto* editor = new juce::TextEditor();
    editor->setMultiLine (true, false);
    editor->setReturnKeyStartsNewLine (true);
    editor->setSize (460, 110);
    editor->setText (library.getFolders().joinIntoString ("\n"), false);
    window->addCustomComponent (editor);
    window->addButton ("Lagre", 1);
    window->addButton ("Avbryt", 0, juce::KeyPress (juce::KeyPress::escapeKey));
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
    showDialog (owner, "Hurtigtaster", view);
}

void showAbout (juce::Component* owner)
{
    showMessage (owner, "SK_DAW " + juce::String (SKDAW_VERSION),
                 theme::utf8 ("En gratis DAW med åpen kildekode.\n\nLisens: AGPL-3.0. Du kan bruke, endre og dele den fritt, også til musikk du selger. Den kommer uten garanti.\n"
                              "Kildekode: github.com/Skattumk/SK_DAW\n\nBygget med JUCE (AGPL-3.0), Tracktion Engine (GPL-3.0) og skrifttypen Geist (SIL Open Font License 1.1).\n"
                              "VST er et varemerke for Steinberg Media Technologies GmbH."));
}

void closeAll()
{
    for (auto& w : std::exchange (getOpen(), {}))
        w.deleteAndZero();
}
}
