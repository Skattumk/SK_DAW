// SPDX-License-Identifier: AGPL-3.0-only
#include "SongEdits.h"
#include "SongFile.h"

#include <cctype>
#include <cmath>
#include <numeric>
#include <utility>

namespace song
{
namespace
{
    constexpr double tiny = 1.0e-6;

    bool isAt (double a, double b)      { return std::abs (a - b) < tiny; }

    double roundTo (double beat, double grid)
    {
        return grid > 0.0 ? std::round (beat / grid) * grid : beat;
    }

    /** Every note list belongs to a channel index, so the indices must follow when channels move. */
    template <typename Function>
    void renumber (Song& s, Function&& newIndex)
    {
        for (auto& p : s.patterns)
        {
            std::map<int, std::vector<Note>> moved;

            for (auto& [channel, notes] : p.notesByChannel)
                if (const int to = newIndex (channel); to >= 0)
                    moved[to] = std::move (notes);

            p.notesByChannel = std::move (moved);
            decltype (p.wheels) movedWheels;

            for (auto& [key, moves] : p.wheels)
                if (const int to = newIndex (key.first); to >= 0)
                    movedWheels[{ to, key.second }] = std::move (moves);

            p.wheels = std::move (movedWheels);
        }

        for (auto& a : s.automation)
            if (a.target.kind == Target::Kind::channelVolume || a.target.kind == Target::Kind::channelPan)
                a.target.index = newIndex (a.target.index);
    }

    size_t countItems (const Song& s, Placement::Kind kind)
    {
        return kind == Placement::Kind::audio ? s.audio.size() : kind == Placement::Kind::automation ? s.automation.size() : s.patterns.size();
    }

    /** Takes out what `isUnwanted` says, with its clips. The rest keeps its order. */
    template <typename Item, typename Function>
    void removeItems (Song& s, std::vector<Item>& items, Placement::Kind kind, Function&& isUnwanted)
    {
        std::vector<int> newIndex (items.size());
        int next = 0;

        for (size_t i = 0; i < items.size(); ++i)
            newIndex[i] = isUnwanted ((int) i) ? -1 : next++;

        if (next == (int) items.size())
            return;

        std::vector<Item> kept;

        for (size_t i = 0; i < items.size(); ++i)
            if (newIndex[i] >= 0)
                kept.push_back (std::move (items[i]));

        items = std::move (kept);
        std::erase_if (s.playlist, [&] (auto& p) { return p.kind == kind && newIndex[(size_t) p.item] < 0; });

        for (auto& p : s.playlist)
            if (p.kind == kind)
                p.item = newIndex[(size_t) p.item];
    }

