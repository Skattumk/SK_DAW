// SPDX-License-Identifier: AGPL-3.0-only
/*  The open song as the panels see it: playback on a simulated sound card, undo, and selection. */
#include "MidiProbe.h"
#include "SessionRig.h"
#include "ui/Actions.h"
#include "ui/Controls.h"
#include "ui/Effects.h"
#include "ui/Recorder.h"
#include "ui/TypingKeyboard.h"

#include <deque>

using namespace test;

namespace
{
    /** Plays in real time without a sound card, and remembers how loud it was. */
    struct Player
    {
        explicit Player (te::Engine& e, int outputLatency = 0, int blockSize = 480) : engine (e), buffer (2, blockSize)
        {
            te::HostedAudioDeviceInterface::Parameters p;
            p.sampleRate = sampleRate;
            p.blockSize = buffer.getNumSamples();
            p.inputChannels = 0;
            p.outputChannels = 2;
            p.outputLatencyNumSamples = outputLatency;
            engine.getDeviceManager().setCpuLimitBeforeMuting (1000.0);
            device.initialise (p);
            device.prepareToPlay (sampleRate, buffer.getNumSamples());
            engine.getDeviceManager().dispatchPendingUpdates();
            juce::MessageManager::getInstance()->runDispatchLoopUntil (200);
            engine.getDeviceManager().dispatchPendingUpdates();
        }

        ~Player()
        {
            engine.getDeviceManager().deviceManager.closeAudioDevice();
            engine.getDeviceManager().removeHostedAudioDeviceInterface();
        }

        /** Returns the peak. The left side of it is in `heard` until the next time. */
        float run (double seconds)
        {
            float peak = 0.0f;
            heard.clear();
            juce::MidiBuffer midi;
            const auto start = juce::Time::getMillisecondCounterHiRes();

            for (int i = 0; i < seconds * sampleRate / buffer.getNumSamples(); ++i)
            {
                buffer.clear();
                device.processBlock (buffer, midi);
                peak = juce::jmax (peak, buffer.getMagnitude (0, buffer.getNumSamples()));
                heard.insert (heard.end(), buffer.getReadPointer (0), buffer.getReadPointer (0) + buffer.getNumSamples());

                while (juce::Time::getMillisecondCounterHiRes() - start < (i + 1) * 1000.0 * buffer.getNumSamples() / sampleRate)
                    juce::MessageManager::getInstance()->runDispatchLoopUntil (1);
            }

            return peak;
        }

        te::Engine& engine;
        te::HostedAudioDeviceInterface& device { engine.getDeviceManager().getHostedAudioDeviceInterface() };
        juce::AudioBuffer<float> buffer;
        std::vector<float> heard;
    };

    void testPlayback (te::Engine& engine, ui::Session& session, Player& player)
    {
        std::cout << "\nPlayback" << std::endl;
        const auto secondsToBeats = session.getSong().bpm / 60.0;

        check ("Silent before it is started", player.run (0.3) < 1.0e-6f);

        // A click on the piano, before anything has been played.
        const auto keys = 9;
        session.playNote (keys, 64);
        const auto note = player.run (0.4);
        check ("Can hear a single note", note > 0.02f && ! session.isPlaying(), "peak " + juce::String (note, 2));
        session.stopNote();
        player.run (1.0);
        check ("... until it is let go", player.run (0.2) < 1.0e-3f);
        session.playNote (keys, 64);
        session.playNote (999, 64);
        player.run (1.0);
        check ("... or until a channel that does not exist", player.run (0.2) < 1.0e-3f);

        session.play();
        const auto peak = player.run (1.5);
        check ("Plays the demo song", session.isPlaying() && peak > 0.05f, "peak " + juce::String (peak, 2));
        check ("Does not clip", peak <= 1.0f);
        check ("The playhead follows", std::abs (session.getPosition() - 1.5 * secondsToBeats) < 0.5, juce::String (session.getPosition(), 2) + " beats");

        // The engine stops everything when a device appears.
        const auto before = session.getPosition();
        engine.getDeviceManager().createVirtualMidiDevice ("Test keyboard");
        engine.getDeviceManager().dispatchPendingUpdates();
        player.run (1.0);
        const auto after = session.getPosition();
        check ("Goes on when a MIDI device appears", session.isPlaying() && player.run (0.5) > 0.05f);
        check ("... from where it was", after > before && after < before + 1.3 * secondsToBeats,
               juce::String (before, 2) + " to " + juce::String (after, 2) + " beats");

        session.pause();
        const auto paused = session.getPosition();
        auto* keyboard = dynamic_cast<te::VirtualMidiInputDevice*> (engine.getDeviceManager().findInputDeviceWithName ("Test keyboard"));
        check ("The test device exists", keyboard != nullptr);

        if (keyboard != nullptr)
            engine.getDeviceManager().deleteVirtualMidiDevice (*keyboard);

        engine.getDeviceManager().dispatchPendingUpdates();
        player.run (0.8);
        check ("Stays paused when a device disappears", ! session.isPlaying() && std::abs (session.getPosition() - paused) < 0.01);

        // The first pattern is 4 beats long, so it has started again after 5.4 beats.
        session.selectPattern (0);
        session.setSongMode (false);
        session.play();
        player.run (2.6);
        check ("Pattern mode repeats the pattern", std::abs (session.getPosition() - (2.6 * secondsToBeats - 4.0)) < 0.5 && session.isPlaying(),
               juce::String (session.getPosition(), 2) + " beats");
        session.stop();
        check ("Stop goes back to the start", ! session.isPlaying() && session.getPosition() < 0.001);
        session.setSongMode (true);

        // The engine keeps the time in seconds.
        session.setPosition (9.5);
        const auto bpm = session.getSong().bpm;
        session.change ([] (song::Song& s) { s.bpm = 62.0; });
        check ("A new tempo does not move the playhead", std::abs (session.getPosition() - 9.5) < 0.01, juce::String (session.getPosition(), 2) + " beats");
        session.change ([bpm] (song::Song& s) { s.bpm = bpm; });

        session.change ([] (song::Song& s) { s.loopStart = 4.0; s.loopEnd = 8.0; });
        session.setPosition (6.0);
        session.play();
        player.run (1.5);
        check ("A loop range repeats", std::abs (session.getPosition() - (6.0 + 1.5 * secondsToBeats - 4.0)) < 0.5, juce::String (session.getPosition(), 2) + " beats");
        session.stop();
        check ("Stop goes back to the start of the loop", std::abs (session.getPosition() - 4.0) < 0.01, juce::String (session.getPosition(), 2) + " beats");
        session.setLooping (false);
        session.setPosition (6.0);
        session.play();
        const auto loud = player.run (1.5);
        check ("... and does not repeat when that is off", session.getPosition() > 8.5, juce::String (session.getPosition(), 2) + " beats");
        const auto beforeVolume = session.getSong();
        session.change ([] (song::Song& s) { s.masterDb = -40.0; });
        player.run (0.5);
        const auto quiet = player.run (1.0);
        check ("The master volume is heard", quiet < loud * 0.05f && quiet > 0.0f, juce::String (loud, 3) + " to " + juce::String (quiet, 3));
        session.undo();
        check ("... and can be undone", session.getSong() == beforeVolume);
        session.stop();
        session.setLooping (true);

        for (auto& s : ui::Session::getBuiltInSounds())
        {
            session.preview (s.first);
            const auto level = player.run (0.25);
            check ("Can hear " + s.second, level > 0.1f && level <= 1.0f, "peak " + juce::String (level, 2));
            player.run (0.8);
        }
    }

    void testUndo (ui::Session& session)
    {
        std::cout << "\nUndo" << std::endl;
        const auto original = session.getSong();
        const auto setTempo = [&] (double bpm) { session.change ([bpm] (song::Song& s) { s.bpm = bpm; }); };

        check ("Nothing to undo at first", ! session.canUndo() && ! session.canRedo());
        setTempo (original.bpm);
        check ("No change, no step", ! session.canUndo());
        setTempo (100.0);
        setTempo (90.0);
        session.undo();
        check ("Undo goes back one step", session.getSong().bpm == 100.0 && session.canRedo());
        session.redo();
        check ("Redo goes forward again", session.getSong().bpm == 90.0 && ! session.canRedo());
        session.undo();
        setTempo (80.0);
        check ("A new change clears redo", ! session.canRedo());

        session.beginGesture();

        for (int i = 0; i < 50; ++i)
            setTempo (81.0 + i);

        session.undo();
        check ("No undo in the middle of a drag", session.getSong().bpm == 130.0);
        session.endGesture();
        session.undo();
        check ("A whole drag is one step", session.getSong().bpm == 80.0);
        session.undo();
        session.undo();
        check ("Back to the original song", session.getSong() == original && ! session.canUndo());

        for (int i = 0; i < 300; ++i)
        {
            session.beginGesture();
            setTempo (40.0 + (i % 2));
            session.endGesture();
        }

        int steps = 0;

        for (; session.canUndo(); ++steps)
            session.undo();

        check ("The history has a limit", steps == 200, juce::String (steps) + " steps");
    }

    void testSelection (ui::Session& session)
    {
        std::cout << "\nSelection" << std::endl;
        session.change ([] (song::Song& s) { s.patterns.push_back ({ "New", 4.0, {}, 0 }); });
        session.selectPattern ((int) session.getSong().patterns.size() - 1);
        const auto selected = session.getPattern();
        session.undo();
        check ("The selection stays inside the song", session.getPattern() == selected - 1);
        session.selectPattern (999);
        session.selectChannel (-5);
        session.selectInsert (999);
        check ("Selections that do not exist are refused", session.getPattern() == selected - 1 && session.getChannel() == 0
                                                            && session.getInsert() == session.getMasterIndex());

        // The demo song has only the bass channel in the bass pattern.
        session.selectPattern (0);
        session.selectChannel (3);
        session.selectPattern (3);
        check ("A pattern brings a channel that has notes in it", session.getSong().patterns[3].notesByChannel.count (session.getChannel()) == 1
                                                                      && session.getChannel() != 3);
        session.selectPattern (0);
        session.selectChannel (3);
        session.selectPattern (1);
        session.selectPattern (0);
        check ("... but a channel that has notes is kept", session.getSong().patterns[0].notesByChannel.count (session.getChannel()) == 1);
    }
}

