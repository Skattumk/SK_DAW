// SPDX-License-Identifier: AGPL-3.0-only
#include "Export.h"
#include "Theme.h"

#include <set>

namespace ui
{
Export::Export (Session& from, const Options& o, std::function<void (juce::Result)> f)
    : session (&from), options (o), pattern (from.isSongMode() ? -1 : from.getPattern()), onDone (std::move (f)), song (from.getSongForFile()), temporary (o.file)
{
    // Copies that are made now, so that they are ready together
    std::set<std::pair<std::string, double>> known;
    const auto playback = song::forPlayback (song, pattern);
    const auto factory = from.getPluginFactory();

    for (auto& clip : playback.playlist)
        if (clip.kind == song::Placement::Kind::audio)
        {
            const auto& audio = playback.audio[(size_t) clip.item];
            const auto speed = song::getSpeed (playback, audio);

            if (const auto file = factory.getFile (audio.sound); audio.keepsPitch && std::abs (speed - 1.0) > 1.0e-9 && file.existsAsFile() && known.insert ({ audio.sound, speed }).second)
                copies.emplace_back (audio.name, factory.getStretched (file, speed));
        }

    from.addListener (this);
    timerCallback();

    if (session != nullptr)
        startTimer (50);
}

void Export::timerCallback()
{
    using State = stretcher::Copy::State;

    if (std::any_of (copies.begin(), copies.end(), [] (auto& c) { return c.second->state == State::waiting; }))
        return;

    stopTimer();
    session->removeListener (this);

    // Better no file than one with the wrong pitch in it
    if (const auto failed = std::find_if (copies.begin(), copies.end(), [] (auto& c) { return c.second->state == State::failed; }); failed != copies.end())
        finishLater (juce::Result::fail (theme::utf8 ("Cannot stretch \"") + juce::String::fromUTF8 (failed->first.c_str())
                                          + theme::utf8 ("\" to the song tempo. Check that there is enough disk space. Stretched audio cannot be longer than one hour.")));
    else
        begin();

    session = nullptr;
}

/** The session is closed or gets another song before we have begun. */
void Export::engineWillStop()
{
    stopTimer();
    session->removeListener (this);
    session = nullptr;
    finishLater (juce::Result::fail (theme::utf8 ("The song was closed before the export started.")));
}

void Export::finishLater (juce::Result result)
{
    juce::MessageManager::callAsync ([this, alive = isAlive, result]
    {
        if (*alive)
            finish (result);
    });
}

void Export::begin()
{
    edit = te::Edit::createSingleTrackEdit (session->getEngine(), te::Edit::EditRole::forRendering);
    compiler = std::make_unique<SongCompiler> (*edit, [this] (te::Edit& e, int c) { return session->createInstrument (e, song.channels[(size_t) c].sound); }, session->getPluginFactory());

    const auto playback = song::forPlayback (song, pattern);
    compiler->sync (playback);
    const auto beats = std::ceil (song::getLength (playback) / song::beatsPerBar - 1.0e-6) * song::beatsPerBar;

    if (beats <= 0.0)
        return finishLater (juce::Result::fail (theme::utf8 ("The playlist is empty. Add a pattern first, or switch to Pattern mode.")));

    te::Renderer::Parameters p (*edit);
    p.destFile = temporary.getFile();
    p.audioFormat = session->getEngine().getAudioFileFormatManager().getWavFormat();
    p.bitDepth = options.bitDepth;
    p.sampleRateForAudio = options.sampleRate;
    p.blockSizeForAudio = 512;
    p.tracksToDo = te::toBitSet (te::getAllTracks (*edit));
    p.time = { tracktion::TimePosition(), edit->tempoSequence.toTime (tracktion::BeatPosition::fromBeats (beats)) };
    p.endAllowance = tracktion::TimeDuration::fromSeconds (options.end == End::cut ? 0.0 : 12.0);
    p.wrapRemainder = options.end == End::loop;
    p.useMasterPlugins = true;
    p.canRenderInMono = false;
    p.ditheringEnabled = options.bitDepth == 16;
    p.checkNodesForAudio = false;

    handle = te::EditRenderer::render (p, [this, alive = isAlive] (auto result)
    {
        // From another thread
        juce::MessageManager::callAsync ([this, alive, r = result ? juce::Result::ok() : juce::Result::fail (juce::String (result.error()))]
        {
            if (*alive)
                finish (r);
        });
    });
}

Export::~Export()
{
    *isAlive = false;

    if (session != nullptr)
        session->removeListener (this);

    handle = nullptr;           // stops the thread
    compiler = nullptr;
    edit = nullptr;
}

void Export::finish (juce::Result result)
{
    // An old file with the same name is only replaced by a finished one.
    if (result.wasOk() && ! temporary.overwriteTargetFileWithTemporary())
        result = juce::Result::fail (theme::utf8 ("Cannot write to ") + temporary.getTargetFile().getFullPathName()
                                      + theme::utf8 (". Is the file open in another program?"));

    if (onDone != nullptr)
        onDone (result);
}

float Export::getProgress() const       { return handle != nullptr ? handle->getProgress() : session != nullptr ? -1.0f : 0.0f; }
}
