// SPDX-License-Identifier: AGPL-3.0-only
#include "Actions.h"
#include "BuiltIn.h"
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

    /** The sounds of SURR are not files, but settings of a plugin. */
    void setSound (Session& session, song::Song& s, int channel, const std::string& sound)
    {
        auto& c = s.channels[(size_t) channel];
        song::setStepPitch (s, channel, builtin::getStepPitch (sound));
        c.instrument.reset();
        c.sound = sound;

        if (builtin::isSurr (sound))
        {
            c.sound.clear();
            c.instrument = builtin::createSurr (sound);
            c.instrument->id = session.makePluginId();
        }
    }

    /** "Kick" and "Kick 2" are the names of a sound, but "Min kick" was chosen by the user. */
    bool isNamedAfterSound (const Session& session, const song::Channel& c)
    {
        const auto name = juce::String::fromUTF8 (c.name.c_str());
        juce::String sound;

        // "Kick 2" is a copy of "Kick".
        const auto isNameOf = [&] (const juce::String& s)
        {
            return name == juce::String::fromUTF8 (toName (s).c_str()) || (name.startsWith (s + " ") && name.substring (s.length() + 1).containsOnly ("0123456789"));
        };

        for (auto* list : { &Session::getBuiltInSounds(), &Session::getSynths() })
            for (auto& [id, name] : *list)
                if (id == c.sound)
                    sound = name;

        if (c.instrument && c.instrument->type == "surr")
        {
            for (auto& group : builtin::getSurrSounds())
                for (auto& entry : group.sounds)
                    if (isNameOf (entry.second))
                        return true;

            return false;
        }

        if (c.instrument)
            sound = juce::String::fromUTF8 (c.instrument->name.c_str());
        else if (sound.isEmpty())
            sound = session.getSoundFile (c.sound).getFileNameWithoutExtension();

        return isNameOf (sound);
    }
}

//==============================================================================
void addChannel (Session& session, const std::string& sound, const juce::String& name)
{
    session.change ([&] (song::Song& s)
    {
        const auto i = song::addChannel (s, toName (name), sound, Session::isSynth (sound) ? getInsertForInstrument (s, toName (name)) : session.getInsertForNewChannel());
        setSound (session, s, i, sound);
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
        setSound (session, s, channel, sound);
    });
}

