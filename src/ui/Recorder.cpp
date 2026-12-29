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

    if (w == What::notes)
        audio.close();
    else if (armed && ! openInput())
        armed = false;

    changed();
}

AudioRecorder::Input Recorder::getInput() const
{
    return { settings.getValue ("recordDevice"), juce::jlimit (0, 63, settings.getIntValue ("recordChannel")), settings.getBoolValue ("recordStereo") };
}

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
    if (session.isPlayWanted())
    {
        finish();
        session.pause();
    }
    else
    {
        play();
    }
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
    setArmed (false);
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

    take = std::make_unique<Take>();
    take->isAudio = isAudio;
    take->isSong = session.isSongMode();
    take->start = take->lastPosition = session.getPosition();

    if (take->isSong)
    {
        session.setPlayingOn (true);

        if (withCountIn)
        {
            session.playFrom (take->start - song::beatsPerBar);
            session.setCountIn (take->start - song::beatsPerBar, take->start - 0.5);
            take->lastPosition = take->start - song::beatsPerBar;
        }
    }
    else if (withCountIn)
    {
        // The last bar of the pattern counts in, with what is in it, and the recording starts when it comes round.
        const auto length = session.getSong().patterns[(size_t) session.getPattern()].lengthBeats;
        const auto from = juce::jmax (0.0, length - song::beatsPerBar);
        take->firstPass = 1;
        take->lastPosition = from;
        session.playFrom (from);
        session.setCountIn (from, length - 0.5);
    }

    if (isAudio)
    {
        take->track = actions::getFreeTrack (session.getSong());

        if (! startFile())
        {
            take = nullptr;
            armed = false;
            session.setCountIn (0.0, 0.0);
            session.setPlayingOn (false);
            session.pause();
            return changed();
        }
    }

    if (! session.isPlayWanted())
        session.play();

    changed();
}

bool Recorder::startFile()
{
    auto folder = getFolder != nullptr ? getFolder() : juce::File();

    if (folder == juce::File())
        folder = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("SK_DAW").getChildFile ("Opptak");

    for (int i = 1; take->file == juce::File() || take->file.exists(); ++i)
        take->file = folder.getChildFile ("Opptak " + juce::String (i) + ".wav");

    const auto result = audio.start (take->file, session.getOutputDelay());

    if (result.failed())
        tell (juce::String::fromUTF8 ("Får ikke tatt opp lyd.\n\n") + result.getErrorMessage());

    return result.wasOk();
}

/** Puts what has been recorded in the playlist. What came before the start, like the count-in, stays in the file and can be pulled out. */
void Recorder::finishFile()
{
    struct Part { double songStart, fileStart, length; };
    std::vector<Part> parts;
    const auto from = session.toSeconds (take->start);
    session.liveClip.reset();

    for (auto& p : audio.stop())
        if (const auto cut = juce::jmax (0.0, from - p.songStart); p.length - cut > 0.05)
            parts.push_back ({ p.songStart + cut, p.fileStart + cut, p.length - cut });

    if (parts.empty())
    {
        take->file.deleteFile();
        return;
    }

    session.beginGesture();
    const auto clip = actions::addAudio (session, take->file.getFullPathName().toStdString(), take->file.getFileNameWithoutExtension(), 0.0, take->track, "Opptak");

    // Usually one part. More if playback jumped, because then the file is not from one place in the song.
    session.change ([&] (song::Song& s)
    {
        const auto it = std::find_if (s.playlist.begin(), s.playlist.end(), [clip] (auto& p) { return p.id == clip; });

        if (it == s.playlist.end())
            return;

        const auto model = *it;
        const auto fileLength = s.audio[(size_t) model.item].seconds;
        s.playlist.erase (it);

        for (auto& part : parts)
        {
            auto p = model;
            p.id = song::getFreeId (s.playlist);
            p.startBeat = juce::jlimit (0.0, song::maxSongBeats, session.toBeats (part.songStart));
            p.offset = part.fileStart;
            p.length = part.fileStart + part.length > fileLength - 0.001 ? 0.0 : part.length;
            s.playlist.push_back (p);
        }
    });
    session.endGesture();
}

