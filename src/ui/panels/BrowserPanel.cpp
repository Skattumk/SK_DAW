// SPDX-License-Identifier: AGPL-3.0-only
#include "ui/Actions.h"
#include "ui/BuiltIn.h"
#include "ui/EditTools.h"
#include "ui/Effects.h"
#include "ui/Panels.h"

namespace ui
{
namespace
{
    constexpr auto foldersKey = "soundFolders";
    constexpr auto extensions = "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3";

    /** Sounds, plugins and effects. One click plays a sound, two use it. Everything can be dragged to where it should go. */
    class BrowserPanel : public Panel,
                         private juce::ListBoxModel,
                         private juce::ChangeListener
    {
    public:
        BrowserPanel (Session& s, PluginWindows& w, juce::PropertiesFile& f, std::function<void()> searchForPlugins)
            : session (s), windows (w), settings (f), searchPlugins (std::move (searchForPlugins))
        {
            session.getPluginLibrary().addChangeListener (this);
            formats.registerBasicFormats();
            thumbnail.addChangeListener (this);

            search.setTextToShowWhenEmpty (theme::utf8 ("Søk"), theme::textDim);
            search.setColour (juce::TextEditor::backgroundColourId, juce::Colours::transparentBlack);
            search.setColour (juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
            search.setColour (juce::TextEditor::focusedOutlineColourId, juce::Colours::transparentBlack);
            search.setFont (theme::font (13.0f));
            search.setIndents (0, 8);
            search.onTextChange = [this] { rebuild(); };
            search.onEscapeKey = [this] { search.clear(); rebuild(); };
            addAndMakeVisible (search);

            list.setModel (this);
            list.setRowHeight (26);
            list.setColour (juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
            addAndMakeVisible (list);

            addFolder.onClick = [this] { chooseFolder(); };
            toolbar.addAndMakeVisible (addFolder);

            roots.push_back ({ theme::utf8 ("Innebygde lyder"), {}, true, Kind::builtIn });
            roots.push_back ({ "SURR", {}, false, Kind::surr });
            roots.push_back ({ "Effekter", {}, false, Kind::effects });
            roots.push_back ({ "VST3-instrumenter", {}, false, Kind::instruments });
            roots.push_back ({ "VST3-effekter", {}, false, Kind::pluginEffects });

            for (auto& path : juce::StringArray::fromLines (settings.getValue (foldersKey)))
                if (juce::File::isAbsolutePath (path))
                    roots.push_back ({ juce::File (path).getFileName(), juce::File (path), false, Kind::folder });

            rebuild();
        }

        ~BrowserPanel() override
        {
            session.getPluginLibrary().removeChangeListener (this);
            thumbnail.removeChangeListener (this);
            list.setModel (nullptr);
        }

        juce::Component* getToolbar() override      { return &toolbar; }

        bool handleKey (const juce::KeyPress& k) override
        {
            const auto selected = list.getSelectedRow();

            if (isKey (k, 'f', ctrl))
                return search.grabKeyboardFocus(), true;

            if (isKey (k, juce::KeyPress::returnKey) && selected >= 0 && selected < (int) rows.size() && ! rows[(size_t) selected].isFolder)
                return use (rows[(size_t) selected], true), true;

            // Through the sounds, and play each one.
            for (auto step : { -1, 1 })
                if (isKey (k, step < 0 ? juce::KeyPress::upKey : juce::KeyPress::downKey, shift))
                {
                    for (int i = selected + step; i >= 0 && i < (int) rows.size(); i += step)
                        if (! rows[(size_t) i].sound.empty())
                        {
                            list.selectRow (i);
                            return listen (rows[(size_t) i]), true;
                        }

                    return true;
                }

            return false;
        }

        void resized() override
        {
            auto r = getWell().reduced (1);
            auto top = r.removeFromTop (38);
            search.setBounds (top.withTrimmedLeft (34).withTrimmedRight (8));
            r.removeFromTop (3);
            r.removeFromBottom (getPreviewArea().getHeight());
            list.setBounds (r);
        }

        void paint (juce::Graphics& g) override
        {
            const auto well = getWell();
            theme::drawWell (g, well.toFloat(), 4.0f);
            theme::drawIcon (g, theme::Icon::search, { (float) well.getX() + 11.0f, (float) well.getY() + 11.0f, 16.0f, 16.0f }, theme::textDim);
            g.setColour (juce::Colour (0xff1f2023));
            g.fillRect (well.getX() + 1, well.getY() + 38, well.getWidth() - 2, 1);

            auto area = getPreviewArea();

            if (area.isEmpty())
                return;

            g.fillRect (area.removeFromTop (1).reduced (1, 0));
            area = area.reduced (11, 9);
            g.setFont (theme::font (12.0f));
            g.setColour (theme::textDim);

            auto line = area.removeFromTop (18);

            if (thumbnail.getTotalLength() > 0.0)
                g.drawText (juce::String (thumbnail.getTotalLength(), 2).replaceCharacter ('.', ',') + " s", line.removeFromRight (60), juce::Justification::centredRight, false);

            g.setColour (theme::text);
            g.setFont (theme::font (13.0f, true));
            g.drawText (selectedName, line, juce::Justification::centredLeft);
            g.setColour (theme::textSoft);

            if (thumbnail.getTotalLength() > 0.0)
                thumbnail.drawChannels (g, area.withTrimmedTop (6), 0.0, thumbnail.getTotalLength(), 0.95f);
        }

    private:
        enum class Kind { builtIn, surr, effects, instruments, pluginEffects, folder };

        struct Root
        {
            juce::String name;
            juce::File folder;      ///< empty unless it is a folder
            bool open = false;
            Kind kind = Kind::folder;
        };

        struct Row
        {
            juce::String name;
            std::string sound;      ///< empty for a folder
            juce::File folder;
            bool isFolder = false, isOpen = false, isRoot = false;
            int depth = 0;
            Kind kind = Kind::folder;
            std::string effect;                             ///< one of our own
            std::optional<juce::PluginDescription> plugin = {};
        };

        juce::Rectangle<int> getWell() const            { return getLocalBounds().reduced (6, 0).withTrimmedBottom (6); }

        juce::Rectangle<int> getPreviewArea() const
        {
            // Only when there is a sound to show. Small windows keep the list instead.
            const auto well = getWell();
            return selectedName.isEmpty() || well.getHeight() < 260 ? juce::Rectangle<int>() : well.withTop (well.getBottom() - 92);
        }

        void rebuild()
        {
            rows.clear();
            foldersRead = 0;
            const auto text = search.getText().trim();

            // The folders are read when a search begins, not again for every letter.
            if (text.isEmpty() || std::exchange (lastSearch, text).isEmpty())
                contents.clear();

            lastSearch = text;

            const auto matches = [&] (const juce::String& name) { return text.isEmpty() || name.containsIgnoreCase (text); };

            for (auto& root : roots)
            {
                const bool open = root.open || text.isNotEmpty();
                const auto header = rows.size();
                rows.push_back ({ root.name, {}, root.folder, true, open, true, 0, root.kind, {}, {} });

                if (! open)
                    continue;

                switch (root.kind)
                {
                    case Kind::builtIn:
                        for (auto* sounds : { &Session::getBuiltInSounds(), &Session::getSynths() })
                            for (auto& s : *sounds)
                                if (matches (s.second))
                                    rows.push_back ({ s.second, s.first, {}, false, false, false, 1, root.kind, {}, {} });

                        break;

                    case Kind::surr:
                        for (auto& group : builtin::getSurrSounds())
                        {
                            const bool isOpen = openGroups.contains (group.name) || text.isNotEmpty();

                            // While searching, only the hits are listed, and a whole group if that is what was searched for.
                            if (text.isEmpty())
                                rows.push_back ({ group.name, {}, {}, true, isOpen, false, 1, root.kind, {}, {} });

                            if (isOpen)
                                for (auto& s : group.sounds)
                                    if (matches (s.second) || matches (group.name))
                                        rows.push_back ({ s.second, s.first, {}, false, false, false, text.isEmpty() ? 2 : 1, root.kind, {}, {} });
                        }

                        break;

                    case Kind::effects:
                        for (auto& e : effects::getAll())
                            if (matches (theme::utf8 (e.name)))
                                rows.push_back ({ theme::utf8 (e.name), {}, {}, false, false, false, 1, root.kind, e.type, {} });

                        break;

                    case Kind::instruments:
                    case Kind::pluginEffects:
                    {
                        const auto& library = session.getPluginLibrary();
                        const auto plugins = root.kind == Kind::instruments ? library.getInstruments() : library.getEffects();

                        for (auto& d : plugins)
                            if (matches (d.name) || matches (d.manufacturerName))
                                rows.push_back ({ d.name, {}, {}, false, false, false, 1, root.kind, {}, d });

                        // Nothing is looked for before the user asks.
                        if (plugins.empty() && text.isEmpty())
                            rows.push_back ({ library.isSearching() ? theme::utf8 ("Søker …") : theme::utf8 ("Søk etter plugins …"), {}, {}, false, false, false, 1, root.kind, {}, {} });

                        break;
                    }

                    case Kind::folder:
                        addContents (root.folder, 1, text);
                        break;
                }

                // Headings without a hit only get in the way.
                if (text.isNotEmpty() && rows.size() == header + 1)
                    rows.pop_back();
            }

            list.updateContent();
            list.repaint();
        }

        void addContents (const juce::File& folder, int depth, const juce::String& text)
        {
            // Limits, so that a whole drive cannot stop the app while it is read.
            constexpr int maxRows = 5000, maxDepth = 12, maxFolders = 1500;

            if (depth > maxDepth || ++foldersRead > maxFolders)
                return;

            const auto [entry, isNew] = contents.try_emplace (folder.getFullPathName());
            auto& [folders, files] = entry->second;

            if (isNew)
            {
                folders = folder.findChildFiles (juce::File::findDirectories | juce::File::ignoreHiddenFiles, false, "*", juce::File::FollowSymlinks::no);
                files = folder.findChildFiles (juce::File::findFiles | juce::File::ignoreHiddenFiles, false, extensions, juce::File::FollowSymlinks::no);
                folders.sort();
                files.sort();
            }

            for (auto& f : folders)
            {
                if ((int) rows.size() >= maxRows)
                    return;

                const bool open = openFolders.contains (f.getFullPathName()) || text.isNotEmpty();

                // While searching, only the hits are listed.
                if (text.isEmpty())
                    rows.push_back ({ f.getFileName(), {}, f, true, open, false, depth, Kind::folder, {}, {} });

                if (open)
                    addContents (f, depth + 1, text);
            }

            for (auto& f : files)
                if ((int) rows.size() < maxRows && (text.isEmpty() || f.getFileName().containsIgnoreCase (text)))
                    rows.push_back ({ f.getFileNameWithoutExtension(), f.getFullPathName().toStdString(), {}, false, false, false, text.isEmpty() ? depth : 1, Kind::folder, {}, {} });
        }

        juce::String getNameForRow (int i) override     { return i >= 0 && i < (int) rows.size() ? rows[(size_t) i].name : juce::String(); }
        int getNumRows() override       { return (int) rows.size(); }

        void paintListBoxItem (int index, juce::Graphics& g, int w, int h, bool selected) override
        {
            if (index >= (int) rows.size())
                return;

            const auto& row = rows[(size_t) index];

            if (selected && ! row.isFolder)
            {
                g.setColour (juce::Colour (0xff232427));
                g.fillRect (0, 0, w, h);
                g.setColour (theme::accent());
                g.fillRect (0, 0, 2, h);
            }

            const auto x = 6 + row.depth * 14;

            if (row.isFolder)
                theme::drawIcon (g, row.isOpen ? theme::Icon::down : theme::Icon::right, { (float) x, (float) h / 2.0f - 8.0f, 16.0f, 16.0f }, theme::textDim);

            g.setColour (row.isRoot ? theme::textDim : selected ? juce::Colours::white : theme::text);
            g.setFont (theme::font (row.isRoot ? 12.0f : 13.0f, row.isRoot));
            g.drawText (row.name, x + 20, 0, w - x - 26, h, juce::Justification::centredLeft);
        }

        void listBoxItemClicked (int index, const juce::MouseEvent& e) override
        {
            const auto row = rows[(size_t) index];

            if (e.mods.isPopupMenu() && ! row.isFolder)
                return showItemMenu (row);

            if (e.mods.isPopupMenu() && row.isRoot && row.folder != juce::File())
            {
                juce::PopupMenu menu;
                menu.addItem ("Fjern mappen fra listen", [this, folder = row.folder]
                {
                    std::erase_if (roots, [&] (auto& r) { return r.folder == folder; });
                    storeFolders();
                    rebuild();
                });
                menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition().withDeletionCheck (*this));
                return;
            }

            if (row.isFolder)
            {
                if (row.isRoot)
                {
                    for (auto& r : roots)
                        if (r.folder == row.folder && r.kind == row.kind)
                            r.open = ! r.open;
                }
                else if (row.kind == Kind::surr)
                {
                    if (openGroups.contains (row.name))
                        openGroups.removeString (row.name);
                    else
                        openGroups.add (row.name);
                }
                else if (openFolders.contains (row.folder.getFullPathName()))
                    openFolders.removeString (row.folder.getFullPathName());
                else
                    openFolders.add (row.folder.getFullPathName());

                return rebuild();
            }

            if (isSearchRow (row))
                return searchPlugins();

            listen (row);
        }

        void listBoxItemDoubleClicked (int index, const juce::MouseEvent&) override
        {
            if (const auto row = rows[(size_t) index]; ! row.isFolder && ! isSearchRow (row))
                use (row, false);
        }

        juce::var getDragSourceDescription (const juce::SparseSet<int>& selected) override
        {
            const auto& row = rows[(size_t) selected[0]];

            if (row.plugin)
                return juce::String (row.kind == Kind::instruments ? "instrument:" : "effect:") + row.plugin->createIdentifierString();

            if (! row.effect.empty())
                return "own:" + juce::String (row.effect);

            return row.sound.empty() ? juce::var() : juce::var ("sound:" + juce::String::fromUTF8 (row.sound.c_str()) + "\n" + row.name);
        }

        static bool isSearchRow (const Row& row)        { return ! row.isFolder && row.sound.empty() && row.effect.empty() && ! row.plugin; }

        void listen (const Row& row)
        {
            const bool hadPreview = selectedName.isNotEmpty();
            selectedName = row.sound.empty() || (Session::isSynth (row.sound) && ! builtin::isSurr (row.sound)) ? juce::String() : row.name;

            if (selectedName.isNotEmpty())
            {
                session.preview (row.sound);
                thumbnail.setSource (new juce::FileInputSource (session.getSoundFile (row.sound)));
            }

            if (hadPreview != selectedName.isNotEmpty())
                resized();

            repaint();
        }

        /** Puts it where it belongs: a sound or an instrument on a new channel, or on the selected one, and an effect on the selected insert. */
        void use (const Row& row, bool replace)
        {
            if (row.plugin && row.kind == Kind::instruments)
            {
                if (replace)
                    actions::replaceSound (session, session.getChannel(), *row.plugin);
                else
                    actions::addChannel (session, *row.plugin);

                if (const auto& instrument = session.getSong().channels[(size_t) session.getChannel()].instrument)
                    windows.show (instrument->id);
            }
            else if (row.plugin || ! row.effect.empty())
            {
                windows.show (row.plugin ? actions::addEffect (session, session.getInsert(), *row.plugin) : actions::addEffect (session, session.getInsert(), row.effect.c_str()));
            }
            else if (! row.sound.empty())
            {
                if (replace)
                    actions::replaceSound (session, session.getChannel(), row.sound, row.name);
                else
                    actions::addChannel (session, row.sound, row.name);
            }
        }

        void showItemMenu (const Row& row)
        {
            juce::PopupMenu menu;

            if (! row.sound.empty())
            {
                menu.addItem ("Legg til som ny kanal", [this, row] { use (row, false); });
                menu.addItem ("Bruk i valgt kanal", [this, row] { use (row, true); });
            }
            else if (row.kind == Kind::instruments && row.plugin)
            {
                menu.addItem ("Legg til som ny kanal", [this, row] { use (row, false); });
                menu.addItem ("Bruk i valgt kanal", [this, row] { use (row, true); });
            }
            else if (! isSearchRow (row))
            {
                menu.addItem ("Legg til i valgt mixer-spor", [this, row] { use (row, false); });
            }

            if (menu.getNumItems() > 0)
                menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition().withDeletionCheck (*this));
        }

        void changeListenerCallback (juce::ChangeBroadcaster* source) override
        {
            if (source == &thumbnail)
                repaint();
            else
                rebuild();
        }

        void chooseFolder()
        {
            chooser = std::make_unique<juce::FileChooser> ("Velg en mappe med lyder");
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                                  [safe = juce::Component::SafePointer<BrowserPanel> (this)] (const juce::FileChooser& c)
            {
                if (safe == nullptr || ! c.getResult().isDirectory())
                    return;

                for (auto& r : safe->roots)
                    if (r.folder == c.getResult())
                        return;

                safe->roots.push_back ({ c.getResult().getFileName(), c.getResult(), true, Kind::folder });
                safe->storeFolders();
                safe->rebuild();
            });
        }

