// SPDX-License-Identifier: AGPL-3.0-only
#include "SongCompiler.h"
#include "SongEdits.h"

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

    if (instruments[channel] == nullptr)
        return;

    // With a WheelPlayer of its own, which knows that the instrument has not been told about any wheels.
    auto& plugins = channelTracks[channel]->pluginList;
    const auto index = factory.createInput != nullptr ? 1 : 0;

    if (auto& wheels = wheelPlayers[channel]; wheels != nullptr)
        wheels->removeFromParent();

    SilentPlugin::create<WheelPlayer> (edit, wheelPlayers[channel]);
    plugins.insertPlugin (wheelPlayers[channel], index, nullptr);
    plugins.insertPlugin (instruments[channel], index + 1, nullptr);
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

        if (! wanted.keepsState() && factory.apply != nullptr && (isNew || running.settings.settings != wanted.settings))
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
        insertTracks.push_back (addTrack (getInsertName (s, (int) i)));
        insertStrips.emplace_back();
    }

    for (auto i = channelTracks.size(); i < s.channels.size(); ++i)
    {
        channelTracks.push_back (addTrack (s.channels[i].name));
        channelStrips.emplace_back();
        instruments.emplace_back();
        sounds.emplace_back();
        wheelPlayers.emplace_back();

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
    syncWheels (s);
    syncAudioClips (s);
    syncAutomation (s);
}

namespace
{
    /** A piece of the song where one clip decides. */
    struct Part
    {
        const song::Placement* clip = nullptr;
        double from = 0.0, to = 0.0;
    };

    /** Beats that are added and subtracted can land a hair beside a point. */
    constexpr double tolerance = 1.0e-6;

    /** From whole clips. Where they lie on top of each other, the one that began last decides. When it ends, the one below goes on. */
    std::vector<Part> findParts (std::vector<Part> clips)
    {
        std::sort (clips.begin(), clips.end(), [] (auto& a, auto& b) { return std::pair (a.from, a.clip->id) < std::pair (b.from, b.clip->id); });
        std::vector<double> edges;

        for (auto& p : clips)
        {
            edges.push_back (p.from);
            edges.push_back (p.to);
        }

        std::sort (edges.begin(), edges.end());
        std::vector<Part> parts, running;
        auto next = clips.begin();

        for (size_t i = 0; i + 1 < edges.size(); ++i)
        {
            const auto from = edges[i], to = edges[i + 1];

            if (to <= from)
                continue;

            // The last one that began is on top. One that ends below another is taken away when it gets to the top.
            for (; next != clips.end() && next->from <= from; ++next)
                running.push_back (*next);

            while (! running.empty() && running.back().to <= from)
                running.pop_back();

            if (running.empty())
                continue;

            if (auto* clip = running.back().clip; ! parts.empty() && parts.back().clip == clip && parts.back().to == from)
                parts.back().to = to;
            else
                parts.push_back ({ clip, from, to });
        }

        return parts;
    }
}