    std::set<int> findUsed (const Song& s, Placement::Kind kind)
    {
        std::set<int> result;

        for (auto& p : s.playlist)
            if (p.kind == kind)
                result.insert (p.item);

        return result;
    }
}

//==============================================================================
void moveNotes (std::vector<Note>& notes, const Indices& selected, double beats, int semitones)
{
    for (auto i : selected)
    {
        const auto& n = notes[(size_t) i];
        beats = std::max (beats, -n.startBeat);
        beats = std::min (beats, maxPatternBeats - n.startBeat - n.lengthBeats);
        semitones = std::clamp (semitones, -n.pitch, 127 - n.pitch);
    }

    for (auto i : selected)
    {
        notes[(size_t) i].startBeat = std::max (0.0, notes[(size_t) i].startBeat + beats);
        notes[(size_t) i].pitch += semitones;
    }
}

void removeNotes (std::vector<Note>& notes, const Indices& selected)
{
    for (auto it = selected.rbegin(); it != selected.rend(); ++it)
        notes.erase (notes.begin() + *it);
}

void quantiseNotes (std::vector<Note>& notes, const Indices& selected, double grid)
{
    for (auto i : selected)
        notes[(size_t) i].startBeat = std::clamp (roundTo (notes[(size_t) i].startBeat, grid), 0.0, maxPatternBeats - shortestNote);
}

Indices glueNotes (std::vector<Note>& notes, const Indices& selected)
{
    auto chosen = copyNotes (notes, selected);
    std::stable_sort (chosen.begin(), chosen.end(), [] (auto& a, auto& b) { return std::pair (a.pitch, a.startBeat) < std::pair (b.pitch, b.startBeat); });
    std::vector<Note> joined;

    for (auto& n : chosen)
    {
        if (! joined.empty() && joined.back().pitch == n.pitch && n.startBeat <= joined.back().startBeat + joined.back().lengthBeats + tiny)
        {
            auto& last = joined.back();
            last.lengthBeats = std::max (last.lengthBeats, n.startBeat + n.lengthBeats - last.startBeat);
        }
        else
        {
            joined.push_back (n);
        }
    }

    removeNotes (notes, selected);
    Indices result;

    for (auto& n : joined)
    {
        result.push_back ((int) notes.size());
        notes.push_back (n);
    }

    return result;
}

bool sliceNote (std::vector<Note>& notes, int index, double beat)
{
    auto& n = notes[(size_t) index];
    const auto end = n.startBeat + n.lengthBeats;

    if (beat < n.startBeat + shortestNote || beat > end - shortestNote)
        return false;

    auto rest = n;
    rest.startBeat = beat;
    rest.lengthBeats = end - beat;
    n.lengthBeats = beat - n.startBeat;
    notes.push_back (rest);
    return true;
}

std::vector<Note> copyNotes (const std::vector<Note>& notes, const Indices& selected)
{
    std::vector<Note> result;

    for (auto i : selected)
        result.push_back (notes[(size_t) i]);

    return result;
}

double getSpan (const std::vector<Note>& notes)
{
    double start = maxPatternBeats, end = 0.0;

    for (auto& n : notes)
    {
        start = std::min (start, n.startBeat);
        end = std::max (end, n.startBeat + n.lengthBeats);
    }

    return notes.empty() ? 1.0 : std::max (1.0, std::ceil (end - tiny) - std::floor (start + tiny));
}

Indices pasteNotes (std::vector<Note>& notes, const std::vector<Note>& copied)
{
    const auto span = getSpan (copied);
    double offset = 0.0;

    const auto isTaken = [&]
    {
        return std::any_of (copied.begin(), copied.end(), [&] (auto& c)
        {
            return std::any_of (notes.begin(), notes.end(), [&] (auto& n) { return n.pitch == c.pitch && isAt (n.startBeat, c.startBeat + offset); });
        });
    };

    while (isTaken())
        offset += span;

    Indices result;

    for (auto n : copied)
    {
        n.startBeat += offset;

        if (n.startBeat + n.lengthBeats > maxPatternBeats)
            continue;

        result.push_back ((int) notes.size());
        notes.push_back (n);
    }

    return result;
}

//==============================================================================
void growToFit (Pattern& p)
{
    for (auto& [channel, notes] : p.notesByChannel)
        for (auto& n : notes)
            if (const auto end = n.startBeat + n.lengthBeats; end > p.lengthBeats + tiny)
                p.lengthBeats = std::min (maxPatternBeats, std::ceil (end / beatsPerBar - tiny) * beatsPerBar);

    for (auto& [key, moves] : p.wheels)
        if (! moves.empty() && moves.back().beat > p.lengthBeats + tiny)
            p.lengthBeats = std::min (maxPatternBeats, std::ceil (moves.back().beat / beatsPerBar - tiny) * beatsPerBar);
}

void setLength (Pattern& p, double beats)
{
    p.lengthBeats = std::clamp (beats, 1.0, maxPatternBeats);

    for (auto& [channel, notes] : p.notesByChannel)
    {
        std::erase_if (notes, [&] (auto& n) { return n.startBeat > p.lengthBeats - tiny; });

        for (auto& n : notes)
            n.lengthBeats = std::min (n.lengthBeats, p.lengthBeats - n.startBeat);
    }

    for (auto& [key, moves] : p.wheels)
        std::erase_if (moves, [&] (auto& m) { return m.beat > p.lengthBeats - tiny; });

    std::erase_if (p.wheels, [] (auto& entry) { return entry.second.empty(); });
}

bool isEmpty (const Pattern& p)
{
    const auto isEmptyRow = [] (auto& entry) { return entry.second.empty(); };
    return std::all_of (p.notesByChannel.begin(), p.notesByChannel.end(), isEmptyRow) && std::all_of (p.wheels.begin(), p.wheels.end(), isEmptyRow);
}

//==============================================================================
double getWheel (const std::vector<WheelMove>& moves, double beat)
{
    const auto next = std::upper_bound (moves.begin(), moves.end(), beat, [] (double b, auto& m) { return b < m.beat; });
    return next != moves.begin() ? std::prev (next)->value : 0.0;
}

double getWheel (const Pattern& p, int channel, Wheel wheel, double beat)
{
    const auto it = p.wheels.find ({ channel, wheel });
    return it != p.wheels.end() ? getWheel (it->second, beat) : 0.0;
}

namespace
{
    double limitWheel (Wheel wheel, double value)      { return std::clamp (value, wheel == Wheel::bend ? -1.0 : 0.0, 1.0); }

