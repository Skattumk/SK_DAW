// SPDX-License-Identifier: AGPL-3.0-only
#include "ui/Panels.h"

namespace ui
{
namespace
{
    constexpr auto foldersKey = "soundFolders";
    constexpr auto extensions = "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3";

    /** Sounds: the built-in ones, and folders the user adds. One click plays a sound, two put it on the selected channel. */
    class BrowserPanel : public Panel,
                         private juce::ListBoxModel,
                         private juce::ChangeListener
    {
    public:
        BrowserPanel (Session& s, juce::PropertiesFile& f) : session (s), settings (f)
        {
            formats.registerBasicFormats();
            thumbnail.addChangeListener (this);

            search.setTextToShowWhenEmpty (theme::utf8 ("Søk i lyder"), theme::textDim);
            search.setColour (juce::TextEditor::backgroundColourId, juce::Colours::transparentBlack);
            search.setColour (juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
            search.setColour (juce::TextEditor::focusedOutlineColourId, juce::Colours::transparentBlack);
            search.setFont (theme::font (13.0f));
            search.setIndents (0, 8);
            search.onTextChange = [this] { rebuild(); };
            search.onEscapeKey = [this] { search.clear(); rebuild(); };
            addAndMakeVisible (search);

            list.setModel (this);
            list.setRowHeight (29);
            list.setColour (juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
            addAndMakeVisible (list);

            addFolder.onClick = [this] { chooseFolder(); };
            toolbar.addAndMakeVisible (addFolder);

            roots.push_back ({ theme::utf8 ("Innebygde lyder"), {}, true, 0 });

            for (auto& path : juce::StringArray::fromLines (settings.getValue (foldersKey)))
                if (juce::File::isAbsolutePath (path))
                    roots.push_back ({ juce::File (path).getFileName(), juce::File (path), false, 0 });

            rebuild();
        }

        ~BrowserPanel() override
        {
            thumbnail.removeChangeListener (this);
            list.setModel (nullptr);
        }

        juce::Component* getToolbar() override      { return &toolbar; }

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

            if (selectedName.isEmpty())
            {
                g.drawFittedText (theme::utf8 ("Klikk på en lyd for å høre den. Dobbeltklikk bruker den i kanalen du har valgt."),
                                  area, juce::Justification::topLeft, 4, 1.0f);
                return;
            }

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
        struct Root
        {
            juce::String name;
            juce::File folder;      ///< empty for the built-in sounds
            bool open = false;
            int depth = 0;
        };

        struct Row
        {
            juce::String name;
            std::string sound;      ///< empty for a folder
            juce::File folder;
            bool isFolder = false, isOpen = false, isRoot = false;
            int depth = 0;
        };

        juce::Rectangle<int> getWell() const            { return getLocalBounds().reduced (6, 0).withTrimmedBottom (6); }

        juce::Rectangle<int> getPreviewArea() const
        {
            // Small windows keep the list instead.
            const auto well = getWell();
            return well.getHeight() < 260 ? juce::Rectangle<int>() : well.withTop (well.getBottom() - 92);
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

            for (auto& root : roots)
            {
                const bool builtIn = root.folder == juce::File();
                const bool open = root.open || text.isNotEmpty();
                rows.push_back ({ root.name, {}, root.folder, true, open, true, 0 });

                if (! open)
                    continue;

                if (builtIn)
                {
                    for (auto& s : Session::getBuiltInSounds())
                        if (text.isEmpty() || s.second.containsIgnoreCase (text))
                            rows.push_back ({ s.second, s.first, {}, false, false, false, 1 });
                }
                else
                {
                    addContents (root.folder, 1, text);
                }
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
                    rows.push_back ({ f.getFileName(), {}, f, true, open, false, depth });

                if (open)
                    addContents (f, depth + 1, text);
            }

            for (auto& f : files)
                if ((int) rows.size() < maxRows && (text.isEmpty() || f.getFileName().containsIgnoreCase (text)))
                    rows.push_back ({ f.getFileNameWithoutExtension(), f.getFullPathName().toStdString(), {}, false, false, false, text.isEmpty() ? depth : 1 });
        }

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

            g.setColour (row.isRoot || selected ? theme::text : theme::textSoft);
            g.setFont (theme::font (13.0f, row.isRoot));
            g.drawText (row.name, x + 20, 0, w - x - 26, h, juce::Justification::centredLeft);
        }

        void listBoxItemClicked (int index, const juce::MouseEvent& e) override
        {
            const auto row = rows[(size_t) index];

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
                        if (r.folder == row.folder)
                            r.open = ! r.open;
                }
                else if (openFolders.contains (row.folder.getFullPathName()))
                    openFolders.removeString (row.folder.getFullPathName());
                else
                    openFolders.add (row.folder.getFullPathName());

                return rebuild();
            }

            selectedName = row.name;
            session.preview (row.sound);
            thumbnail.setSource (new juce::FileInputSource (session.getSoundFile (row.sound)));
            repaint();
        }

        void listBoxItemDoubleClicked (int index, const juce::MouseEvent&) override
        {
            const auto& row = rows[(size_t) index];

            if (row.isFolder)
                return;

            session.change ([&, channel = session.getChannel()] (song::Song& s)
            {
                s.channels[(size_t) channel].sound = row.sound;
                s.channels[(size_t) channel].name = row.name.toStdString();
            });
        }

        void changeListenerCallback (juce::ChangeBroadcaster*) override     { repaint(); }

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

                safe->roots.push_back ({ c.getResult().getFileName(), c.getResult(), true, 0 });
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
        juce::PropertiesFile& settings;
        juce::TextEditor search;
        juce::ListBox list;
        KeyButton addFolder { theme::Icon::plus, "Legg til en mappe med lyder" };
        Toolbar toolbar { addFolder };
        std::vector<Root> roots;
        std::vector<Row> rows;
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

std::unique_ptr<Panel> createBrowserPanel (Session& s, juce::PropertiesFile& f)     { return std::make_unique<BrowserPanel> (s, f); }
}
