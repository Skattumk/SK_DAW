// SPDX-License-Identifier: AGPL-3.0-only
#include "Session.h"
#include "BuiltIn.h"
#include "Effects.h"
#include "Sounds.h"
#include "song/SongFile.h"

namespace ui
{
namespace
{
    constexpr float silence = -100.0f;
    constexpr size_t maxUndoSteps = 200;

    juce::File writeSound (const juce::File& folder, const juce::String& id)
    {
        const auto file = folder.getChildFile (id + ".wav");
        const auto buffer = sounds::create (id);
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();

        if (stream != nullptr)
            if (auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (sounds::sampleRate)
                                                                                            .withNumChannels (1).withBitsPerSample (24)))
                writer->writeFromAudioSampleBuffer (buffer, 0, buffer.getNumSamples());

        return file;
    }

    tracktion::BeatPosition toBeat (double b)       { return tracktion::BeatPosition::fromBeats (b); }
}

const std::vector<std::pair<std::string, juce::String>>& Session::getBuiltInSounds()
{
    static const std::vector<std::pair<std::string, juce::String>> all {
        { "kick", "Kick" }, { "snare", "Snare" }, { "clap", "Clap" }, { "hat", "Hat" }, { "openhat", "Open hat" },
        { "perc", "Perc" }, { "shaker", "Shaker" }, { "crash", "Crash" } };
    return all;
}

const std::vector<std::pair<std::string, juce::String>>& Session::getSynths()
{
    static const std::vector<std::pair<std::string, juce::String>> all { { "synth:bass", "Bass" }, { "synth:keys", "Keys" }, { "synth:lead", "Lead" } };
    return all;
}

Session::Session (te::Engine& e, PluginLibrary& l) : engine (e), library (l), song (createDemoSong())
{
    soundFolder = juce::File::createTempFile ("skdaw");
    soundFolder.createDirectory();

    for (auto& s : getBuiltInSounds())
        writeSound (soundFolder, s.first);

    formats.registerBasicFormats();
    stretches.onDone = [this]
    {
        syncEngine();
        listeners.call (&Listener::copiesChanged);
    };
    previewThread.startThread();
    previewPlayer.setSource (&previewSource);
    engine.getDeviceManager().deviceManager.addAudioCallback (&previewPlayer);

    startEngine();
    startTimerHz (60);
}

void Session::startEngine()
{
    edit = te::Edit::createSingleTrackEdit (engine);
    edit->clickTrackEnabled = metronome;
    edit->clickTrackEmphasiseBars = true;
    edit->setCountInMode (te::Edit::CountIn::oneBar);       // lets the playhead start a bar before the song

    auto factory = getPluginFactory();
    factory.createInput = [this] (te::Edit& e, int c) { return live.createInput (e, c); };
    compiler = std::make_unique<SongCompiler> (*edit, [this] (te::Edit& e, int c) { return createInstrument (e, song.channels[(size_t) c].sound); }, std::move (factory));
    edit->getMasterPluginList().insertPlugin (live.createClock (*edit), 0, nullptr);
    live.setChannel (channel);
    lastPluginId = juce::jmax (lastPluginId, song::getFreePluginId (song) - 1);
    levels.assign (song.inserts.size() + 1, { silence, silence });
    syncEngine();

    // Ready to sound at once, also for a single note before the first playback.
    edit->getTransport().ensureContextAllocated();
}

void Session::stopEngine()
{
    listeners.call (&Listener::engineWillStop);
    shouldPlay = false;
    stopNote();
    live.allNotesOff();
    edit->getTransport().stop (false, true);

    meters.clear();
    compiler = nullptr;     // before the edit it holds clips in
    edit = nullptr;
}

void Session::openSong (song::Song s)
{
    // A new edit for every song, so that nothing is left over from the one before.
    stopEngine();
    song = std::move (s);
    inGesture = playsOn = false;
    beforeRecording.reset();
    undoSteps.clear();
    redoSteps.clear();
    pattern = channel = insert = 0;
    looping = true;
    songMode = ! song.playlist.empty();         // otherwise the first beat would be silent
    playedPosition = 0.0;
    startEngine();
    listeners.call (&Listener::songChanged);
    listeners.call (&Listener::selectionChanged);
}