namespace
{
    /** Whatever makes or removes a mixer track */
    void testMasterStaysSelected (te::Engine& engine)
    {
        SessionRig rig (engine);
        auto& session = rig.session;
        session.openSong (song::createEmptySong());
        session.selectInsert (session.getMasterIndex());
        const auto isMaster = [&] { return session.getInsert() == session.getMasterIndex(); };
        const auto before = session.getMasterIndex();
        check ("A recording is allowed to make a mixer track", session.record ([] (song::Song& s) { s.inserts.push_back ({ "Recordings" }); }));
        session.finishRecording();
        const auto afterRecording = isMaster() && session.getMasterIndex() == before + 1;
        session.undo();
        const auto afterUndo = isMaster() && session.getMasterIndex() == before;
        session.redo();
        check ("The master stays selected, also after undo and redo", afterRecording && afterUndo && isMaster() && session.getMasterIndex() == before + 1);
    }

    /** Every mixer track and the master have a meter, also when tracks come and go. */
    void testMeters (te::Engine& engine, Player& player)
    {
        std::cout << "\nMeters" << std::endl;
        SessionRig rig (engine);
        auto& session = rig.session;
        session.play();
        player.run (1.0);
        const auto master = session.getLevel (session.getMasterIndex(), 0);
        check ("The master shows a level", master > -30.0f, juce::String (master, 1) + " dB");

        session.change ([] (song::Song& s) { s.inserts.push_back ({ "Empty" }); });
        player.run (1.0);
        const auto added = session.getMasterIndex() - 1;
        check ("A new track without sound shows nothing", session.getLevel (added, 0) < -80.0f, juce::String (session.getLevel (added, 0), 1) + " dB");
        check ("... and the master still shows a level", session.getLevel (session.getMasterIndex(), 0) > -30.0f);

        session.undo();
        player.run (0.5);
        check ("After an undo, the master is where the new track was", session.getLevel (added, 0) > -30.0f);
        session.openSong (ui::createDemoSong());
        session.play();
        player.run (0.5);
        check ("Another song can be opened after that", session.getLevel (session.getMasterIndex(), 0) > -30.0f);
    }

    /** A drag changes the song for every movement of the mouse. */
    void testLargePlugins (te::Engine& engine)
    {
        SessionRig rig (engine);
        auto& session = rig.session;
        auto song = session.getSong();
        song.masterEffects = { { 1, "vst3", "Large", {}, "ff", true, {}, std::make_shared<const std::string> (40 * 1024 * 1024, 'A') } };
        session.openSong (song);
        session.beginGesture();
        const auto start = juce::Time::getMillisecondCounterHiRes();

        for (int i = 0; i < 100; ++i)
            session.change ([i] (song::Song& s) { s.masterDb = -0.1 * i; });

        const auto each = (juce::Time::getMillisecondCounterHiRes() - start) / 100.0;
        session.endGesture();
        check ("A fader is not slowed down by what a plugin remembers", each < 5.0, juce::String (each, 2) + " ms for each step");
    }
}

    /** Knobs follow automation on the screen, as the engine hears it. */
    void testMovingKnobs (te::Engine& engine, Player& player)
    {
        std::cout << "\nMoving knobs" << std::endl;
        using Kind = song::Target::Kind;
        SessionRig rig (engine);
        auto& session = rig.session;
        const auto id = session.makePluginId();
        const song::Target filter { Kind::plugin, id, "frequency" }, volume { Kind::insertVolume, 0, {} }, pan { Kind::insertPan, 0, {} };

        auto song = song::createEmptySong();
        song.bpm = 120.0;
        song.inserts[0].volumeDb = -9.0;
        song.inserts[0].effects.push_back ({ id, "lowpass", "Filter" });
        song.inserts[0].effects[0].settings["frequency"] = 500.0;
        song.automation = { { "Filter", filter, { { 0.0, 0.2 }, { 2.0, 0.9, song::hold }, { 3.0, 0.4, 0.6 }, { 4.0, 0.7 } } },
                            { "Volume", volume, { { 0.0, 0.0 }, { 4.0, 1.0 } } } };
        song.playlist = { { 1, 0, 1.0, 0, false, song::Placement::Kind::automation, 0.0, 4.0 }, { 2, 1, 1.0, 1, false, song::Placement::Kind::automation, 0.0, 4.0 } };
        session.openSong (song);
        session.setSongMode (true);
        check ("The song is one that can be saved", session.getSong().automation.size() == 2 && song::isValid (session.getSong()));

        ui::Knob knob (session, "Volume", -90.0, 6.0, 0.0, false), other (session, "Pan", -1.0, 1.0, 0.0, true);
        knob.target = volume;
        other.target = pan;
        juce::Component window;
        window.setSize (120, 60);
        window.addAndMakeVisible (knob);
        window.addAndMakeVisible (other);
        knob.setBounds (0, 0, 60, 60);
        other.setBounds (60, 0, 60, 60);
        window.addToDesktop (0);
        window.setVisible (true);
        knob.setValue (-9.0, juce::dontSendNotification);
        int numMoves = 0;
        knob.onShownValueChange = [&] { ++numMoves; };
        knob.onValueChange = [] { check ("Automation does not touch the user's value", false); };

        player.run (0.1);
        check ("Nothing moves while the song stands still", ! session.getAutomatedValue (filter) && ! session.getAutomatedValue (volume) && knob.getShownValue() == -9.0 && numMoves == 0);

        const auto parameter = session.getKnob (filter).parameter;
        const auto range = effects::getRange (*effects::findControl (song.inserts[0].effects[0], "frequency"));
        double worst = 0.0, worstKnob = 0.0, atStart = -1.0;
        bool follows = true, sawAll = false;
        session.play();

        while (session.getPosition() < 6.0 && session.isPlaying())
        {
            player.run (0.05);
            const auto beat = session.getPosition();
            const auto value = session.getAutomatedValue (filter);
            follows = follows && value && ! session.getAutomatedValue (pan);

            if (beat < 0.9)
                atStart = value.value_or (-1.0);

            // The step at 4.0 can be on either side in the two.
            if (value && std::abs (beat - 4.0) > 0.15 && std::abs (beat - 1.0) > 0.15)
                worst = std::max (worst, std::abs (range.convertTo0to1 (parameter->getCurrentValue()) - *value));

            if (beat > 1.3 && beat < 4.8)
                worstKnob = std::max (worstKnob, std::abs (song::toFader (knob.getShownValue()) - (beat - 1.0) / 4.0));

            sawAll = beat > 5.3;
        }

        check ("The song was played to the end of the clips", sawAll);
        check ("Only what automation turns has a value from it", follows);
        check ("... the user's own until the first clip", std::abs (atStart - range.convertTo0to1 (500.0)) < 1.0e-6, juce::String (atStart, 3));
        check ("... and then where the engine has it", worst < 0.15, juce::String (worst, 3));
        check ("The fader moves", worstKnob < 0.1 && numMoves > 50, juce::String (worstKnob, 3) + ", " + juce::String (numMoves) + " times");
        check ("... and stays where the clip ended", std::abs (song::toFader (knob.getShownValue()) - 1.0) < 1.0e-6);
        check ("The user's value and the song are as before", knob.getValue() == -9.0 && session.getSong() == song);
        check ("A knob without automation stands still", other.getShownValue() == other.getValue());

        knob.startedDragging();
        player.run (0.1);
        check ("The hand on it decides", knob.getShownValue() == -9.0);
        knob.stoppedDragging();
        player.run (0.1);
        check ("... until it lets go", knob.getShownValue() > 5.0);
        session.setSongMode (false);
        player.run (0.1);
        check ("A pattern alone has no automation", session.isPlaying() && ! session.getAutomatedValue (volume) && knob.getShownValue() == -9.0);
        session.setSongMode (true);
        session.setPosition (3.0);
        player.run (0.1);
        check ("... the song has", knob.getShownValue() > -40.0 && knob.getShownValue() != -9.0);
        session.stop();
        player.run (0.1);
        check ("Stop puts it back", knob.getShownValue() == -9.0);
        session.play();
        player.run (0.1);
        session.change ([] (song::Song& s) { s.playlist.clear(); });
        player.run (0.1);
        check ("... and so does removing the clip", ! session.getAutomatedValue (volume) && knob.getShownValue() == -9.0);
        session.stop();
    }

namespace
{
    /** Playing along on a MIDI keyboard and on the computer's keyboard. */
    void testLiveInput (te::Engine& engine, Player& player)
    {
        std::cout << "\nPlaying along" << std::endl;
        SessionRig rig (engine);
        auto& session = rig.session;
        auto& live = session.getLiveInput();
        const int keys = 9, lead = 10;
        const auto send = [&] (juce::MidiMessage m) { live.handleMessage (m); };

        session.selectChannel (keys);
        player.run (0.2);
        send (juce::MidiMessage::noteOn (5, 60, (juce::uint8) 100));
        const auto one = player.run (0.3);
        send (juce::MidiMessage::noteOn (5, 64, (juce::uint8) 100));
        send (juce::MidiMessage::noteOn (5, 67, (juce::uint8) 100));
        const auto three = player.run (0.3);
        check ("A MIDI keyboard is heard, on any MIDI channel", one > 0.01f, juce::String (one, 3));
        check ("... with several notes at once", three > one * 1.5f, juce::String (three, 3));

        // The hand is still down when another channel is chosen.
        session.selectChannel (lead);
        send (juce::MidiMessage::noteOff (5, 60));
        send (juce::MidiMessage::noteOff (5, 64));
        send (juce::MidiMessage::noteOn (5, 67, (juce::uint8) 0));         // some keyboards end a note like this
        player.run (1.2);
        check ("Notes end where they began, also after another channel is chosen", player.run (0.2) < 1.0e-3f);

        const auto events = live.takeEvents();
        check ("Every note is remembered with its channel", events.size() == 6 && std::all_of (events.begin(), events.end(), [&] (auto& e) { return e.channel == keys; })
                                                               && events[0].velocity == 100 && events[5].velocity == 0, juce::String ((int) events.size()));

        session.playNote (lead, 60);
        send (juce::MidiMessage::noteOn (1, 72, (juce::uint8) 100));
        player.run (0.2);
        session.openSong (ui::createDemoSong());
        player.run (0.5);
        check ("Nothing hangs when another song is opened", player.run (0.3) < 1.0e-3f);

        // The computer's keyboard
        ui::TypingKeyboard typing (session);
        std::set<int> down;
        typing.isDown = [&] (int code) { return down.count (code) > 0; };
        const auto press = [&] (int code) { down.insert (code); return typing.handleKey (juce::KeyPress (code)); };
        live.takeEvents();
        check ("Letters are letters until it is turned on", ! press ('Z'));
        typing.setOn (true);
        press ('Z');
        press ('Q');
        press ('Q');            // it repeats while it is held
        press ('2');
        player.run (0.1);
        auto played = live.takeEvents();
        check ("Z, Q and 2 are C4, C5 and C sharp 5", played.size() == 3 && played[0].pitch == 48 && played[1].pitch == 60 && played[2].pitch == 61, juce::String ((int) played.size()));
        check ("Other keys and shortcuts are left alone", ! typing.handleKey (juce::KeyPress (juce::KeyPress::F5Key)) && ! typing.handleKey (juce::KeyPress ('Z', juce::ModifierKeys::ctrlModifier, 0)));
        down = { 'Q' };
        player.run (0.1);
        played = live.takeEvents();
        check ("Keys that are up end their notes", played.size() == 2 && played[0].velocity == 0 && typing.isPitchHeld (60) && ! typing.isPitchHeld (48));
        typing.setOn (false);
        played = live.takeEvents();
        check ("... and so does turning it off", played.size() == 1 && played[0].pitch == 60 && played[0].velocity == 0);
    }

