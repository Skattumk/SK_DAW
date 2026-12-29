// SPDX-License-Identifier: AGPL-3.0-only
#include "SongCompiler.h"

#include <cmath>
#include <set>
#include <tuple>

SongCompiler::SongCompiler (te::Edit& e, InstrumentFactory f, PluginFactory p)
    : edit (e), createInstrument (std::move (f)), factory (std::move (p))
{
    for (auto* track : te::getAudioTracks (edit))
        edit.deleteTrack (track);
}

te::AudioTrack* SongCompiler::addTrack (const std::string& name)
{
    auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
    jassert (track != nullptr);     // see SongEngineBehaviour
    track->setName (name);
    return track.get();
}

void SongCompiler::apply (te::AudioTrack& track, Strip& current, const Strip& wanted)
{
    // Only differences are written, so an untouched fader stays at exactly unity gain.
    if (auto* volume = track.getVolumePlugin())
    {
        if (current.volumeDb != wanted.volumeDb)
            volume->setVolumeDb ((float) wanted.volumeDb);

        if (current.pan != wanted.pan)
            volume->setPan ((float) wanted.pan);
    }

    if (current.mute != wanted.mute)
        track.setMute (wanted.mute);

    current = wanted;
}

/** A VST3 is known by its id, and one of our own sounds by its name. */
static std::string describeInstrument (const song::Channel& c)
{
    return c.instrument ? "plugin " + std::to_string (c.instrument->id) : c.sound;
}

/** All of them before any new one is put in: a VST3 may be on its way from one channel to another. */
void SongCompiler::removeOldInstruments (const song::Song& s)
{
    for (size_t i = 0; i < instruments.size(); ++i)
    {
        if (instruments[i] == nullptr || (i < s.channels.size() && sounds[i] == describeInstrument (s.channels[i])))
            continue;

        instruments[i]->removeFromParent();
        instruments[i] = nullptr;
        sounds[i].clear();
    }
}

void SongCompiler::addInstrument (const song::Song& s, size_t channel)
{
    const auto& c = s.channels[channel];
    const auto wanted = c.instrument ? te::Plugin::Ptr (updatePlugin (*c.instrument)) : nullptr;

    if (instruments[channel] != nullptr)
        return;

    instruments[channel] = c.instrument ? wanted : createInstrument (edit, (int) channel);
    sounds[channel] = describeInstrument (c);

    if (instruments[channel] != nullptr)
        channelTracks[channel]->pluginList.insertPlugin (instruments[channel], factory.createInput != nullptr ? 1 : 0, nullptr);
}

te::Plugin* SongCompiler::getPlugin (int id) const
{
    const auto it = plugins.find (id);
    return it != plugins.end() ? it->second.plugin.get() : nullptr;
}

void SongCompiler::retryMissingPlugins()
{
    std::erase_if (plugins, [] (auto& entry) { return entry.second.plugin == nullptr; });
}

te::Plugin* SongCompiler::updatePlugin (const song::Plugin& wanted)
{
    auto [it, isNew] = plugins.try_emplace (wanted.id);
    auto& running = it->second;

    if (isNew)
    {
        running.plugin = factory.create != nullptr ? factory.create (edit, wanted) : nullptr;
        running.settings.on = true;
    }

    if (auto* plugin = running.plugin.get())
    {
        if (running.settings.on != wanted.on)
            plugin->setEnabled (wanted.on);

        if (! wanted.isVst3() && factory.apply != nullptr && (isNew || running.settings.settings != wanted.settings))
            factory.apply (*plugin, wanted);
    }

    running.settings.on = wanted.on;
    running.settings.settings = wanted.settings;
    return running.plugin.get();
}

void SongCompiler::syncChain (te::PluginList& list, const std::vector<song::Plugin>& effects)
{
    int index = 0;

    for (auto& effect : effects)
    {
        auto* plugin = updatePlugin (effect);

        if (plugin == nullptr)
            continue;

        // Moving a plugin rebuilds the sound for a moment, so it only happens when the order is wrong.
        if (index >= list.size() || list[index] != plugin)
        {
            const te::Plugin::Ptr keep (plugin);
            plugin->removeFromParent();
            list.insertPlugin (keep, index, nullptr);
        }

        ++index;
    }
}