Session::~Session()
{
    stopTimer();
    engine.getDeviceManager().deviceManager.removeAudioCallback (&previewPlayer);
    previewPlayer.setSource (nullptr);
    previewSource.setSource (nullptr);
    stopEngine();
    engine.getAudioFileManager().releaseAllFiles();         // so that they can be deleted
    soundFolder.deleteRecursively();
}

//==============================================================================
bool Session::record (const std::function<void (song::Song&)>& f)
{
    auto after = song;
    f (after);

    if (after == song)
        return true;

    if (inGesture || ! song::isValid (after, nullptr, song::States::trust))
        return false;

    auto before = replaceSong (std::move (after));

    if (! beforeRecording)
        beforeRecording = std::move (before);

    redoSteps.clear();
    songWasChanged();
    return true;
}

void Session::finishRecording()
{
    if (auto before = std::exchange (beforeRecording, std::nullopt); before && *before != song)
    {
        addUndoStep (std::move (*before));
        listeners.call (&Listener::selectionChanged);
    }
}

void Session::change (const std::function<void (song::Song&)>& f)
{
    auto after = song;
    f (after);

    // For example of an effect that has been deleted
    song::removeLostAutomation (after);

    if (after == song)
        return;

    // It would make a file that cannot be opened again.
    if (! song::isValid (after, nullptr, song::States::trust))
        return;

    finishRecording();
    keepStates (song, after);
    auto before = replaceSong (std::move (after));

    if (! inGesture)
        addUndoStep (std::move (before));

    redoSteps.clear();
    songWasChanged();
}

/** Returns the song as it was. */
song::Song Session::replaceSong (song::Song s)
{
    const bool isMaster = insert == getMasterIndex();
    std::swap (song, s);

    // The master stays selected when it gets another number.
    if (isMaster)
        insert = getMasterIndex();

    return s;
}

void Session::addUndoStep (song::Song s)
{
    lastGestureKey = nullptr;
    undoSteps.push_back (std::move (s));

    if (undoSteps.size() > maxUndoSteps)
        undoSteps.erase (undoSteps.begin());
}

void Session::beginGesture()
{
    finishRecording();

    if (! std::exchange (inGesture, true))
        beforeGesture = song;
}

void Session::endGesture (const void* key)
{
    if (std::exchange (inGesture, false) && song != beforeGesture)
    {
        const auto now = juce::Time::getMillisecondCounter();
        const bool goesOn = key != nullptr && key == lastGestureKey && now - lastGestureEnd < 800 && ! undoSteps.empty();

        if (! goesOn)
            addUndoStep (std::move (beforeGesture));

        lastGestureKey = key;
        lastGestureEnd = now;
        listeners.call (&Listener::selectionChanged);
    }
}

void Session::step (std::vector<song::Song>& from, std::vector<song::Song>& to)
{
    finishRecording();

    if (from.empty() || inGesture)
        return;

    lastGestureKey = nullptr;

    keepStates (song, from.back());
    to.push_back (replaceSong (std::move (from.back())));
    from.pop_back();
    songWasChanged();
}

//==============================================================================
namespace
{
    /** Copies what a VST3 remembers now into the song, if it is running. */
    void updateState (te::Plugin* plugin, song::Plugin& p, const song::Song& s)
    {
        auto* external = dynamic_cast<te::ExternalPlugin*> (plugin);

        if (! p.keepsState() || external == nullptr || external->getAudioPluginInstance() == nullptr)
            return;

        effects::storeKnobs (*external, p, s);
        external->flushPluginStateToValueTree();

        if (const auto state = external->state.getProperty (te::IDs::state).toString().toStdString(); ! state.empty() && (p.state == nullptr || *p.state != state))
            p.state = std::make_shared<const std::string> (state);
    }
}

void Session::keepStates (song::Song& leaving, const song::Song& entering) const
{
    std::set<int> stays;
    song::forEachPlugin (entering, [&] (auto& p) { stays.insert (p.id); });

    // A plugin that goes away must come back as it was, if this is undone.
    song::forEachPlugin (leaving, [&] (song::Plugin& p)
    {
        if (stays.count (p.id) == 0)
            updateState (getPlugin (p.id), p, leaving);
    });
}