    /** The loudest place in a file, in seconds. */
    double findPeak (const juce::File& file, int channel, double from = 0.0)
    {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        const std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));

        if (reader == nullptr)
            return -1.0;

        juce::AudioBuffer<float> audio ((int) reader->numChannels, (int) reader->lengthInSamples);
        reader->read (&audio, 0, audio.getNumSamples(), 0, true, true);
        int best = 0;

        for (int i = (int) (from * reader->sampleRate); i < audio.getNumSamples() && channel < audio.getNumChannels(); ++i)
            if (std::abs (audio.getSample (channel, i)) > std::abs (audio.getSample (channel, best)))
                best = i;

        return best / reader->sampleRate;
    }

    /** Passes sound on a tenth of a second late, and says so. */
    struct LatePlugin : te::Plugin
    {
        static constexpr int latency = 4800;
        explicit LatePlugin (te::PluginCreationInfo info) : Plugin (info) {}
        ~LatePlugin() override                                      { notifyListenersOfDeletion(); }

        static constexpr const char* xmlTypeName = "lateTest";
        static const char* getPluginName()                          { return "Late"; }

        juce::String getName() const override                       { return getPluginName(); }
        juce::String getPluginType() override                       { return xmlTypeName; }
        juce::String getSelectableDescription() override            { return getPluginName(); }
        BusLayout getBusses() const override                        { return BusLayout::singleStereoInOut(); }
        void initialise (const te::PluginInitialisationInfo&) override { delay.setSize (2, latency); delay.clear(); at = 0; }
        void deinitialise() override                                {}
        double getLatencySeconds() override                         { return latency / sampleRate; }

        void applyToBuffer (const te::PluginRenderContext& fc) override
        {
            for (int i = 0; fc.destBuffer != nullptr && i < fc.bufferNumSamples; ++i, at = (at + 1) % latency)
                for (int c = 0; c < juce::jmin (2, fc.destBuffer->getNumChannels()); ++c)
                {
                    const auto x = fc.destBuffer->getSample (c, fc.bufferStartSample + i);
                    fc.destBuffer->setSample (c, fc.bufferStartSample + i, delay.getSample (c, at));
                    delay.setSample (c, at, x);
                }
        }

        juce::AudioBuffer<float> delay;
        int at = 0;
    };

    /** Sound cards that are not there. Like real ones, they have separate buffers for input and output, an input that has to be
        opened, and a device for the inputs that can fail. */
    struct FakeCards : juce::AudioIODeviceType
    {
        FakeCards() : AudioIODeviceType ("Fake") {}

        struct Card : juce::AudioIODevice
        {
            Card (FakeCards& t, const juce::String& in) : AudioIODevice ("Speakers", "Fake"), type (t), input (in)     { type.current = this; }

            ~Card() override
            {
                close();

                if (type.current == this)
                    type.current = nullptr;
            }

            juce::StringArray getOutputChannelNames() override                  { return { "L", "R" }; }
            juce::StringArray getInputChannelNames() override                   { return input.isEmpty() ? juce::StringArray() : juce::StringArray { "1", "2" }; }
            juce::Array<double> getAvailableSampleRates() override              { return { sampleRate }; }
            juce::Array<int> getAvailableBufferSizes() override                 { return { 480 }; }
            int getDefaultBufferSize() override                                 { return 480; }

            juce::String open (const juce::BigInteger& in, const juce::BigInteger& out, double, int) override
            {
                inputs = in;
                inputs.setRange (getInputChannelNames().size(), 64, false);
                outputs = out;
                opened = input != "Broken";
                return opened ? juce::String() : juce::String ("No permission");
            }

            void close() override                                               { stop(); opened = false; }
            bool isOpen() override                                              { return opened; }
            void start (juce::AudioIODeviceCallback* c) override                { callback = c; c->audioDeviceAboutToStart (this); }
            void stop() override                                                { if (auto* c = std::exchange (callback, nullptr)) c->audioDeviceStopped(); }
            bool isPlaying() override                                           { return callback != nullptr; }
            juce::String getLastError() override                                { return {}; }
            int getCurrentBufferSizeSamples() override                          { return 480; }
            double getCurrentSampleRate() override                              { return sampleRate; }
            int getCurrentBitDepth() override                                   { return 24; }
            juce::BigInteger getActiveOutputChannels() const override           { return outputs; }
            juce::BigInteger getActiveInputChannels() const override            { return inputs; }
            int getOutputLatencyInSamples() override                            { return 700; }
            int getInputLatencyInSamples() override                             { return 500; }

            FakeCards& type;
            const juce::String input;
            juce::BigInteger inputs, outputs;
            juce::AudioIODeviceCallback* callback = nullptr;
            bool opened = false;
        };

        void scanForDevices() override                                                      {}
        juce::StringArray getDeviceNames (bool isInput) const override                      { return isInput ? juce::StringArray { "Mic", "Broken" } : juce::StringArray { "Speakers" }; }
        int getDefaultDeviceIndex (bool) const override                                     { return 0; }
        int getIndexOfDevice (juce::AudioIODevice* d, bool isInput) const override          { return d == nullptr ? -1 : isInput ? getDeviceNames (true).indexOf (static_cast<Card*> (d)->input) : 0; }
        bool hasSeparateInputsAndOutputs() const override                                   { return true; }
        juce::AudioIODevice* createDevice (const juce::String&, const juce::String& in) override    { return new Card (*this, in); }

        Card* current = nullptr;
    };

    /** The microphone hears what comes out of the speakers. */
    struct Room
    {
        static constexpr int delay = 1217;       // 17 more than the card says

        explicit Room (te::Engine& e) : engine (e)
        {
            auto type = std::make_unique<FakeCards>();
            cards = type.get();
            auto& devices = engine.getDeviceManager();
            devices.deviceManager.addAudioDeviceType (std::move (type));
            devices.deviceManager.setCurrentAudioDeviceType ("Fake", true);
            devices.setCpuLimitBeforeMuting (1000.0);
            devices.initialise (0, 2);
            devices.dispatchPendingUpdates();
            devices.rescanMidiDeviceList();         // as the app does, or it comes in the middle of a recording
            pump (200);
            devices.dispatchPendingUpdates();
        }

        void run (double seconds)
        {
            const auto start = juce::Time::getMillisecondCounterHiRes();

            for (int i = 0; i < seconds * sampleRate / 480; ++i)
            {
                if (auto* card = cards->current; card != nullptr && card->callback != nullptr)
                {
                    for (int s = 0; s < 480; ++s)
                    {
                        input.setSample (0, s, heard.front());
                        input.setSample (1, s, -0.5f * heard.front());
                        heard.pop_front();
                        heard.push_back (0.0f);
                    }

                    // Only the channels that are open, as real cards do.
                    std::vector<const float*> in;

                    for (int c = 0; c < 2; ++c)
                        if (card->inputs[c])
                            in.push_back (input.getReadPointer (c));

                    output.clear();
                    card->callback->audioDeviceIOCallbackWithContext (in.data(), (int) in.size(), output.getArrayOfWritePointers(), 2, 480, {});

                    for (int s = 0; s < 480; ++s)
                        heard[(size_t) (delay - 480 + s)] = output.getSample (0, s);
                }

                while (juce::Time::getMillisecondCounterHiRes() - start < (i + 1) * 480000.0 / sampleRate)
                    juce::MessageManager::getInstance()->runDispatchLoopUntil (1);
            }
        }

        te::Engine& engine;
        FakeCards* cards = nullptr;
        juce::AudioBuffer<float> input { 2, 480 }, output { 2, 480 };
        std::deque<float> heard = std::deque<float> ((size_t) delay, 0.0f);
    };

    void testRecordingAudio (te::Engine& engine, Room& player)
    {
        std::cout << "\nRecording audio" << std::endl;
        SessionRig rig (engine);
        TemporaryFolder folder;
        auto& session = rig.session;
        ui::Recorder recorder (session, rig.settings);
        juce::String problem;
        recorder.getFolder = [&] { return folder.getChildFile ("Recordings"); };
        recorder.onProblem = [&] (const juce::String& text) { problem = text; };

        // One click, at 2.5 beats
        const auto click = folder.getChildFile ("click.wav");
        {
            juce::AudioBuffer<float> sound (1, 48000);
            sound.clear();
            sound.setSample (0, 0, 0.9f);
            juce::WavAudioFormat format;
            std::unique_ptr<juce::OutputStream> stream (click.createOutputStream());
            format.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (48000.0).withNumChannels (1).withBitsPerSample (16))->writeFromAudioSampleBuffer (sound, 0, 48000);
        }
        auto song = song::createEmptySong();
        song.bpm = 120.0;
        session.openSong (song);
        ui::actions::addAudio (session, click.getFullPathName().toStdString(), "click", 2.5, 0);
        const auto before = session.getSong();
        player.run (0.2);

        // Where in the song a clip has the click, in beats
        const auto getClickBeat = [&] (const song::Placement& p, int channel = 0)
        {
            const auto& s = session.getSong();
            const auto file = session.getSoundFile (s.audio[(size_t) p.item].sound);
            return p.startBeat + (findPeak (file, channel, p.offset) - p.offset) * s.bpm / 60.0;
        };
        const auto wanted = 2.5 + 17.0 / 24000.0;        // the card says that it is 1200 samples late, and it is 1217

        session.setSongMode (false);
        recorder.setWhat (ui::Recorder::What::audio);
        recorder.setArmed (true);
        check ("The input can be opened", recorder.isArmed() && recorder.getAudio().isOpen(), problem);
        recorder.play();
        player.run (1.0);
        check ("Audio is recorded in the song, with a count-in", session.isSongMode() && ! recorder.isRecording() && session.getPosition() < 0.0 && ! session.liveClip);
        player.run (2.5);
        check ("What comes in is shown at once", recorder.isRecording() && session.liveClip && session.liveClip->peaks.size() > 50 && session.liveClip->startBeat == 0.0
                                                    && std::any_of (session.liveClip->peaks.begin(), session.liveClip->peaks.end(), [&] (auto& p) { return p.second > 0.3f && std::abs (p.first - wanted) < 0.2; }));
        recorder.stop();
        const auto after = session.getSong();
        const auto clip = after.playlist.back();
        const auto file = after.audio.empty() ? juce::File() : session.getSoundFile (after.audio.back().sound);
        check ("The recording becomes a clip on a mixer track of its own", after.playlist.size() == before.playlist.size() + 1 && clip.kind == song::Placement::Kind::audio && clip.track == 1
                                                                              && after.inserts[(size_t) after.audio.back().insert].name == "Recordings" && ! session.liveClip);
        check ("... of a file with a name of its own", file.existsAsFile() && file.getFileName() == "Recording 1.wav" && file.getParentDirectory() == folder.getChildFile ("Recordings"));
        const auto found = getClickBeat (clip);
        check ("The sound is where it was played, to the sample", std::abs (found - wanted) * 24000.0 < 1.5, juce::String ((found - wanted) * 24000.0, 2) + " samples off");
        check ("The clip begins where the recording did, and the count-in is left in the file", clip.startBeat == 0.0 && clip.offset > 1.9 && clip.offset < 2.2, juce::String (clip.offset, 3));
        session.undo();
        check ("It is one step to undo, and the file stays", session.getSong() == before && file.existsAsFile());
        session.redo();
        check ("... and to do again", session.getSong() == after);
        session.undo();

        // From the middle, without a count-in, in stereo
        rig.settings.setValue ("recordCountIn", false);
        recorder.setInput ({ {}, 0, true });
        session.setPosition (2.0);
        recorder.setArmed (true);
        recorder.play();
        player.run (0.8);
        recorder.setArmed (false);
        check ("Recording can end while the song goes on", session.isPlaying() && session.getSong().playlist.size() == before.playlist.size() + 1);
        const auto stereo = session.getSong().playlist.back();
        const auto left = getClickBeat (stereo, 0), right = getClickBeat (stereo, 1);
        check ("What is recorded follows the tempo from now on", session.getSong().audio.back().bpm == 120.0);
        check ("Stereo has both sides, in the same place", std::abs (left - wanted) * 24000.0 < 1.5 && std::abs (right - wanted) * 24000.0 < 1.5 && stereo.startBeat == 2.0,
               juce::String (left, 4) + ", " + juce::String (right, 4) + " for " + juce::String (wanted, 4));
        session.stop();
        session.undo();

        // Another try from the same place, and one that is given up
        session.setPosition (2.0);
        recorder.setArmed (true);
        recorder.play();
        player.run (0.5);
        recorder.stop();
        const auto firstTry = session.getSong();
        session.setPosition (2.0);
        recorder.play();
        player.run (0.5);
        recorder.stop();
        const auto& tries = session.getSong().playlist;
        check ("Another try from the same place mutes the one before", tries.size() == before.playlist.size() + 2 && tries[tries.size() - 2].mute && ! tries.back().mute
                                                                            && tries.back().track != tries[tries.size() - 2].track);
        session.undo();
        check ("... and undo gives it back", session.getSong() == firstTry);
        session.undo();

        // A new tempo in the middle: beats 2 to 3.2, and on from there at 150
        session.setPosition (2.0);
        recorder.play();
        player.run (0.6);
        session.change ([] (song::Song& s) { s.bpm = 150.0; });
        player.run (0.6);
        recorder.stop();
        {
            const auto& now = session.getSong();
            const auto a = now.playlist[now.playlist.size() - 2], b = now.playlist.back();
            const auto endOfA = a.startBeat + song::getLength (now, a);
            check ("... each at the tempo it was played at", now.audio[(size_t) a.item].bpm == 120.0 && now.audio[(size_t) b.item].bpm == 150.0 && now.audio[(size_t) a.item].sound == now.audio[(size_t) b.item].sound
                                                               && std::abs (endOfA - b.startBeat) < 0.05, juce::String (endOfA, 3) + " and " + juce::String (b.startBeat, 3));
            check ("A new tempo in the middle keeps both parts in their places", now.playlist.size() == before.playlist.size() + 2 && a.startBeat == 2.0 && std::abs (b.startBeat - 3.2) < 0.2 && endOfA <= b.startBeat + 1.0e-6
                                                                                    && song::getLength (now, b) > 1.2, juce::String (a.startBeat, 3) + " to " + juce::String (endOfA, 3) + ", " + juce::String (b.startBeat, 3));
        }

        while (session.canUndo())
            session.undo();

        ui::actions::addAudio (session, click.getFullPathName().toStdString(), "click", 2.5, 0);

        // A plugin that is late. The engine delays the rest to match, and that must not be counted twice.
        {
            const auto id = ui::actions::addEffect (session, 0, "eq");
            engine.getPluginManager().createBuiltInType<LatePlugin>();
            auto* effect = session.getPlugin (id);
            const auto late = createPlugin (effect->edit, LatePlugin::xmlTypeName);
            effect->getOwnerTrack()->pluginList.insertPlugin (late, 0, nullptr);
            session.setPosition (2.0);
            recorder.play();
            player.run (1.0);
            recorder.stop();
            const auto clickBeat = getClickBeat (session.getSong().playlist.back());
            check ("Plugins that are late do not move a recording", std::abs (clickBeat - wanted) * 24000.0 < 1.5, juce::String ((clickBeat - wanted) * 24000.0, 1) + " samples off");
            session.undo();
            session.undo();

            late->removeFromParent();
        }

        check ("The song is as before", session.getSong() == before);

        // Stopped in the count-in: nothing is left
        rig.settings.setValue ("recordCountIn", true);
        session.setPosition (0.0);
        const auto numFiles = [&] { return folder.getChildFile ("Recordings").getNumberOfChildFiles (juce::File::findFiles); };
        const auto filesBefore = numFiles();
        recorder.setArmed (true);
        recorder.play();
        player.run (0.7);
        recorder.stop();
        check ("Stopping in the count-in leaves nothing behind", session.getSong() == before && numFiles() == filesBefore);

        // Playback jumps while it records
        rig.settings.setValue ("recordCountIn", false);
        recorder.setArmed (true);
        recorder.play();
        player.run (0.6);
        session.setPosition (16.0);
        player.run (0.6);
        recorder.stop();
        const auto& jumped = session.getSong();
        check ("After a jump, each part is a clip where it was played", jumped.playlist.size() == before.playlist.size() + 2 && jumped.playlist[jumped.playlist.size() - 2].startBeat == 0.0
                                                                          && std::abs (jumped.playlist.back().startBeat - 16.0) < 0.15 && numFiles() == filesBefore + 1,
               juce::String (jumped.playlist.back().startBeat, 3));
        session.undo();

        // The sound card is taken away and comes back
        recorder.setArmed (true);
        recorder.play();
        player.run (1.6);
        auto& manager = engine.getDeviceManager().deviceManager;
        const auto setup = manager.getAudioDeviceSetup();
        problem = {};
        manager.closeAudioDevice();
        waitFor ([&] { return ! recorder.isArmed(); }, 1000);
        check ("Without its sound card the recording stops, and says so", ! recorder.isArmed() && problem.isNotEmpty());
        check ("... and the speakers are opened again", player.cards->current != nullptr && player.cards->current->isPlaying() && player.cards->current->inputs.isZero());
        const auto rescued = session.getSong().playlist.back();
        check ("... and what there was is kept", session.getSong().playlist.size() == before.playlist.size() + 1 && std::abs (getClickBeat (rescued) - wanted) * 24000.0 < 1.5);
        juce::ignoreUnused (setup);
        player.run (0.3);
        session.undo();

        // Another song in the middle
        recorder.setArmed (true);
        recorder.play();
        player.run (0.5);
        session.openSong (song);
        check ("Another song ends it", ! recorder.isArmed() && ! recorder.isBusy() && session.getSong() == song && ! session.liveClip);

        recorder.setArmed (true);
        player.run (0.1);
        check ("The input is open as long as the button is on", recorder.getAudio().isOpen());
        recorder.setArmed (false);
        player.run (0.1);
        check ("... and closed when it is off", ! recorder.getAudio().isOpen() && player.cards->current != nullptr && player.cards->current->isPlaying());

        // An input that does not work
        recorder.setInput ({ "Broken", 0, false });
        recorder.setWhat (ui::Recorder::What::audio);
        problem = {};
        recorder.setArmed (true);
        check ("An input that cannot be opened gives a message", ! recorder.isArmed() && problem.contains ("No permission"));
        session.play();
        player.run (0.3);
        check ("... and the speakers still work", session.isPlaying() && session.getPosition() > 0.2 && player.cards->current != nullptr && player.cards->current->input.isEmpty());
        session.stop();
    }

    /** Copies of sounds at another tempo, which are made in the background */
    void testTempo (te::Engine& engine, Player& player)
    {
        std::cout << "\nAudio that follows the tempo" << std::endl;
        SessionRig rig (engine);
        TemporaryFolder folder;
        auto& session = rig.session;
        const auto write = [&] (const juce::String& name, double seconds, const juce::StringPairArray& data = {})
        {
            // A tone of 300 Hz
            juce::AudioBuffer<float> sound (1, (int) std::lround (seconds * 48000.0));

            for (int i = 0; i < sound.getNumSamples(); ++i)
                sound.setSample (0, i, 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * 300.0 * i / 48000.0));

            const auto file = folder.getChildFile (name + ".wav");
            juce::WavAudioFormat format;
            std::unique_ptr<juce::OutputStream> stream (file.createOutputStream());
            std::unordered_map<juce::String, juce::String> values;

            for (auto& key : data.getAllKeys())
                values[key] = data[key];

            format.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (48000.0).withNumChannels (1).withBitsPerSample (24).withMetadataValues (values))
                ->writeFromAudioSampleBuffer (sound, 0, sound.getNumSamples());
            return file;
        };

        // What a file says about its tempo
        juce::String wrong;
        const auto expect = [&] (const juce::String& name, double seconds, double bpm, const juce::StringPairArray& data = {})
        {
            const auto file = write (name, seconds, data);

            if (const auto found = session.findTempo (file.getFullPathName().toStdString(), name); std::abs (found - bpm) > 1.0e-3)
                wrong << name << ": " << found << " ";
        };
        expect ("Drums 128 BPM", 7.5, 128.0);
        expect ("bpm_92.5_keys", 5.2, 92.5);
        expect ("pad-100bpm-Cm", 9.9, 100.0);
        expect ("loop_140_Fm", 4 * 4 * 60.0 / 140.0, 140.0);
        expect ("TR-808 loop 120", 8.0, 120.0);
        expect ("Drum Loop 47 BPM 124", 4 * 4 * 60.0 / 124.0, 124.0);
        expect ("Vocal_Loop_64_BPM_128_Am", 4 * 4 * 60.0 / 128.0, 128.0);
        expect ("Top Loop 101 - BPM 125", 8 * 4 * 60.0 / 125.0, 125.0);
        expect ("Drums 90 bpm 2", 7.0, 90.0);
        expect ("Strings 60", 4.0, 0.0);
        expect ("Synth 90", 8.0, 0.0);
        expect ("Atmosphere 120", 10.0, 0.0);
        expect ("Regn 120 sek", 120.0 / 4.0 * 1.0, 0.0);
        expect ("Rain 120 sec", 120.0 / 4.0 * 1.0, 0.0);
        expect ("Track 128kbps", 15.0, 0.0);
        expect ("kick 128 bpm", 0.4, 0.0);
        expect ("Take 120", 7.3, 0.0);
        expect ("Vokal", 8.0, 0.0);
        expect ("2026-12-30 opptak", 8.0, 0.0);
        expect ("bpm", 8.0, 0.0);
        expect ("9999999999999999999999 bpm", 8.0, 0.0);
        juce::StringPairArray acid;
        acid.set (juce::WavAudioFormat::acidTempo, "110");
        acid.set (juce::WavAudioFormat::acidBeats, "8");
        acid.set (juce::WavAudioFormat::acidNumerator, "4");
        acid.set (juce::WavAudioFormat::acidDenominator, "4");
        expect ("with data", 8 * 60.0 / 110.0, 110.0, acid);
        expect ("with wrong data", 3.0, 0.0, acid);
        check ("The tempo is found in the file or its name", wrong.isEmpty(), wrong);

        // Four bars at 128, dropped into a song at 120
        const auto loop = folder.getChildFile ("Drums 128 BPM.wav");
        auto song = song::createEmptySong();
        song.bpm = 120.0;
        session.openSong (song);
        ui::actions::addAudio (session, loop.getFullPathName().toStdString(), "Drums 128 BPM", 0.0, 0);
        check ("A loop that says its tempo fits at once", session.getSong().audio[0].bpm == 128.0 && std::abs (song::getLength (session.getSong()) - 16.0) < 1.0e-9);

        const auto isAbout = [] (int a, int b) { return std::abs (a - b) <= 6; };

        /** The pitch of what comes out. It can take a little while before a change is heard, and longer on a machine that is busy. */
        const auto getPitch = [&] (int wanted)
        {
            int n = 0;

            for (int tries = 0; tries < 20 && ! isAbout (n * 5, wanted); ++tries)
            {
                player.run (0.4);
                const auto& x = player.heard;
                n = 0;

                for (size_t k = 9600; k < std::min (x.size(), (size_t) 19200); ++k)
                    n += x[k - 1] < 0.0f && x[k] >= 0.0f;
            }

            return n * 5;
        };
        const auto waitForCopy = [&] { test::waitFor ([&] { return ! session.isStretching(); }, 60000); player.run (0.1); };

        waitForCopy();
        session.setSongMode (true);
        session.play();
        player.run (0.2);
        const auto kept = getPitch (300);
        check ("It is heard with its own pitch", isAbout (kept, 300), juce::String (kept) + " Hz");
        session.change ([] (song::Song& s) { s.bpm = 160.0; });
        waitForCopy();
        const auto faster = getPitch (300);
        check ("... also when the tempo changes while it plays", session.isPlaying() && isAbout (faster, 300), juce::String (faster) + " Hz");
        session.change ([] (song::Song& s) { s.audio[0].keepsPitch = false; });
        player.run (0.1);
        const auto record = getPitch (375);
        check ("... or with the pitch that follows, if that is wanted", isAbout (record, 375), juce::String (record) + " Hz");
        session.stop();

        // Many tempos in a short time, as when somebody drags the number
        session.beginGesture();

        for (int i = 0; i < 40; ++i)
        {
            session.change ([i] (song::Song& s) { s.audio[0].keepsPitch = true; s.bpm = 100.0 + i; });
            test::pump (2);
        }

        session.endGesture();
        const auto started = juce::Time::getMillisecondCounter();
        waitForCopy();
        const auto duration = juce::Time::getMillisecondCounter() - started;
        session.play();
        player.run (0.2);
        const auto last = getPitch (300);
        check ("After many tempos in a short time, the last one is heard", session.getSong().bpm == 139.0 && isAbout (last, 300) && duration < 30000, juce::String (last) + " Hz after " + juce::String (duration) + " ms");
        session.stop();

        // A hundred times as long takes a while to make, and then it is not wanted after all.
        const auto clipId = session.getSong().playlist[0].id;
        check ("A clip with a copy says so", session.getCopyState (clipId) == stretcher::Copy::State::ready);
        session.change ([] (song::Song& s) { s.audio[0].bpm = 999.0; s.bpm = 10.0; });
        const bool wasWaiting = session.getCopyState (clipId) == stretcher::Copy::State::waiting;
        session.change ([&] (song::Song& s) { s.audio[0].sound = folder.getChildFile ("pad-100bpm-Cm.wav").getFullPathName().toStdString(); s.audio[0].seconds = 9.9; s.audio[0].bpm = 100.0; s.bpm = 90.0; });
        waitForCopy();
        check ("... and when it is on its way", wasWaiting && session.getCopyState (clipId) == stretcher::Copy::State::ready);
        session.change ([] (song::Song& s) { s.audio[0].bpm = 0.0; });
        check ("... and when none is needed", ! session.getCopyState (clipId));

        // A file that goes away, and one that never was there
        session.change ([] (song::Song& s) { s.bpm = 90.0; s.audio[0].sound = "/gone.wav"; });
        waitForCopy();
        check ("A file that is missing does no harm", ! session.isStretching());
    }

    /** What the instruments get while somebody plays, and while it is recorded. */
    void testWheelsHeard (te::Engine& engine, Player& player)
    {
        std::cout << "\nWheels in the hand and in the song" << std::endl;
        constexpr auto bend = song::Wheel::bend, modulation = song::Wheel::modulation;
        SessionRig rig (engine);
        auto& session = rig.session;
        auto& live = session.getLiveInput();
        ui::Recorder recorder (session, rig.settings);

        auto song = song::createEmptySong();
        song.bpm = 120.0;
        song.channels[0].sound = song.channels[1].sound = "synth:lead";
        std::vector<te::Plugin::Ptr> owners;
        std::vector<MidiProbe*> probes;
        const auto open = [&] (const song::Song& s)
        {
            owners.clear();
            probes.clear();
            session.openSong (s);
            session.setSongMode (false);
            session.selectChannel (0);

            // In front of the instruments, on the tracks after those of the mixer. The newest edit is ours.
            const auto edits = engine.getActiveEdits().getEdits();
            const auto tracks = te::getAudioTracks (*edits.getLast());

            for (size_t i = 0; i < 2 && tracks.size() > (int) (s.inserts.size() + i); ++i)
            {
                probes.push_back (SilentPlugin::create<MidiProbe> (*edits.getLast(), owners.emplace_back()));
                tracks[(int) (s.inserts.size() + i)]->pluginList.insertPlugin (owners.back(), 2, nullptr);
            }

            player.run (0.2);
        };
        const auto turn = [&] (song::Wheel w, double value) { live.handleMessage (WheelPlayer::toMessage (w, value)); };

        /** What came since the last time: "b" and "m" with the value of the wheel, and "n" for a note. */
        const auto getHeard = [&] (size_t channel)
        {
            juce::StringArray result;

            for (auto& [at, m] : std::exchange (probes[channel]->messages, {}))
                if (m.isPitchWheel())               result.add ("b" + juce::String (m.getPitchWheelValue()));
                else if (m.isControllerOfType (1))  result.add ("m" + juce::String (m.getControllerValue()));
                else if (m.isNoteOn())              result.add ("n");

            return result.joinIntoString (" ");
        };
        const auto waitForBeat = [&] (double beat)
        {
            for (int i = 0; i < 800 && session.getPosition() >= beat; ++i)
                player.run (0.01);

            for (int i = 0; i < 800 && session.getPosition() < beat; ++i)
                player.run (0.01);
        };
        const auto record = [&]
        {
            recorder.setArmed (true);
            session.play();             // without the count-in
            recorder.setArmed (false);
            recorder.setArmed (true);
        };

        // The mod wheel has no spring, so it is often left somewhere.
        song.patterns[0].notesByChannel[0] = { { 0.0, 0.5, 60, 100 } };
        auto withWheel = song;
        withWheel.patterns[0].wheels[{ 0, modulation }] = { { 1.0, 0.3 }, { 2.0, 1.0 } };
        open (withWheel);
        check ("There is an instrument to listen to", probes.size() == 2);
        getHeard (0);
        turn (modulation, 100.0 / 127.0);
        player.run (0.1);
        auto heard = getHeard (0);
        check ("The wheel is heard while nothing plays", heard == "m100", heard);
        session.play();
        waitForBeat (3.0);
        heard = getHeard (0);
        check ("The song decides from the first beat", heard == "m0 n m38 m127", heard);
        waitForBeat (3.0);
        heard = getHeard (0);
        check ("... and in the next round", heard == "m0 n m38 m127", heard);
        session.stop();
        player.run (0.1);
        heard = getHeard (0);
        check ("... until it stops", heard == "m100", heard);

        // Turned while it plays
        withWheel.patterns[0].wheels[{ 0, modulation }] = { { 0.0, 1.0 }, { 3.0, 0.5 } };
        withWheel.patterns[0].wheels[{ 1, modulation }] = { { 0.0, 1.0 } };
        turn (modulation, 0.0);
        open (withWheel);
        session.play();
        waitForBeat (0.5);
        getHeard (0);
        turn (modulation, 60.0 / 127.0);
        player.run (0.05);
        turn (modulation, 40.0 / 127.0);
        waitForBeat (3.5);
        heard = getHeard (0);
        check ("The hand has it until the song has something new", heard == "m60 m40 m64", heard);
        waitForBeat (0.5);
        heard = getHeard (0);
        check ("... or starts again", heard == "m127 n", heard);
        live.handleMessage (juce::MidiMessage::pitchWheel (1, 8192 + 40));
        player.run (0.05);
        getHeard (0);
        getHeard (1);
        session.selectChannel (1);
        player.run (0.05);
        session.selectChannel (0);
        player.run (0.05);
        heard = getHeard (0) + getHeard (1);
        check ("To choose another channel is not to turn a wheel", ! heard.contains ("m"), heard);
        session.stop();
        turn (modulation, 0.0);
        turn (bend, 0.0);

        // Up and back again, while it is recorded
        for (auto isSong : { false, true })
        {
            open (song);
            session.setSongMode (isSong);
            record();
            player.run (0.3);
            getHeard (0);

            for (int i = 1; i <= 10; ++i)
            {
                turn (bend, i / 10.0);
                player.run (0.02);
            }

            turn (bend, 0.0);
            player.run (0.6);
            heard = getHeard (0).removeCharacters ("bn");
            const auto values = juce::StringArray::fromTokens (heard, " ", {});
            bool isUp = values.size() > 5;

            for (int i = 1; i + 1 < values.size(); ++i)
                isUp = isUp && values[i].getIntValue() > values[i - 1].getIntValue();

            check (isSong ? "... and in the song" : "What is recorded is heard once", isUp && values[values.size() - 1] == "8192", heard);
            recorder.stop();
            recorder.setArmed (false);
        }

        // Over something that was there
        withWheel = song;

        for (int i = 0; i < 32; ++i)
            withWheel.patterns[0].wheels[{ 0, bend }].push_back ({ i / 8.0, i % 2 == 0 ? -0.2 : 0.2 });

        open (withWheel);
        record();
        player.run (0.3);
        turn (bend, 0.5);
        player.run (0.02);
        getHeard (0);

        for (int i = 1; i <= 10; ++i)
        {
            turn (bend, 0.5 + i / 20.0);
            player.run (0.03);
        }

        heard = getHeard (0);
        check ("The old curve is not heard while the hand turns", heard.containsChar ('b') && ! heard.contains ("b6554") && ! heard.contains ("b9830"), heard);
        turn (bend, 0.0);
        recorder.stop();
        recorder.setArmed (false);

        // Another channel, with the wheel up
        const auto getMoves = [&] (int channel, song::Wheel w)
        {
            const auto& wheels = session.getSong().patterns[0].wheels;
            const auto it = wheels.find ({ channel, w });
            return it != wheels.end() ? it->second : std::vector<song::WheelMove>();
        };
        open (song);
        record();
        player.run (0.2);
        turn (modulation, 0.8);
        player.run (0.2);
        session.selectChannel (1);
        player.run (0.1);
        live.noteOn (1, 60, 100);
        player.run (0.2);
        live.noteOff (1, 60);
        turn (modulation, 0.0);
        player.run (0.3);
        recorder.stop();
        recorder.setArmed (false);
        {
            const auto first = getMoves (0, modulation), second = getMoves (1, modulation);
            check ("A wheel that comes along to another channel ends in the first", first.size() == 2 && std::abs (first[0].value - 0.8) < 0.01 && first[1].value == 0.0);
            check ("... and begins in the other", second.size() == 2 && first.size() == 2 && std::abs (second[0].value - 0.8) < 0.01 && std::abs (second[0].beat - first[1].beat) < 0.01 && second[1].value == 0.0);
        }

        const auto playNote = [&]
        {
            live.noteOn (session.getChannel(), 60, 100);
            player.run (0.1);
            live.noteOff (session.getChannel(), 60);
        };

        // There and back again, and a pattern without anything in it where the wheel is up all the time
        open (song);
        record();
        player.run (0.2);
        turn (modulation, 0.8);
        player.run (0.2);
        session.selectChannel (1);
        player.run (0.2);
        session.selectChannel (0);
        player.run (0.2);
        const auto noteAt = session.getPosition();
        playNote();
        player.run (0.3);
        recorder.stop();
        recorder.setArmed (false);
        check ("A wheel that comes back to a channel is recorded there again", std::abs (song::getWheel (session.getSong().patterns[0], 0, modulation, noteAt) - 0.8) < 0.01
                                                                                 && song::getWheel (session.getSong().patterns[0], 0, modulation, noteAt - 0.6) == 0.0 && getMoves (1, modulation).empty());
        open (song);
        record();
        waitForBeat (1.0);
        waitForBeat (1.0);
        playNote();
        player.run (0.3);
        recorder.stop();
        recorder.setArmed (false);
        {
            const auto moves = getMoves (0, modulation);
            check ("One that stood there for a whole round is there from the first beat", moves.size() == 1 && moves[0].beat == 0.0 && std::abs (moves[0].value - 0.8) < 0.01);
        }

        // Over an old curve: in the pattern, and in the song with clips on top of each other
        withWheel = song;
        withWheel.patterns[0].notesByChannel[0] = { { 0.0, 0.25, 40, 100 } };
        withWheel.patterns[0].wheels[{ 0, modulation }] = { { 0.0, 0.1 }, { 1.0, 0.2 }, { 1.75, 0.3 }, { 3.0, 0.4 } };
        withWheel.playlist = { { 1, 0, 0.0, 0 } };

        for (auto isSong : { false, true })
        {
            turn (modulation, 0.0);
            open (withWheel);
            session.setSongMode (isSong);
            record();

            while (session.isPlaying() && session.getPosition() < 1.4)
                player.run (0.01);

            turn (modulation, 0.8);
            player.run (0.05);
            turn (modulation, 0.7);

            while (session.isPlaying() && session.getPosition() < 3.4)
                player.run (0.01);

            const auto whileRecording = getHeard (0).replace ("n ", "");
            recorder.stop();
            recorder.setArmed (false);
            session.setPosition (0.0);
            player.run (0.1);
            getHeard (0);
            session.play();

            while (session.isPlaying() && session.getPosition() < 3.4)
                player.run (0.01);

            const auto afterwards = getHeard (0).replace ("n ", "");
            session.stop();
            check (isSong ? "... and in the song" : "Over an old curve, a recording sounds as it did when it was made", whileRecording.endsWith ("m13 m25 m102 m89 m51") && afterwards.endsWith ("m13 m25 m102 m89 m51"), whileRecording + " | " + afterwards);
        }

        turn (modulation, 0.0);
        const auto playUntil = [&] (double beat)
        {
            for (int i = 0; i < 1000 && session.isPlaying() && session.getPosition() < beat; ++i)
                player.run (0.01);
        };

        // The record button in the middle of a round, with the wheel already in the hand
        withWheel = song;
        withWheel.patterns[0].wheels[{ 0, modulation }] = { { 0.0, 0.1 }, { 0.5, 0.2 }, { 1.0, 0.3 } };
        open (withWheel);
        session.play();
        playUntil (1.5);
        turn (modulation, 0.8);
        playUntil (2.0);
        recorder.setArmed (true);
        playUntil (2.4);
        playNote();
        player.run (0.3);
        recorder.stop();
        recorder.setArmed (false);
        {
            const auto old = withWheel.patterns[0].wheels.at ({ 0, modulation }), moves = getMoves (0, modulation);
            check ("To begin in the middle leaves what is before it alone", moves.size() == 4 && std::equal (old.begin(), old.end(), moves.begin()) && std::abs (moves[3].beat - 2.0) < 0.15 && std::abs (moves[3].value - 0.8) < 0.01,
                   juce::String ((int) moves.size()) + " moves, the last at " + juce::String (moves.empty() ? -1.0 : moves.back().beat, 2));
        }

        // From a long pattern to a short one
        turn (modulation, 0.0);
        withWheel.patterns[0].wheels.clear();
        withWheel.patterns[0].lengthBeats = 16.0;
        withWheel.patterns.push_back ({ "Short", 4.0 });
        withWheel.patterns[1].wheels[{ 0, modulation }] = { { 0.0, 0.1 }, { 2.0, 0.2 } };
        open (withWheel);
        record();
        playUntil (5.0);
        turn (modulation, 0.8);
        playUntil (5.6);
        session.selectPattern (1);
        player.run (0.6);
        recorder.stop();
        recorder.setArmed (false);
        check ("A shorter pattern does not get longer because a wheel is up", session.getSong().patterns[1] == withWheel.patterns[1] && ! session.getSong().patterns[0].wheels.empty(),
               juce::String (session.getSong().patterns[1].lengthBeats, 1) + " beats");
        turn (modulation, 0.0);

        // Another sound, while the wheel is up. The pattern is long, so that it does not start again before the last note.
        withWheel = song;
        withWheel.patterns[0].lengthBeats = 16.0;
        withWheel.patterns[0].notesByChannel[0] = { { 0.0, 2.0, 60, 100 }, { 5.0, 2.0, 60, 100 } };
        withWheel.patterns[0].wheels[{ 0, bend }] = { { 0.0, 1.0 } };
        open (withWheel);
        const auto getPitch = [&] (double beat)
        {
            while (session.isPlaying() && session.getPosition() < beat)
                player.run (0.01);

            player.run (0.5);
            const auto& x = player.heard;
            double best = 0.0;
            int period = 1;

            for (int lag = 100; lag < 600; ++lag)
            {
                double same = 0.0, all = 1.0e-9;

                for (size_t i = 0; i < 20000 && i + (size_t) lag < x.size(); ++i)
                {
                    const double a = x[i], b = x[i + (size_t) lag];
                    same += a * b;
                    all += 0.5 * (a * a + b * b);
                }

                if (same / all > best + 0.01)
                {
                    best = same / all;
                    period = lag;
                }
            }

            return sampleRate / period;
        };
        session.play();
        const auto before = getPitch (0.5);
        ui::actions::replaceSound (session, 0, "synth:keys", "Keys");
        const auto after = getPitch (5.5);
        check ("A new sound knows about the wheels at once", std::abs (before - 293.7) < 5.0 && std::abs (after - 293.7) < 5.0, juce::String (before, 1) + " and " + juce::String (after, 1) + " Hz");
        session.stop();
    }

    /** Whoever plays hears the sound late, and what they do then belongs a little earlier. */
    void testWheelsAtStart (te::Engine& engine, Player& player)
    {
        SessionRig rig (engine);
        auto& session = rig.session;
        auto& live = session.getLiveInput();
        ui::Recorder recorder (session, rig.settings);
        auto song = song::createEmptySong();
        song.bpm = 120.0;

        for (auto isLetGo : { true, false })
        {
            session.openSong (song);
            player.run (0.2);
            live.handleMessage (WheelPlayer::toMessage (song::Wheel::bend, 0.5));
            player.run (0.1);
            recorder.setArmed (true);
            session.play();
            recorder.setArmed (false);
            recorder.setArmed (true);
            player.run (0.03);

            if (isLetGo)
                live.handleMessage (WheelPlayer::toMessage (song::Wheel::bend, 0.0));

            player.run (0.3);
            live.noteOn (0, 60, 100);
            player.run (0.2);
            live.noteOff (0, 60);
            player.run (0.6);
            recorder.stop();
            recorder.setArmed (false);
            const auto& patterns = session.getSong().patterns;
            const bool hasWheels = std::any_of (patterns.begin(), patterns.end(), [] (auto& p) { return ! p.wheels.empty(); });
            check (isLetGo ? "A wheel let go of before the start is heard is not recorded" : "... but one that is held is", session.getOutputDelay() > 0.09 && hasWheels != isLetGo);
        }
    }

    /** The song takes a wheel back right where a recording begins, after somebody turned it in the count-in. */
    void testWheelsAfterCountIn (te::Engine& engine, Player& player)
    {
        SessionRig rig (engine);
        auto& session = rig.session;
        ui::Recorder recorder (session, rig.settings);
        rig.settings.setValue ("recordCountIn", true);
        auto song = song::createEmptySong();
        song.bpm = 120.0;
        song.patterns[0].wheels[{ 0, song::Wheel::modulation }] = { { 0.0, 0.1 }, { 1.0, 0.2 } };
        song.playlist = { { 1, 0, 4.0, 0 } };
        int numWrong = 0;

        for (int i = 0; i < 12; ++i)
        {
            session.openSong (song);
            session.setSongMode (true);
            session.setPosition (4.0);
            recorder.setArmed (true);
            recorder.play();
            player.run (0.5 + i * 0.003);
            session.getLiveInput().handleMessage (WheelPlayer::toMessage (song::Wheel::modulation, 0.8));

            for (int j = 0; j < 1000 && session.getPosition() < 4.3; ++j)
                player.run (0.005);

            session.getLiveInput().noteOn (0, 60, 100);
            player.run (0.05);
            session.getLiveInput().noteOff (0, 60);
            player.run (0.2);
            recorder.stop();
            recorder.setArmed (false);
            const auto& now = session.getSong();
            numWrong += now.playlist.size() != 2 || ! now.patterns[(size_t) now.playlist.back().item].wheels.empty();
            session.getLiveInput().handleMessage (WheelPlayer::toMessage (song::Wheel::modulation, 0.0));
        }

        check ("After a count-in, the song has its wheels back, also with small blocks", numWrong == 0, juce::String (numWrong) + " wrong");
    }

    /** Notes that are played while the song runs. */
    void testRecordingNotes (te::Engine& engine, Player& player)
    {
        std::cout << "\nRecording notes" << std::endl;
        SessionRig rig (engine);
        auto& session = rig.session;
        auto& live = session.getLiveInput();
        ui::Recorder recorder (session, rig.settings);
        auto song = song::createEmptySong();
        song.bpm = 120.0;
        session.openSong (song);
        player.run (0.2);

        const auto waitForBeat = [&] (double beat, bool after)
        {
            // Past `beat`, and for the next round of the pattern: first until it has started again.
            for (int i = 0; i < 800 && after && session.getPosition() >= beat; ++i)
                player.run (0.01);

            for (int i = 0; i < 800 && session.getPosition() < beat; ++i)
                player.run (0.01);

            return session.getPosition();
        };
        const auto getNotes = [&]() -> std::vector<song::Note>
        {
            const auto& notes = session.getSong().patterns[(size_t) session.getPattern()].notesByChannel;
            const auto it = notes.find (0);
            return it != notes.end() ? it->second : std::vector<song::Note>();
        };
        const auto play = [&] (int pitch, double beats)
        {
            const auto start = session.getPosition();
            live.noteOn (0, pitch, 90);
            player.run (beats * 0.5);
            live.noteOff (0, pitch);
            return start;
        };

        // The metronome alone, and a silent song
        session.play();
        check ("An empty pattern is silent", player.run (0.7) < 1.0e-5f);
        session.setMetronome (true);
        player.run (0.3);
        check ("The metronome is heard", player.run (1.2) > 0.02f);
        session.setMetronome (false);
        player.run (0.5);
        check ("... until it is off", player.run (0.8) < 1.0e-5f);
        recorder.stop();

        // With a count-in, which must not be recorded
        recorder.setArmed (true);
        check ("Arming does not start anything", ! session.isPlaying() && ! recorder.isRecording());
        recorder.play();
        const auto clicks = player.run (0.8);
        play (61, 0.25);
        check ("One bar is counted in, and heard", clicks > 0.02f && ! recorder.isRecording(), juce::String (clicks, 3));

        waitForBeat (1.0, true);
        check ("Then it records", recorder.isRecording());
        const auto first = play (62, 0.5), second = play (63, 0.25);
        player.run (0.4);
        auto notes = getNotes();
        check ("What is played ends up in the pattern", notes.size() == 2 && notes[0].pitch == 62 && notes[1].pitch == 63 && notes[0].velocity == 90, juce::String ((int) notes.size()));

        if (notes.size() == 2)
        {
            check ("... where it was played", std::abs (notes[0].startBeat - first) < 0.07 && std::abs (notes[1].startBeat - second) < 0.07,
                   juce::String (notes[0].startBeat, 3) + " for " + juce::String (first, 3) + ", " + juce::String (notes[1].startBeat, 3) + " for " + juce::String (second, 3));
            check ("... and as long", std::abs (notes[0].lengthBeats - 0.5) < 0.07 && std::abs (notes[1].lengthBeats - 0.25) < 0.07,
                   juce::String (notes[0].lengthBeats, 3) + ", " + juce::String (notes[1].lengthBeats, 3));
        }

        // The next round adds to it. One note is held past the end of the pattern.
        waitForBeat (3.5, true);
        play (65, 1.0);
        player.run (0.4);
        notes = getNotes();
        check ("The next round adds more", notes.size() == 3);

        if (notes.size() == 3)
            check ("A note stops at the end of the pattern", std::abs (notes[2].startBeat + notes[2].lengthBeats - 4.0) < 1.0e-6, juce::String (notes[2].startBeat + notes[2].lengthBeats, 3));

        live.noteOn (0, 70, 90);
        player.run (0.3);
        recorder.stop();
        notes = getNotes();
        check ("A key that is down when it stops is kept too", notes.size() == 4 && ! session.isPlaying());
        check ("The record button stays on, as in FL Studio", recorder.isArmed() && ! recorder.isBusy());
        recorder.setArmed (false);
        live.noteOff (0, 70);
        session.undo();
        check ("All of it is one step to undo", session.getSong() == song && ! session.canUndo());
        session.redo();
        check ("... and to do again", getNotes().size() == 4);
        session.undo();

        // The wheels, on whatever MIDI channel the keyboard sends
        {
            const auto turn = [&] (song::Wheel w, double value)
            {
                auto m = WheelPlayer::toMessage (w, value);
                m.setChannel (3);
                live.handleMessage (m);
            };
            const auto getMoves = [&] (song::Wheel w) -> std::vector<song::WheelMove>
            {
                const auto& wheels = session.getSong().patterns[(size_t) session.getPattern()].wheels;
                const auto it = wheels.find ({ session.getChannel(), w });
                return it != wheels.end() ? it->second : std::vector<song::WheelMove>();
            };
            const auto getAt = [&] (song::Wheel w, double beat) { return song::getWheel (getMoves (w), beat); };
            constexpr auto bend = song::Wheel::bend, modulation = song::Wheel::modulation;

            turn (modulation, 0.5);         // before it begins
            recorder.setArmed (true);
            session.play();
            recorder.setArmed (false);
            recorder.setArmed (true);
            waitForBeat (1.0, false);
            player.run (0.05);
            const auto noteAt = play (62, 0.25);
            const auto from = session.getPosition();

            for (int i = 1; i <= 40; ++i)
            {
                turn (bend, i / 40.0);
                turn (bend, i / 40.0 + (i < 40 ? 0.001 : 0.0));      // trembling
                player.run (0.01);
            }

            const auto top = session.getPosition();
            player.run (0.1);
            turn (bend, 0.0);
            const auto down = session.getPosition();
            player.run (0.2);
            const auto moves = getMoves (bend);
            check ("A wheel is recorded", moves.size() > 15 && moves.size() <= 42 && getAt (bend, from - 0.1) == 0.0 && std::abs (getAt (bend, (from + top) / 2.0) - 0.5) < 0.15 && getAt (bend, top + 0.05) > 0.99
                                                && getAt (bend, down + 0.1) == 0.0, juce::String ((int) moves.size()) + " moves, " + juce::String (getAt (bend, (from + top) / 2.0), 2) + " in the middle");
            check ("One that was turned already is there from the start", getMoves (modulation).size() == 1 && getMoves (modulation)[0].beat == 0.0 && std::abs (getMoves (modulation)[0].value - 0.5) < 0.01);
            check ("... together with the notes", ! getNotes().empty() && std::abs (getNotes().back().startBeat - noteAt) < 0.07);

            // The next round turns the bend where nothing was, and over a part of the first turn
            const auto middle = (from + top) / 2.0;
            waitForBeat (middle, true);
            turn (bend, -1.0);
            player.run (0.05);
            turn (bend, -0.5);
            player.run (0.05);
            turn (bend, 0.0);
            player.run (0.3);
            const auto now = getMoves (bend);
            check ("Another round replaces only what it turns over", std::any_of (now.begin(), now.end(), [] (auto& m) { return m.value == -1.0; }) && getAt (bend, from + 0.05) == song::getWheel (moves, from + 0.05)
                                                                           && std::none_of (now.begin(), now.end(), [&] (auto& m) { return m.beat > middle + 0.12 && m.beat < middle + 0.17 && m.value > 0.0; }));
            recorder.stop();
            recorder.setArmed (false);
            session.undo();
            check ("Wheels are in the same step to undo", session.getSong() == song);
            turn (modulation, 0.0);
            live.takeEvents();

            // Nobody plays, and the wheel trembles
            recorder.setArmed (true);
            session.setSongMode (true);
            session.play();
            recorder.setArmed (false);
            recorder.setArmed (true);

            for (int i = 0; i < 30; ++i)
            {
                turn (bend, i % 2 == 0 ? 0.003 : -0.005);
                player.run (0.01);
            }

            recorder.stop();
            recorder.setArmed (false);
            check ("A wheel that trembles is not a recording", session.getSong() == song);

            // Only the wheel, for notes that are there already
            recorder.setArmed (true);
            session.play();
            recorder.setArmed (false);
            recorder.setArmed (true);
            player.run (0.2);
            turn (modulation, 1.0);
            player.run (0.3);
            recorder.stop();
            recorder.setArmed (false);
            check ("In the song, a wheel alone gets a clip", session.getSong().playlist.size() == 1 && session.getSong().patterns[(size_t) session.getSong().playlist[0].item].wheels.size() == 1);
            session.undo();
            turn (modulation, 0.0);
            session.setSongMode (false);
            live.takeEvents();
            check ("... and all of it is one step", session.getSong() == song);
        }

        // Something else is changed in the middle
        recorder.setArmed (true);
        session.play();
        recorder.setArmed (false);
        recorder.setArmed (true);
        check ("It can begin while the song plays, without a count-in", recorder.isArmed());
        waitForBeat (1.0, false);
        play (62, 0.25);
        player.run (0.3);
        session.change ([] (song::Song& s) { s.masterDb = -7.0; });
        const auto withFader = session.getSong();
        play (64, 0.25);
        player.run (0.3);
        recorder.stop();
        check ("A change in between is a step of its own", getNotes().size() == 2);
        session.undo();
        check ("... first the notes after it", session.getSong() == withFader);
        session.undo();
        check ("... then the change", getNotes().size() == 1 && session.getSong().masterDb != -7.0);
        session.undo();
        check ("... then the notes before it", session.getSong() == song);

        // Fixed to the grid. Just before the end means the first beat.
        recorder.setQuantising (true);
        rig.settings.setValue ("recordCountIn", false);
        recorder.setArmed (true);
        recorder.play();
        waitForBeat (1.0, false);
        play (60, 0.3);
        waitForBeat (3.93, false);
        play (61, 0.3);
        player.run (0.5);
        recorder.stop();
        notes = getNotes();
        check ("Notes can go to the nearest step", notes.size() == 2 && notes[0].startBeat == 1.0 && notes[0].lengthBeats == 0.25 && notes[1].startBeat == 0.0,
               notes.size() == 2 ? juce::String (notes[0].startBeat) + ", " + juce::String (notes[1].startBeat) : juce::String ((int) notes.size()));
        recorder.setQuantising (false);

        // Another pattern right after a note
        recorder.play();
        waitForBeat (1.0, false);
        play (62, 0.1);
        session.change ([] (song::Song& s) { s.patterns.push_back ({ "Other", 4.0 }); });
        const auto recordedIn = session.getPattern();
        session.selectPattern ((int) session.getSong().patterns.size() - 1);
        player.run (0.5);
        recorder.stop();
        check ("A note stays in the pattern where it was played", song::isEmpty (session.getSong().patterns.back()) && ! song::isEmpty (session.getSong().patterns[(size_t) recordedIn]));

        // While something is dragged
        session.openSong (song);
        recorder.setArmed (true);
        recorder.play();
        waitForBeat (0.5, false);
        session.beginGesture();
        play (62, 0.1);
        session.change ([] (song::Song& s) { s.masterDb = -9.0; });
        play (64, 0.1);
        player.run (0.4);
        session.change ([] (song::Song& s) { s.masterDb = -12.0; });
        session.endGesture();
        player.run (0.2);
        check ("Notes that are played while a knob is turned are kept", getNotes().size() == 2 && session.getSong().masterDb == -12.0, juce::String ((int) getNotes().size()));
        session.beginGesture();
        play (65, 0.1);
        recorder.stop();
        const auto during = getNotes().size();
        session.change ([] (song::Song& s) { s.masterDb = -3.0; });
        session.endGesture();
        player.run (0.1);
        check ("... also when it is stopped in the middle of that", during == 2 && getNotes().size() == 3 && session.getSong().masterDb == -3.0);

        for (int i = 0; i < 4; ++i)
            session.undo();

        check ("... and the undo history is in order", session.getSong() == song && ! session.canUndo());

        // In the song: a pattern of its own in the playlist
        auto demo = ui::createDemoSong();
        demo.bpm = 120.0;
        session.openSong (demo);
        rig.settings.setValue ("recordCountIn", true);
        session.setPosition (1.0);
        recorder.setArmed (true);
        recorder.play();
        player.run (0.1);
        check ("The count-in begins before the song", session.getPosition() < 0.0, juce::String (session.getPosition(), 2));
        waitForBeat (6.0, false);
        const auto inSong = play (62, 0.5);
        player.run (0.4);
        recorder.stop();
        const auto& after = session.getSong();
        const auto clip = after.playlist.back();
        const auto& recorded = after.patterns[(size_t) clip.item].notesByChannel;
        check ("A recording in the song gets a pattern and a clip of its own", after.playlist.size() == demo.playlist.size() + 1 && after.patterns.size() == demo.patterns.size() + 1
                                                                                  && session.getPattern() == clip.item);
        check ("... at the bar where it began", clip.startBeat == 0.0 && recorded.count (0) == 1 && recorded.at (0).size() == 1
                                                   && std::abs (recorded.at (0)[0].startBeat - inSong) < 0.07,
               recorded.count (0) == 1 ? juce::String (recorded.at (0)[0].startBeat, 3) + " for " + juce::String (inSong, 3) : juce::String());
        session.undo();
        check ("... and is one step to undo", session.getSong() == demo);

        // Undone in the middle, and patterns that get other numbers
        rig.settings.setValue ("recordCountIn", false);
        recorder.play();
        player.run (0.3);
        play (62, 0.2);
        player.run (0.4);
        session.undo();
        play (63, 0.2);
        player.run (0.4);
        session.selectPattern (0);
        ui::actions::clonePattern (session);
        play (64, 0.2);
        player.run (0.4);
        recorder.stop();
        {
            const auto& now = session.getSong();
            const auto& notesNow = now.patterns[(size_t) now.playlist.back().item].notesByChannel;
            check ("Undo and new patterns do not disturb a recording", now.playlist.size() == demo.playlist.size() + 1 && notesNow.count (0) == 1 && notesNow.at (0).size() == 2
                                                                          && notesNow.at (0)[0].pitch == 63 && notesNow.at (0)[1].pitch == 64);
        }
        recorder.play();
        player.run (0.3);
        session.setSongMode (false);
        player.run (0.1);
        check ("From the song to a pattern ends it", ! recorder.isArmed() && ! recorder.isBusy() && session.isPlaying());
        session.stop();
        session.openSong (demo);
        session.setSongMode (true);

        // Past the end of the song, which otherwise starts again
        session.setPosition (song::getLength (demo) - 1.0);
        rig.settings.setValue ("recordCountIn", false);
        recorder.setArmed (true);
        recorder.play();
        player.run (1.5);
        check ("The song goes on past its end while it records", session.getPosition() > song::getLength (demo) + 1.0, juce::String (session.getPosition(), 1));
        recorder.stop();
        session.setPosition (song::getLength (demo) - 1.0);
        session.play();
        player.run (1.5);
        check ("... and starts again when it does not", session.getPosition() < 8.0, juce::String (session.getPosition(), 1));
        session.stop();
    }
}

int main()
{
    juce::ScopedJuceInitialiser_GUI init;

    {
        te::Engine engine ("SkDawRecordingTest", nullptr, std::make_unique<Behaviour>());
        Room room (engine);
        testRecordingAudio (engine, room);
    }

    {
        te::Engine engine ("SkDawLatencyTest", nullptr, std::make_unique<Behaviour>());
        Player player (engine, 4800);
        testWheelsAtStart (engine, player);
    }

    {
        te::Engine engine ("SkDawSmallBlockTest", nullptr, std::make_unique<Behaviour>());
        Player player (engine, 0, 128);
        testWheelsAfterCountIn (engine, player);
    }

    te::Engine engine ("SkDawSessionTest", nullptr, std::make_unique<Behaviour>());
    Player player (engine);

    {
        SessionRig rig (engine);
        testUndo (rig.session);
    }

    SessionRig rig (engine);
    testSelection (rig.session);
    testPlayback (engine, rig.session, player);
    testMasterStaysSelected (engine);
    testMeters (engine, player);
    testLargePlugins (engine);
    testMovingKnobs (engine, player);
    testLiveInput (engine, player);
    testTempo (engine, player);
    testWheelsHeard (engine, player);
    testRecordingNotes (engine, player);
    return finish();
}
