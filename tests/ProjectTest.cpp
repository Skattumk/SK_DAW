// SPDX-License-Identifier: AGPL-3.0-only
/*  Project files, export, effects and VST3 plugins, the way the menus use them. */
#include "SessionRig.h"
#include "song/SongEdits.h"
#include "song/SongFile.h"
#include "ui/Actions.h"
#include "ui/BuiltIn.h"
#include "ui/Effects.h"
#include "ui/Export.h"
#include "ui/PluginWindows.h"
#include "ui/Project.h"

#include <set>

using namespace test;

namespace
{
    juce::File writeSound (const juce::File& target)
    {
        target.getParentDirectory().createDirectory();
        target.deleteFile();
        juce::AudioBuffer<float> sound (1, 4800);
        sound.clear();
        sound.setSample (0, 0, 0.5f);
        juce::WavAudioFormat format;
        std::unique_ptr<juce::OutputStream> stream (target.createOutputStream());
        auto writer = format.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (48000.0).withNumChannels (1).withBitsPerSample (16));
        writer->writeFromAudioSampleBuffer (sound, 0, sound.getNumSamples());
        return target;
    }

    void testProject (te::Engine& engine)
    {
        std::cout << "\nProject files" << std::endl;
        SessionRig rig (engine);
        TemporaryFolder folder;
        auto& session = rig.session;
        ui::Project project (session, rig.settings, rig.data.folder);

        check ("The demo song is not modified at first", ! project.isModified());
        session.change ([] (song::Song& s) { s.bpm = 99.0; });
        check ("A change is noticed", project.isModified());
        session.undo();
        check ("... and undoing it too", ! project.isModified());
        session.change ([] (song::Song& s) { s.bpm = 99.0; });

        // A name with letters that are not in ASCII
        const auto file = folder.getChildFile (theme::utf8 ("Blåbær.skdaw"));
        const auto saved = session.getSong();
        check ("Can be saved", project.save (file).wasOk() && file.existsAsFile() && ! project.isModified());
        check ("... and has the name of the file", project.getName() == theme::utf8 ("Blåbær"));

        project.startNew();
        check ("A new project is empty", song::getLength (session.getSong()) == 0.0 && project.getFile() == juce::File() && ! session.canUndo());
        check ("Opening gives back the same song", project.open (file).wasOk() && session.getSong() == saved && ! project.isModified());
        check ("It is the first recent file", ! project.getRecentFiles().empty() && project.getRecentFiles().front() == file);
        check ("The next version has a number", project.getNextVersion().getFileName() == theme::utf8 ("Blåbær 2.skdaw"), project.getNextVersion().getFileName());

        // Damaged and wrong files
        const auto bad = folder.getChildFile ("bad.skdaw");
        bad.replaceWithText (file.loadFileAsString().dropLastCharacters (500));
        check ("A damaged file changes nothing", project.open (bad).failed() && session.getSong() == saved && project.getFile() == file);
        bad.replaceWithText ("hello");
        check ("Neither does another kind of file", project.open (bad).failed() && session.getSong() == saved);
        check ("... or one that is gone", project.open (folder.getChildFile ("gone.skdaw")).failed() && session.getSong() == saved);

        // Backups
        const auto before = file.loadFileAsString();
        session.change ([] (song::Song& s) { s.bpm = 140.0; });
        project.save (file);
        auto backups = project.getBackupFolder().findChildFiles (juce::File::findFiles, false, "*.skdaw");
        check ("Saving again keeps the old version", backups.size() == 1 && backups[0].loadFileAsString() == before);

        // Another project, whose name begins in the same way
        const auto other = folder.getChildFile (theme::utf8 ("Blåbær 2.skdaw"));
        project.save (other);

        for (int i = 0; i < ui::Project::maxBackups + 5; ++i)
        {
            session.change ([i] (song::Song& s) { s.bpm = 100.0 + i; });
            project.save (other);
            project.save (other);
        }

        const auto count = [&] (const juce::String& pattern) { return project.getBackupFolder().getNumberOfChildFiles (juce::File::findFiles, pattern); };
        check ("The number of backups is limited, and saving twice without a change makes one", count (theme::utf8 ("Blåbær 2 *.skdaw")) == ui::Project::maxBackups,
               juce::String (count (theme::utf8 ("Blåbær 2 *.skdaw"))));
        check ("... and those of another project are left alone", backups[0].existsAsFile() && backups[0].loadFileAsString() == before);
        check ("Nothing else is left in the folder", folder.folder.getNumberOfChildFiles (juce::File::findFiles) == 3);

        const auto history = project.getBackupFolder().findChildFiles (juce::File::findFiles, false, "*.skdaw");
        check ("A damaged file can be saved over", other.replaceWithText ("damaged") && project.save (other).wasOk());
        check ("... and there is a copy of it", count ("*unreadable.skdaw") == 1
               && project.getBackupFolder().findChildFiles (juce::File::findFiles, false, "*unreadable.skdaw")[0].loadFileAsString() == "damaged");
        check ("... that takes no place in the history", count ("*.skdaw") == history.size() + 1
               && std::all_of (history.begin(), history.end(), [] (const auto& f) { return f.existsAsFile(); }));
        project.open (file);

        const auto blocked = folder.getChildFile ("file").getChildFile ("song.skdaw");
        folder.getChildFile ("file").replaceWithText ("not a folder");
        session.change ([] (song::Song& s) { s.bpm = 141.0; });
        check ("A failed save says so, and the song stays modified", project.save (blocked).failed() && project.isModified() && project.getFile() == file);
        project.save (file);

        // Recovery
        check ("Nothing to recover after a save", ! project.findRecovery());
        session.change ([] (song::Song& s) { s.bpm = 150.0; });
        const auto unsaved = session.getSong();
        project.writeRecovery();

        // The session trusts plugin states. The file reader checks them.
        const auto recoveryFile = rig.data.getChildFile ("Recovery.skdaw");
        const auto goodCopy = recoveryFile.loadFileAsString();
        session.change ([&] (song::Song& s)
        {
            auto& plugin = s.masterEffects.emplace_back();
            plugin.id = session.makePluginId();
            plugin.type = "vst3";
            plugin.name = "Missing";
            plugin.state = std::make_shared<const std::string> ("invalid!");
        });
        check ("The plugin state cannot be read back", std::holds_alternative<song::FileError> (song::fromText (song::toText (session.getSongForFile()))));
        project.writeRecovery();
        check ("An unreadable song leaves the recovery copy intact", goodCopy.isNotEmpty() && recoveryFile.loadFileAsString() == goodCopy);
        session.undo();

        {
            ui::Project next (session, rig.settings, rig.data.folder);
            next.startNew();
            const auto recovery = next.findRecovery();
            check ("A copy is found after a crash", recovery && recovery->original == file);
            check ("... and gives back the song, not saved yet", next.recover().wasOk() && session.getSong() == unsaved && next.isModified() && next.getFile() == file);
            const auto copy = rig.data.getChildFile ("Recovery.skdaw").loadFileAsString();
            const auto numBackups = count ("*.skdaw");
            next.setRecoveryAside();
            const auto isCopy = [&] (const juce::File& f) { return f.loadFileAsString() == copy; };
            const auto all = project.getBackupFolder().findChildFiles (juce::File::findFiles, false, "*.skdaw");
            check ("... and is kept with the backups when it is not wanted", ! next.findRecovery() && all.size() == numBackups + 1 && std::any_of (all.begin(), all.end(), isCopy));
        }

        // Automatically, when there has been a pause
        project.startNew();
        session.change ([] (song::Song& s) { s.bpm = 77.0; });
        check ("The copy is written by itself", waitFor ([&] { return project.findRecovery().has_value(); }, 9000));

        // A plugin that reports a change once must not lead to a new copy again and again.
        project.discardRecovery();
        ++session.numPluginTouches;
        project.writeRecovery();
        check ("A change in a plugin gives a copy", project.findRecovery().has_value() && project.isModified());
        rig.data.getChildFile ("Recovery.skdaw").deleteFile();
        check ("... but only one", ! waitFor ([&] { return project.findRecovery().has_value(); }, 9000));

        session.change ([] (song::Song& s) { s.bpm = 78.0; });
        const auto obstacle = recoveryFile.getChildFile ("obstacle");
        check ("A directory blocks the recovery file", recoveryFile.createDirectory().wasOk() && obstacle.replaceWithText ("occupied"));
        project.writeRecovery();
        check ("The obstruction can be removed", obstacle.existsAsFile() && obstacle.deleteFile() && recoveryFile.deleteFile());
        check ("A failed recovery write is retried without another edit", waitFor ([&] { return project.findRecovery().has_value(); }, 9000)
               && project.recover().wasOk() && session.getSong().bpm == 78.0);
    }

    void testUnclaimedRecovery (te::Engine& engine)
    {
        SessionRig rig (engine);
        const auto copy = rig.data.getChildFile ("Recovery.skdaw");
        const auto lost = song::toText (rig.session.getSong());
        check ("A recovery copy from an earlier run is present", copy.replaceWithData (lost.data(), lost.size()));
        ui::Project project (rig.session, rig.settings, rig.data.folder);
        project.startNew();
        const auto backup = project.getBackupFolder();
        check ("The backup folder cannot be created", backup.replaceWithText ("occupied"));
        project.setRecoveryAside();
        check ("A failed move leaves the earlier recovery in place", copy.loadFileAsString().toStdString() == lost);
        rig.session.change ([] (song::Song& s) { s.bpm = 91.0; });
        project.writeRecovery();
        check ("Writing a different song does not replace an unclaimed recovery", copy.loadFileAsString().toStdString() == lost);
        check ("Saving a different song does not delete an unclaimed recovery", project.save (rig.data.getChildFile ("new.skdaw")).wasOk()
               && copy.loadFileAsString().toStdString() == lost);
        check ("The backup folder is unblocked", backup.deleteFile());
        rig.session.change ([] (song::Song& s) { s.bpm = 92.0; });
        project.writeRecovery();
        const auto copies = backup.findChildFiles (juce::File::findFiles, false, "*.skdaw");
        check ("The earlier recovery is archived before writing another one", copies.size() == 1
               && copies[0].loadFileAsString().toStdString() == lost && copy.loadFileAsString().toStdString() != lost
               && copy.existsAsFile());
    }

    void testSounds (te::Engine& engine)
    {
        std::cout << "\nSounds in projects" << std::endl;
        SessionRig rig (engine);
        TemporaryFolder folder;
        auto& session = rig.session;
        ui::Project project (session, rig.settings, rig.data.folder);
        const auto near = writeSound (folder.getChildFile (juce::String ("song/lyder/k") + theme::utf8 ("ø") + ".wav")), far = writeSound (folder.getChildFile ("library/far.wav"));
        const auto secret = folder.getChildFile ("library/secret.txt");
        secret.replaceWithText ("secret");

        session.change ([&] (song::Song& s)
        {
            s.channels[0].sound = near.getFullPathName().toStdString();
            s.channels[1].sound = far.getFullPathName().toStdString();
        });

        // A recording in the playlist, beside the project, and one that no clip plays any more
        const auto recording = writeSound (folder.getChildFile ("song/Recordings/Recording 1.wav"));
        ui::actions::addAudio (session, recording.getFullPathName().toStdString(), "Recording 1", 4.0, 7);
        const auto gone = ui::actions::addAudio (session, far.getFullPathName().toStdString(), "Slettet", 8.0, 7);
        session.change ([gone] (song::Song& s) { song::removeClips (s.playlist, { gone }); });
        const auto file = folder.getChildFile ("song/song.skdaw");
        project.save (file);
        check ("A sound next to the project is stored relative to it", ! file.loadFileAsString().contains (near.getFullPathName().replace ("\\", "\\\\")));
        check ("Saving changes nothing in the open song", session.getSong().channels[0].sound == near.getFullPathName().toStdString() && ! project.isModified());

        const auto moved = folder.getChildFile ("moved");
        folder.getChildFile ("song").moveFileTo (moved);
        check ("The folder can be moved", project.open (moved.getChildFile ("song.skdaw")).wasOk() && project.getMissing().isEmpty(), project.getMissing().joinIntoString (", "));
        check ("... and the sound is found there", session.getSoundFile (session.getSong().channels[0].sound) == moved.getChildFile ("lyder").getChildFile (near.getFileName()));

        check ("... and so is a recording in the playlist", session.getSong().audio.size() == 1
                                                              && session.getSoundFile (session.getSong().audio[0].sound) == moved.getChildFile ("Recordings").getChildFile ("Recording 1.wav"));

        far.deleteFile();
        project.open (moved.getChildFile ("song.skdaw"));
        const auto missing = project.getMissing();
        check ("A sound that is gone is listed", missing.size() == 1 && missing[0].contains ("far.wav"), missing.joinIntoString (", "));
        project.save (moved.getChildFile ("song.skdaw"));
        writeSound (far);
        project.open (moved.getChildFile ("song.skdaw"));
        check ("... and works again when it is back", project.getMissing().isEmpty(), project.getMissing().joinIntoString (", "));

        // What a stranger could write
        auto song = session.getSong();
        song.channels[0].sound = "\\\\server\\share\\kick.wav";
        song.channels[1].sound = "//server/share/kick.wav";
        song.channels[2].sound = secret.getFullPathName().toStdString();
        song.channels[3].sound = "../library/far.wav";
        song.audio[0].sound = "\\\\server\\share\\vocal.wav";
        const auto strange = folder.getChildFile ("strange.skdaw");
        strange.replaceWithText (song::toText (song));
        project.open (strange);
        bool opened = false;

        for (int i = 0; i < 4; ++i)
            opened = opened || session.getSoundFile (session.getSong().channels[(size_t) i].sound).existsAsFile()
                            || ! juce::String (session.getSong().channels[(size_t) i].sound).startsWith ("missing:")
                            || ! juce::String (session.getSong().audio[0].sound).startsWith ("missing:");

        check ("Servers, other kinds of files and paths out of the folder are not opened", ! opened);
    }

    juce::AudioBuffer<float> readWav (const juce::File& file, double& rate)
    {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));

        if (reader == nullptr)
            return {};

        rate = reader->sampleRate;
        juce::AudioBuffer<float> result ((int) reader->numChannels, (int) reader->lengthInSamples);
        reader->read (&result, 0, result.getNumSamples(), 0, true, true);
        return result;
    }

    juce::Result exportNow (ui::Session& session, const ui::Export::Options& options)
    {
        std::optional<juce::Result> result;
        ui::Export work (session, options, [&] (juce::Result r) { result = r; });
        return waitFor ([&] { return result.has_value(); }, 60000) ? *result : juce::Result::fail ("too slow");
    }

    void testExport (te::Engine& engine)
    {
        std::cout << "\nExport" << std::endl;
        SessionRig rig (engine);
        TemporaryFolder folder;
        auto& session = rig.session;
        session.setSongMode (true);
        ui::Export::Options options;
        options.file = folder.getChildFile ("song.wav");
        options.end = ui::Export::End::cut;
        double rate = 0.0;

        auto result = exportNow (session, options);
        auto audio = readWav (options.file, rate);
        const auto seconds = song::getLength (session.getSong()) * 60.0 / session.getSong().bpm;
        check ("The song is written", result.wasOk() && rate == 44100.0 && audio.getNumChannels() == 2, result.getErrorMessage());
        check ("... in its whole length", std::abs (audio.getNumSamples() / 44100.0 - seconds) < 0.01, juce::String (audio.getNumSamples() / 44100.0, 3) + " of " + juce::String (seconds, 3) + " s");

        options.end = ui::Export::End::tail;
        options.sampleRate = 48000.0;
        options.bitDepth = 32;
        exportNow (session, options);
        const auto withTail = readWav (options.file, rate);
        const auto peak = withTail.getMagnitude (0, withTail.getNumSamples());
        check ("The demo song is loud, but does not clip", peak > 0.3f && peak < 1.0f, juce::String (peak, 3));
        check ("The sound can die out", rate == 48000.0 && withTail.getNumSamples() / 48000.0 > seconds + 0.05, juce::String (withTail.getNumSamples() / 48000.0 - seconds, 3) + " s more");

        // A pattern as a loop: as long as the pattern, with the end at the start.
        session.setSongMode (false);
        session.selectPattern (0);
        options.end = ui::Export::End::loop;
        exportNow (session, options);
        const auto loop = readWav (options.file, rate);
        const auto wanted = session.getSong().patterns[0].lengthBeats * 60.0 / session.getSong().bpm;
        check ("A loop is exactly as long as the pattern", std::abs (loop.getNumSamples() - juce::roundToInt (wanted * 48000.0)) <= 1,
               juce::String (loop.getNumSamples()) + " of " + juce::String (wanted * 48000.0, 1));

        // Nothing but a sound in the playlist, from bar 2
        session.openSong (song::createEmptySong());
        session.setSongMode (true);
        ui::actions::addAudio (session, writeSound (folder.getChildFile ("sounds/one.wav")).getFullPathName().toStdString(), "one", 4.0, 0);
        options.end = ui::Export::End::cut;
        const auto done = exportNow (session, options);
        const auto single = readWav (options.file, rate);
        const auto at = juce::roundToInt (4.0 * 60.0 / session.getSong().bpm * 48000.0);
        check ("Audio in the playlist is exported in its place", done.wasOk() && single.getNumSamples() > at && single.getMagnitude (0, at - 1) == 0.0f && single.getSample (0, at) > 0.1f,
               done.getErrorMessage());

        // A tone of 300 Hz at another tempo, right after it was changed, so that the export has to wait for the copy
        const auto toneFile = folder.getChildFile ("sounds/tone.wav");
        {
            juce::AudioBuffer<float> tone (1, 96000);

            for (int i = 0; i < tone.getNumSamples(); ++i)
                tone.setSample (0, i, 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * 300.0 * i / 48000.0));

            juce::WavAudioFormat format;
            std::unique_ptr<juce::OutputStream> stream (toneFile.createOutputStream());
            format.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (48000.0).withNumChannels (1).withBitsPerSample (24))->writeFromAudioSampleBuffer (tone, 0, tone.getNumSamples());
        }
        auto tempoSong = song::createEmptySong();
        tempoSong.bpm = 120.0;
        session.openSong (tempoSong);
        session.setSongMode (true);
        ui::actions::addAudio (session, toneFile.getFullPathName().toStdString(), "tone", 4.0, 0);
        session.change ([] (song::Song& s) { s.audio[0].bpm = 120.0; s.bpm = 90.0; });
        const auto slowly = exportNow (session, options);
        const auto slow = readWav (options.file, rate);
        int rises = 0;

        // It lasts four beats, from beat 4, and that is 2.67 to 5.33 seconds.
        for (int i = 3 * 48000; i < 5 * 48000 && i < slow.getNumSamples(); ++i)
            rises += slow.getSample (0, i - 1) < 0.0f && slow.getSample (0, i) >= 0.0f;

        check ("Audio that follows the tempo is stretched in an export", slowly.wasOk() && std::abs (rises - 600) < 5 && slow.getMagnitude (0, 127900) == 0.0f && slow.getMagnitude (0, 128000, 1000) > 0.2f
                                                                          && slow.getMagnitude (0, 254000, 1900) > 0.2f && slow.getNumSamples() == 256000,
               slowly.getErrorMessage() + juce::String (rises) + " waves, " + juce::String (slow.getNumSamples()) + " samples");

        // One that cannot be stretched: it would last for hours
        {
            juce::AudioBuffer<float> silence (1, 8000 * 60);
            silence.clear();
            const auto file = folder.getChildFile ("sounds/minute.wav");
            juce::WavAudioFormat format;
            std::unique_ptr<juce::OutputStream> stream (file.createOutputStream());
            format.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (8000.0).withNumChannels (1).withBitsPerSample (16))->writeFromAudioSampleBuffer (silence, 0, silence.getNumSamples());
            const auto old = options.file.getSize();
            session.openSong (tempoSong);
            session.setSongMode (true);
            ui::actions::addAudio (session, file.getFullPathName().toStdString(), "minute", 0.0, 0);
            session.change ([] (song::Song& s) { s.audio[0].bpm = 999.0; s.bpm = 10.0; });
            const auto failed = exportNow (session, options);
            check ("An export says so when a sound cannot be stretched", failed.failed() && failed.getErrorMessage().contains ("minute") && options.file.getSize() == old
                                                                          && session.getCopyState (session.getSong().playlist[0].id) == stretcher::Copy::State::failed, failed.getErrorMessage());

            // Another song while it waits
            std::optional<juce::Result> result;
            session.openSong (tempoSong);
            session.setSongMode (true);
            ui::actions::addAudio (session, toneFile.getFullPathName().toStdString(), "tone", 0.0, 0);
            session.change ([] (song::Song& s) { s.audio[0].bpm = 120.0; s.bpm = 71.0; });
            ui::Export work (session, options, [&] (juce::Result r) { result = r; });
            session.openSong (tempoSong);
            waitFor ([&] { return result.has_value(); }, 30000);
            const bool isWhole = result && result->wasOk() && std::abs (readWav (options.file, rate).getNumSamples() - 162254) < 3;       // if it had time to begin
            check ("An export that has not begun ends when the song is closed", isWhole || (result && result->getErrorMessage().contains ("closed")), result ? result->getErrorMessage() : "never");
        }

        // Reload what was left by the previous export when the next one fails.
        session.openSong (song::createEmptySong());
        session.setSongMode (true);
        const auto size = options.file.getSize();
        check ("An empty song gives a message, and keeps the old file", exportNow (session, options).failed() && options.file.getSize() == size);
        check ("Nothing else is left behind", folder.folder.getNumberOfChildFiles (juce::File::findFiles) == 1);

        // Stopping in the middle
        session.openSong (ui::createDemoSong());

        {
            ui::Export work (session, options, [] (juce::Result) { check ("A stopped export never reports back", false); });
            pump (100);
        }

        pump (200);
        check ("An export can be stopped", options.file.getSize() == size && folder.folder.getNumberOfChildFiles (juce::File::findFiles) == 1);
    }

    /** Renders one bar of a pattern with noise-like sound through one effect. */
    juce::AudioBuffer<float> renderEffect (ui::Session& session, const juce::File& file)
    {
        ui::Export::Options options;
        options.file = file;
        options.sampleRate = 48000.0;
        options.bitDepth = 32;
        options.end = ui::Export::End::cut;
        file.deleteFile();      // or an export that fails would look like the one before it
        exportNow (session, options);
        double rate;
        return readWav (file, rate);
    }

    float getDifference (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
    {
        float result = 0.0f;

        for (int c = 0; c < juce::jmin (a.getNumChannels(), b.getNumChannels()); ++c)
            for (int i = 0; i < juce::jmin (a.getNumSamples(), b.getNumSamples()); ++i)
                result = juce::jmax (result, std::abs (a.getSample (c, i) - b.getSample (c, i)));

        return result;
    }

    float getLevelBelow (juce::AudioBuffer<float> audio, double frequency)
    {
        for (int pass = 0; pass < 2; ++pass)
        {
            juce::IIRFilter filter;
            filter.setCoefficients (juce::IIRCoefficients::makeLowPass (48000.0, frequency));
            filter.processSamples (audio.getWritePointer (0), audio.getNumSamples());
        }

        return audio.getRMSLevel (0, 0, audio.getNumSamples());
    }

    void testEffects (te::Engine& engine)
    {
        std::cout << "\nEffects" << std::endl;
        SessionRig rig (engine);
        TemporaryFolder folder;
        auto& session = rig.session;
        const auto file = folder.getChildFile ("effect.wav");
        session.setSongMode (false);
        session.selectPattern (0);
        const auto clean = renderEffect (session, file);

        for (auto& effect : effects::getAll())
        {
            ui::actions::addEffect (session, session.getMasterIndex(), effect.type);
            const auto id = session.getSong().masterEffects.back().id;

            // The engine's phaser puts the filtered sound on top of the original, which can be 6 dB more.
            const auto louder = juce::Decibels::gainToDecibels (renderEffect (session, file).getRMSLevel (0, 0, clean.getNumSamples()) / clean.getRMSLevel (0, 0, clean.getNumSamples()));
            check (juce::String (effect.type) + " is not much louder with normal settings", louder < 6.0f, juce::String (louder, 1) + " dB");

            for (auto& control : effect.controls)
            {
                // Everything at once, so that a band of the EQ or a mix does not hide the others.
                const auto set = [&] (double value)
                {
                    session.change ([&] (song::Song& s)
                    {
                        auto* p = song::findPlugin (s, id);
                        p->settings.clear();

                        for (auto& other : effect.controls)
                            if (juce::String (other.id).contains ("Gain"))
                                p->settings[other.id] = 12.0;

                        p->settings[control.id] = value;
                    });
                    return renderEffect (session, file);
                };

                const auto difference = getDifference (set (control.low), set (control.high));
                check (juce::String (effect.type) + ": " + control.id + " is heard", difference > 0.002f, juce::String (difference, 4));
            }

            if (juce::String (effect.type).endsWith ("pass"))
            {
                session.change ([&] (song::Song& s) { song::findPlugin (s, id)->settings["frequency"] = 1000.0; });
                const auto filtered = renderEffect (session, file);
                const auto low = getLevelBelow (filtered, 200.0) / getLevelBelow (clean, 200.0);
                check (juce::String (effect.type) + " lets the right end through", juce::String (effect.type) == "lowpass" ? low > 0.9f : low < 0.2f, juce::String (low, 2));
            }

            session.change ([&] (song::Song& s) { song::findPlugin (s, id)->on = false; });
            check (juce::String (effect.type) + " can be switched off", getDifference (renderEffect (session, file), clean) < 1.0e-5f);
            ui::actions::removeEffect (session, id);
            check (juce::String (effect.type) + " can be removed", session.getSong().masterEffects.empty() && getDifference (renderEffect (session, file), clean) < 1.0e-5f);
        }
    }

    /** Automation turns the knobs of a VST3 itself. Where the user had put them must not be lost, whenever the song is saved. */
    void testKnobOfUser (ui::Session& session, ui::Project& project, const song::Target& target, const juce::File& saved, const juce::File& file)
    {
        const auto removeClip = [&] { session.change ([] (song::Song& s) { std::erase_if (s.playlist, [] (auto& p) { return p.kind == song::Placement::Kind::automation; }); s.automation.clear(); }); };

        // As the audio thread does it while the song plays
        const auto turn = [&] { session.getKnob (target).parameter->updateFromAutomationSources (tracktion::TimePosition::fromSeconds (3.0 * 60.0 / session.getSong().bpm)); };
        const auto getUserValue = [&] { return session.getKnob (target).normal; };
        const auto getInstance = [&] { return dynamic_cast<te::ExternalPlugin&> (*session.getPlugin (target.index)).getAudioPluginInstance(); };
        const auto getParameter = [&]() -> juce::AudioProcessorParameter*
        {
            for (auto* p : getInstance()->getParameters())
                if (auto* hosted = dynamic_cast<juce::HostedAudioProcessorParameter*> (p); hosted != nullptr && hosted->getParameterID().toStdString() == target.parameter)
                    return p;

            return nullptr;
        };
        const auto part = juce::roundToInt (2.0 * 60.0 / session.getSong().bpm * 48000.0) - 600;
        const auto isSame = [&] (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b, int numSamples)
        {
            auto difference = 0.0f;

            for (int i = 0; i < numSamples; ++i)
                difference = juce::jmax (difference, std::abs (a.getSample (0, i) - b.getSample (0, i)));

            return difference < 1.0e-5f;
        };

        const auto clips = session.getSong();
        removeClip();
        const auto plain = renderEffect (session, file);
        const auto normal = getUserValue();
        const auto level = plain.getMagnitude (0, part);
        check ("The knob is somewhere in the middle", normal > 0.1 && normal < 0.9 && level > 0.01f, juce::String (normal, 3));

        session.change ([&] (song::Song& s)
        {
            s = clips;
            s.automation[0].points = { { 0.0, 1.0 } };

            for (auto& p : s.playlist)
                if (p.kind == song::Placement::Kind::automation)
                    p.startBeat = 2.0;
        });
        const auto later = renderEffect (session, file);
        check ("Before the clip, a VST3 is where the user had it", isSame (later, plain, part) && later.getMagnitude (part + 1200, plain.getNumSamples() - part - 1200) > level * 1.5f,
               juce::String (later.getMagnitude (0, part), 4) + ", " + juce::String (later.getMagnitude (part + 1200, plain.getNumSamples() - part - 1200), 4) + " for " + juce::String (level, 4));

        turn();
        check ("The clip turns the knob of the plugin", session.getKnob (target).parameter->getCurrentValue() > 0.99f && std::abs (getUserValue() - normal) < 1.0e-6);
        getInstance()->updateHostDisplay();
        pump (100);
        check ("... also when the plugin says that something has changed", std::abs (getUserValue() - normal) < 1.0e-6, juce::String (getUserValue(), 3));
        project.save (saved);
        project.startNew();
        project.open (saved);
        session.setSongMode (true);
        check ("... which does not change where it is before the clip, after it is saved and opened", std::abs (getUserValue() - normal) < 1.0e-6 && isSame (renderEffect (session, file), later, later.getNumSamples()));

        // In the window of the plugin
        const auto getStart = [&] { return session.getKnob (target).parameter->getCurve().getValueAt (tracktion::TimePosition(), 0.0f); };
        getParameter()->setValueNotifyingHost (0.6f);
        pump (200);
        check ("A knob that is turned in the plugin counts before the clip at once", std::abs (getUserValue() - 0.6) < 0.001 && std::abs (getStart() - 0.6f) < 0.001f, juce::String (getStart(), 3));
        getParameter()->setValueNotifyingHost ((float) normal);
        pump (200);
        turn();
        session.change ([] (song::Song& s) { s.channels[0].instrument.reset(); });
        session.undo();
        check ("... or after the plugin is deleted and comes back", std::abs (getUserValue() - normal) < 1.0e-6, juce::String (getUserValue(), 3));
        removeClip();
        check ("Without the clip it sounds as before", isSame (renderEffect (session, file), plain, plain.getNumSamples()));
    }

    /** Every knob: a flat curve must sound the same as the knob at that place. */
    void testEffectAutomation (te::Engine& engine)
    {
        std::cout << "\nAutomation of effects" << std::endl;
        SessionRig rig (engine);
        TemporaryFolder folder;
        auto& session = rig.session;
        const auto file = folder.getChildFile ("effect.wav");
        session.change ([] (song::Song& s) { s.playlist = { { 1, 0, 0.0, 0 } }; });
        session.setSongMode (true);
        int numAutomated = 0;

        for (auto& effect : effects::getAll())
        {
            ui::actions::addEffect (session, session.getMasterIndex(), effect.type);
            const auto id = session.getSong().masterEffects.back().id;

            for (auto& control : effect.controls)
            {
                const song::Target target { song::Target::Kind::plugin, id, control.id };

                if (control.parameter == nullptr)
                {
                    check (juce::String (effect.type) + ": " + control.id + " cannot be automated, and says so", ui::actions::addAutomation (session, target) == 0);
                    continue;
                }

                // Not 0.8 of a gain, because that is the 12 dB that all of them have here.
                const auto value = juce::String (control.id).contains ("Gain") ? 0.3 : 0.8, real = effects::getRange (control).convertFrom0to1 (value);
                const auto set = [&] (std::optional<double> knob)
                {
                    session.change ([&] (song::Song& s)
                    {
                        auto* p = song::findPlugin (s, id);
                        p->settings.clear();

                        for (auto& other : effect.controls)
                            if (juce::String (other.id).contains ("Gain"))
                                p->settings[other.id] = 12.0;

                        if (knob)
                            p->settings[control.id] = *knob;
                    });
                    return renderEffect (session, file);
                };

                const auto wanted = set (real), normal = set ({});
                const auto clip = ui::actions::addAutomation (session, target);
                session.change ([&] (song::Song& s) { s.automation.back().points = { { 0.0, value } }; });
                const auto automated = renderEffect (session, file);
                const auto difference = getDifference (wanted, automated), change = getDifference (wanted, normal);
                check (juce::String (effect.type) + ": " + control.id + " can be automated", clip != 0 && change > 0.0005f && difference < change * 0.05f,
                       juce::String (difference, 5) + " off, of " + juce::String (change, 5));

                session.change ([&] (song::Song& s) { song::removeClips (s.playlist, { clip }); song::removeUnusedAutomation (s); });
                const auto after = getDifference (renderEffect (session, file), normal);
                check ("... and the knob decides again afterwards", after < 1.0e-5f, juce::String (after, 6));
                ++numAutomated;
            }

            ui::actions::removeEffect (session, id);
        }

        check ("Most knobs can be automated", numAutomated > 20, juce::String (numAutomated));
    }

    /** The frequency of a steady tone, from how far it has to be moved to lie on top of itself */
    double getFrequency (const juce::AudioBuffer<float>& b, int from, int length)
    {
        const auto* x = b.getReadPointer (0, from);
        std::vector<double> likeness;
        auto best = 0.0;

        for (int lag = 40; lag < 1600; ++lag)
        {
            auto same = 0.0, power = 1.0e-9;

            for (int i = 0; i < length - 1600; ++i)
            {
                same += x[i] * x[i + lag];
                power += 0.5 * (x[i] * x[i] + x[i + lag] * x[i + lag]);
            }

            likeness.push_back (same / power);
            best = juce::jmax (best, same / power);
        }

        for (size_t i = 1; i + 1 < likeness.size(); ++i)
            if (likeness[i] > best * 0.97 && likeness[i] >= likeness[i - 1] && likeness[i] >= likeness[i + 1])
                return 48000.0 / (40.0 + (double) i);

        return 0.0;
    }

    /** All of our own synths follow the wheels of a keyboard, also in an export. */
    void testWheels (te::Engine& engine)
    {
        std::cout << "\nWheels" << std::endl;
        TemporaryFolder folder;
        SessionRig rig (engine);
        auto& session = rig.session;
        const auto file = folder.getChildFile ("wheels.wav");

        for (const char* sound : { "synth:bass", "synth:keys", "synth:lead", "surr:start.tomtbord" })
        {
            session.openSong (song::createEmptySong());
            ui::actions::replaceSound (session, 0, sound, "x");
            session.change ([] (song::Song& s) { s.patterns[0].notesByChannel[0] = { { 0.0, 4.0, 60, 100 } }; });
            const auto plain = renderEffect (session, file);
            session.change ([] (song::Song& s) { s.patterns[0].wheels[{ 0, song::Wheel::bend }] = { { 0.0, 1.0 }, { 2.0, 0.0 } }; });
            const auto bent = renderEffect (session, file);
            const auto beat = juce::roundToInt (60.0 / session.getSong().bpm * 48000.0);
            const auto low = getFrequency (plain, beat / 2, beat), high = getFrequency (bent, beat / 2, beat), after = getFrequency (bent, beat * 5 / 2, beat);
            check (juce::String (sound) + " bends two semitones up, and back", low > 100.0 && std::abs (high / low - 1.122) < 0.02 && std::abs (after / low - 1.0) < 0.01,
                   juce::String (low, 1) + ", " + juce::String (high, 1) + ", " + juce::String (after, 1) + " Hz");

            if (juce::String (sound).startsWith ("synth:"))
            {
                session.change ([] (song::Song& s) { s.patterns[0].wheels = { { { 0, song::Wheel::modulation }, { { 0.0, 1.0 } } } }; });
                const auto bright = renderEffect (session, file);
                const auto getEdge = [&] (const juce::AudioBuffer<float>& b) { auto sum = 0.0; for (int i = beat / 2; i < beat * 3 / 2; ++i) sum += std::abs (b.getSample (0, i) - b.getSample (0, i - 1)); return sum; };
                check ("... and the modulation wheel makes it brighter", getEdge (bright) > getEdge (plain) * 1.03, juce::String (getEdge (bright) / getEdge (plain), 2));
            }
        }
    }

    void testManyEffects (te::Engine& engine)
    {
        SessionRig rig (engine);
        TemporaryFolder folder;
        auto& session = rig.session;
        const auto file = folder.getChildFile ("effect.wav");
        session.setSongMode (false);
        session.selectPattern (0);
        const auto clean = renderEffect (session, file);

        for (auto insert : { 0, session.getMasterIndex() })
        {
            for (int i = 0; i < 17; ++i)
                ui::actions::addEffect (session, insert, "eq");

            // Only the last one changes anything.
            const auto id = ui::actions::addEffect (session, insert, "highpass");
            session.change ([id] (song::Song& s) { song::findPlugin (s, id)->settings["frequency"] = 20000.0; });
            const auto level = renderEffect (session, file).getRMSLevel (0, 0, clean.getNumSamples()) / clean.getRMSLevel (0, 0, clean.getNumSamples());
            check (juce::String (insert == 0 ? "A track" : "The master") + " can have 18 effects, and the last one is heard", level < 0.2f, juce::String (level, 3));

            while (session.canUndo())
                session.undo();
        }

        for (int i = 0; i < (int) song::maxEffects + 3; ++i)
            ui::actions::addEffect (session, 0, "eq");

        check ("... but not more than a file can hold", session.getSong().inserts[0].effects.size() == song::maxEffects);
    }

    void testPlugins (te::Engine& engine)
    {
        std::cout << "\nVST3 plugins" << std::endl;
        SessionRig rig (engine);
        TemporaryFolder folder;
        auto& session = rig.session;
        auto& library = rig.library;

        const auto plugins = folder.getChildFile ("plugins"), effectFile = juce::File (TEST_EFFECT_PATH), synthFile = juce::File (TEST_SYNTH_PATH), crashFile = juce::File (CRASH_EFFECT_PATH);
        const auto copy = [&] (const juce::File& f)
        {
            const auto target = plugins.getChildFile (f.getFileName());
            return f.isDirectory() ? f.copyDirectoryTo (target) : (plugins.createDirectory(), f.copyFileTo (target));
        };
        check ("The test plugins are there", copy (effectFile) && copy (synthFile) && copy (crashFile));

        library.setFolders ({ plugins.getFullPathName() });
        bool done = false;
        library.onSearchDone = [&] { done = true; };
        library.startSearch();
        check ("The search ends, also with a plugin that crashes", waitFor ([&] { return done; }, 90000));

        const auto list = library.getEffects();
        const auto found = std::find_if (list.begin(), list.end(), [] (auto& d) { return d.name == "SK Test Effect"; });
        const auto failed = library.getProgress().failed;
        check ("The good one is found", found != list.end(), juce::String ((int) list.size()));
        check ("The bad one is reported", failed.contains ("SK Crash Effect"), failed.joinIntoString (", "));

        if (found == list.end())
            return;

        ui::Project project (session, rig.settings, rig.data.folder);
        session.setSongMode (false);
        session.selectPattern (0);
        const auto file = folder.getChildFile ("plugin.wav");
        const auto clean = renderEffect (session, file);

        ui::actions::addEffect (session, session.getMasterIndex(), *found);
        const auto id = session.getSong().masterEffects.back().id;
        const auto getGain = [&]() -> juce::AudioProcessorParameter*
        {
            auto* external = dynamic_cast<te::ExternalPlugin*> (session.getPlugin (id));
            auto* instance = external != nullptr ? external->getAudioPluginInstance() : nullptr;
            return instance != nullptr ? instance->getParameters()[0] : nullptr;
        };
        check ("The plugin runs in the song", getGain() != nullptr);

        if (getGain() == nullptr)
            return;

        // Turned in its own window, which the song does not see
        getGain()->setValueNotifyingHost (0.25f);
        ++session.numPluginTouches;
        check ("A change in its window counts as a change", project.isModified());
        const auto quiet = renderEffect (session, file);
        const auto ratio = quiet.getMagnitude (0, quiet.getNumSamples()) / clean.getMagnitude (0, clean.getNumSamples());
        check ("The export has the change", std::abs (ratio - 0.25f) < 0.01f, juce::String (ratio, 3));

        const auto saved = folder.getChildFile ("plugin.skdaw");
        project.save (saved);
        check ("The project file has no path to the plugin", ! saved.loadFileAsString().containsIgnoreCase (".vst3"));
        project.startNew();
        check ("It is gone in a new project", session.getPlugin (id) == nullptr);
        project.open (saved);
        const auto openedId = session.getSong().masterEffects.at (0).id;
        const auto getOpenedGain = [&]
        {
            auto* external = dynamic_cast<te::ExternalPlugin*> (session.getPlugin (openedId));
            return external != nullptr && external->getAudioPluginInstance() != nullptr ? external->getAudioPluginInstance()->getParameters()[0]->getValue() : -1.0f;
        };
        check ("It is back with its settings when the project is opened", std::abs (getOpenedGain() - 0.25f) < 0.001f, juce::String (getOpenedGain(), 3));
        check ("... and nothing is missing or modified", project.getMissing().isEmpty() && ! project.isModified());

        ui::actions::removeEffect (session, openedId);
        session.undo();
        check ("Undo brings it back with its settings", std::abs (getOpenedGain() - 0.25f) < 0.001f, juce::String (getOpenedGain(), 3));

        // On a computer without it
        auto& known = engine.getPluginManager().knownPluginList;
        const auto description = *found;
        known.clear();
        project.open (saved);
        check ("A plugin that is not installed is listed", project.getMissing().size() == 1 && project.getMissing()[0].contains ("SK Test Effect"));
        project.save (saved);
        known.addType (description);
        session.retryMissingPlugins();
        const auto gain = [&]
        {
            auto* external = dynamic_cast<te::ExternalPlugin*> (session.getPlugin (session.getSong().masterEffects.at (0).id));
            return external != nullptr && external->getAudioPluginInstance() != nullptr ? external->getAudioPluginInstance()->getParameters()[0]->getValue() : -1.0f;
        }();
        check ("... and starts with its settings after a search", std::abs (gain - 0.25f) < 0.001f, juce::String (gain, 3));
        project.open (saved);
        const auto stored = song::fromText (saved.loadFileAsString().toStdString());
        const auto* kept = std::get_if<song::Song> (&stored);
        check ("... which were kept when it was saved without it", kept != nullptr && kept->masterEffects.at (0).state != nullptr && ! kept->masterEffects[0].state->empty());

        // An instrument, from the search to the finished file
        done = false;
        library.startSearch();
        waitFor ([&] { return done; }, 90000);
        const auto all = library.getInstruments();
        const auto synth = std::find_if (all.begin(), all.end(), [] (auto& d) { return d.name == "SK Test Synth"; });
        check ("The instrument is found, and only once", synth != all.end() && std::count_if (all.begin(), all.end(), [] (auto& d) { return d.name == "SK Test Synth"; }) == 1);

        if (synth == all.end())
            return;

        project.startNew();
        const auto numInserts = session.getMasterIndex();
        ui::actions::addChannel (session, *synth);
        check ("It gets a channel, and a mixer track of its own", session.getSong().channels.back().instrument.has_value() && session.getMasterIndex() == numInserts
                                                                      && session.getSong().inserts[(size_t) session.getSong().channels.back().insert].name == "SK Test Synth");
        ui::actions::fillSteps (session, 4);
        const auto heard = renderEffect (session, file);
        check ("It is heard", heard.getMagnitude (0, heard.getNumSamples()) > 0.05f, juce::String (heard.getMagnitude (0, heard.getNumSamples()), 3));

        auto* running = dynamic_cast<te::ExternalPlugin*> (session.getPlugin (session.getSong().channels.back().instrument->id));
        ui::actions::moveChannel (session, session.getChannel(), 0);
        check ("It keeps running, on its new track, when the channel is moved", running != nullptr && session.getPlugin (session.getSong().channels[0].instrument->id) == running
                                                                                     && running->getOwnerTrack() != nullptr);
        project.save (folder.getChildFile ("synth.skdaw"));
        project.startNew();
        project.open (folder.getChildFile ("synth.skdaw"));
        const auto again = renderEffect (session, file);
        check ("It sounds the same tomorrow", getDifference (heard, again) < 1.0e-5f, juce::String (getDifference (heard, again), 5));

        // Automation of the plugin's own level, from silence to full
        {
            const auto synthId = session.getSong().channels[0].instrument->id;
            std::string levelId;

            // Only the id is kept. A parameter must not outlive its plugin, and the plugin is replaced below.
            for (auto& p : effects::getParameters (*session.getPlugin (synthId)))
                if (p.name == "Level")
                    levelId = p.id;

            check ("The parameters of a VST3 are listed", ! levelId.empty());

            if (! levelId.empty())
            {
                session.change ([&] (song::Song& s) { s.playlist = { { 1, session.getPattern(), 0.0, 0 } }; });
                session.setSongMode (true);
                const song::Target target { song::Target::Kind::plugin, synthId, levelId };
                const auto touches = session.numPluginTouches.load();
                const auto clip = ui::actions::addAutomation (session, target);
                const auto flat = session.getSong().automation.back().points[0].value;
                check ("Automation of a VST3 begins where the knob is", clip != 0 && std::abs (flat - session.getKnob (target).parameter->getCurrentBaseValue()) < 0.001 && ui::actions::describe (session, target).contains ("Level"),
                       juce::String (flat, 3) + " " + ui::actions::describe (session, target));
                session.change ([] (song::Song& s) { s.automation.back().points = { { 0.0, 0.0 }, { 2.0, 0.0 }, { 2.0, 1.0 } }; });
                const auto automated = renderEffect (session, file);
                const auto half = juce::roundToInt (2.0 * 60.0 / session.getSong().bpm * 48000.0);
                check ("... and is heard, from the right sample", automated.getMagnitude (0, half - 600) < 1.0e-6f && automated.getMagnitude (half, automated.getNumSamples() - half) > heard.getMagnitude (0, heard.getNumSamples()) * 2.0f,
                       juce::String (automated.getMagnitude (0, half - 600), 4) + ", " + juce::String (automated.getMagnitude (half, automated.getNumSamples() - half), 3));
                project.save (folder.getChildFile ("automation.skdaw"));
                project.startNew();
                project.open (folder.getChildFile ("automation.skdaw"));
                session.setSongMode (true);
                check ("... also after it is saved and opened", session.getSong().automation.size() == 1 && getDifference (renderEffect (session, file), automated) < 1.0e-5f
                                                                 && session.numPluginTouches == touches && ! project.isModified());
                session.change ([] (song::Song& s) { s.channels[0].instrument.reset(); });
                check ("Without the plugin, its automation goes too", session.getSong().automation.empty());
                session.undo();
                check ("... and comes back with it", session.getSong().automation.size() == 1 && session.getPlugin (session.getSong().channels[0].instrument->id) != nullptr);
                testKnobOfUser (session, project, target, folder.getChildFile ("turned.skdaw"), file);
            }
        }

        // Stopping a search that has work to do
        known.clear();
        const auto hanging = folder.getChildFile ("hang");
        plugins.getChildFile (crashFile.getFileName()).isDirectory() ? plugins.getChildFile (crashFile.getFileName()).copyDirectoryTo (hanging.getChildFile (crashFile.getFileName()))
                                                                     : (hanging.createDirectory(), crashFile.copyFileTo (hanging.getChildFile (crashFile.getFileName())));
        library.setFolders ({ hanging.getFullPathName() });
        done = false;
        library.startSearch();
        const bool hangs = waitFor ([&] { return library.getProgress().file == "SK Crash Effect"; }, 60000);
        pump (2000);
        const auto start = juce::Time::getMillisecondCounter();
        library.stopSearch();
        const auto taken = juce::Time::getMillisecondCounter() - start;
        check ("A search can be stopped at once, also when a plugin never answers", hangs && ! done && taken < 3000, juce::String (taken) + " ms");
        library.setFolders ({ plugins.getFullPathName() });
        done = false;
        library.startSearch();
        check ("... and the next one works", waitFor ([&] { return done; }, 90000) && ! library.getInstruments().empty());
        known.clear();
    }

    /** What the menus and shortcuts do, in a row, as when a song is made from nothing. */
    void testActions (te::Engine& engine)
    {
        std::cout << "\nMaking a song" << std::endl;
        SessionRig rig (engine);
        auto& session = rig.session;
        namespace actions = ui::actions;
        session.openSong (song::createEmptySong());

        actions::addChannel (session, "kick", "Kick");
        const auto kick = session.getChannel();
        check ("A new channel is selected", session.getSong().channels[(size_t) kick].name.rfind ("Kick", 0) == 0);
        actions::fillSteps (session, 4);
        check ("Steps can be filled in", (int) session.getSong().patterns[(size_t) session.getPattern()].notesByChannel.at (kick).size() == 4);

        const auto firstPattern = session.getPattern();
        actions::clonePattern (session);
        check ("A pattern can be cloned", session.getPattern() != firstPattern && session.getSong().patterns[(size_t) session.getPattern()].notesByChannel
                                                                                     == session.getSong().patterns[(size_t) firstPattern].notesByChannel);
        const auto numPatterns = session.getSong().patterns.size();
        actions::goToEmptyPattern (session, actions::Pattern::nextEmpty);
        check ("F4 goes to an empty pattern", song::isEmpty (session.getSong().patterns[(size_t) session.getPattern()]));
        actions::removePattern (session);
        check ("A pattern can be deleted", session.getSong().patterns.size() <= numPatterns && session.getPattern() < (int) session.getSong().patterns.size());

        const auto numInserts = session.getMasterIndex();
        actions::addInsert (session);
        check ("A mixer track can be added", session.getMasterIndex() == numInserts + 1 && session.getInsert() == numInserts);

        actions::removeInsert (session);
        check ("... and removed", session.getMasterIndex() == numInserts);
        actions::addInsert (session);

        actions::addChannel (session, "synth:bass", "Bass");
        const auto lead = session.getSong().channels.back().insert;
        check ("An instrument does not share a mixer track with the drums", std::count_if (session.getSong().channels.begin(), session.getSong().channels.end(), [&] (auto& c) { return c.insert == lead; }) == 1);
        actions::replaceSound (session, session.getChannel(), "kick", "Kick");
        check ("A new sound renames a channel that was named after the old one", session.getSong().channels.back().name == "Kick");
        session.change ([] (song::Song& s) { s.channels.back().name = "Min kick"; });
        actions::replaceSound (session, session.getChannel(), "hat", "Hat");
        check ("... but not one that the user has named", session.getSong().channels.back().name == "Min kick");

        // The same pattern twice in the playlist
        session.change ([&] (song::Song& s) { s.playlist = { { 1, firstPattern, 0.0, 0 }, { 2, firstPattern, 4.0, 0 } }; });
        session.change ([] (song::Song& s) { song::makeUnique (s, { 2 }); });
        const auto& made = session.getSong();
        check ("A clip can be made independent of the others", made.playlist[0].item != made.playlist[1].item
                                                                   && made.patterns[(size_t) made.playlist[0].item].notesByChannel == made.patterns[(size_t) made.playlist[1].item].notesByChannel);

        const auto numChannels = session.getSong().channels.size();
        actions::cloneChannel (session);
        actions::moveChannel (session, session.getChannel(), 0);
        actions::removeChannel (session);
        check ("Channels can be cloned, moved and deleted", session.getSong().channels.size() == numChannels);

        while (session.canUndo())
            session.undo();

        check ("All of it can be undone", session.getSong() == song::createEmptySong());

        while (session.canRedo())
            session.redo();

        check ("... and done again", session.getSong().playlist.size() == 2 && song::isValid (session.getSong()));
    }
}