void Session::updatePluginStates()
{
    song::forEachPlugin (song, [&] (song::Plugin& p) { updateState (getPlugin (p.id), p, song); });
}

song::Song Session::getSongForFile() const
{
    auto copy = song;
    song::forEachPlugin (copy, [&] (song::Plugin& p) { updateState (getPlugin (p.id), p, copy); });
    song::removeUnusedAudio (copy);
    song::removeUnusedAutomation (copy);
    return copy;
}

SongCompiler::PluginFactory Session::getPluginFactory() const
{
    return { [this] (te::Edit& e, const song::Plugin& p) -> te::Plugin::Ptr
             {
                 if (! p.keepsState())
                 {
                     const auto* effect = effects::find (p.type);
                     return effect != nullptr ? effects::create (e, *effect) : nullptr;
                 }

                 const auto description = library.find (p);

                 if (! description)
                     return nullptr;

                 auto tree = te::ExternalPlugin::create (engine, *description);

                 if (p.state != nullptr)
                     tree.setProperty (te::IDs::state, juce::String (*p.state), nullptr);

                 auto plugin = e.getPluginCache().createNewPlugin (tree);
                 auto* external = dynamic_cast<te::ExternalPlugin*> (plugin.get());

                 if (external == nullptr || external->getAudioPluginInstance() == nullptr)
                     return nullptr;

                 effects::restoreKnobs (*external, p);
                 return plugin;
             },
             [] (te::Plugin& plugin, const song::Plugin& p) { effects::apply (plugin, p); },
             [this] (const std::string& sound) { return getSoundFile (sound); },
             [this] (const juce::File& file, double speed) { return stretches.get (file, speed); },
             effects::getKnob,
             effects::getUserValue,
             nullptr };
}

juce::StringArray Session::getMissingPlugins() const
{
    juce::StringArray names;
    song::forEachPlugin (song, [&] (auto& p)
    {
        if (getPlugin (p.id) == nullptr)
            names.addIfNotAlreadyThere (juce::String::fromUTF8 ((p.name.empty() ? p.type : p.name).c_str())
                                          + (p.maker.empty() ? juce::String() : " (" + juce::String::fromUTF8 (p.maker.c_str()) + ")"));
    });
    return names;
}

juce::StringArray Session::getMissingSounds() const
{
    juce::StringArray names;

    song::forEachSound (song, [&] (auto& sound)
    {
        if (! isSynth (sound) && ! getSoundFile (sound).existsAsFile())
            names.addIfNotAlreadyThere (juce::String::fromUTF8 (sound.c_str()));
    });

    return names;
}

void Session::retryMissingPlugins()
{
    compiler->retryMissingPlugins();
    syncEngine();
    listeners.call (&Listener::songChanged);
}

void Session::songWasChanged()
{
    pattern = juce::jlimit (0, (int) song.patterns.size() - 1, pattern);
    channel = juce::jlimit (0, (int) song.channels.size() - 1, channel);
    insert = juce::jlimit (0, (int) song.inserts.size(), insert);
    live.setChannel (channel);
    syncEngine();
    listeners.call (&Listener::songChanged);
}

void Session::syncEngine()
{
    // The engine keeps the time in seconds, so with a new tempo the playhead would land on another beat.
    const auto beat = getPosition();
    const bool newTempo = edit->tempoSequence.getTempo (0)->getBpm() != song.bpm;

    compiler->sync (song::forPlayback (song, songMode ? -1 : pattern));
    updateLoop();

    if (newTempo && ! isPlaying())
        setPosition (beat);
}

void Session::updateLoop()
{
    auto& transport = edit->getTransport();
    const bool hasRange = song.loopEnd > song.loopStart;
    double start = 0.0, end = 0.0;

    if (! songMode)
        end = song.patterns[(size_t) pattern].lengthBeats;
    else if (looping && hasRange)
        std::tie (start, end) = std::pair (song.loopStart, song.loopEnd);
    else
        end = std::max (4.0, std::ceil (song::getLength (song) / 4.0) * 4.0);

    transport.setLoopRange ({ edit->tempoSequence.toTime (toBeat (start)), edit->tempoSequence.toTime (toBeat (end)) });
    transport.looping = ! songMode || (looping && ! playsOn);
}