void SongCompiler::sync (const song::Song& s)
{
    clipsTouched = 0;

    // First what is gone, so that nothing is played twice.
    std::set<int> wantedPlugins;
    song::forEachPlugin (s, [&] (auto& p) { wantedPlugins.insert (p.id); });

    std::erase_if (plugins, [&] (auto& entry)
    {
        if (wantedPlugins.count (entry.first) > 0)
            return false;

        for (size_t i = 0; i < instruments.size(); ++i)
            if (entry.second.plugin != nullptr && instruments[i] == entry.second.plugin)
            {
                instruments[i] = nullptr;
                sounds[i].clear();
            }

        if (entry.second.plugin != nullptr)
            entry.second.plugin->removeFromParent();

        return true;
    });

    auto* tempo = edit.tempoSequence.getTempo (0);

    if (tempo->getBpm() != s.bpm)
        tempo->setBpm (s.bpm);     // the engine moves the clips along

    if (masterDb != s.masterDb)
    {
        edit.getMasterVolumePlugin()->setVolumeDb ((float) s.masterDb);
        masterDb = s.masterDb;
    }

    for (auto i = insertTracks.size(); i < s.inserts.size(); ++i)
    {
        insertTracks.push_back (addTrack (s.inserts[i].name));
        insertStrips.emplace_back();
    }

    for (auto i = channelTracks.size(); i < s.channels.size(); ++i)
    {
        channelTracks.push_back (addTrack (s.channels[i].name));
        channelStrips.emplace_back();
        instruments.emplace_back();
        sounds.emplace_back();

        if (factory.createInput != nullptr)
            channelTracks.back()->pluginList.insertPlugin (factory.createInput (edit, (int) i), 0, nullptr);
    }

    for (size_t i = 0; i < s.inserts.size(); ++i)
        apply (*insertTracks[i], insertStrips[i],
               { s.inserts[i].volumeDb, s.inserts[i].pan, ! song::isHeard (s.inserts, (int) i) });

    removeOldInstruments (s);

    for (size_t i = 0; i < s.channels.size(); ++i)
    {
        addInstrument (s, i);
        apply (*channelTracks[i], channelStrips[i], { s.channels[i].volumeDb, s.channels[i].pan, ! song::isHeard (s.channels, (int) i) });

        auto* destination = insertTracks[(size_t) s.channels[i].insert];

        if (channelTracks[i]->getOutput().getDestinationTrack() != destination)
            channelTracks[i]->getOutput().setOutputToTrack (destination);
    }

    for (size_t i = 0; i < s.inserts.size(); ++i)
        syncChain (insertTracks[i]->pluginList, s.inserts[i].effects);

    syncChain (edit.getMasterPluginList(), s.masterEffects);
    syncPatternClips (s);
    syncAudioClips (s);
}

void SongCompiler::syncPatternClips (const song::Song& s)
{
    std::set<std::pair<int, int>> wanted;

    for (const auto& placement : s.playlist)
    {
        const auto length = song::getLength (s, placement);

        if (placement.kind != song::Placement::Kind::pattern || length <= 0.0)
            continue;

        const auto& pattern = s.patterns[(size_t) placement.item];

        for (const auto& [channel, notes] : pattern.notesByChannel)
        {
            if (notes.empty())
                continue;

            const std::pair key { placement.id, channel };
            wanted.insert (key);
            auto& compiled = clips[key];

            const bool moved = compiled.startBeat != placement.startBeat
                                || compiled.lengthBeats != length;

            if (compiled.clip != nullptr && ! moved && compiled.offset == placement.offset && compiled.notes == notes)
                continue;

            if (compiled.clip != nullptr && moved)
            {
                compiled.clip->removeFromParent();
                compiled.clip = nullptr;
            }

            if (compiled.clip == nullptr)
            {
                const auto start = tracktion::BeatPosition::fromBeats (placement.startBeat);
                const auto end = tracktion::BeatPosition::fromBeats (placement.startBeat + length);
                const tracktion::TimeRange range (edit.tempoSequence.toTime (start), edit.tempoSequence.toTime (end));
                compiled.clip = channelTracks[(size_t) channel]->insertMIDIClip (pattern.name, range, nullptr);
            }

            if (compiled.clip == nullptr)
            {
                jassertfalse;       // the engine has a lower limit than the song, see SongEngineBehaviour
                continue;
            }

            auto& sequence = compiled.clip->getSequence();
            sequence.clear (nullptr);

            for (const auto& n : notes)
                if (! n.mute && n.startBeat >= placement.offset && n.startBeat < placement.offset + length)
                    sequence.addNote (n.pitch, tracktion::BeatPosition::fromBeats (n.startBeat - placement.offset),
                                      tracktion::BeatDuration::fromBeats (n.lengthBeats), n.velocity, 0, nullptr);

            compiled.notes = notes;
            compiled.startBeat = placement.startBeat;
            compiled.lengthBeats = length;
            compiled.offset = placement.offset;
            ++clipsTouched;
        }
    }

    for (auto it = clips.begin(); it != clips.end();)
    {
        if (wanted.contains (it->first))
        {
            ++it;
            continue;
        }

        if (it->second.clip != nullptr)
            it->second.clip->removeFromParent();

        it = clips.erase (it);
        ++clipsTouched;
    }
}

