// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "Song.h"
#include <functional>
#include <map>
#include <utility>
#include <tracktion_engine/tracktion_engine.h>

namespace te = tracktion::engine;

/** Turns our Song into Tracktion tracks and clips, and keeps them in sync.

    Channel -> audio track with an instrument, routed to its insert's track.
    Placement x channel -> one MIDI clip.

    It holds references to clips in the edit, so destroy it before the edit.
    This is the only class that translates between the two models.
*/
class SongCompiler
{
public:
    using InstrumentFactory = std::function<te::Plugin::Ptr (te::Edit&, int channel)>;

    SongCompiler (te::Edit&, InstrumentFactory);

    /** Applies all differences between the song and the edit. Call on the message thread. */
    void sync (const song::Song&);

    te::AudioTrack* getInsertTrack (int index) const    { return insertTracks[(size_t) index]; }
    te::AudioTrack* getChannelTrack (int index) const   { return channelTracks[(size_t) index]; }

    /** Number of clips rewritten by the last sync(). */
    int getNumClipsTouched() const                      { return clipsTouched; }

private:
    struct CompiledClip
    {
        te::MidiClip::Ptr clip;
        std::vector<song::Note> notes;
        double startBeat = 0.0, lengthBeats = 0.0;
    };

    te::AudioTrack* addTrack (const std::string& name);

    te::Edit& edit;
    InstrumentFactory createInstrument;
    std::vector<te::AudioTrack*> insertTracks, channelTracks;
    std::map<std::pair<int, int>, CompiledClip> clips;   // key: placement id, channel
    int clipsTouched = 0;
};