namespace
{
    /** Our own synth, which is run as a plugin. Its sound has tests of its own, in synth/. */
    void testSurr (te::Engine& engine)
    {
        std::cout << "\nSURR" << std::endl;
        TemporaryFolder folder;
        SessionRig rig (engine);
        auto& session = rig.session;
        ui::Project project (session, rig.settings, rig.data.folder);
        const auto file = folder.getChildFile ("surr.wav");
        const auto level = [] (const juce::AudioBuffer<float>& b) { return juce::Decibels::gainToDecibels (b.getRMSLevel (0, 0, b.getNumSamples())); };
        project.startNew();

        const auto& groups = ui::builtin::getSurrSounds();
        size_t numSounds = 0;
        juce::String silent;
        auto slowest = 0.0, slowestPreview = 0.0;

        for (auto& group : groups)
            for (auto& [sound, name] : group.sounds)
            {
                ++numSounds;
                auto start = juce::Time::getMillisecondCounterHiRes();
                const auto plugin = ui::builtin::createSurr (sound);
                slowest = juce::jmax (slowest, juce::Time::getMillisecondCounterHiRes() - start);
                start = juce::Time::getMillisecondCounterHiRes();
                double rate = 0.0;
                const auto preview = readWav (session.getSoundFile (sound), rate);
                slowestPreview = juce::jmax (slowestPreview, juce::Time::getMillisecondCounterHiRes() - start);

                if (plugin.state == nullptr || plugin.state->empty() || preview.getMagnitude (0, preview.getNumSamples()) < 0.02f || preview.getMagnitude (0, preview.getNumSamples()) > 1.0f)
                    silent << name << " ";
            }

        check ("Every preset can be listened to", numSounds > 40 && groups.size() > 5 && silent.isEmpty(), juce::String ((int) numSounds) + " presets. " + silent);
        std::cout << "INFO  Slowest to make: " << juce::String (slowest, 1) << " ms, and to listen to: " << juce::String (slowestPreview, 1) << " ms" << std::endl;

        const auto getFirst = [&] (const char* group) { return std::find_if (groups.begin(), groups.end(), [group] (auto& g) { return g.name == group; })->sounds.at (0); };
        const auto [bass, bassName] = getFirst ("Bass");
        const auto [bell, bellName] = getFirst ("Bells");
        ui::actions::addChannel (session, bass, bassName);
        ui::actions::fillSteps (session, 4);
        const auto channel = (size_t) session.getChannel();
        const auto getId = [&] { return session.getSong().channels[channel].instrument->id; };
        const auto getInstance = [&]() -> juce::AudioPluginInstance*
        {
            auto* external = dynamic_cast<te::ExternalPlugin*> (session.getPlugin (getId()));
            return external != nullptr ? external->getAudioPluginInstance() : nullptr;
        };
        check ("A preset becomes an instrument on a channel", session.getSong().channels[channel].instrument.has_value() && getInstance() != nullptr && session.getMissingPlugins().isEmpty(),
               juce::String::fromUTF8 (session.getSong().channels[channel].name.c_str()));

        if (getInstance() == nullptr)
            return;

        check ("The steps of a bass are low", session.getSong().patterns[(size_t) session.getPattern()].notesByChannel.at ((int) channel).at (0).pitch == 36);
        const auto first = renderEffect (session, file);
        check ("It sounds the same every time", getDifference (first, renderEffect (session, file)) < 1.0e-5f);
        check ("It is heard", level (first) > -40.0f, juce::String (level (first), 1) + " dB");

        // The knobs of its own window
        std::set<std::string> knobs;

        for (auto& p : effects::getParameters (*session.getPlugin (getId())))
            knobs.insert (p.id);

        const auto touches = session.numPluginTouches.load();
        check ("Its knobs can be automated", knobs.size() > 100, juce::String ((int) knobs.size()));

        ui::actions::replaceSound (session, (int) channel, bell, bellName);
        const auto second = renderEffect (session, file);
        check ("Another preset sounds different, and gives the channel its name", getDifference (first, second) > 0.02f && session.getSong().channels[channel].name == bellName.toStdString());
        check ("... and the steps play its own note", session.getSong().patterns[(size_t) session.getPattern()].notesByChannel.at ((int) channel).at (0).pitch == 60);
        session.undo();
        check ("Undo brings back the first", getDifference (renderEffect (session, file), first) < 1.0e-5f && session.getSong().channels[channel].name == bassName.toStdString());

        project.save (folder.getChildFile ("surr.skdaw"));
        const auto text = folder.getChildFile ("surr.skdaw").loadFileAsString();
        project.startNew();
        project.open (folder.getChildFile ("surr.skdaw"));
        check ("It is the same after it is saved and opened", getInstance() != nullptr && getDifference (renderEffect (session, file), first) < 1.0e-5f && ! project.isModified()
                                                               && session.numPluginTouches == touches, juce::String (text.length()) + " characters");

        getInstance()->prepareToPlay (48000.0, 512);        // there is no sound card here that does it
        check ("It says how late it is", getInstance()->getLatencySamples() == 16, juce::String (getInstance()->getLatencySamples()));

        // The window of the app, more than once
        {
            juce::Component mainArea;
            mainArea.setBounds (0, 0, 1000, 700);
            mainArea.addToDesktop (0);          // the windows belong to it, as they do in the app
            ui::PluginWindows windows (session, rig.settings, mainArea);
            const auto getWindow = []() -> juce::DocumentWindow*
            {
                for (int i = 0; i < juce::TopLevelWindow::getNumTopLevelWindows(); ++i)
                    if (auto* w = dynamic_cast<juce::DocumentWindow*> (juce::TopLevelWindow::getTopLevelWindow (i)); w != nullptr && dynamic_cast<juce::AudioProcessorEditor*> (w->getContentComponent()) != nullptr)
                        return w;

                return nullptr;
            };
            juce::StringArray sizes;

            for (int i = 0; i < 3; ++i)
            {
                windows.show (getId());
                pump (60);

                if (auto* w = getWindow(); w != nullptr && dynamic_cast<juce::GenericAudioProcessorEditor*> (w->getContentComponent()) == nullptr)
                    sizes.addIfNotAlreadyThere (juce::String (w->getContentComponent()->getWidth()) + " x " + juce::String (w->getContentComponent()->getHeight()));
                else
                    sizes.add ("none");

                windows.toggle (getId());
                pump (60);
            }

            check ("Its window is the same every time it is opened", sizes.size() == 1 && sizes[0] != "none", sizes.joinIntoString (", "));
            windows.show (getId());
            pump (60);

            if (auto* w = getWindow())
            {
                const auto getShape = [&] { return (double) w->getContentComponent()->getWidth() / w->getContentComponent()->getHeight(); };
                const auto shape = 1080.0 / 700.0;
                check ("... has the right shape from the start", std::abs (getShape() - shape) < 0.01, juce::String (getShape(), 3) + ", " + w->getBounds().toString());
                const auto before = w->getBounds();
                w->setBoundsConstrained (before.withSize (before.getWidth() * 9 / 10, before.getHeight() * 7 / 10));     // still larger than the smallest it can be
                pump (60);
                check ("... and keeps its shape", std::abs (getShape() - shape) < 0.02 && w->getBounds() != before, juce::String (getShape(), 3) + " for " + juce::String (shape, 3) + ", " + w->getBounds().toString());
            }
        }

        // The editor alone. It is closed before the plugin.
        {
            const std::unique_ptr<juce::AudioProcessorEditor> editor (getInstance()->createEditorAndMakeActive());
            check ("It has a window", editor != nullptr && editor->getWidth() > 300 && editor->createComponentSnapshot (editor->getLocalBounds()).isValid(),
                   editor != nullptr ? juce::String (editor->getWidth()) + " x " + juce::String (editor->getHeight()) : juce::String());

            if (editor != nullptr && editor->isResizable())
            {
                editor->setSize (editor->getWidth() * 3 / 4, editor->getHeight() * 3 / 4);
                check ("... that can be made smaller", editor->getNumChildComponents() > 0 && editor->getChildComponent (0)->getBounds() == editor->getLocalBounds());
            }
        }

        // From silence to full, with the volume knob of the synth
        check ("It has a volume knob", knobs.count ("volume") == 1);

        {
            session.change ([&] (song::Song& s) { s.playlist = { { 1, session.getPattern(), 0.0, 0 } }; });
            session.setSongMode (true);
            const auto clip = ui::actions::addAutomation (session, { song::Target::Kind::plugin, getId(), "volume" });
            session.change ([] (song::Song& s) { s.automation.back().points = { { 0.0, 0.0, song::hold }, { 2.0, 0.7 } }; });
            const auto automated = renderEffect (session, file);
            const auto half = juce::roundToInt (2.0 * 60.0 / session.getSong().bpm * 48000.0);
            check ("... which automation can turn", clip != 0 && automated.getMagnitude (0, half - 600) < 0.003f && automated.getMagnitude (half, automated.getNumSamples() - half) > 0.03f,
                   juce::String (automated.getMagnitude (0, half - 600), 4) + ", " + juce::String (automated.getMagnitude (half, automated.getNumSamples() - half), 3));
        }

        // Automation has one of the knobs. The user's own place for it must not be lost, whatever is done meanwhile.
        {
            ui::actions::replaceSound (session, (int) channel, bass, bassName);
            const auto getTarget = [&] { return song::Target { song::Target::Kind::plugin, getId(), "volume" }; };     // it gets another id when it is opened
            const auto getKnob = [&] { return session.getKnob (getTarget()).normal; };
            const auto getHeard = [&] { return session.getKnob (getTarget()).parameter != nullptr ? getInstance()->getParameters()[session.getKnob (getTarget()).parameter->paramID.getIntValue()]->getValue() : -1.0f; };
            const auto play = [&] { session.getKnob (getTarget()).parameter->updateFromAutomationSources (tracktion::TimePosition::fromSeconds (0.1)); };
            const auto preset = getKnob();
            ui::actions::addAutomation (session, getTarget());
            session.change ([] (song::Song& s) { s.automation.back().points = { { 0.0, 0.25 } }; });
            play();
            pump (60);
            check ("Automation of SURR does not move the user's knob", std::abs (getKnob() - preset) < 1.0e-5 && std::abs (getHeard() - 0.25f) < 1.0e-4f, juce::String (getKnob(), 3) + ", " + juce::String (getHeard(), 3));

            // As when it is turned in its window, and automation is there again before the message is
            ui::builtin::setChosen (dynamic_cast<te::ExternalPlugin&> (*session.getPlugin (getId())), session.getKnob (getTarget()).parameter->paramID.getIntValue(), 0.66f);
            play();
            pump (60);
            check ("... and what is chosen in its window counts", std::abs (getKnob() - 0.66) < 1.0e-5, juce::String (getKnob(), 3));
            play();
            project.save (folder.getChildFile ("surr.skdaw"));
            project.startNew();
            project.open (folder.getChildFile ("surr.skdaw"));
            check ("... and is there after it is saved and opened", std::abs (getKnob() - 0.66) < 1.0e-5, juce::String (getKnob(), 3));
            play();
            session.change ([] (song::Song& s) { std::erase_if (s.playlist, [] (auto& p) { return p.kind == song::Placement::Kind::automation; }); s.automation.clear(); });
            pump (60);
            check ("... and is heard without the clip", std::abs (getHeard() - 0.66f) < 1.0e-4f, juce::String (getHeard(), 3));
        }

        while (session.canUndo())
            session.undo();

        while (session.canRedo())
            session.redo();

        check ("Undo and redo of everything leaves it running", getInstance() != nullptr);
    }
}

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI init;

    const juce::StringArray arguments (argv + 1, argc - 1);

    if (isPluginSearch (arguments))
        return 0;

    theme::Look look;
    juce::LookAndFeel::setDefaultLookAndFeel (&look);

    {
        te::Engine engine ("SkDawProjectTest", nullptr, std::make_unique<ScanningBehaviour>());
        const auto wants = [&] (const char* name) { return arguments.isEmpty() || arguments.contains (name); };

        if (wants ("project"))      { testProject (engine); testUnclaimedRecovery (engine); }
        if (wants ("sounds"))       testSounds (engine);
        if (wants ("export"))       testExport (engine);
        if (wants ("effects"))      { testEffects (engine); testManyEffects (engine); testEffectAutomation (engine); }
        if (wants ("wheels"))       testWheels (engine);
        if (wants ("plugins"))      testPlugins (engine);
        if (wants ("surr"))         testSurr (engine);
        if (wants ("actions"))      testActions (engine);
    }

    juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
    return finish();
}