void SongCompiler::syncWheels (const song::Song& s)
{
    struct Clip
    {
        double from = 0.0, to = 0.0, toSong = 0.0;
        const std::vector<song::WheelMove>* moves = nullptr;
    };

    std::map<song::Pattern::WheelKey, std::vector<Clip>> clipsOfWheel;

    for (auto& p : s.playlist)
        if (p.kind == song::Placement::Kind::pattern && ! s.patterns[(size_t) p.item].wheels.empty())
            for (auto& [key, moves] : s.patterns[(size_t) p.item].wheels)
                if (const auto end = p.startBeat + song::getLength (s, p); ! moves.empty() && end > p.startBeat)
                    clipsOfWheel[key].push_back ({ p.startBeat, end, p.startBeat - p.offset, &moves });

    std::vector<WheelPlayer::Moves> all (channelTracks.size());

    for (auto& [key, clips] : clipsOfWheel)
    {
        auto& moves = all[(size_t) key.first][(size_t) key.second];
        const auto add = [&] (double beat, float value)
        {
            // The last one at a place counts.
            if (const auto seconds = beat * 60.0 / s.bpm; ! moves.empty() && seconds <= moves.back().first)
                moves.back().second = value;
            else
                moves.push_back ({ seconds, value });
        };

        // Clips can lie on top of each other, for example when a wheel is recorded over an old curve. Then the newest move
        // counts, except that a clip further back in the playlist, which was made earlier, waits as it would for a hand.
        enum What { ends, begins, moved };
        struct Event { double beat; What what; int clip; float value; };
        std::vector<Event> events;

        for (int i = 0; i < (int) clips.size(); ++i)
        {
            const auto& c = clips[(size_t) i];
            auto it = std::upper_bound (c.moves->begin(), c.moves->end(), c.from - c.toSong + tolerance, [] (double b, auto& m) { return b < m.beat; });
            events.push_back ({ c.from, begins, i, 0.0f });
            events.push_back ({ c.to, ends, i, 0.0f });

            if (it != c.moves->begin())
                events.push_back ({ c.from, moved, i, (float) std::prev (it)->value });

            for (; it != c.moves->end() && it->beat + c.toSong < c.to - tolerance; ++it)
                events.push_back ({ it->beat + c.toSong, moved, i, (float) it->value });
        }

        std::stable_sort (events.begin(), events.end(), [] (auto& a, auto& b) { return std::tie (a.beat, a.what, a.clip) < std::tie (b.beat, b.what, b.clip); });

        std::vector<float> values (clips.size());
        std::set<std::pair<double, int>> latest;            // of the clips that play and have moved the wheel: when, and which one
        std::vector<double> lastMove (clips.size(), -1.0);
        int decides = -1, numPlaying = 0;
        const auto holdBeats = WheelPlayer::hold * s.bpm / 60.0;

        for (const auto& [beat, what, clip, value] : events)
        {
            const auto i = (size_t) clip;

            if (what == begins)
            {
                // At rest until its first move, if no other clip has it
                ++numPlaying;

                if (decides < 0)
                    add (beat, 0.0f);
            }
            else if (what == moved)
            {
                const auto isFree = decides < 0 || clip >= decides || beat >= lastMove[(size_t) decides] + holdBeats - tolerance;
                latest.erase ({ lastMove[i], clip });
                latest.insert ({ lastMove[i] = beat, clip });
                values[i] = value;

                if (isFree)
                {
                    decides = clip;
                    add (beat, value);
                }
            }
            else
            {
                --numPlaying;
                latest.erase ({ lastMove[i], clip });

                if (clip == decides)
                    decides = latest.empty() ? -1 : latest.rbegin()->second;
                else if (decides >= 0 || numPlaying > 0)
                    continue;

                add (beat, decides >= 0 ? values[(size_t) decides] : numPlaying > 0 ? 0.0f : WheelPlayer::noClip);
            }
        }
    }

    for (size_t i = 0; i < all.size(); ++i)
        if (auto* player = dynamic_cast<WheelPlayer*> (wheelPlayers[i].get()))
            player->setMoves (std::move (all[i]));
}

std::optional<stretcher::Copy::State> SongCompiler::getCopyState (int clip) const
{
    const auto it = audioClips.find (clip);
    return it != audioClips.end() && it->second.stretched != nullptr ? std::optional (it->second.stretched->state.load()) : std::nullopt;
}