te::Plugin::Ptr Session::createInstrument (te::Edit& ed, const std::string& sound) const
{
    if (isSynth (sound))
    {
        auto plugin = ed.getPluginCache().createNewPlugin (te::FourOscPlugin::xmlTypeName, {});

        if (auto* synth = dynamic_cast<te::FourOscPlugin*> (plugin.get()))
        {
            const bool bass = sound == "synth:bass", keys = sound == "synth:keys";
            synth->oscParams[0]->waveShapeValue = bass ? 4 : keys ? 2 : 3;     // saw, triangle, saw
            synth->oscParams[0]->level->setParameter (bass ? -8.0f : keys ? -14.0f : -16.0f, juce::sendNotification);
            synth->filterTypeValue = 1;
            synth->filterFreq->setParameter (bass ? 52.0f : keys ? 84.0f : 92.0f, juce::sendNotification);
            synth->ampAttack->setParameter (0.004f, juce::sendNotification);
            synth->ampDecay->setParameter (bass ? 0.25f : 0.6f, juce::sendNotification);
            synth->ampSustain->setParameter (bass ? 60.0f : 45.0f, juce::sendNotification);
            synth->ampRelease->setParameter (keys ? 0.25f : 0.08f, juce::sendNotification);

            // The modulation wheel opens the filter.
            synth->setModulationDepth ((te::FourOscPlugin::ModSource) (te::FourOscPlugin::ccBankSelect + 1), synth->filterFreq, keys ? 0.6f : 0.25f);
        }

        return plugin;
    }

    auto plugin = ed.getPluginCache().createNewPlugin (te::SamplerPlugin::xmlTypeName, {});

    if (auto* sampler = dynamic_cast<te::SamplerPlugin*> (plugin.get()))
    {
        sampler->addSound (getSoundFile (sound).getFullPathName(), "Sound", 0.0, 0.0, 0.0f);
        sampler->setSoundParams (0, 60, 0, 127);
        sampler->setSoundOpenEnded (0, true);
    }

    return plugin;
}

juce::File Session::getSoundFile (const std::string& sound) const
{
    for (auto& s : getBuiltInSounds())
        if (s.first == sound)
            return soundFolder.getChildFile (juce::String (sound) + ".wav");

    // Only to listen to. In a song it is an instrument.
    if (builtin::isSurr (sound))
        return builtin::getSurrPreview (sound, soundFolder);

    const auto path = juce::String::fromUTF8 (sound.c_str());
    return juce::File::isAbsolutePath (path) ? juce::File (path) : juce::File();
}

void Session::playNote (int c, int pitch, int velocity)
{
    stopNote();

    if (c < 0 || c >= (int) song.channels.size())
        return;

    edit->getTransport().ensureContextAllocated();
    live.noteOn (c, pitch, velocity);
    notePlaying = { c, pitch };
}

void Session::stopNote()
{
    if (const auto note = std::exchange (notePlaying, std::nullopt))
        live.noteOff (note->first, note->second);
}

bool Session::isSoundFile (const juce::File& f)     { return f.hasFileExtension ("wav;aif;aiff;flac;ogg;mp3"); }

double Session::getSeconds (const std::string& sound)
{
    const auto file = getSoundFile (sound);
    const std::unique_ptr<juce::AudioFormatReader> reader (file.existsAsFile() ? formats.createReaderFor (file) : nullptr);
    const auto seconds = reader != nullptr && reader->sampleRate > 0.0 ? (double) reader->lengthInSamples / reader->sampleRate : 0.0;

    // A small file can say that it is very long. Drawing it would take all the memory there is.
    return seconds > 0.0 && seconds < song::maxSeconds ? seconds : 0.0;
}