    /** Takes out moves that go nowhere, and the whole list if nothing is left. */
    void tidyWheel (Pattern& p, const Pattern::WheelKey& key)
    {
        const auto it = p.wheels.find (key);

        if (it == p.wheels.end())
            return;

        auto last = 0.0;
        std::erase_if (it->second, [&last] (auto& m) { return std::exchange (last, m.value) == m.value; });

        if (it->second.empty())
            p.wheels.erase (it);
    }
}

void drawWheel (Pattern& p, int channel, Wheel wheel, WheelMove from, WheelMove to)
{
    const auto newest = to;

    if (from.beat > to.beat)
        std::swap (from, to);

    const auto first = (long long) std::floor (std::clamp (from.beat, 0.0, p.lengthBeats) / wheelStep + tiny);
    const auto last = std::max (first, std::min ((long long) std::floor (std::max (0.0, to.beat) / wheelStep + tiny), (long long) std::ceil (p.lengthBeats / wheelStep - tiny) - 1));

    if (first * wheelStep > p.lengthBeats - tiny)
        return;

    auto& moves = p.wheels[{ channel, wheel }];
    const auto start = first * wheelStep, end = (last + 1) * wheelStep;
    const auto after = getWheel (moves, end);
    std::vector<WheelMove> drawn;

    for (auto i = first; i <= last; ++i)
    {
        const auto t = to.beat > from.beat ? std::clamp ((i * wheelStep - from.beat) / (to.beat - from.beat), 0.0, 1.0) : 1.0;
        drawn.push_back ({ i * wheelStep, limitWheel (wheel, from.value + (to.value - from.value) * t) });
    }

    // Where the mouse is now, the step has just that value.
    const auto now = std::clamp ((long long) std::floor (std::max (0.0, newest.beat) / wheelStep + tiny), first, last);
    drawn[(size_t) (now - first)].value = limitWheel (wheel, newest.value);

    // Only what was drawn over is changed.
    if (end < p.lengthBeats - tiny)
        drawn.push_back ({ end, after });

    std::erase_if (moves, [&] (auto& m) { return m.beat > start - tiny && m.beat < end + tiny; });
    moves.insert (std::lower_bound (moves.begin(), moves.end(), start, [] (auto& m, double b) { return m.beat < b; }), drawn.begin(), drawn.end());
    tidyWheel (p, { channel, wheel });
}

void recordWheel (Pattern& p, int channel, Wheel wheel, WheelMove move, double until)
{
    auto& moves = p.wheels[{ channel, wheel }];
    move.value = limitWheel (wheel, move.value);

    std::erase_if (moves, [&] (auto& m) { return std::abs (m.beat - move.beat) < tiny || (m.beat > move.beat && m.beat < until - tiny); });
    moves.insert (std::upper_bound (moves.begin(), moves.end(), move.beat, [] (double b, auto& m) { return b < m.beat; }), move);
}

int findEmptyPattern (Song& s, int from)
{
    for (int i = from + 1; i < (int) s.patterns.size(); ++i)
        if (isEmpty (s.patterns[(size_t) i]))
            return i;

    const auto number = (int) s.patterns.size() + 1;
    s.patterns.push_back ({ "Pattern " + std::to_string (number), beatsPerBar, {}, number - 1 });
    return number - 1;
}

int clonePattern (Song& s, int pattern)
{
    auto copy = s.patterns[(size_t) pattern];
    copy.name = makeCopyName (copy.name);
    s.patterns.insert (s.patterns.begin() + pattern + 1, std::move (copy));

    for (auto& p : s.playlist)
        if (p.kind == Placement::Kind::pattern && p.item > pattern)
            ++p.item;

    return pattern + 1;
}

void removePattern (Song& s, int pattern)
{
    std::erase_if (s.playlist, [&] (auto& p) { return p.kind == Placement::Kind::pattern && p.item == pattern; });

    if (s.patterns.size() == 1)
    {
        s.patterns.front() = { "Pattern 1", beatsPerBar, {}, 0 };
        return;
    }

    s.patterns.erase (s.patterns.begin() + pattern);

    for (auto& p : s.playlist)
        if (p.kind == Placement::Kind::pattern && p.item > pattern)
            --p.item;
}

void rotateSteps (Pattern& p, int channel, int steps)
{
    const auto it = p.notesByChannel.find (channel);

    if (it == p.notesByChannel.end())
        return;

    for (auto& n : it->second)
    {
        n.startBeat = std::fmod (n.startBeat + steps * 0.25, p.lengthBeats);

        if (n.startBeat < 0.0)
            n.startBeat += p.lengthBeats;

        if (isAt (n.startBeat, p.lengthBeats))
            n.startBeat = 0.0;

        n.lengthBeats = std::min (n.lengthBeats, p.lengthBeats - n.startBeat);
    }
}

void fillSteps (Pattern& p, int channel, int every, int pitch)
{
    auto& notes = p.notesByChannel[channel];
    notes.clear();

    for (int step = 0; step * 0.25 < p.lengthBeats - tiny; step += std::max (1, every))
        notes.push_back ({ step * 0.25, 0.25, pitch, 100 });
}

bool isStep (const Note& n, int stepPitch)
{
    return n.pitch == stepPitch && std::abs (n.startBeat * 4.0 - std::round (n.startBeat * 4.0)) < 0.001 && n.lengthBeats < 0.26;
}

void setStepPitch (Song& s, int channel, int pitch)
{
    const auto old = std::exchange (s.channels[(size_t) channel].stepPitch, pitch);

    if (old != pitch)
        for (auto& p : s.patterns)
            if (const auto row = p.notesByChannel.find (channel); row != p.notesByChannel.end())
                if (auto& notes = row->second; std::all_of (notes.begin(), notes.end(), [old] (auto& n) { return isStep (n, old); }))
                    for (auto& n : notes)
                        n.pitch = pitch;
}

//==============================================================================
std::string makeCopyName (const std::string& name)
{
    auto end = name.size();

    while (end > 0 && std::isdigit ((unsigned char) name[end - 1]))
        --end;

    const auto digits = name.size() - end;

    if (digits > 0 && digits < 7 && end > 1 && name[end - 1] == ' ')
        return name.substr (0, end) + std::to_string (std::stoi (name.substr (end)) + 1);

    return name + " 2";
}

int addChannel (Song& s, const std::string& name, const std::string& sound, int insert)
{
    s.channels.push_back ({ name, std::clamp (insert, 0, (int) s.inserts.size() - 1), sound });
    return (int) s.channels.size() - 1;
}

int cloneChannel (Song& s, int channel, int pluginId)
{
    auto copy = s.channels[(size_t) channel];
    copy.name = makeCopyName (copy.name);
    copy.solo = false;

    if (copy.instrument)
        copy.instrument->id = pluginId;

    renumber (s, [=] (int c) { return c > channel ? c + 1 : c; });
    s.channels.insert (s.channels.begin() + channel + 1, std::move (copy));

    for (auto& p : s.patterns)
        if (const auto it = p.notesByChannel.find (channel); it != p.notesByChannel.end())
        {
            const auto notes = it->second;
            p.notesByChannel[channel + 1] = notes;
        }

    for (auto& p : s.patterns)
        for (auto wheel : { Wheel::bend, Wheel::modulation })
            if (const auto it = p.wheels.find ({ channel, wheel }); it != p.wheels.end())
            {
                const auto moves = it->second;
                p.wheels[{ channel + 1, wheel }] = moves;
            }

    return channel + 1;
}

void removeChannel (Song& s, int channel)
{
    if (s.channels.size() <= 1)
        return;

    renumber (s, [=] (int c) { return c == channel ? -1 : c > channel ? c - 1 : c; });
    s.channels.erase (s.channels.begin() + channel);
    removeLostAutomation (s);
}

void moveChannel (Song& s, int from, int to)
{
    to = std::clamp (to, 0, (int) s.channels.size() - 1);

    if (from == to)
        return;

    auto moved = std::move (s.channels[(size_t) from]);
    s.channels.erase (s.channels.begin() + from);
    s.channels.insert (s.channels.begin() + to, std::move (moved));

    renumber (s, [=] (int c)
    {
        if (c == from)                      return to;
        if (from < to && c > from && c <= to)   return c - 1;
        if (to < from && c >= to && c < from)   return c + 1;
        return c;
    });
}

//==============================================================================
int getFreeId (const std::vector<Placement>& clips)
{
    int id = 0;

    for (auto& c : clips)
        id = std::max (id, c.id);

    return id + 1;
}

void moveClips (std::vector<Placement>& clips, const Ids& selected, double beats, int tracks, int numTracks)
{
    for (auto& c : clips)
        if (selected.count (c.id) > 0)
        {
            beats = std::clamp (beats, -c.startBeat, maxSongBeats - c.startBeat);
            tracks = std::clamp (tracks, -c.track, numTracks - 1 - c.track);
        }

    for (auto& c : clips)
        if (selected.count (c.id) > 0)
        {
            c.startBeat = std::clamp (c.startBeat + beats, 0.0, maxSongBeats);
            c.track += tracks;
        }
}

void removeClips (std::vector<Placement>& clips, const Ids& selected)
{
    std::erase_if (clips, [&] (auto& c) { return selected.count (c.id) > 0; });
}

void quantiseClips (std::vector<Placement>& clips, const Ids& selected, double grid)
{
    for (auto& c : clips)
        if (selected.count (c.id) > 0)
            c.startBeat = std::clamp (roundTo (c.startBeat, grid), 0.0, maxSongBeats);
}

std::vector<Placement> copyClips (const std::vector<Placement>& clips, const Ids& selected)
{
    std::vector<Placement> result;

    for (auto& c : clips)
        if (selected.count (c.id) > 0)
            result.push_back (c);

    return result;
}

Clipboard copy (const Song& s, const Ids& selected)
{
    return { copyClips (s.playlist, selected), s.patterns, s.audio, s.automation };
}

//==============================================================================
int getFreeTrack (const Song& s)
{
    std::set<int> used;

    for (auto& p : s.playlist)
        used.insert (p.track);

    int track = 0;

    while (used.count (track) > 0)
        ++track;

    return track;
}

int makeFreeTrack (Song& s)
{
    const auto track = getFreeTrack (s);

    if (track == (int) s.tracks.size())
        s.tracks.push_back ({});

    return track;
}

static void renumberTracks (Song& s, const std::function<int (int)>& newIndex)
{
    for (auto& p : s.playlist)
        p.track = newIndex (p.track);
}

void insertTrack (Song& s, int before)
{
    s.tracks.insert (s.tracks.begin() + before, Track());
    renumberTracks (s, [=] (int t) { return t >= before ? t + 1 : t; });
}

void removeTrack (Song& s, int track)
{
    if (s.tracks.size() <= 1)
        return;

    std::erase_if (s.playlist, [track] (auto& p) { return p.track == track; });
    s.tracks.erase (s.tracks.begin() + track);
    renumberTracks (s, [=] (int t) { return t > track ? t - 1 : t; });
}

void moveTrack (Song& s, int from, int to)
{
    to = std::clamp (to, 0, (int) s.tracks.size() - 1);
    auto moved = std::move (s.tracks[(size_t) from]);
    s.tracks.erase (s.tracks.begin() + from);
    s.tracks.insert (s.tracks.begin() + to, std::move (moved));
    renumberTracks (s, [=] (int t) { return t == from ? to : from < t && t <= to ? t - 1 : to <= t && t < from ? t + 1 : t; });
}

bool sliceClip (Song& s, int id, double beat)
{
    const auto it = std::find_if (s.playlist.begin(), s.playlist.end(), [id] (auto& p) { return p.id == id; });

    if (it == s.playlist.end() || beat > maxSongBeats || beat <= it->startBeat + shortestNote || beat >= it->startBeat + getLength (s, *it) - shortestNote)
        return false;

    auto second = *it;
    const auto first = fromBeats (s, *it, beat - it->startBeat), whole = fromBeats (s, *it, getLength (s, *it));
    second.id = getFreeId (s.playlist);
    second.startBeat = beat;
    second.offset += first;
    second.length = second.length > 0.0 ? whole - first : 0.0;
    it->length = first;
    s.playlist.insert (it + 1, second);     // what is made later counts more where clips lie on top of each other
    return true;
}

bool setAudioTempo (Song& s, int audio, double bpm)
{
    if (audio < 0 || audio >= (int) s.audio.size() || ! (bpm == 0.0 || (bpm >= minBpm && bpm <= maxBpm)))
        return false;

    // The clips of this sound, in order, with where they end now: in the song, and in the file
    struct Clip { Placement* placement; double end, endInFile; };
    std::vector<Clip> clips;

    for (auto& p : s.playlist)
        if (p.kind == Placement::Kind::audio && p.item == audio)
        {
            const auto length = getLength (s, p);
            clips.push_back ({ &p, p.startBeat + length, p.offset + fromBeats (s, p, length) });
        }

    std::stable_sort (clips.begin(), clips.end(), [] (auto& a, auto& b) { return std::tie (a.placement->track, a.placement->startBeat) < std::tie (b.placement->track, b.placement->startBeat); });

    // And which one each of them follows. Copies of a loop can lie on top of each other, so first the pieces of a cut find the one
    // that they go on from in the file. Then each of the others can follow one that nothing follows yet.
    constexpr double close = 1.0e-4;
    std::vector<int> byEnd (clips.size()), before (clips.size(), -1);
    std::vector<bool> isFollowed (clips.size());
    std::iota (byEnd.begin(), byEnd.end(), 0);
    const auto getEnd = [&] (int c) { return std::pair (clips[(size_t) c].placement->track, clips[(size_t) c].end); };
    std::sort (byEnd.begin(), byEnd.end(), [&] (int a, int b) { return getEnd (a) < getEnd (b); });

    const auto findBefore = [&] (size_t i, auto&& isRight)
    {
        const auto& p = *clips[i].placement;
        int numTried = 0, last = -1;

        for (auto it = std::lower_bound (byEnd.begin(), byEnd.end(), std::pair (p.track, p.startBeat - close), [&] (int c, auto& wanted) { return getEnd (c) < wanted; });
             it != byEnd.end() && getEnd (*it) < std::pair (p.track, p.startBeat + close) && ++numTried < 1000; ++it)
            if (*it > last && *it < (int) i && isRight ((size_t) *it))
                last = *it;

        return last;
    };

    for (size_t i = 0; i < clips.size(); ++i)
        if ((before[i] = findBefore (i, [&] (size_t c) { return std::abs (clips[c].endInFile - clips[i].placement->offset) < close; })) >= 0)
            isFollowed[(size_t) before[i]] = true;

    for (size_t i = 0; i < clips.size(); ++i)
        if (before[i] < 0 && (before[i] = findBefore (i, [&] (size_t c) { return ! isFollowed[c]; })) >= 0)
            isFollowed[(size_t) before[i]] = true;

    s.audio[(size_t) audio].bpm = bpm;

    for (size_t i = 0; i < clips.size(); ++i)
        if (before[i] >= 0)
        {
            const auto& last = *clips[(size_t) before[i]].placement;
            clips[i].placement->startBeat = std::min (maxSongBeats, last.startBeat + getLength (s, last));
        }

    return true;
}

bool stretchClip (Song& s, int id, double beats)
{
    const auto it = std::find_if (s.playlist.begin(), s.playlist.end(), [id] (auto& p) { return p.id == id; });

    if (it == s.playlist.end() || it->kind != Placement::Kind::audio)
        return false;

    const auto seconds = fromBeats (s, *it, getLength (s, *it));
    return seconds > 0.0 && beats > 0.0 && setAudioTempo (s, it->item, beats * 60.0 / seconds);
}

void trimClips (Song& s, const Ids& selected, double startBeats, double endBeats, double shortest)
{
    for (auto& p : s.playlist)
    {
        if (selected.count (p.id) == 0)
            continue;

        const auto offset = toBeats (s, p, p.offset), length = getLength (s, p), full = toBeats (s, p, getFullLength (s, p));

        // Something is always left of it, and it never gets longer than what it plays.
        const auto least = std::max (shortestClip, std::min (shortest, length));
        const auto start = std::clamp (startBeats, std::max (-offset, -p.startBeat), std::clamp (length - least, 0.0, maxSongBeats - p.startBeat));
        const auto end = std::clamp (length + endBeats, start + least, std::max (start + least, full - offset));
        p.startBeat += start;
        p.offset = std::max (0.0, fromBeats (s, p, offset + start));
        p.length = isAt (offset + end, full) ? 0.0 : fromBeats (s, p, end - start);
    }
}

void removeUnusedAudio (Song& s)
{
    removeItems (s, s.audio, Placement::Kind::audio, [used = findUsed (s, Placement::Kind::audio)] (int i) { return used.count (i) == 0; });
}

/** Finds what a clip plays: the same thing in the same place, or anywhere, or else it is put in again. */
template <typename Item>
static int findOrAdd (std::vector<Item>& items, const std::vector<Item>& copied, int index)
{
    const auto& wanted = copied[(size_t) index];

    if (index < (int) items.size() && items[(size_t) index] == wanted)
        return index;

    if (const auto it = std::find (items.begin(), items.end(), wanted); it != items.end())
        return (int) (it - items.begin());

    // Edited since it was copied
    for (auto i : { index, 0 })
        for (; i < (int) items.size(); ++i)
            if (items[(size_t) i].name == wanted.name)
                return i;

    items.push_back (wanted);
    return (int) items.size() - 1;
}

Ids pasteClips (Song& s, Clipboard clipboard)
{
    auto& copied = clipboard.clips;
    std::erase_if (copied, [&] (auto& c)
    {
        return c.track < 0 || c.track >= (int) s.tracks.size()
                || (c.kind == Placement::Kind::automation && ! exists (s, clipboard.automation[(size_t) c.item].target));
    });

    if (copied.empty())
        return {};

    // A pattern can have notes for channels that are gone.
    for (auto& p : clipboard.patterns)
    {
        std::erase_if (p.notesByChannel, [&] (auto& entry) { return entry.first >= (int) s.channels.size(); });
        std::erase_if (p.wheels, [&] (auto& entry) { return entry.first.first >= (int) s.channels.size(); });
    }

    for (auto& a : clipboard.audio)
        a.insert = a.insert < (int) s.inserts.size() ? a.insert : 0;

    for (auto& c : copied)
        c.item = c.kind == Placement::Kind::audio ? findOrAdd (s.audio, clipboard.audio, c.item)
                    : c.kind == Placement::Kind::automation ? findOrAdd (s.automation, clipboard.automation, c.item) : findOrAdd (s.patterns, clipboard.patterns, c.item);

    double start = copied.front().startBeat, end = 0.0;

    for (auto& c : copied)
    {
        start = std::min (start, c.startBeat);
        end = std::max (end, c.startBeat + getLength (s, c));
    }

    // The copy starts at the same place in a bar as the original.
    const auto span = std::max (beatsPerBar, std::ceil ((end - start) / beatsPerBar - tiny) * beatsPerBar);
    double offset = 0.0;

    const auto isTaken = [&]
    {
        return std::any_of (copied.begin(), copied.end(), [&] (auto& c)
        {
            return std::any_of (s.playlist.begin(), s.playlist.end(), [&] (auto& p)
            {
                return p.track == c.track && p.kind == c.kind && p.item == c.item && isAt (p.startBeat, c.startBeat + offset);
            });
        });
    };

    while (isTaken())
        offset += span;

    Ids result;

    auto id = getFreeId (s.playlist);

    for (auto c : copied)
    {
        c.id = id++;
        c.startBeat += offset;

        if (c.startBeat > maxSongBeats)
            continue;

        result.insert (c.id);
        s.playlist.push_back (c);
    }

    return result;
}

//==============================================================================
int makeUnique (Song& s, const Ids& ids)
{
    std::map<Placement::Kind, std::set<int>> items;

    for (auto& p : s.playlist)
        if (ids.count (p.id) > 0)
            items[p.kind].insert (p.item);

    const auto use = [&] (Placement::Kind kind, int old, int copy)
    {
        for (auto& p : s.playlist)
            if (p.kind == kind && p.item == old && ids.count (p.id) > 0)
                p.item = copy;
    };

    const auto copyAll = [&] (auto& list, Placement::Kind kind)
    {
        for (auto i : items[kind])
        {
            auto copy = list[(size_t) i];
            copy.name = makeCopyName (copy.name);
            list.push_back (std::move (copy));
            use (kind, i, (int) list.size() - 1);
        }
    };
    copyAll (s.audio, Placement::Kind::audio);
    copyAll (s.automation, Placement::Kind::automation);
    const auto& patterns = items[Placement::Kind::pattern];
    int result = -1;

    // From the end, because a copy moves the patterns after it.
    for (auto it = patterns.rbegin(); it != patterns.rend(); ++it)
    {
        const auto copy = clonePattern (s, *it);
        result = result < 0 ? copy : result + 1;
        use (Placement::Kind::pattern, *it, copy);
    }

    return result;
}

void removeInsert (Song& s, int insert)
{
    if (s.inserts.size() <= 1 || insert < 0 || insert >= (int) s.inserts.size())
        return;

    s.inserts.erase (s.inserts.begin() + insert);

    const auto update = [insert] (auto& item) { item.insert = item.insert == insert ? 0 : item.insert > insert ? item.insert - 1 : item.insert; };
    std::for_each (s.channels.begin(), s.channels.end(), update);
    std::for_each (s.audio.begin(), s.audio.end(), update);

    for (auto& a : s.automation)
        if (a.target.kind == Target::Kind::insertVolume || a.target.kind == Target::Kind::insertPan)
            a.target.index = a.target.index == insert ? -1 : a.target.index > insert ? a.target.index - 1 : a.target.index;

    removeLostAutomation (s);
}

//==============================================================================
bool exists (const Song& s, const Target& t)
{
    const auto isIn = [&t] (auto& list) { return t.index >= 0 && t.index < (int) list.size(); };

    switch (t.kind)
    {
        case Target::Kind::masterVolume:        return true;
        case Target::Kind::insertVolume:
        case Target::Kind::insertPan:           return isIn (s.inserts);
        case Target::Kind::channelVolume:
        case Target::Kind::channelPan:          return isIn (s.channels);
        case Target::Kind::plugin:              break;
    }

    return findPlugin (s, t.index) != nullptr;
}

void removeLostAutomation (Song& s)
{
    removeItems (s, s.automation, Placement::Kind::automation, [&s] (int i) { return ! exists (s, s.automation[(size_t) i].target); });
}

void removeUnusedAutomation (Song& s)
{
    removeItems (s, s.automation, Placement::Kind::automation, [used = findUsed (s, Placement::Kind::automation)] (int i) { return used.count (i) == 0; });
}

double getStaticValue (const Song& s, const Target& t)
{
    const auto fromPan = [] (double pan) { return (pan + 1.0) / 2.0; };

    switch (t.kind)
    {
        case Target::Kind::masterVolume:        return toFader (s.masterDb);
        case Target::Kind::insertVolume:        return toFader (s.inserts[(size_t) t.index].volumeDb);
        case Target::Kind::insertPan:           return fromPan (s.inserts[(size_t) t.index].pan);
        case Target::Kind::channelVolume:       return toFader (s.channels[(size_t) t.index].volumeDb);
        case Target::Kind::channelPan:          return fromPan (s.channels[(size_t) t.index].pan);
        case Target::Kind::plugin:              break;
    }

    return 0.0;
}

int addPoint (std::vector<Point>& points, Point p)
{
    p.beat = std::clamp (p.beat, 0.0, maxSongBeats);
    p.value = std::clamp (p.value, 0.0, 1.0);
    const auto index = std::upper_bound (points.begin(), points.end(), p.beat, [] (double b, auto& q) { return b < q.beat; }) - points.begin();

    // In the middle of a step, the rest of it is still a step.
    if (index > 0 && points[(size_t) index - 1].bend == hold)
        p.bend = hold;

    points.insert (points.begin() + index, p);
    return (int) index;
}

void movePoint (std::vector<Point>& points, int index, double beat, double value)
{
    const auto i = (size_t) index;
    const auto low = i > 0 ? points[i - 1].beat : 0.0, high = i + 1 < points.size() ? points[i + 1].beat : maxSongBeats;
    points[i].beat = std::clamp (beat, low, high);
    points[i].value = std::clamp (value, 0.0, 1.0);
}

std::vector<Plugin>& getEffects (Song& s, int insert)
{
    return insert >= 0 && insert < (int) s.inserts.size() ? s.inserts[(size_t) insert].effects : s.masterEffects;
}

const std::vector<Plugin>& getEffects (const Song& s, int insert)
{
    return insert >= 0 && insert < (int) s.inserts.size() ? s.inserts[(size_t) insert].effects : s.masterEffects;
}

int getFreePluginId (const Song& s)
{
    int id = 0;
    forEachPlugin (s, [&id] (auto& p) { id = std::max (id, p.id); });
    return id + 1;
}

Plugin* findPlugin (Song& s, int id)
{
    Plugin* found = nullptr;
    forEachPlugin (s, [&] (Plugin& p) { found = p.id == id ? &p : found; });
    return found;
}

const Plugin* findPlugin (const Song& s, int id)        { return findPlugin (const_cast<Song&> (s), id); }

int takeInsert (Song& s, const std::string& name)
{
    const auto isUsed = [&s] (int i)
    {
        const auto isHere = [i] (auto& x) { return x.insert == i; };
        return std::any_of (s.channels.begin(), s.channels.end(), isHere) || std::any_of (s.audio.begin(), s.audio.end(), isHere)
                || std::any_of (s.automation.begin(), s.automation.end(), [i] (auto& a) { return a.target.index == i && (a.target.kind == Target::Kind::insertVolume || a.target.kind == Target::Kind::insertPan); });
    };
    const auto count = (int) s.inserts.size();

    for (int i = 0; i < count; ++i)
        if (s.inserts[(size_t) i].name == name && ! isUsed (i))
            return i;

    for (int i = 0; i < count; ++i)
        if (s.inserts[(size_t) i] == Insert() && ! isUsed (i))
        {
            s.inserts[(size_t) i].name = name;
            return i;
        }

    if (s.inserts.size() >= maxInserts)
        return 0;

    s.inserts.push_back ({ name });
    return count;
}

//==============================================================================
Song createEmptySong()
{
    Song s;
    s.bpm = 130.0;
    s.masterDb = -3.0;

    s.inserts.resize (16);
    s.channels = { { "Kick", 0, "kick" }, { "Clap", 1, "clap" }, { "Hat", 2, "hat" }, { "Snare", 3, "snare" } };
    s.patterns = { { "Pattern 1", beatsPerBar, {}, 0 } };

    s.tracks.resize (20);

    return s;
}
}
