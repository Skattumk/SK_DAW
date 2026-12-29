// SPDX-License-Identifier: AGPL-3.0-only
#include "Actions.h"
#include "Recorder.h"

namespace ui
{
namespace
{
    /** Someone who comes in a little early on the first beat means the first beat. */
    constexpr double early = 0.25;
}

Recorder::Recorder (Session& s, juce::PropertiesFile& f) : session (s), settings (f), audio (s.getEngine(), s.getLiveInput())
{
    session.addListener (this);
}

Recorder::~Recorder()
{
    session.liveClip.reset();
    session.removeListener (this);
}

//==============================================================================
std::optional<Recorder::What> Recorder::getWhat() const
{
    const auto text = settings.getValue ("recordWhat");
    return text == "audio" ? std::optional (What::audio) : text == "notes" ? std::optional (What::notes) : std::nullopt;
}

void Recorder::setWhat (What w)
{
    finish();
    settings.setValue ("recordWhat", w == What::audio ? "audio" : "notes");

    // For notes, the input is closed in playheadMoved().
    if (w == What::audio && armed && ! openInput())
        armed = false;

    changed();
}

AudioRecorder::Input Recorder::getInput() const
{
    return { settings.getValue ("recordDevice"), juce::jlimit (0, 63, settings.getIntValue ("recordChannel")), settings.getBoolValue ("recordStereo") };
}

juce::String Recorder::getInsertName() const        { return settings.getValue ("recordInsert", "Opptak"); }

void Recorder::setInput (const AudioRecorder::Input& input)
{
    finish();
    settings.setValue ("recordDevice", input.device);
    settings.setValue ("recordChannel", input.channel);
    settings.setValue ("recordStereo", input.stereo);

    if (armed && getWhat() == What::audio && ! openInput())
        armed = false;

    changed();
}

void Recorder::tell (const juce::String& problem)
{
    if (onProblem != nullptr)
        onProblem (problem);
}

bool Recorder::openInput()
{
    const auto result = audio.open (getInput());

    if (result.failed())
        tell (juce::String::fromUTF8 ("Får ikke åpnet inngangen til opptak.\n\n") + result.getErrorMessage()
                + juce::String::fromUTF8 ("\n\nHøyreklikk på opptaksknappen for å velge en annen. I Windows må apper også ha lov til å bruke mikrofonen: Innstillinger > Personvern > Mikrofon."));

    return result.wasOk();
}

/** While something is dragged, the song belongs to the mouse. */
void Recorder::whenFree (std::function<void()> f)
{
    if (session.isInGesture())
        waiting.push_back (std::move (f));
    else
        f();
}

double Recorder::getPatternLength() const       { return session.getSong().patterns[(size_t) session.getPattern()].lengthBeats; }

//==============================================================================
void Recorder::setArmed (bool on)
{
    if (armed == on)
        return;

    if (on && getWhat() == What::audio && ! openInput())
        return changed();

    armed = on;

    if (! armed)
        finish();
    else if (session.isPlaying())
        begin (false);

    changed();
}

void Recorder::togglePlay()
{
    if (! session.isPlayWanted())
        return play();

    finish();
    session.pause();
}

void Recorder::play()
{
    if (armed && ! session.isPlayWanted())
        begin (hasCountIn());
    else
        session.play();
}

void Recorder::stop()
{
    finish();
    session.stop();
}

/** Without a count-in, playback goes on from where it is. */
void Recorder::begin (bool withCountIn)
{
    finish();
    session.getLiveInput().takeEvents();        // what was played before does not count
    const bool isAudio = getWhat() == What::audio;

    // A pattern has nowhere to put a sound that is longer than itself.
    if (isAudio)
        session.setSongMode (true);

    const auto position = session.getPosition();
    take = std::make_unique<Take>();
    take->isAudio = isAudio;
    take->start = take->lastPosition = position;
    take->destination.isSong = session.isSongMode();
    recordInto (session.getPattern());

    if (session.isSongMode())
    {
        session.setPlayingOn (true);

        if (withCountIn)
        {
            session.playFrom (position - song::beatsPerBar);
            session.setCountIn (position - song::beatsPerBar, position - 0.5);
            take->lastPosition = position - song::beatsPerBar;
        }
    }
    else if (withCountIn)
    {
        // The last bar of the pattern counts in, with what is in it, and the recording starts when it comes round.
        const auto length = getPatternLength();
        const auto from = juce::jmax (0.0, length - song::beatsPerBar);
        take->firstPass = 1;
        take->lastPosition = from;
        session.playFrom (from);
        session.setCountIn (from, length - 0.5);
    }

    if (isAudio)
    {
        muteLastTake();
        take->sound.track = song::getFreeTrack (session.getSong());

        if (! startFile())
        {
            armed = false;
            finish();
            session.pause();
            return;
        }
    }

    if (! session.isPlayWanted())
        session.play();

    changed();
}

void Recorder::finish()
{
    if (take == nullptr || isFinishing)
        return;

    {
        const juce::ScopedValueSetter<bool> setter (isFinishing, true);

        if (session.isPlayWanted())
            update();               // what came since the last time
    }

    // It may have ended by itself.
    if (take == nullptr)
        return;

    if (take->isAudio)
    {
        finishFile();
    }
    else
    {
        endHeldNotes();
        whenFree ([this, destination = take->destination, notes = std::move (take->done)] () mutable { insert (destination, notes); });
    }

    take = nullptr;
    session.setCountIn (0.0, 0.0);
    session.setPlayingOn (false);
    whenFree ([this] { session.finishRecording(); });
    changed();
}

void Recorder::engineWillStop()
{
    // Another song comes, and nothing more goes into this one.
    audio.stop();
    session.liveClip.reset();
    waiting.clear();
    take = nullptr;
    last = {};

    if (std::exchange (armed, false))
        changed();
}

void Recorder::playheadMoved()
{
    if (! waiting.empty() && ! session.isInGesture())
        for (auto& f : std::exchange (waiting, {}))
            f();

    // Not in the middle of the song, because the sound stops for a moment.
    if (audio.shouldClose() && take == nullptr && ! session.isPlayWanted() && (! armed || getWhat() != What::audio))
        audio.close();

    if (take == nullptr || isFinishing)
        return;

    // Stopped from somewhere else
    if (! session.isPlayWanted())
        return finish();

    update();
}

void Recorder::recordInto (int pattern)
{
    const auto& patterns = session.getSong().patterns;
    take->destination.pattern = pattern;
    take->pattern = patterns[(size_t) pattern];
    take->numPatterns = patterns.size();
}

/** Patterns get other numbers when one is cloned or removed. */
void Recorder::songChanged()
{
    if (take == nullptr || take->destination.isSong)
        return;

    const auto& patterns = session.getSong().patterns;
    auto& index = take->destination.pattern;

    if (std::exchange (take->numPatterns, patterns.size()) != patterns.size()
         && ! (index < (int) patterns.size() && patterns[(size_t) index].name == take->pattern.name))
    {
        const auto it = std::find (patterns.begin(), patterns.end(), take->pattern);
        index = it != patterns.end() ? (int) (it - patterns.begin()) : -1;
    }

    if (index >= 0 && index < (int) patterns.size())
        take->pattern = patterns[(size_t) index];
}

/** Another pattern, or from the pattern to the song. */
void Recorder::selectionChanged()
{
    if (take == nullptr || isFinishing)
        return;

    auto& to = take->destination;

    if (session.isSongMode() != to.isSong)
    {
        armed = false;
        return finish();
    }

    if (to.isSong || session.getPattern() == to.pattern)
        return;

    // What was played belongs to the pattern it was played in.
    endHeldNotes();
    whenFree ([this, destination = to, notes = std::exchange (take->done, {})] () mutable { insert (destination, notes); });
    recordInto (session.getPattern());
}

void Recorder::update()
{
    if (take->isAudio)
    {
        addPieces();

        if (audio.isInterrupted() || audio.hasFailed())
            return goOnAfterProblem();
    }

    const auto clock = session.getLiveInput().getClock();

    if (! clock.isPlaying)
        return;

    const auto position = session.toBeats (clock.seconds);
    const auto length = getPatternLength();

    if (! take->destination.isSong && position < take->lastPosition - 0.05)
        ++take->pass;

    take->lastPosition = position;

    for (auto& event : session.getLiveInput().takeEvents())
        if (! take->isAudio)
            handleEvent (event, clock, length);

    if (! take->hasBegun && (take->destination.isSong ? position >= take->start - 0.01 : take->pass >= take->firstPass))
    {
        take->hasBegun = true;
        session.setCountIn (0.0, 0.0);
        changed();
    }

    if (take->isAudio && take->hasBegun)
        updateLiveClip (position);

    writeNotes (position);
}

//==============================================================================
// Notes

void Recorder::handleEvent (const LiveInput::Event& e, const LiveClock::Reading& clock, double length)
{
    // Whoever plays follows what comes out of the speakers, and that is behind the engine.
    auto beat = session.toBeats (clock.seconds + (e.time - clock.time) / 1000.0 - session.getOutputDelay());
    auto pass = take->pass;

    if (! take->destination.isSong)
    {
        while (beat < 0.0)      { beat += length; --pass; }
        while (beat >= length)  { beat -= length; ++pass; }
    }

    if (e.velocity == 0)
        return endNote (e.channel, e.pitch, beat, pass, length);

    if (take->destination.isSong)
    {
        if (beat < take->start - early)
            return;

        beat = juce::jmax (beat, take->start);
    }
    else if (pass < take->firstPass)
    {
        if (pass < take->firstPass - 1 || beat < length - early)
            return;

        beat = 0.0;
        pass = take->firstPass;
    }

    endNote (e.channel, e.pitch, beat, pass, length);
    take->held[{ e.channel, e.pitch }] = { beat, pass, e.velocity };
}

void Recorder::endNote (int channel, int pitch, double beat, int pass, double length)
{
    const auto it = take->held.find ({ channel, pitch });

    if (it == take->held.end())
        return;

    const auto [start, startPass, velocity] = it->second;
    take->held.erase (it);

    song::Note note { start, beat - start + (pass - startPass) * length, pitch, velocity };

    if (isQuantising())
    {
        note.startBeat = std::round (note.startBeat / step) * step;
        note.lengthBeats = juce::jmax (step, std::round (note.lengthBeats / step) * step);
    }

    auto notePass = startPass;

    if (! take->destination.isSong)
    {
        // Late in the last step is early on the first beat of the next round.
        if (note.startBeat >= length)
        {
            note.startBeat = 0.0;
            ++notePass;
        }

        note.lengthBeats = juce::jmin (note.lengthBeats, length - note.startBeat);
    }

    note.lengthBeats = juce::jlimit (song::shortestNote, song::maxPatternBeats / 2.0, note.lengthBeats);
    take->done.push_back ({ channel, notePass, note });
}

/** Keys that are still down when it stops. */
void Recorder::endHeldNotes()
{
    for (const auto held = take->held; auto& [key, note] : held)
        endNote (key.first, key.second, take->lastPosition, take->pass, getPatternLength());
}

/** Puts notes into the song once the playhead is well past them. Earlier, they would be heard a second time. */
void Recorder::writeNotes (double position)
{
    // They stay here as long as something is dragged.
    if (session.isInGesture())
        return;

    const auto isPast = [&] (const Done& d) { return d.pass < take->pass || position > d.note.startBeat + 0.2; };
    std::vector<Done> ready;
    std::copy_if (take->done.begin(), take->done.end(), std::back_inserter (ready), isPast);

    if (! ready.empty())
    {
        insert (take->destination, ready);
        std::erase_if (take->done, isPast);
    }
}

bool Recorder::insert (Destination& to, const std::vector<Done>& notes)
{
    auto next = to;
    const auto isWritten = session.record ([&] (song::Song& s)
    {
        for (auto& d : notes)
        {
            auto note = d.note;

            if (to.isSong)
            {
                const auto findClip = [&] { return std::find_if (s.playlist.begin(), s.playlist.end(), [&] (auto& p) { return p.id == next.clip && p.kind == song::Placement::Kind::pattern; }); };
                auto clip = findClip();

                // The first note, or the clip has been removed, or the pattern is full.
                if (clip == s.playlist.end() || note.startBeat < next.start || note.startBeat + note.lengthBeats - next.start > song::maxPatternBeats)
                {
                    // From the bar where the recording began, but later when that has been done already
                    const auto from = next.clip == 0 && take != nullptr && note.startBeat - take->start < song::maxPatternBeats / 2.0 ? take->start : note.startBeat;
                    next.start = std::floor (juce::jmin (from, note.startBeat) / song::beatsPerBar) * song::beatsPerBar;
                    next.clip = song::getFreeId (s.playlist);
                    const auto selected = session.getPattern();
                    const auto pattern = song::isEmpty (s.patterns[(size_t) selected]) ? selected : song::findEmptyPattern (s, selected);
                    s.playlist.push_back ({ next.clip, pattern, next.start, song::makeFreeTrack (s) });
                    clip = findClip();
                }

                next.pattern = clip->item;
                note.startBeat -= next.start;
            }

            if (d.channel < (int) s.channels.size() && next.pattern >= 0 && next.pattern < (int) s.patterns.size())
            {
                auto& target = s.patterns[(size_t) next.pattern];

                // The pattern can have been made shorter while it was recorded.
                note.startBeat = juce::jlimit (0.0, song::maxPatternBeats - song::shortestNote, note.startBeat);
                target.notesByChannel[d.channel].push_back (note);
                song::growToFit (target);
            }
        }
    });

    if (! isWritten)
        return false;

    const bool isNew = next.clip != to.clip;
    to = next;

    if (isNew)
        session.selectPattern (to.pattern);

    return true;
}

//==============================================================================
// Sound

/** Another try from the same place. The one before would be heard in the headphones, and then twice in the song. */
void Recorder::muteLastTake()
{
    last.muted.clear();

    if (std::abs (last.start - take->start) > 0.01)
        return;

    session.record ([this] (song::Song& s)
    {
        for (auto& p : s.playlist)
            if (last.clips.count (p.id) > 0 && ! p.mute && p.kind == song::Placement::Kind::audio && s.audio[(size_t) p.item].sound == last.sound)
            {
                p.mute = true;
                last.muted.insert (p.id);
            }
    });
}

void Recorder::unmuteLast()
{
    session.record ([this] (song::Song& s) { for (auto& p : s.playlist) p.mute = p.mute && last.muted.count (p.id) == 0; });
}

bool Recorder::startFile()
{
    auto folder = getFolder != nullptr ? getFolder() : juce::File();
    auto& sound = take->sound;

    if (folder == juce::File())
        folder = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("SK_DAW").getChildFile ("Opptak");

    sound.file = juce::File();
    sound.pieces.clear();
    sound.start = take->start;

    for (int i = 1; sound.file == juce::File() || sound.file.exists(); ++i)
        sound.file = folder.getChildFile ("Opptak " + juce::String (i) + ".wav");

    const auto result = audio.start (sound.file, session.getOutputDelay());

    if (result.failed())
        tell (juce::String::fromUTF8 ("Får ikke tatt opp lyd.\n\n") + result.getErrorMessage());

    return result.wasOk();
}

/** At once, because the tempo can be another one later. */
void Recorder::addPieces()
{
    for (auto& p : audio.takePieces())
        take->sound.pieces.push_back ({ session.toBeats (p.songStart), session.getSong().bpm, p.fileStart });
}

void Recorder::finishFile()
{
    auto& sound = take->sound;
    session.liveClip.reset();
    sound.seconds = audio.stop();
    addPieces();
    whenFree ([this, sound] { insert (sound); });
}

/** What came before the start, like the count-in, stays in the file and can be pulled out. */
void Recorder::insert (const Sound& sound)
{
    struct Part { double beat, offset, length; };
    std::vector<Part> parts;
    const auto bpm = session.getSong().bpm;

    // Usually one. More if playback jumped, because then the file is not from one place in the song.
    for (size_t i = 0; i < sound.pieces.size(); ++i)
    {
        const auto& piece = sound.pieces[i];
        const auto cut = juce::jmax (0.0, sound.start - piece.beat) * 60.0 / piece.bpm;
        const auto end = i + 1 < sound.pieces.size() ? sound.pieces[i + 1].fileStart : sound.seconds;
        const auto beat = juce::jlimit (0.0, song::maxSongBeats, juce::jmax (piece.beat, sound.start));

        // Not on top of each other, which could be when the tempo went up.
        if (! parts.empty() && beat > parts.back().beat)
            parts.back().length = juce::jmin (parts.back().length, (beat - parts.back().beat) * 60.0 / bpm);

        if (end - piece.fileStart - cut > 0.05)
            parts.push_back ({ beat, piece.fileStart + cut, end - piece.fileStart - cut });
    }

    if (parts.empty())
    {
        // Stopped before it began. The try before is wanted after all.
        sound.file.deleteFile();
        return unmuteLast();
    }

    const auto path = sound.file.getFullPathName().toStdString();
    const auto seconds = session.getSeconds (path);
    song::Ids clips;
    const auto isWritten = seconds > 0.0 && session.record ([&] (song::Song& s)
    {
        const auto item = actions::addAudio (s, path, sound.file.getFileNameWithoutExtension(), seconds, getInsertName());

        // There was room on the track when it began.
        const auto from = parts.front().beat, to = parts.back().beat + parts.back().length * bpm / 60.0;
        const bool isFree = sound.track < (int) s.tracks.size() && std::none_of (s.playlist.begin(), s.playlist.end(), [&] (auto& p)
        {
            return p.track == sound.track && p.startBeat < to && p.startBeat + song::getLength (s, p) > from + 0.01;
        });
        const auto track = isFree ? sound.track : song::makeFreeTrack (s);

        for (auto& part : parts)
        {
            song::Placement p;
            p.id = song::getFreeId (s.playlist);
            p.item = item;
            p.kind = song::Placement::Kind::audio;
            p.startBeat = part.beat;
            p.track = track;
            p.offset = part.offset;
            p.length = part.offset + part.length > seconds - 0.001 ? 0.0 : part.length;
            s.playlist.push_back (p);
            clips.insert (p.id);
        }
    });

    if (! isWritten)
    {
        unmuteLast();
        return tell (juce::String::fromUTF8 ("Opptaket kom ikke inn i playlisten. Det som ble tatt opp, ligger her:\n\n") + sound.file.getFullPathName());
    }

    last = { sound.start, path, clips, {} };
}

/** Shows the sound while it comes in, so that the user can see that something is recorded. */
void Recorder::updateLiveClip (double position)
{
    if (! session.liveClip)
    {
        session.liveClip = Session::LiveClip { take->sound.track, take->start, take->start, {} };
        take->peakTime = session.toSeconds (position) - audio.getSeconds();
    }

    auto& clip = *session.liveClip;

    for (auto peak : audio.takePeaks())
    {
        if (const auto beat = session.toBeats (take->peakTime); beat >= take->start)
            clip.peaks.emplace_back (beat, peak);

        take->peakTime += 0.01;
    }

    clip.endBeat = juce::jmax (take->start, position);
}

/** The sound card came or went, or the disk is full. What has been recorded so far is kept. */
void Recorder::goOnAfterProblem()
{
    const bool isFull = audio.hasFailed();
    finishFile();
    take->start = juce::jmax (take->start, session.getPosition());
    take->hasBegun = false;

    if (! isFull && audio.isOpen() && startFile())
        return;

    // The end of finish(), without a file
    take = nullptr;
    armed = false;
    session.setCountIn (0.0, 0.0);
    session.setPlayingOn (false);
    session.pause();
    whenFree ([this] { session.finishRecording(); });
    audio.restoreOutput();
    changed();
    tell (juce::String::fromUTF8 (isFull ? "Opptaket stoppet, for filen kan ikke skrives. Er disken full?" : "Opptaket stoppet, for lydkortet forsvant.")
            + juce::String::fromUTF8 ("\n\nDet som var tatt opp til da, er tatt vare på."));
}
}