double Session::findTempo (const std::string& sound, const juce::String& name)
{
    const auto file = getSoundFile (sound);
    const std::unique_ptr<juce::AudioFormatReader> reader (file.existsAsFile() ? formats.createReaderFor (file) : nullptr);

    if (reader == nullptr || reader->sampleRate <= 0.0)
        return 0.0;

    const auto seconds = (double) reader->lengthInSamples / reader->sampleRate;
    const auto isPossible = [] (double bpm) { return bpm >= 40.0 && bpm <= 300.0; };
    const auto getBeats = [seconds] (double bpm) { return seconds * bpm / 60.0; };
    const auto& data = reader->metadataValues;

    // Many programs write 120 into every file, so the number of beats has to fit as well.
    if (const auto bpm = data.getValue (juce::WavAudioFormat::acidTempo, "0").getDoubleValue(), beats = data.getValue (juce::WavAudioFormat::acidBeats, "0").getDoubleValue();
        isPossible (bpm) && beats >= 2.0 && std::abs (getBeats (bpm) - beats) < 0.1 && data.getValue (juce::WavAudioFormat::acidOneShot, "0").getIntValue() == 0)
        return bpm;

    // "Loop 128 bpm", "BPM128", "loop_92.5bpm". Then a number alone, if the sound lasts as a loop at that tempo would.
    const auto text = name.toLowerCase().replaceCharacter (',', '.');
    const auto isDigit = [&] (int at) { return at >= 0 && at < text.length() && juce::CharacterFunctions::isDigit (text[at]); };
    const auto isLoop = [&] (double bpm)
    {
        const auto bars = getBeats (bpm) / song::beatsPerBar;
        const auto known = { 1, 2, 4, 8, 16, 32 };
        return std::any_of (known.begin(), known.end(), [bars] (int n) { return std::abs (bars - n) < 0.01; });
    };

    // Many sounds that are no loops last a whole number of seconds, and that is also a number of bars at 60 or 120.
    const bool canBeAlone = std::abs (seconds - std::round (seconds)) > 0.001 || text.contains ("loop") || text.contains ("beat");
    std::vector<double> named;
    double alone = 0.0;

    for (int start = 0; start < text.length(); ++start)
    {
        if (! isDigit (start) || isDigit (start - 1))
            continue;

        auto end = start;

        while (isDigit (end) || (text[end] == '.' && isDigit (end + 1)))
            ++end;

        const auto bpm = text.substring (start, end).getDoubleValue();
        const auto before = text.substring (0, start).trimCharactersAtEnd (" _-.:="), after = text.substring (end).trimCharactersAtStart (" _-.");
        const bool hasUnit = juce::CharacterFunctions::isLetter (text[end]);
        start = end;

        if (! isPossible (bpm) || getBeats (bpm) < 1.98)
            continue;

        if (after.startsWith ("bpm") || before.endsWith ("bpm"))
            named.push_back (bpm);
        else if (alone == 0.0 && canBeAlone && ! hasUnit && ! after.startsWith ("sek") && ! after.startsWith ("sec") && ! after.startsWith ("min") && bpm >= 60.0 && bpm <= 200.0 && isLoop (bpm))
            alone = bpm;
    }

    // "Loop 47 BPM 124": there can be a number on both sides. The most likely one is a loop, and neither very slow nor very fast.
    const auto getLikelihood = [&] (double bpm) { return (isLoop (bpm) ? 2 : 0) + (bpm >= 70.0 && bpm <= 180.0 ? 1 : 0); };
    const auto best = std::max_element (named.begin(), named.end(), [&] (double a, double b) { return getLikelihood (a) < getLikelihood (b); });
    return best != named.end() ? *best : alone;
}

void Session::stopPreview()
{
    // stop() fades out, but waits up to a second for a sound card that is not running.
    if (auto* device = engine.getDeviceManager().deviceManager.getCurrentAudioDevice(); device != nullptr && device->isPlaying())
        previewSource.stop();
}

void Session::preview (const std::string& sound)
{
    stopPreview();

    previewSource.setSource (nullptr);
    previewReader = nullptr;

    if (auto* reader = formats.createReaderFor (getSoundFile (sound)))
    {
        previewReader = std::make_unique<juce::AudioFormatReaderSource> (reader, true);
        previewSource.setSource (previewReader.get(), 32768, &previewThread, reader->sampleRate);
        previewSource.start();
    }
}

