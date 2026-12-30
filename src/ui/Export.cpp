// SPDX-License-Identifier: AGPL-3.0-only
#include "Export.h"
#include "Theme.h"

namespace ui
{
Export::Export (Session& session, const Options& options, std::function<void (juce::Result)> f)
    : onDone (std::move (f)), song (session.getSongForFile()), temporary (options.file)
{
    edit = te::Edit::createSingleTrackEdit (session.getEngine(), te::Edit::EditRole::forRendering);
    auto factory = session.getPluginFactory();
    factory.getStretched = [get = factory.getStretched] (const juce::File& file, double speed)
    {
        auto copy = get (file, speed);
        StretchCache::waitFor (*copy);
        return copy;
    };
    compiler = std::make_unique<SongCompiler> (*edit, [this, &session] (te::Edit& e, int c) { return session.createInstrument (e, song.channels[(size_t) c].sound); },
                                               std::move (factory));

    const auto playback = song::forPlayback (song, session.isSongMode() ? -1 : session.getPattern());
    compiler->sync (playback);
    const auto beats = std::ceil (song::getLength (playback) / song::beatsPerBar - 1.0e-6) * song::beatsPerBar;

    const auto finishLater = [this, alive = isAlive] (juce::Result result)
    {
        juce::MessageManager::callAsync ([this, alive, result]
        {
            if (*alive)
                finish (result);
        });
    };

    if (beats <= 0.0)
    {
        finishLater (juce::Result::fail (theme::utf8 ("Playlisten er tom. Legg inn et pattern først, eller bytt til Pattern-modus.")));
        return;
    }

    te::Renderer::Parameters p (*edit);
    p.destFile = temporary.getFile();
    p.audioFormat = session.getEngine().getAudioFileFormatManager().getWavFormat();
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

    handle = te::EditRenderer::render (p, [finishLater] (auto result)
    {
        finishLater (result ? juce::Result::ok() : juce::Result::fail (juce::String (result.error())));
    });
}

Export::~Export()
{
    *isAlive = false;
    handle = nullptr;           // stops the thread
    compiler = nullptr;
    edit = nullptr;
}

void Export::finish (juce::Result result)
{
    // An old file with the same name is only replaced by a finished one.
    if (result.wasOk() && ! temporary.overwriteTargetFileWithTemporary())
        result = juce::Result::fail (theme::utf8 ("Kan ikke skrive til ") + temporary.getTargetFile().getFullPathName()
                                      + theme::utf8 (". Er filen åpen i et annet program?"));

    if (onDone != nullptr)
        onDone (result);
}

float Export::getProgress() const       { return handle != nullptr ? handle->getProgress() : 0.0f; }
}
