// SPDX-License-Identifier: AGPL-3.0-only
#include "Actions.h"
#include "Effects.h"
#include "song/SongEdits.h"
#include "song/SongFile.h"

namespace ui::actions
{
namespace
{
    std::string toName (const juce::String& s)      { return s.trim().substring (0, 80).toStdString(); }

    song::Plugin createPlugin (Session& session, const juce::PluginDescription& d)
    {
        auto p = PluginLibrary::describe (d);
        p.id = session.makePluginId();
        return p;
    }

    /** A melody gets a mixer track of its own, so that it does not share effects with the drums. */
    int getInsertForInstrument (song::Song& s, const std::string& name)
    {
        for (int i = 0; i < (int) s.inserts.size(); ++i)
            if (s.inserts[(size_t) i].name == name && std::none_of (s.channels.begin(), s.channels.end(), [i] (auto& c) { return c.insert == i; }))
                return i;

        if (s.inserts.size() >= song::maxInserts)
            return 0;

        s.inserts.push_back ({ name });
        return (int) s.inserts.size() - 1;
    }

    /** "Kick" and "Kick 2" are the names of a sound, but "Min kick" was chosen by the user. */
    bool isNamedAfterSound (const Session& session, const song::Channel& c)
    {
        juce::String sound;

        for (auto* list : { &Session::getBuiltInSounds(), &Session::getSynths() })
            for (auto& [id, name] : *list)
                if (id == c.sound)
                    sound = name;

        if (c.instrument)
            sound = juce::String::fromUTF8 (c.instrument->name.c_str());
        else if (sound.isEmpty())
            sound = session.getSoundFile (c.sound).getFileNameWithoutExtension();

        const auto name = juce::String::fromUTF8 (c.name.c_str());
        return name == juce::String::fromUTF8 (toName (sound).c_str()) || (name.startsWith (sound + " ") && name.substring (sound.length() + 1).containsOnly ("0123456789"));
    }
}

//==============================================================================
void addChannel (Session& session, const std::string& sound, const juce::String& name)
{
    session.change ([&] (song::Song& s)
    {
        song::addChannel (s, toName (name), sound, Session::isSynth (sound) ? getInsertForInstrument (s, toName (name)) : session.getInsertForNewChannel());
    });
    session.selectChannel ((int) session.getSong().channels.size() - 1);
}

void addChannel (Session& session, const juce::PluginDescription& d)
{
    session.change ([&] (song::Song& s)
    {
        const auto i = song::addChannel (s, toName (d.name), {}, getInsertForInstrument (s, toName (d.name)));
        s.channels[(size_t) i].instrument = createPlugin (session, d);
    });
    session.selectChannel ((int) session.getSong().channels.size() - 1);
}

void replaceSound (Session& session, int channel, const std::string& sound, const juce::String& name)
{
    session.change ([&] (song::Song& s)
    {
        auto& c = s.channels[(size_t) channel];
        c.name = isNamedAfterSound (session, c) ? toName (name) : c.name;
        c.sound = sound;
        c.instrument.reset();
    });
}

void replaceSound (Session& session, int channel, const juce::PluginDescription& d)
{
    session.change ([&] (song::Song& s)
    {
        auto& c = s.channels[(size_t) channel];
        c.name = isNamedAfterSound (session, c) ? toName (d.name) : c.name;
        c.instrument = createPlugin (session, d);
    });
}

void cloneChannel (Session& session)
{
    // The copy of a plugin starts with the settings it has now.
    session.updatePluginStates();
    session.change ([&] (song::Song& s) { song::cloneChannel (s, session.getChannel(), session.makePluginId()); });
    session.selectChannel (session.getChannel() + 1);
}

void removeChannel (Session& session)
{
    session.change ([&] (song::Song& s) { song::removeChannel (s, session.getChannel()); });
}

void moveChannel (Session& session, int from, int to)
{
    to = juce::jlimit (0, (int) session.getSong().channels.size() - 1, to);
    session.change ([=] (song::Song& s) { song::moveChannel (s, from, to); });
    session.selectChannel (to);
}

void fillSteps (Session& session, int every)
{
    session.change ([&] (song::Song& s) { song::fillSteps (s.patterns[(size_t) session.getPattern()], session.getChannel(), every); });
}

//==============================================================================
void goToEmptyPattern (Session& session, Pattern which)
{
    int found = 0;
    session.change ([&] (song::Song& s) { found = song::findEmptyPattern (s, which == Pattern::firstEmpty ? -1 : session.getPattern()); });
    session.selectPattern (found);
}

void clonePattern (Session& session)
{
    session.change ([&] (song::Song& s) { song::clonePattern (s, session.getPattern()); });
    session.selectPattern (session.getPattern() + 1);
}

void removePattern (Session& session)
{
    session.change ([&] (song::Song& s) { song::removePattern (s, session.getPattern()); });
}

//==============================================================================
int addEffect (Session& session, int insert, const char* type)
{
    song::Plugin p;
    p.id = session.makePluginId();
    p.type = type;
    session.change ([&] (song::Song& s) { song::getEffects (s, insert).push_back (p); });
    return p.id;
}

int addEffect (Session& session, int insert, const juce::PluginDescription& d)
{
    const auto p = createPlugin (session, d);
    session.change ([&] (song::Song& s) { song::getEffects (s, insert).push_back (p); });
    return p.id;
}

void removeEffect (Session& session, int id)
{
    session.change ([id] (song::Song& s)
    {
        for (int i = 0; i <= (int) s.inserts.size(); ++i)
            std::erase_if (song::getEffects (s, i), [id] (auto& p) { return p.id == id; });
    });
}

void moveEffect (Session& session, int id, int steps)
{
    session.change ([=] (song::Song& s)
    {
        for (int i = 0; i <= (int) s.inserts.size(); ++i)
        {
            auto& list = song::getEffects (s, i);

            for (int k = 0; k < (int) list.size(); ++k)
                if (list[(size_t) k].id == id)
                {
                    const auto to = juce::jlimit (0, (int) list.size() - 1, k + steps);
                    auto moved = list[(size_t) k];
                    list.erase (list.begin() + k);
                    list.insert (list.begin() + to, std::move (moved));
                    return;
                }
        }
    });
}

void addInsert (Session& session)
{
    session.change ([] (song::Song& s) { s.inserts.push_back ({ "Spor " + std::to_string (s.inserts.size() + 1) }); });
    session.selectInsert ((int) session.getSong().inserts.size() - 1);
}

void removeInsert (Session& session)
{
    session.change ([&] (song::Song& s) { song::removeInsert (s, session.getInsert()); });
}

//==============================================================================
void addPlugins (juce::PopupMenu& menu, const juce::String& title, const std::vector<juce::PluginDescription>& plugins, ChoosePlugin choose, std::function<void()> search)
{
    juce::PopupMenu sub;

    if (plugins.size() <= 24)
    {
        for (auto& d : plugins)
            sub.addItem (d.name, [choose, d] { choose (d); });
    }
    else
    {
        std::map<juce::String, juce::PopupMenu> byMaker;

        for (auto& d : plugins)
            byMaker[d.manufacturerName.isEmpty() ? juce::String ("Andre") : d.manufacturerName].addItem (d.name, [choose, d] { choose (d); });

        for (auto& [maker, items] : byMaker)
            sub.addSubMenu (maker, items);
    }

    if (plugins.empty())
        sub.addItem (juce::PopupMenu::Item ("Ingen funnet").setEnabled (false));

    sub.addSeparator();
    sub.addItem (theme::utf8 ("Søk etter VST3-plugins …"), std::move (search));
    menu.addSubMenu (title, sub);
}

juce::PopupMenu createSoundMenu (Session& session, ChooseSound chooseSound, ChoosePlugin choosePlugin, std::function<void()> search)
{
    juce::PopupMenu menu, sounds;

    for (auto& [id, name] : Session::getBuiltInSounds())
        sounds.addItem (name, [chooseSound, id = id, name = name] { chooseSound (id, name); });

    menu.addSubMenu ("Trommer", sounds);

    for (auto& [id, name] : Session::getSynths())
        menu.addItem (name, [chooseSound, id = id, name = name] { chooseSound (id, name); });

    menu.addSeparator();
    addPlugins (menu, "VST3-instrumenter", session.getPluginLibrary().getInstruments(), std::move (choosePlugin), std::move (search));
    menu.addSeparator();
    menu.addItem (theme::utf8 ("Lydfil …"), [chooseSound]
    {
        auto chooser = std::make_shared<juce::FileChooser> ("Velg en lyd", juce::File(), "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [chooseSound, chooser] (const juce::FileChooser& c)
        {
            if (const auto f = c.getResult(); f.existsAsFile())
                chooseSound (f.getFullPathName().toStdString(), f.getFileNameWithoutExtension());
        });
    });
    return menu;
}

//==============================================================================
void askForName (juce::Component* owner, const juce::String& title, const juce::String& old, std::function<void (juce::String)> use)
{
    auto* window = new juce::AlertWindow (title, {}, juce::MessageBoxIconType::NoIcon, owner);
    window->addTextEditor ("name", old);
    window->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
    window->addButton ("Avbryt", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    window->enterModalState (true, juce::ModalCallbackFunction::create ([window, use = std::move (use)] (int result)
    {
        if (const auto name = window->getTextEditorContents ("name").trim(); result == 1 && name.isNotEmpty())
            use (name);
    }), true);

    if (auto* editor = window->getTextEditor ("name"))
    {
        editor->grabKeyboardFocus();
        editor->selectAll();
    }
}

void renamePattern (Session& session, juce::Component* owner)
{
    const auto pattern = session.getPattern();
    askForName (owner, theme::utf8 ("Navn på pattern"), juce::String::fromUTF8 (session.getSong().patterns[(size_t) pattern].name.c_str()), [&session, pattern] (juce::String name)
    {
        session.change ([&] (song::Song& s)
        {
            if (pattern < (int) s.patterns.size())
                s.patterns[(size_t) pattern].name = toName (name);
        });
    });
}

void renameInsert (Session& session, int insert, juce::Component* owner)
{
    if (insert >= (int) session.getSong().inserts.size())
        return;

    askForName (owner, theme::utf8 ("Navn på mixer-spor"), juce::String::fromUTF8 (session.getSong().inserts[(size_t) insert].name.c_str()), [&session, insert] (juce::String name)
    {
        session.change ([&] (song::Song& s)
        {
            if (insert < (int) s.inserts.size())
                s.inserts[(size_t) insert].name = toName (name);
        });
    });
}

int getFreeTrack (const song::Song& s)
{
    int track = 0;

    while (track + 1 < (int) s.tracks.size() && std::any_of (s.playlist.begin(), s.playlist.end(), [track] (auto& p) { return p.track == track; }))
        ++track;

    return track;
}

int addAudio (Session& session, const std::string& sound, const juce::String& name, double beat, int track, const juce::String& insertName)
{
    const auto seconds = session.getSeconds (sound);

    if (seconds < 0.001 || Session::isSynth (sound))
        return 0;

    int id = 0;
    session.change ([&] (song::Song& s)
    {
        const auto insert = toName (insertName);
        auto i = std::find_if (s.inserts.begin(), s.inserts.end(), [&] (auto& in) { return in.name == insert; }) - s.inserts.begin();

        if (i == (std::ptrdiff_t) s.inserts.size())
        {
            if (s.inserts.size() < song::maxInserts)
                s.inserts.push_back ({ insert });
            else
                i = 0;
        }

        s.audio.push_back ({ toName (name), sound, seconds, (int) i, 0.0, 0.0, (int) s.audio.size() + 2 });
        id = song::getFreeId (s.playlist);
        s.playlist.push_back ({ id, (int) s.audio.size() - 1, juce::jlimit (0.0, song::maxSongBeats, beat), juce::jlimit (0, (int) s.tracks.size() - 1, track), false, song::Placement::Kind::audio });
    });
    return id;
}

void renameAudio (Session& session, int audio, juce::Component* owner)
{
    askForName (owner, theme::utf8 ("Navn på lydklippet"), juce::String::fromUTF8 (session.getSong().audio[(size_t) audio].name.c_str()), [&session, audio] (juce::String name)
    {
        session.change ([&] (song::Song& s)
        {
            if (audio < (int) s.audio.size())
                s.audio[(size_t) audio].name = toName (name);
        });
    });
}

void renameTrack (Session& session, int track, juce::Component* owner)
{
    askForName (owner, theme::utf8 ("Navn på spor"), juce::String::fromUTF8 (session.getSong().tracks[(size_t) track].name.c_str()), [&session, track] (juce::String name)
    {
        session.change ([&] (song::Song& s)
        {
            if (track < (int) s.tracks.size())
                s.tracks[(size_t) track].name = toName (name);
        });
    });
}

void renameChannel (Session& session, int channel, juce::Component* owner)
{
    askForName (owner, theme::utf8 ("Navn på kanal"), juce::String::fromUTF8 (session.getSong().channels[(size_t) channel].name.c_str()), [&session, channel] (juce::String name)
    {
        session.change ([&] (song::Song& s)
        {
            if (channel < (int) s.channels.size())
                s.channels[(size_t) channel].name = toName (name);
        });
    });
}
}