//==============================================================================
void Session::selectPattern (int p)
{
    if (p == pattern || p < 0 || p >= (int) song.patterns.size())
        return;

    pattern = p;

    // Go to a channel that plays in this pattern, so that the notes are never empty without a reason.
    const auto& notes = song.patterns[(size_t) p].notesByChannel;

    if (const auto own = notes.find (channel); own == notes.end() || own->second.empty())
        for (auto& [index, list] : notes)
            if (! list.empty() && index >= 0 && index < (int) song.channels.size())
            {
                channel = index;
                live.setChannel (channel);
                break;
            }

    if (! songMode)
        syncEngine();

    listeners.call (&Listener::selectionChanged);
}

void Session::selectChannel (int c)
{
    if (std::exchange (channel, juce::jlimit (0, (int) song.channels.size() - 1, c)) != channel)
    {
        live.setChannel (channel);
        listeners.call (&Listener::selectionChanged);
    }
}

void Session::selectInsert (int i)
{
    if (std::exchange (insert, juce::jlimit (0, (int) song.inserts.size(), i)) != insert)
        listeners.call (&Listener::selectionChanged);
}

void Session::editCurve (int clip)
{
    curveClip = clip;
    listeners.call (&Listener::selectionChanged);

    if (onEditCurve != nullptr)
        onEditCurve();
}

bool Session::isAutomated (const song::Target& t) const
{
    return std::any_of (song.playlist.begin(), song.playlist.end(), [&] (auto& p)
    {
        return p.kind == song::Placement::Kind::automation && song.automation[(size_t) p.item].target == t;
    });
}

std::optional<double> Session::getAutomatedValue (const song::Target& t) const
{
    return isPlaying() ? compiler->getAutomatedValue (song, t, getPosition()) : std::nullopt;
}

SongCompiler::PluginFactory::Knob Session::getKnob (const song::Target& t) const
{
    const auto* p = song::findPlugin (song, t.index);
    auto* plugin = getPlugin (t.index);
    return t.kind == song::Target::Kind::plugin && p != nullptr && plugin != nullptr ? effects::getKnob (*plugin, *p, t.parameter) : SongCompiler::PluginFactory::Knob();
}

void Session::play()
{
    shouldPlay = true;
    playedPosition = getPosition();
    edit->getTransport().play (false);
}

void Session::playFrom (double beat)
{
    auto& transport = edit->getTransport();
    transport.setPosition (edit->tempoSequence.toTime (toBeat (beat)));
    play();
}

void Session::setMetronome (bool on)
{
    metronome = on;
    edit->clickTrackEnabled = on;
    listeners.call (&Listener::selectionChanged);
}

void Session::setCountIn (double start, double end)
{
    // With an empty range the metronome decides alone.
    edit->setClickTrackRange (metronome || end <= start ? tracktion::TimeRange()
                                                        : tracktion::TimeRange (edit->tempoSequence.toTime (toBeat (start)), edit->tempoSequence.toTime (toBeat (end))));
}

void Session::setPlayingOn (bool on)
{
    playsOn = on;
    updateLoop();
}

double Session::getOutputDelay() const
{
    // Not the delay of the plugins: the engine has already taken that away from the time that LiveClock gets.
    auto* device = engine.getDeviceManager().deviceManager.getCurrentAudioDevice();
    return device != nullptr && device->getCurrentSampleRate() > 0.0 ? device->getOutputLatencyInSamples() / device->getCurrentSampleRate() : 0.0;
}

void Session::pause()
{
    shouldPlay = false;
    edit->getTransport().stop (false, false);
}

bool Session::isPlaying() const     { return edit->getTransport().isPlaying(); }

void Session::stop()
{
    stopPreview();
    pause();
    setPosition (songMode && looping && song.loopEnd > song.loopStart && getPosition() > song.loopStart + 0.01 ? song.loopStart : 0.0);
}

void Session::setSongMode (bool m)
{
    if (std::exchange (songMode, m) == m)
        return;

    syncEngine();
    setPosition (0.0);
    listeners.call (&Listener::selectionChanged);
}