void SongCompiler::syncAudioClips (const song::Song& s)
{
    std::set<int> wanted;

    // Where in the song, and where in which sound. Rounded, because the numbers have been through a few sums.
    using Edge = std::tuple<int, int, long long, long long>;
    const auto getEdge = [&s] (const song::Placement& p, double beats)
    {
        return Edge { p.item, p.track, std::llround ((p.startBeat + beats) * 1.0e5), std::llround ((p.offset + song::fromBeats (s, p, beats)) * 1.0e5) };
    };
    std::set<Edge> starts, ends;

    for (const auto& p : s.playlist)
        if (p.kind == song::Placement::Kind::audio)
        {
            starts.insert (getEdge (p, 0.0));
            ends.insert (getEdge (p, song::getLength (s, p)));
        }

    for (const auto& placement : s.playlist)
    {
        const auto length = song::getLength (s, placement);

        if (placement.kind != song::Placement::Kind::audio || length <= 0.0 || factory.getFile == nullptr)
            continue;

        const auto& audio = s.audio[(size_t) placement.item];
        wanted.insert (placement.id);
        auto& compiled = audioClips[placement.id];

        const bool isSame = compiled.clip != nullptr && compiled.audio.sound == audio.sound && compiled.audio.insert == audio.insert
                             && compiled.startBeat == placement.startBeat && compiled.offset == placement.offset && compiled.lengthBeats == length && compiled.bpm == s.bpm;

        if (! isSame)
        {
            if (compiled.clip != nullptr)
                compiled.clip->removeFromParent();

            compiled = {};
            compiled.startBeat = placement.startBeat;
            compiled.offset = placement.offset;
            compiled.lengthBeats = length;
            compiled.bpm = s.bpm;
            ++clipsTouched;

            const auto file = factory.getFile (audio.sound);

            if (! file.existsAsFile())
                continue;           // tried again when something in the song changes

            const auto start = edit.tempoSequence.toTime (tracktion::BeatPosition::fromBeats (placement.startBeat));
            const auto seconds = tracktion::TimeDuration::fromSeconds (length * 60.0 / s.bpm);
            compiled.clip = insertTracks[(size_t) audio.insert]->insertWaveClip (audio.name, file, { { start, start + seconds }, tracktion::TimeDuration::fromSeconds (placement.offset) },
                                                                                 false);

            if (compiled.clip == nullptr)
                continue;

            compiled.clip->setUsesProxy (false);
        }

        if (compiled.clip == nullptr)
            continue;

        // A cut in the middle of a sound would click, unless the next clip goes on where this one ends.
        const auto fade = std::min (0.003, length * 60.0 / s.bpm / 4.0);
        const auto fadeIn = placement.offset > 0.0 && ends.count (getEdge (placement, 0.0)) == 0 ? fade : 0.0;
        const bool isCut = placement.length > 0.0 && placement.offset + placement.length < audio.seconds - 1.0e-4;
        const auto fadeOut = isCut && starts.count (getEdge (placement, length)) == 0 ? fade : 0.0;

        if (std::exchange (compiled.fadeIn, fadeIn) != fadeIn)
            compiled.clip->setFadeIn (tracktion::TimeDuration::fromSeconds (fadeIn));

        if (std::exchange (compiled.fadeOut, fadeOut) != fadeOut)
            compiled.clip->setFadeOut (tracktion::TimeDuration::fromSeconds (fadeOut));

        if (compiled.audio.volumeDb != audio.volumeDb)
            compiled.clip->setGainDB ((float) audio.volumeDb);

        if (compiled.audio.pan != audio.pan)
            compiled.clip->setPan ((float) audio.pan);

        compiled.audio = audio;
    }

    std::erase_if (audioClips, [&] (auto& entry)
    {
        if (wanted.count (entry.first) > 0)
            return false;

        if (entry.second.clip != nullptr)
            entry.second.clip->removeFromParent();

        ++clipsTouched;
        return true;
    });
}