void replaceSound (Session& session, int channel, const juce::PluginDescription& d)
{
    session.change ([&] (song::Song& s)
    {
        auto& c = s.channels[(size_t) channel];
        c.name = isNamedAfterSound (session, c) ? toName (d.name) : c.name;
        c.instrument = createPlugin (session, d);
        song::setStepPitch (s, channel, 60);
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
    session.change ([&] (song::Song& s) { song::fillSteps (s.patterns[(size_t) session.getPattern()], session.getChannel(), every, s.channels[(size_t) session.getChannel()].stepPitch); });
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
    juce::PopupMenu surr;

    for (auto& group : builtin::getSurrSounds())
    {
        juce::PopupMenu sub;

        for (auto& [id, name] : group.sounds)
            sub.addItem (name, [chooseSound, id = id, name = name] { chooseSound (id, name); });

        surr.addSubMenu (group.name, sub);
    }

    menu.addSubMenu ("SURR", surr);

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

int addAudio (song::Song& s, const std::string& sound, const juce::String& name, double seconds, const juce::String& insertName, double bpm)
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

    s.audio.push_back ({ toName (name), sound, seconds, (int) i, 0.0, 0.0, (int) s.audio.size() + 2, bpm });
    return (int) s.audio.size() - 1;
}

int addAudio (Session& session, const std::string& sound, const juce::String& name, double beat, int track, const juce::String& insertName)
{
    const auto seconds = session.getSeconds (sound);

    if (seconds < 0.001 || Session::isSynth (sound))
        return 0;

    int id = 0;
    const auto bpm = session.findTempo (sound, name);
    session.change ([&] (song::Song& s)
    {
        while (track >= (int) s.tracks.size() && s.tracks.size() < song::maxTracks)
            song::insertTrack (s, (int) s.tracks.size());

        const auto item = addAudio (s, sound, name, seconds, insertName, bpm);
        id = song::getFreeId (s.playlist);
        s.playlist.push_back ({ id, item, juce::jlimit (0.0, song::maxSongBeats, beat), juce::jlimit (0, (int) s.tracks.size() - 1, track), false, song::Placement::Kind::audio });
    });

    // The song may have been full.
    const auto& clips = session.getSong().playlist;
    return std::any_of (clips.begin(), clips.end(), [id] (auto& p) { return p.id == id; }) ? id : 0;
}

juce::String describeTempo (double bpm)
{
    const auto rounded = std::round (bpm * 10.0) / 10.0;
    return juce::String (rounded, rounded == std::round (rounded) ? 0 : 1).replaceCharacter ('.', ',');
}

void addTempoItems (juce::PopupMenu& menu, Session& session, int id, juce::Component* owner)
{
    const auto& s = session.getSong();
    const auto it = std::find_if (s.playlist.begin(), s.playlist.end(), [id] (auto& p) { return p.id == id; });

    if (it == s.playlist.end() || it->kind != song::Placement::Kind::audio)
        return;

    const auto item = it->item;
    const auto audio = s.audio[(size_t) item];
    const auto length = song::getLength (s, *it), seconds = song::fromBeats (s, *it, length);
    const auto change = [&session, item, sound = audio.sound] (std::function<void (song::Song&)> f)
    {
        return [&session, item, sound, f]
        {
            // The menu can have been open for a while.
            session.change ([&] (song::Song& now)
            {
                if (item < (int) now.audio.size() && now.audio[(size_t) item].sound == sound)
                    f (now);
            });
        };
    };
    const auto setTempo = [change, item] (double bpm) { return change ([item, bpm] (song::Song& now) { song::setAudioTempo (now, item, bpm); }); };
    const auto isPossible = [] (double bpm) { return bpm >= song::minBpm && bpm <= song::maxBpm; };
    const bool follows = audio.bpm > 0.0;
    const auto found = follows ? 0.0 : session.findTempo (audio.sound, juce::String::fromUTF8 (audio.name.c_str()));
    const auto now = song::getBpm (s, audio), suggested = found > 0.0 ? found : now;

    menu.addItem (theme::utf8 ("Følg tempoet i låten"), true, follows, setTempo (follows ? 0.0 : suggested));
    menu.addItem (theme::utf8 ("Behold tonehøyden"), follows, audio.keepsPitch, change ([item] (song::Song& n) { auto& a = n.audio[(size_t) item]; a.keepsPitch = ! a.keepsPitch; }));
    menu.addSeparator();
    menu.addItem (follows ? "Tempo i lydfilen: " + describeTempo (audio.bpm) + theme::utf8 (" …") : theme::utf8 ("Tempo i lydfilen …"),
                  [setTempo, suggested, safe = juce::Component::SafePointer (owner)]
    {
        if (safe != nullptr)
            askForName (safe, "Tempo i lydfilen (BPM)", describeTempo (suggested), [setTempo, suggested] (juce::String text)
            {
                // What is shown is rounded. If nobody changed it, the exact tempo still counts.
                if (const auto bpm = text == describeTempo (suggested) ? suggested : parseTempo (text); bpm > 0.0)
                    setTempo (bpm)();
            });
    });

    juce::PopupMenu bars;

    for (int n : { 1, 2, 4, 8, 16, 32 })
        bars.addItem (n == 1 ? "1 takt" : juce::String (n) + " takter", isPossible (n * song::beatsPerBar * 60.0 / seconds), follows && std::abs (length - n * song::beatsPerBar) < 1.0e-6,
                      change ([id, n] (song::Song& s2) { song::stretchClip (s2, id, n * song::beatsPerBar); }));

    menu.addSubMenu (theme::utf8 ("Strekk så klippet varer"), bars);
    menu.addItem (theme::utf8 ("Dobbelt så langt"), isPossible (now * 2.0), false, setTempo (now * 2.0));
    menu.addItem (theme::utf8 ("Halvparten så langt"), isPossible (now / 2.0), false, setTempo (now / 2.0));
}

double parseTempo (const juce::String& text)
{
    const auto number = text.replaceCharacter (',', '.').fromFirstOccurrenceOf (text.retainCharacters ("0123456789").substring (0, 1), true, false);
    const auto bpm = number.getDoubleValue();
    return bpm >= song::minBpm && bpm <= song::maxBpm ? bpm : 0.0;
}

//==============================================================================
juce::String describe (Session& session, const song::Target& t)
{
    using Kind = song::Target::Kind;
    const auto& s = session.getSong();
    const auto text = [] (const std::string& name) { return juce::String::fromUTF8 (name.c_str()); };

    if (! song::exists (s, t))
        return {};

    switch (t.kind)
    {
        case Kind::masterVolume:        return "Master - Volum";
        case Kind::insertVolume:        return text (s.inserts[(size_t) t.index].name) + " - Volum";
        case Kind::insertPan:           return text (s.inserts[(size_t) t.index].name) + " - Pan";
        case Kind::channelVolume:       return text (s.channels[(size_t) t.index].name) + " - Volum";
        case Kind::channelPan:          return text (s.channels[(size_t) t.index].name) + " - Pan";
        case Kind::plugin:              break;
    }

    const auto& p = *song::findPlugin (s, t.index);

    if (const auto* effect = effects::find (p.type))
    {
        const auto* control = effects::findControl (p, t.parameter);
        return theme::utf8 (effect->name) + " - " + (control != nullptr ? theme::utf8 (control->name) : juce::String());
    }

    const auto knob = session.getKnob (t);
    return text (p.name) + (knob.parameter != nullptr ? " - " + knob.parameter->getParameterName() : juce::String());
}

juce::String describeValue (Session& session, const song::Target& t, double value)
{
    using Kind = song::Target::Kind;

    if (t.kind == Kind::masterVolume || t.kind == Kind::insertVolume || t.kind == Kind::channelVolume)
        return theme::describeDb (song::fromFader (value)) + " dB";

    if (t.kind == Kind::insertPan || t.kind == Kind::channelPan)
        return describePan (value * 2.0 - 1.0);

    const auto* p = song::findPlugin (session.getSong(), t.index);

    if (const auto* control = p != nullptr ? effects::findControl (*p, t.parameter) : nullptr)
        return effects::describe (*control, effects::getRange (*control).convertFrom0to1 (value));

    // A VST3 knows itself what its values are called.
    if (const auto knob = session.getKnob (t); knob.parameter != nullptr)
        if (const auto text = (knob.parameter->valueToString (knob.getValue (value)) + " " + knob.parameter->getLabel()).trim(); text.isNotEmpty())
            return text;

    return juce::String (juce::roundToInt (value * 100.0)) + " %";
}

int addAutomation (Session& session, const song::Target& target)
{
    auto value = 0.0;

    if (target.kind != song::Target::Kind::plugin)
    {
        value = song::getStaticValue (session.getSong(), target);
    }
    else if (const auto knob = session.getKnob (target); knob.parameter != nullptr)
    {
        value = knob.normal;
    }
    else
    {
        return 0;
    }

    const auto name = toName (describe (session, target));
    int id = 0;
    session.change ([&] (song::Song& s)
    {
        const bool hasLoop = s.loopEnd > s.loopStart;
        const auto start = hasLoop ? s.loopStart : 0.0;
        const auto whole = std::ceil (song::getLength (s) / song::beatsPerBar) * song::beatsPerBar;
        const auto length = hasLoop ? s.loopEnd - s.loopStart : whole > 0.0 ? whole : 4.0 * song::beatsPerBar;
        s.automation.push_back ({ name, target, { { 0.0, value }, { length, value } }, (int) s.automation.size() + 4 });
        id = song::getFreeId (s.playlist);
        s.playlist.push_back ({ id, (int) s.automation.size() - 1, start, song::makeFreeTrack (s), false, song::Placement::Kind::automation, 0.0, length });
    });
    return id;
}

void addAutomationItems (juce::PopupMenu& menu, Session& session, const song::Target& target)
{
    const auto& s = session.getSong();

    for (auto& p : s.playlist)
        if (p.kind == song::Placement::Kind::automation && s.automation[(size_t) p.item].target == target)
        {
            menu.addItem ("Rediger automation", [&session, id = p.id] { session.editCurve (id); });
            break;
        }

    menu.addItem ("Lag automation-klipp", [&session, target]
    {
        if (const auto id = addAutomation (session, target); id != 0)
            session.editCurve (id);
    });
}

void addAutomationMenu (juce::PopupMenu& menu, Session& session, int id)
{
    const auto* p = song::findPlugin (session.getSong(), id);
    auto* plugin = session.getPlugin (id);

    if (p == nullptr || ! p->keepsState() || plugin == nullptr)
        return;

    const auto parameters = effects::getParameters (*plugin);
    const auto touched = session.lastTouched.load();
    const auto makeItem = [&session, id] (const std::string& parameter)
    {
        return [&session, id, parameter]
        {
            if (const auto clip = addAutomation (session, { song::Target::Kind::plugin, id, parameter }); clip != 0)
                session.editCurve (clip);
        };
    };

    if ((touched >> 32) == id)
        for (auto& parameter : parameters)
            if (parameter.index == (int) (touched & 0xffffffff))
                menu.addItem ("Automatiser " + parameter.name + theme::utf8 (" (sist endret)"), makeItem (parameter.id));

    // Some have thousands.
    constexpr int perMenu = 30;
    juce::PopupMenu all;

    for (int first = 0; first < (int) parameters.size(); first += perMenu)
    {
        juce::PopupMenu part;
        const auto last = juce::jmin ((int) parameters.size(), first + perMenu) - 1;

        for (int i = first; i <= last; ++i)
            ((int) parameters.size() <= perMenu ? all : part).addItem (parameters[(size_t) i].name, makeItem (parameters[(size_t) i].id));

        if ((int) parameters.size() > perMenu)
            all.addSubMenu (parameters[(size_t) first].name + " ... " + parameters[(size_t) last].name, part);
    }

    menu.addSubMenu ("Automatiser", all, ! parameters.empty());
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

void renameAutomation (Session& session, int automation, juce::Component* owner)
{
    askForName (owner, theme::utf8 ("Navn på automation"), juce::String::fromUTF8 (session.getSong().automation[(size_t) automation].name.c_str()), [&session, automation] (juce::String name)
    {
        session.change ([&] (song::Song& s)
        {
            if (automation < (int) s.automation.size())
                s.automation[(size_t) automation].name = toName (name);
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

namespace ui
{
double toKnobValue (const Session& session, const song::Target& t, double value)
{
    using Kind = song::Target::Kind;

    if (t.kind == Kind::insertPan || t.kind == Kind::channelPan)
        return value * 2.0 - 1.0;

    if (t.kind != Kind::plugin)
        return song::fromFader (value);

    const auto* p = song::findPlugin (session.getSong(), t.index);
    const auto* control = p != nullptr ? effects::findControl (*p, t.parameter) : nullptr;
    return control != nullptr ? effects::getRange (*control).convertFrom0to1 (value) : value;
}

void showKnobMenu (Knob& knob, Session& session)
{
    juce::PopupMenu menu;
    const juce::Component::SafePointer<Knob> safe (&knob);

    if (knob.target)
    {
        actions::addAutomationItems (menu, session, *knob.target);
        menu.addSeparator();
    }

    menu.addItem (theme::utf8 ("Skriv inn verdi …"), [safe]
    {
        if (safe == nullptr)
            return;

        const auto value = safe->toTyped != nullptr ? safe->toTyped (safe->getValue()) : safe->getValue();
        const auto old = juce::String (value, 2).replaceCharacter ('.', ',');
        actions::askForName (safe, safe->getTitle(), old, [safe] (juce::String text)
        {
            if (safe == nullptr || ! text.containsAnyOf ("0123456789"))
                return;

            // "1,2 kHz" is shown, so it can be typed too.
            const auto typed = text.replaceCharacter (',', '.').replace (theme::utf8 ("−"), "-").getDoubleValue() * (text.containsIgnoreCase ("k") ? 1000.0 : 1.0);
            safe->setValue (safe->fromTyped != nullptr ? safe->fromTyped (typed) : typed, juce::sendNotificationSync);
        });
    });
    menu.addItem ("Tilbake til normal", [safe] { if (safe != nullptr) safe->setValue (safe->getDoubleClickReturnValue(), juce::sendNotificationSync); });
    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition().withDeletionCheck (knob));
}
}
