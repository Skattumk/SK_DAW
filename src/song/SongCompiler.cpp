// SPDX-License-Identifier: AGPL-3.0-only
#include "SongCompiler.h"

#include <set>

SongCompiler::SongCompiler (te::Edit& e, InstrumentFactory f)
    : edit (e), createInstrument (std::move (f))
{
    for (auto* track : te::getAudioTracks (edit))
        edit.deleteTrack (track);
}

te::AudioTrack* SongCompiler::addTrack (const std::string& name)
{
    auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
    track->setName (name);
    return track.get();
}

void SongCompiler::sync (const song::Song& s)
{
    clipsTouched = 0;

    auto* tempo = edit.tempoSequence.getTempo (0);

    if (tempo->getBpm() != s.bpm)
        tempo->setBpm (s.bpm);

    for (auto i = insertTracks.size(); i < s.inserts.size(); ++i)
        insertTracks.push_back (addTrack (s.inserts[i].name));

    for (auto i = channelTracks.size(); i < s.channels.size(); ++i)
    {
        auto* track = addTrack (s.channels[i].name);

        if (auto instrument = createInstrument (edit, (int) i))
            track->pluginList.insertPlugin (instrument, 0, nullptr);

        channelTracks.push_back (track);
    }

    for (size_t i = 0; i < s.channels.size(); ++i)
    {
        auto* destination = insertTracks[(size_t) s.channels[i].insert];

        if (channelTracks[i]->getOutput().getDestinationTrack() != destination)
            channelTracks[i]->getOutput().setOutputToTrack (destination);
    }

    std::set<std::pair<int, int>> wanted;

    for (const auto& placement : s.playlist)
    {
        const auto& pattern = s.patterns[(size_t) placement.pattern];

        for (const auto& [channel, notes] : pattern.notesByChannel)
        {
            if (notes.empty())
                continue;

            const std::pair key { placement.id, channel };
            wanted.insert (key);
            auto& compiled = clips[key];

            const bool moved = compiled.startBeat != placement.startBeat
                                || compiled.lengthBeats != pattern.lengthBeats;

            if (compiled.clip != nullptr && ! moved && compiled.notes == notes)
                continue;

            if (compiled.clip != nullptr && moved)
            {
                compiled.clip->removeFromParent();
                compiled.clip = nullptr;
            }

            if (compiled.clip == nullptr)
            {
                const auto start = tracktion::BeatPosition::fromBeats (placement.startBeat);
                const auto end = tracktion::BeatPosition::fromBeats (placement.startBeat + pattern.lengthBeats);
                const tracktion::TimeRange range (edit.tempoSequence.toTime (start), edit.tempoSequence.toTime (end));
                compiled.clip = channelTracks[(size_t) channel]->insertMIDIClip (pattern.name, range, nullptr);
            }

            auto& sequence = compiled.clip->getSequence();
            sequence.clear (nullptr);

            for (const auto& n : notes)
                sequence.addNote (n.pitch, tracktion::BeatPosition::fromBeats (n.startBeat),
                                  tracktion::BeatDuration::fromBeats (n.lengthBeats), n.velocity, 0, nullptr);

            compiled.notes = notes;
            compiled.startBeat = placement.startBeat;
            compiled.lengthBeats = pattern.lengthBeats;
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