void Session::setLooping (bool l)
{
    looping = l;
    updateLoop();
    listeners.call (&Listener::selectionChanged);
}

double Session::getPosition() const
{
    return edit->tempoSequence.toBeats (edit->getTransport().getPosition()).inBeats();
}

void Session::setPosition (double beat)
{
    edit->getTransport().setPosition (edit->tempoSequence.toTime (toBeat (juce::jmax (0.0, beat))));
    playedPosition = getPosition();
}

double Session::getPositionInPattern() const
{
    const auto now = getPosition();

    if (! songMode)
        return std::fmod (now, song.patterns[(size_t) pattern].lengthBeats);

    for (auto& p : song.playlist)
        if (p.kind == song::Placement::Kind::pattern && p.item == pattern && now >= p.startBeat && now < p.startBeat + song::getLength (song, p)
             && ! p.mute && song::isHeard (song.tracks, p.track))
            return now - p.startBeat + p.offset;

    return -1.0;
}

//==============================================================================
float Session::getCpuUsage() const              { return engine.getDeviceManager().getCpuUsage(); }

bool Session::Meter::listenTo (te::LevelMeasurer* wanted)
{
    if (source.get() == wanted)
        return false;

    if (source != nullptr)
        source->removeClient (client);

    source = wanted;
    client.reset();

    if (wanted != nullptr)
        wanted->addClient (client);

    return true;
}

void Session::tick()
{
    const auto time = juce::Time::getMillisecondCounter();
    const auto fall = 0.045f * (float) juce::jmin ((juce::uint32) 100, time - std::exchange (lastTick, time));      // 45 dB a second

    // The engine stops whenever a sound card or a MIDI device comes or goes. The music should go on.
    if (isPlaying())
    {
        playedPosition = getPosition();
    }
    else if (const auto now = juce::Time::getMillisecondCounter(); shouldPlay && now - lastResume > 300)
    {
        lastResume = now;
        setPosition (playedPosition);
        edit->getTransport().play (false);
    }

    // Not before a drag is over, because every sync goes through the whole song.
    if (compiler->hasUserTurnedKnob() && ! juce::ModifierKeys::getCurrentModifiersRealtime().isAnyMouseButtonDown())
        syncEngine();

    // One meter for each insert, and the master last. The engine makes a new master whenever it rebuilds playback.
    while (meters.size() < song.inserts.size() + 1)
        meters.push_back (std::make_unique<Meter>());

    meters.resize (song.inserts.size() + 1);
    levels.resize (meters.size(), { silence, silence });

    for (size_t i = 0; i < meters.size(); ++i)
    {
        te::LevelMeasurer* source = nullptr;

        if (i < song.inserts.size())
        {
            if (auto* plugin = compiler->getInsertTrack ((int) i)->getLevelMeterPlugin())
                source = &plugin->measurer;
        }
        else if (auto* context = edit->getCurrentPlaybackContext())
        {
            source = &context->masterLevels;
        }

        auto& meter = *meters[i];

        // For example when a track was added, so that this is no longer the master.
        if (meter.listenTo (source))
            levels[i] = { silence, silence };

        for (int side = 0; side < 2; ++side)
        {
            auto& level = levels[i][(size_t) side];
            const auto fresh = source != nullptr && isPlaying() ? meter.client.getAndClearAudioLevel (side).dB : silence;
            level = juce::jmax (fresh, level - fall, silence);
        }
    }

    listeners.call (&Listener::playheadMoved);
}

