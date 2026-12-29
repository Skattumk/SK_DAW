// SPDX-License-Identifier: AGPL-3.0-only
#include "SongEdits.h"

#include <cctype>
#include <cmath>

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
        }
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
}

bool isEmpty (const Pattern& p)
{
    return std::all_of (p.notesByChannel.begin(), p.notesByChannel.end(), [] (auto& entry) { return entry.second.empty(); });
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

void fillSteps (Pattern& p, int channel, int every)
{
    auto& notes = p.notesByChannel[channel];
    notes.clear();

    for (int step = 0; step * 0.25 < p.lengthBeats - tiny; step += std::max (1, every))
        notes.push_back ({ step * 0.25, 0.25, 60, 100 });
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

    return channel + 1;
}

void removeChannel (Song& s, int channel)
{
    if (s.channels.size() <= 1)
        return;

    renumber (s, [=] (int c) { return c == channel ? -1 : c > channel ? c - 1 : c; });
    s.channels.erase (s.channels.begin() + channel);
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

static bool hasItem (const Song& s, const Placement& p)
{
    return p.item >= 0 && p.item < (int) (p.kind == Placement::Kind::audio ? s.audio.size() : s.patterns.size());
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
    s.playlist.push_back (second);
    return true;
}

void trimClips (Song& s, const Ids& selected, double startBeats, double endBeats)
{
    for (auto& p : s.playlist)
    {
        if (selected.count (p.id) == 0)
            continue;

        const auto offset = toBeats (s, p, p.offset), length = getLength (s, p), full = toBeats (s, p, getFullLength (s, p));

        // Something is always left of it, and it never gets longer than what it plays.
        const auto start = std::clamp (startBeats, std::max (-offset, -p.startBeat), std::clamp (length - shortestClip, 0.0, maxSongBeats - p.startBeat));
        const auto end = std::clamp (length + endBeats, start + shortestClip, std::max (start + shortestClip, full - offset));
        p.startBeat += start;
        p.offset = std::max (0.0, fromBeats (s, p, offset + start));
        p.length = isAt (offset + end, full) ? 0.0 : fromBeats (s, p, end - start);
    }
}

void removeUnusedAudio (Song& s)
{
    for (int i = (int) s.audio.size(); --i >= 0;)
    {
        const auto isAudio = [] (auto& p) { return p.kind == Placement::Kind::audio; };

        if (std::any_of (s.playlist.begin(), s.playlist.end(), [&] (auto& p) { return isAudio (p) && p.item == i; }))
            continue;

        s.audio.erase (s.audio.begin() + i);

        for (auto& p : s.playlist)
            if (isAudio (p) && p.item > i)
                --p.item;
    }
}

Ids pasteClips (Song& s, const std::vector<Placement>& all)
{
    auto copied = all;
    std::erase_if (copied, [&] (auto& c) { return ! hasItem (s, c) || c.track < 0 || c.track >= (int) s.tracks.size(); });

    if (copied.empty())
        return {};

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
    std::set<int> patterns, audio;

    for (auto& p : s.playlist)
        if (ids.count (p.id) > 0)
            (p.kind == Placement::Kind::audio ? audio : patterns).insert (p.item);

    const auto use = [&] (Placement::Kind kind, int old, int copy)
    {
        for (auto& p : s.playlist)
            if (p.kind == kind && p.item == old && ids.count (p.id) > 0)
                p.item = copy;
    };

    for (auto i : audio)
    {
        auto copy = s.audio[(size_t) i];
        copy.name = makeCopyName (copy.name);
        s.audio.push_back (std::move (copy));
        use (Placement::Kind::audio, i, (int) s.audio.size() - 1);
    }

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

//==============================================================================
Song createEmptySong()
{
    Song s;
    s.bpm = 130.0;
    s.masterDb = -3.0;

    for (auto* name : { "Trommer", "Bass", "Keys", "Lead" })
        s.inserts.push_back ({ name });

    s.channels = { { "Kick", 0, "kick" }, { "Clap", 0, "clap" }, { "Hat", 0, "hat" }, { "Snare", 0, "snare" } };
    s.patterns = { { "Pattern 1", beatsPerBar, {}, 0 } };

    for (int i = 1; i <= 20; ++i)
        s.tracks.push_back ({ "Spor " + std::to_string (i) });

    return s;
}
}