bool SongCompiler::isWheelInHand (int channel, song::Wheel wheel) const
{
    const auto* player = channel >= 0 && channel < (int) wheelPlayers.size() ? dynamic_cast<const WheelPlayer*> (wheelPlayers[(size_t) channel].get()) : nullptr;
    return player != nullptr && player->isInHand (wheel);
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

        const auto speed = song::getSpeed (s, audio);
        const bool isStretched = audio.keepsPitch && std::abs (speed - 1.0) > 1.0e-9;

        // Until a stretched copy is ready, the sound is played faster or slower. So it is always in time.
        const auto isReady = [&] { return compiled.stretched != nullptr && compiled.stretched->state == stretcher::Copy::State::ready; };
        const bool isSame = compiled.clip != nullptr && compiled.audio.sound == audio.sound && compiled.audio.insert == audio.insert
                             && compiled.startBeat == placement.startBeat && compiled.offset == placement.offset && compiled.lengthBeats == length && compiled.bpm == s.bpm
                             && compiled.speed == speed && compiled.isStretched == isStretched && (! isStretched || compiled.playsCopy == isReady());

        if (! isSame)
        {
            if (compiled.clip != nullptr)
                compiled.clip->removeFromParent();

            // The copy is still good if the clip has only been moved or cut. One that failed is tried again, because there can be room on the disk now.
            const bool isGood = compiled.stretched != nullptr && compiled.stretched->state != stretcher::Copy::State::failed;
            auto copy = isGood && isStretched && compiled.audio.sound == audio.sound && compiled.speed == speed ? compiled.stretched : nullptr;
            compiled = {};
            compiled.stretched = std::move (copy);
            compiled.speed = speed;
            compiled.isStretched = isStretched;
            compiled.startBeat = placement.startBeat;
            compiled.offset = placement.offset;
            compiled.lengthBeats = length;
            compiled.bpm = s.bpm;
            ++clipsTouched;

            const auto file = factory.getFile (audio.sound);

            if (! file.existsAsFile())
                continue;           // tried again when something in the song changes

            if (isStretched && compiled.stretched == nullptr && factory.getStretched != nullptr)
                compiled.stretched = factory.getStretched (file, speed);

            compiled.playsCopy = isReady();

            const auto start = edit.tempoSequence.toTime (tracktion::BeatPosition::fromBeats (placement.startBeat));
            const auto seconds = tracktion::TimeDuration::fromSeconds (length * 60.0 / s.bpm);
            const te::ClipPosition position { { start, start + seconds }, tracktion::TimeDuration::fromSeconds (placement.offset / speed) };
            compiled.clip = insertTracks[(size_t) audio.insert]->insertWaveClip (audio.name, compiled.playsCopy ? compiled.stretched->file : file, position, false);

            if (compiled.clip == nullptr)
                continue;

            // The engine reads the tempo from the name and the data of a file, and would stretch it by itself.
            auto& clip = *compiled.clip;
            clip.setUsesProxy (false);
            clip.setAutoTempo (false);
            clip.setAutoPitch (false);
            clip.disableLooping();
            clip.setTimeStretchMode (te::TimeStretcher::disabled);

            if (! compiled.playsCopy && speed != 1.0)
            {
                clip.setResamplingQuality (te::ResamplingQuality::sincMedium);
                clip.setSpeedRatio (speed);
            }

            clip.setPosition (position);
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

//==============================================================================
SongCompiler::PluginFactory::Knob SongCompiler::findKnob (const song::Song& s, const song::Target& t, te::Plugin::Ptr& owner) const
{
    using Kind = song::Target::Kind;

    if (t.kind == Kind::plugin)
    {
        const auto* p = song::findPlugin (s, t.index);
        owner = getPlugin (t.index);

        if (p == nullptr || owner == nullptr || factory.getKnob == nullptr)
            return {};

        // A VST3 can have thousands of parameters, so it is not searched again for every change of the song.
        if (const auto it = curves.find (t); p->keepsState() && it != curves.end() && it->second.owner == owner)
            if (auto knob = it->second.knob; knob.parameter != nullptr && owner->getAutomatableParameterByID (knob.parameter->paramID) == knob.parameter)
            {
                knob.normal = factory.getUserValue (*owner, *knob.parameter);
                return knob;
            }

        return factory.getKnob (*owner, *p, t.parameter);
    }

    const te::VolumeAndPanPlugin::Ptr volume = t.kind == Kind::masterVolume ? edit.getMasterVolumePlugin()
                                                 : (t.kind == Kind::insertVolume || t.kind == Kind::insertPan ? insertTracks : channelTracks)[(size_t) t.index]->getVolumePlugin();
    owner = volume.get();

    if (volume == nullptr)
        return {};

    const auto normal = song::getStaticValue (s, t);

    if (t.kind == Kind::insertPan || t.kind == Kind::channelPan)
        return { volume->panParam, [] (double v) { return (float) (v * 2.0 - 1.0); }, true, normal };

    // The engine's own faders have the same scale as song::toFader().
    return { volume->volParam, [] (double v) { return (float) v; }, true, normal };
}

std::optional<double> SongCompiler::getAutomatedValue (const song::Song& s, const song::Target& target, double beat) const
{
    const auto curve = curves.find (target);

    if (curve == curves.end() || curve->second.pieces.empty())
        return {};

    // As in syncAutomation(): the knob itself until the first clip, and after a clip its last value.
    const auto& pieces = curve->second.pieces;
    const auto next = std::upper_bound (pieces.begin(), pieces.end(), beat, [] (double b, auto& p) { return b < p.from; });

    if (next == pieces.begin())
        return curve->second.knob.normal;

    const auto& piece = *std::prev (next);
    return piece.item < (int) s.automation.size() ? std::optional (song::getValue (s.automation[(size_t) piece.item].points, std::min (beat, piece.to) - piece.toSong + tolerance)) : std::nullopt;
}

bool SongCompiler::hasUserTurnedKnob() const
{
    return factory.getUserValue != nullptr && std::any_of (curves.begin(), curves.end(), [this] (auto& entry)
    {
        const auto& knob = entry.second.knob;
        return dynamic_cast<te::ExternalPlugin*> (entry.second.owner.get()) != nullptr && factory.getUserValue (*entry.second.owner, *knob.parameter) != knob.normal;
    });
}

void SongCompiler::syncAutomation (const song::Song& s)
{
    std::map<song::Target, std::vector<Part>> wanted;

    for (const auto& p : s.playlist)
        if (p.kind == song::Placement::Kind::automation)
            wanted[s.automation[(size_t) p.item].target].push_back ({ &p, p.startBeat, p.startBeat + p.length });

    const auto setPoints = [] (CompiledCurve& c, std::vector<std::pair<double, float>> points)
    {
        auto& curve = c.knob.parameter->getCurve();
        curve.clear (nullptr);

        for (auto& [seconds, value] : points)
            curve.addPoint (tracktion::TimePosition::fromSeconds (seconds), value, 0.0f, nullptr);

        // Now, and not a little later as the engine would do it, because an export begins at once.
        c.knob.parameter->updateStream();
        c.points = std::move (points);
    };

    std::erase_if (curves, [&] (auto& entry)
    {
        if (wanted.count (entry.first) > 0)
            return false;

        setPoints (entry.second, {});       // back to what the knob says
        return true;
    });

    for (auto& [target, clipsOfTarget] : wanted)
    {
        te::Plugin::Ptr owner;
        const auto knob = findKnob (s, target, owner);
        auto& compiled = curves[target];

        if (compiled.knob.parameter != nullptr && compiled.knob.parameter != knob.parameter)
            setPoints (compiled, {});

        compiled.knob = knob;           // before the owner, which can be the last to hold the old plugin
        compiled.owner = owner;

        if (knob.parameter == nullptr)
        {
            curves.erase (target);
            continue;
        }

        std::vector<std::pair<double, float>> points;
        const auto add = [&] (double beat, double value)
        {
            // Never backwards, or a jump could turn round because of a rounding error.
            const auto seconds = std::max (beat * 60.0 / s.bpm, points.empty() ? 0.0 : points.back().first);

            if (const std::pair point { seconds, knob.getValue (value) }; points.empty() || points.back() != point)
                points.push_back (point);
        };

        // The knob itself decides until the first clip. After a clip, its last value stays until the next one.
        auto last = knob.normal;

        const auto parts = findParts (clipsOfTarget);

        compiled.pieces.clear();

        for (const auto& [clip, start, end] : parts)
            compiled.pieces.push_back ({ clip->item, clip->startBeat - clip->offset, start, end });

        if (! parts.empty() && parts.front().from > 0.0)
            add (0.0, last);

        for (const auto& [clip, start, end] : parts)
        {
            const auto& curve = s.automation[(size_t) clip->item].points;
            const auto toSong = clip->startBeat - clip->offset;
            const auto valueAt = [&, origin = toSong] (double beat) { return song::getValue (curve, beat - origin); };

            if (start > 0.0)
                add (start, last);

            add (start, valueAt (start + tolerance));

            for (size_t j = 0; j < curve.size(); ++j)
            {
                const auto to = curve[j].beat + toSong;

                if (j > 0 && to > start + tolerance)
                {
                    const auto& before = curve[j - 1];
                    const auto from = before.beat + toSong;

                    if (from >= end)
                        break;

                    // The engine only gets straight lines. Eight of them for each beat are enough to sound like a curve.
                    const bool isStraight = before.value == curve[j].value || (knob.isStraight && before.bend == 0.0) || before.bend == song::hold;
                    const auto pieces = isStraight ? 1 : std::clamp ((int) std::ceil ((to - from) * 8.0), 4, 512);

                    for (int k = 1; k < pieces; ++k)
                        if (const auto t = (double) k / pieces, beat = from + (to - from) * t; beat > start && beat < end)
                            add (beat, before.value + (curve[j].value - before.value) * song::bendLine (t, before.bend));

                    if (before.bend == song::hold && to <= end + tolerance)
                        add (std::min (to, end), before.value);
                }

                if (to > start + tolerance && to <= end + tolerance)
                    add (std::min (to, end), curve[j].value);
            }

            // With a point at the very end, also the last of two in the same place
            last = valueAt (end + tolerance);
            add (end, last);
        }

        if (points != compiled.points)
            setPoints (compiled, std::move (points));
    }
}
