// SPDX-License-Identifier: AGPL-3.0-only
/*  The open song as the panels see it: playback on a simulated sound card, undo, and selection. */
#include "SessionRig.h"

using namespace test;

namespace
{
    /** Plays in real time without a sound card, and remembers how loud it was. */
    struct Player
    {
        explicit Player (te::Engine& e) : engine (e)
        {
            te::HostedAudioDeviceInterface::Parameters p;
            p.sampleRate = sampleRate;
            p.blockSize = buffer.getNumSamples();
            p.inputChannels = 0;
            p.outputChannels = 2;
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

        /** Returns the peak. */
        float run (double seconds)
        {
            float peak = 0.0f;
            juce::MidiBuffer midi;
            const auto start = juce::Time::getMillisecondCounterHiRes();

            for (int i = 0; i < seconds * sampleRate / buffer.getNumSamples(); ++i)
            {
                buffer.clear();
                device.processBlock (buffer, midi);
                peak = juce::jmax (peak, buffer.getMagnitude (0, buffer.getNumSamples()));

                while (juce::Time::getMillisecondCounterHiRes() - start < (i + 1) * 1000.0 * buffer.getNumSamples() / sampleRate)
                    juce::MessageManager::getInstance()->runDispatchLoopUntil (1);
            }

            return peak;
        }

        te::Engine& engine;
        te::HostedAudioDeviceInterface& device { engine.getDeviceManager().getHostedAudioDeviceInterface() };
        juce::AudioBuffer<float> buffer { 2, 480 };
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

int main()
{
    juce::ScopedJuceInitialiser_GUI init;
    te::Engine engine ("SkDawSessionTest", nullptr, std::make_unique<Behaviour>());
    Player player (engine);

    {
        SessionRig rig (engine);
        testUndo (rig.session);
    }

    SessionRig rig (engine);
    testSelection (rig.session);
    testPlayback (engine, rig.session, player);
    testMeters (engine, player);
    testLargePlugins (engine);
    return finish();
}