//==============================================================================
song::Song createDemoSong()
{
    song::Song s;
    s.bpm = 124.0;
    s.masterDb = -4.0;
    s.inserts = { { "Drums", -1.5 }, { "Perc", -8.2, 0.25 }, { "Bass", -4.2 }, { "Keys", -7.1, -0.35 }, { "Lead", -8.6, 0.3 } };
    s.channels = { { "Kick", 0, "kick", 0.0 }, { "Snare", 0, "snare", -1.0 }, { "Hat", 0, "hat", -4.0, 0.25 }, { "Open hat", 0, "openhat", -6.0, -0.3 },
                   { "Clap", 0, "clap", -3.0, 0.1 }, { "Perc", 1, "perc", -2.0, 0.45 }, { "Crash", 0, "crash", -6.0, -0.2 }, { "Shaker", 1, "shaker", 0.0, 0.2 },
                   { "Bass", 2, "synth:bass" }, { "Keys", 3, "synth:keys" }, { "Lead", 4, "synth:lead" } };

    // Velocity 1 to 9 for each of the 16 steps.
    const auto drums = [] (const char* name, int colour, std::vector<const char*> rows)
    {
        song::Pattern p { name, 4.0, {}, colour };

        for (size_t c = 0; c < rows.size(); ++c)
            for (int i = 0; i < 16; ++i)
                if (rows[c][i] != '.')
                    p.notesByChannel[(int) c].push_back ({ i * 0.25, 0.25, 60, (rows[c][i] - '0') * 14 });

        return p;
    };

    const auto melody = [] (const char* name, int colour, int channel, const std::vector<std::array<int, 3>>& notes)
    {
        song::Pattern p { name, 8.0, {}, colour };

        for (auto& n : notes)
            p.notesByChannel[channel].push_back ({ n[0] * 0.25, n[1] * 0.25, n[2], 100 });

        return p;
    };

    s.patterns = {
        drums ("Drums", 0, { "9...9...9...9..5", "....9.......9..3", "8.5.8.5.8.5.8.64", "..7...7...7...7.", "............8...",
                               "...5......7..4..", "................", ".4.6.4.6.4.6.4.6" }),
        drums ("Fill", 0, { "9...9...9.9.9.99", "....9..4....9.79", "7777777777777777", "................", "....8.......8...",
                            "..........5.6.7.", "9...............", "................" }),
        drums ("Perc", 1, { "................", "................", "................", "................", "................",
                            "..8..5....8..5.3", "................", "6.4.6.4.6.4.6.46" }),
        melody ("Bass", 2, 8, { { 0, 3, 41 }, { 3, 3, 41 }, { 6, 2, 48 }, { 8, 3, 37 }, { 11, 3, 37 }, { 14, 2, 44 }, { 16, 3, 44 }, { 19, 3, 44 },
                                { 22, 2, 39 }, { 24, 4, 39 }, { 28, 2, 39 }, { 30, 2, 36 } }),
        melody ("Chords", 3, 9, { { 0, 7, 53 }, { 0, 7, 56 }, { 0, 7, 60 }, { 8, 6, 49 }, { 8, 6, 53 }, { 8, 6, 56 }, { 16, 7, 56 }, { 16, 7, 60 },
                                    { 16, 7, 63 }, { 24, 4, 51 }, { 24, 4, 55 }, { 24, 4, 58 }, { 29, 3, 51 }, { 29, 3, 55 }, { 29, 3, 58 } }),
        melody ("Lead", 4, 10, { { 0, 2, 72 }, { 3, 1, 75 }, { 4, 4, 77 }, { 10, 2, 73 }, { 12, 3, 72 }, { 16, 2, 72 }, { 19, 1, 75 }, { 20, 3, 80 },
                                 { 24, 2, 79 }, { 26, 2, 77 }, { 28, 4, 75 } }) };

    s.tracks = { { "Drums" }, { "Perc" }, { "Bass" }, { "Keys" }, { "Lead" } };

    for (int i = 6; i <= 20; ++i)
        s.tracks.push_back ({});

    int id = 1;
    const auto place = [&] (int pattern, int track, std::initializer_list<int> bars)
    {
        for (auto bar : bars)
            s.playlist.push_back ({ id++, pattern, bar * 4.0, track });
    };
    place (0, 0, { 0, 1, 2, 3, 4, 5, 6, 8, 9, 10, 11, 12, 13, 14 });
    place (1, 0, { 7, 15 });
    place (2, 1, { 4, 5, 6, 8, 9, 10, 11, 12, 13, 14 });
    place (3, 2, { 2, 4, 6, 8, 10, 12, 14 });
    place (4, 3, { 0, 2, 4, 6, 8, 10, 12, 14 });
    place (5, 4, { 8, 10, 12, 14 });
    return s;
}
}