/** Shows the sound while it comes in, so that the user can see that something is recorded. */
void Recorder::updateLiveClip (double position)
{
    if (! session.liveClip)
    {
        session.liveClip = Session::LiveClip { take->track, take->start, take->start, {} };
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

void Recorder::finish()
{
    if (take == nullptr)
        return;

    playheadMoved();        // what came since the last time

    if (take == nullptr)
        return;

    const auto length = session.getSong().patterns[(size_t) session.getPattern()].lengthBeats;

    // Keys that are still down end here.
    for (const auto held = take->held; auto& [key, note] : held)
        endNote (key.first, key.second, session.getPosition(), take->pass, length);

    writeNotes (0.0, true);

    if (take->isAudio)
        finishFile();

    take = nullptr;
    session.setCountIn (0.0, 0.0);
    session.setPlayingOn (false);
    session.finishRecording();
    changed();
}

void Recorder::engineWillStop()
{
    // Another song comes, and nothing more goes into this one.
    audio.stop();
    session.liveClip.reset();
    take = nullptr;

    if (std::exchange (armed, false))
        changed();
}

void Recorder::playheadMoved()
{
    if (take == nullptr)
        return;

    if (! session.isPlayWanted())
    {
        // Stopped from somewhere else. The flag first, because finish() comes back here.
        const auto ended = std::exchange (armed, false);
        finish();

        if (ended)
            changed();

        return;
    }

    if (take->isAudio && (audio.isInterrupted() || audio.hasFailed()))
        return goOnAfterProblem();

    const auto clock = session.getLiveInput().getClock();

    if (! clock.isPlaying)
        return;

    const auto position = session.toBeats (clock.seconds);
    const auto length = session.getSong().patterns[(size_t) session.getPattern()].lengthBeats;

    if (! take->isSong && position < take->lastPosition - 0.05)
        ++take->pass;

    take->lastPosition = position;

    for (auto& event : session.getLiveInput().takeEvents())
        if (! take->isAudio)
            handleEvent (event, clock, length);

    if (! take->hasBegun && (take->isSong ? position >= take->start - 0.01 : take->pass >= take->firstPass))
    {
        take->hasBegun = true;
        session.setCountIn (0.0, 0.0);
        changed();
    }

    if (take->isAudio && take->hasBegun)
        updateLiveClip (position);

    writeNotes (position, false);
}

/** The sound card came or went, or the disk is full. What has been recorded so far is kept. */
void Recorder::goOnAfterProblem()
{
    const bool isFull = audio.hasFailed();
    finishFile();
    take->file = juce::File();
    take->start = juce::jmax (take->start, session.getPosition());

    if (! isFull && audio.isOpen())
        if (startFile())
            return;

    armed = false;
    take = nullptr;
    session.setCountIn (0.0, 0.0);
    session.setPlayingOn (false);
    session.pause();
    changed();
    tell (juce::String::fromUTF8 (isFull ? "Opptaket stoppet, for filen kan ikke skrives. Er disken full?" : "Opptaket stoppet, for lydkortet forsvant.")
            + juce::String::fromUTF8 ("\n\nDet som var tatt opp til da, ligger i playlisten."));
}

void Recorder::handleEvent (const LiveInput::Event& e, const LiveClock::Reading& clock, double length)
{
    // Whoever plays follows what comes out of the speakers, and that is behind the engine.
    auto beat = session.toBeats (clock.seconds + (e.time - clock.time) / 1000.0 - session.getOutputDelay());
    auto pass = take->pass;

    if (! take->isSong)
    {
        while (beat < 0.0)      { beat += length; --pass; }
        while (beat >= length)  { beat -= length; ++pass; }
    }

    if (e.velocity == 0)
        return endNote (e.channel, e.pitch, beat, pass, length);

    if (take->isSong)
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

    if (! take->isSong)
    {
        // Late in the last step is early on the first beat of the next round.
        if (note.startBeat >= length)
        {
            note.startBeat = 0.0;
            ++notePass;
        }

        note.lengthBeats = juce::jmin (note.lengthBeats, length - note.startBeat);
    }

    note.lengthBeats = juce::jmax (song::shortestNote, note.lengthBeats);
    take->done.push_back ({ channel, notePass, note });
}

/** Puts notes into the song once the playhead is well past them. Earlier, they would be heard a second time. */
void Recorder::writeNotes (double position, bool all)
{
    std::vector<Take::Done> ready;
    std::erase_if (take->done, [&] (auto& d)
    {
        const bool isPast = all || d.pass < take->pass || position > d.note.startBeat + 0.2;

        if (isPast)
            ready.push_back (d);

        return isPast;
    });

    if (ready.empty())
        return;

    auto pattern = take->isSong ? take->pattern : session.getPattern();

    session.record ([&] (song::Song& s)
    {
        if (pattern < 0)
        {
            // A pattern of its own, on the first track that nothing is on, from the start of the bar.
            pattern = song::isEmpty (s.patterns[(size_t) session.getPattern()]) ? session.getPattern() : song::findEmptyPattern (s, session.getPattern());
            take->patternStart = std::floor (take->start / song::beatsPerBar) * song::beatsPerBar;
            s.playlist.push_back ({ song::getFreeId (s.playlist), pattern, take->patternStart, actions::getFreeTrack (s) });
        }

        auto& target = s.patterns[(size_t) pattern];

        for (auto& d : ready)
        {
            auto note = d.note;

            if (take->isSong)
                note.startBeat -= take->patternStart;

            if (d.channel < (int) s.channels.size())
                target.notesByChannel[d.channel].push_back (note);
        }

        song::growToFit (target);
    });

    if (take->isSong && take->pattern < 0)
    {
        take->pattern = pattern;
        session.selectPattern (pattern);
    }
}
}