        void storeFolders()
        {
            juce::StringArray paths;

            for (auto& r : roots)
                if (r.folder != juce::File())
                    paths.add (r.folder.getFullPathName());

            settings.setValue (foldersKey, paths.joinIntoString ("\n"));
        }

        struct Toolbar : public juce::Component
        {
            explicit Toolbar (KeyButton& b) : button (b)        { setInterceptsMouseClicks (false, true); }
            void resized() override     { button.setBounds (getLocalBounds().removeFromRight (30).withSizeKeepingCentre (28, 28)); }
            KeyButton& button;
        };

        Session& session;
        PluginWindows& windows;
        juce::PropertiesFile& settings;
        std::function<void()> searchPlugins;
        juce::TextEditor search;
        /** What is dragged looks like a small key with the name. */
        struct List : juce::ListBox
        {
            /** Shortcuts of the panel, which the list would use for something else. */
            bool keyPressed (const juce::KeyPress& k) override
            {
                return ! k.getModifiers().isAnyModifierKeyDown() && k.getKeyCode() != juce::KeyPress::returnKey && juce::ListBox::keyPressed (k);
            }

            juce::ScaledImage createSnapshotOfRows (const juce::SparseSet<int>& selected, int& x, int& y) override
            {
                const auto name = selected.isEmpty() ? juce::String() : getListBoxModel()->getNameForRow (selected[0]);
                const auto font = theme::font (13.0f, true);
                const int w = juce::jmin (260, theme::textWidth (font, name) + 28), h = 28;
                juce::Image image (juce::Image::ARGB, w * 2, h * 2, true);
                juce::Graphics g (image);
                g.addTransform (juce::AffineTransform::scale (2.0f));
                theme::drawKey (g, juce::Rectangle<int> (w, h).toFloat(), 4.0f, theme::KeyLook::hover);
                g.setColour (theme::text);
                g.setFont (font);
                g.drawText (name, juce::Rectangle<int> (w, h), juce::Justification::centred);

                // Below and to the right of the mouse, so that it does not hide where it lands.
                const auto mouse = getMouseXYRelative();
                x = mouse.x + 12;
                y = mouse.y + 8;
                return { image, 2.0 };
            }
        };

        List list;
        KeyButton addFolder { theme::Icon::plus, "Legg til en mappe med lyder" };
        Toolbar toolbar { addFolder };
        std::vector<Root> roots;
        std::vector<Row> rows;
        juce::StringArray openGroups;
        juce::StringArray openFolders;
        std::map<juce::String, std::pair<juce::Array<juce::File>, juce::Array<juce::File>>> contents;      ///< folders and files, by path
        int foldersRead = 0;
        juce::String lastSearch;
        juce::String selectedName;
        std::unique_ptr<juce::FileChooser> chooser;
        juce::AudioFormatManager formats;
        juce::AudioThumbnailCache cache { 32 };
        juce::AudioThumbnail thumbnail { 64, formats, cache };
    };
}

std::unique_ptr<Panel> createBrowserPanel (Session& s, PluginWindows& w, juce::PropertiesFile& f, std::function<void()> searchPlugins)
{
    return std::make_unique<BrowserPanel> (s, w, f, std::move (searchPlugins));
}
}
