// SPDX-License-Identifier: AGPL-3.0-only
#include "Pages.h"

namespace
{
    constexpr int numChannels = 8, numSteps = 16, numPatterns = 2, numBars = 8;
    constexpr double sampleRate = 48000.0;

    /** Generates simple drum sounds, so the prototype ships without any samples. */
    juce::AudioBuffer<float> synthesise (int channel)
    {
        juce::Random random (channel + 1);
        const double lengths[] { 0.35, 0.2, 0.06, 0.3, 0.18, 0.3, 0.05, 0.4 };
        const int length = (int) (lengths[channel] * sampleRate);
        juce::AudioBuffer<float> buffer (1, length);
        double phase = 0.0;
        float previousNoise = 0.0f;

        for (int i = 0; i < length; ++i)
        {
            const double t = i / sampleRate;
            const double x = (double) i / length;
            const float noise = random.nextFloat() * 2.0f - 1.0f;
            const float bright = noise - previousNoise;
            previousNoise = noise;

            auto tone = [&] (double hz) { phase += hz / sampleRate; return std::sin (phase * juce::MathConstants<double>::twoPi); };
            double v = 0.0;

            switch (channel)
            {
                case 0: v = tone (45.0 + 140.0 * std::exp (-t * 35.0)) * std::exp (-t * 9.0); break;
                case 1: v = 0.4 * tone (190.0) * std::exp (-t * 25.0) + 0.5 * noise * std::exp (-t * 22.0); break;
                case 2: v = 0.35 * bright * std::exp (-t * 70.0); break;
                case 3: v = 0.3 * bright * std::exp (-t * 12.0); break;
                case 4: v = 0.6 * noise * std::exp (-std::fmod (t, t < 0.03 ? 0.01 : 1.0) * 30.0); break;
                case 5: v = 0.8 * tone (90.0 + 60.0 * std::exp (-t * 20.0)) * std::exp (-t * 11.0); break;
                case 6: v = 0.6 * tone (820.0) * std::exp (-t * 90.0); break;
                case 7: v = 0.6 * std::tanh (2.0 * tone (55.0)) * std::exp (-t * 4.0); break;
                default: break;
            }

            const double fadeOut = juce::jmin (1.0, (1.0 - x) * 20.0);
            buffer.setSample (0, i, (float) (0.6 * v * fadeOut));
        }

        return buffer;
    }

    juce::File writeSample (const juce::File& folder, int channel)
    {
        const auto file = folder.getChildFile ("channel" + juce::String (channel + 1) + ".wav");
        const auto buffer = synthesise (channel);
        file.deleteFile();

        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();

        if (stream != nullptr)
            if (auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions()
                                                               .withSampleRate (sampleRate)
                                                               .withNumChannels (1)
                                                               .withBitsPerSample (24)))
                writer->writeFromAudioSampleBuffer (buffer, 0, buffer.getNumSamples());

        return file;
    }

    /** Shows a plugin's own editor. Delete it before the plugin. */
    class PluginWindow : public juce::DocumentWindow
    {
    public:
        PluginWindow (juce::AudioPluginInstance& plugin, std::function<void()> closed)
            : DocumentWindow (plugin.getName(), theme::panel, closeButton), onClose (std::move (closed))
        {
            setUsingNativeTitleBar (true);

            if (auto* editor = plugin.createEditorAndMakeActive())
            {
                setContentOwned (editor, true);
                setResizable (editor->isResizable(), false);
            }
            else
            {
                setContentOwned (new juce::GenericAudioProcessorEditor (plugin), true);
            }

            centreWithSize (getWidth(), getHeight());
            setVisible (true);
        }

        void closeButtonPressed() override      { onClose(); }

    private:
        std::function<void()> onClose;
    };

    juce::String utf8 (const char* text)        { return juce::String (juce::CharPointer_UTF8 (text)); }

    song::Song createDefaultSong()
    {
        song::Song s;
        s.bpm = 124.0;
        s.inserts = { { "Trommer" }, { "Hats" }, { "Bass" } };
        s.channels = { { "Kick", 0 }, { "Snare", 0 }, { "Hat", 1 }, { "Open hat", 1 },
                       { "Clap", 0 }, { "Tom", 0 }, { "Rim", 1 }, { "Bass", 2 } };

        const char* steps[numPatterns][numChannels] {
            { "x...x...x...x...", "....x.......x...", "x.x.x.x.x.x.x.xx", "..x...x...x...x.",
              "............x...", "................", "...x......x.....", "..x...x...x..x.." },
            { "x...x...x.x.x.xx", "....x..x....x.x.", "xxxxxxxxxxxxxxxx", "................",
              "....x.......x...", "..........x.xx.x", "................", "x.x...x.x...x.x." } };

        for (int p = 0; p < numPatterns; ++p)
        {
            song::Pattern pattern { "Pattern " + std::to_string (p + 1), 4.0, {} };

            for (int c = 0; c < numChannels; ++c)
                for (int step = 0; step < numSteps; ++step)
                    if (steps[p][c][step] == 'x')
                        pattern.notesByChannel[c].push_back ({ step * 0.25, 0.25, 60, 100 });

            s.patterns.push_back (pattern);
        }

        for (int bar = 0; bar < numBars; ++bar)
            s.playlist.push_back ({ bar + 1, bar % 4 == 3 ? 1 : 0, bar * 4.0 });

        return s;
    }

    class PatternPage : public juce::Component,
                        private juce::Timer
    {
    public:
        explicit PatternPage (te::Engine& e) : engine (e), song (createDefaultSong())
        {
            samples.createDirectory();
            edit = te::Edit::createSingleTrackEdit (engine);
            compiler = std::make_unique<SongCompiler> (*edit, [this] (te::Edit& ed, int channel) -> te::Plugin::Ptr
            {
                auto plugin = ed.getPluginCache().createNewPlugin (te::SamplerPlugin::xmlTypeName, {});

                if (auto* sampler = dynamic_cast<te::SamplerPlugin*> (plugin.get()))
                {
                    sampler->addSound (writeSample (samples, channel).getFullPathName(), "Sound", 0.0, 0.0, 0.0f);
                    sampler->setSoundParams (0, 60, 0, 127);
                    sampler->setSoundOpenEnded (0, true);
                }

                return plugin;
            });
            compiler->sync (song);

            recordTrack = edit->insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (*edit), nullptr);
            recordTrack->setName ("Opptak");

            auto& transport = edit->getTransport();
            transport.setLoopRange ({ tracktion::TimePosition(),
                                      edit->tempoSequence.toTime (tracktion::BeatPosition::fromBeats (numBars * 4.0)) });
            transport.looping = true;

            for (auto* b : { &play, &patternButtons[0], &patternButtons[1], &audioSettings,
                             &choosePlugin, &openPlugin, &record })
                addAndMakeVisible (b);

            play.setButtonText ("Spill av");
            play.onClick = [this]
            {
                auto& t = edit->getTransport();

                if (t.isRecording())
                    return stopRecording();

                t.isPlaying() ? t.stop (false, false) : t.playFromStart (true);
            };

            choosePlugin.setButtonText ("Last VST3");
            choosePlugin.onClick = [this] { showPluginMenu(); };
            openPlugin.setButtonText (utf8 ("Åpne plugin"));
            openPlugin.setEnabled (false);
            openPlugin.onClick = [this] { showPluginWindow(); };
            record.setButtonText ("Ta opp");
            record.onClick = [this] { toggleRecording(); };

            audioSettings.setButtonText ("Lydenhet");
            audioSettings.onClick = [this] { showAudioSettings(); };

            for (int i = 0; i < numPatterns; ++i)
            {
                patternButtons[i].setButtonText ("Pattern " + juce::String (i + 1));
                patternButtons[i].onClick = [this, i] { selectedPattern = i; repaint(); };
            }

            for (int i = 0; i < 3; ++i)
            {
                addAndMakeVisible (faders[i]);
                faders[i].setSliderStyle (juce::Slider::LinearHorizontal);
                faders[i].setTextBoxStyle (juce::Slider::TextBoxRight, false, 64, 22);
                faders[i].setRange (-60.0, 6.0, 0.1);
                faders[i].setTextValueSuffix (" dB");
                faders[i].setDoubleClickReturnValue (true, 0.0);
                faders[i].setValue (0.0, juce::dontSendNotification);
                faders[i].setTitle (song.inserts[(size_t) i].name);
                faders[i].onValueChange = [this, i]
                {
                    if (auto* volume = compiler->getInsertTrack (i)->getVolumePlugin())
                        volume->setVolumeDb ((float) faders[i].getValue());
                };
            }

            startTimerHz (30);
        }

        ~PatternPage() override
        {
            edit->getTransport().stop (false, true);
            pluginWindow = nullptr;
            plugin = nullptr;
            replacedInstrument = nullptr;
            recordTrack = nullptr;
            compiler = nullptr;
            edit = nullptr;
            samples.deleteRecursively();
        }

        void resized() override
        {
            auto top = getLocalBounds().reduced (16).removeFromTop (32);
            play.setBounds (top.removeFromLeft (110));
            top.removeFromLeft (16);

            for (auto& b : patternButtons)
            {
                b.setBounds (top.removeFromLeft (100));
                top.removeFromLeft (6);
            }

            audioSettings.setBounds (top.removeFromRight (110));

            auto extras = getExtrasArea().withTrimmedTop (26).removeFromTop (30);

            for (auto* b : { &choosePlugin, &openPlugin, &record })
            {
                b->setBounds (extras.removeFromLeft (110));
                extras.removeFromLeft (6);
            }

            for (int i = 0; i < 3; ++i)
                faders[i].setBounds (getMixerArea().withTrimmedLeft (labelWidth)
                                         .withY (getMixerArea().getY() + 26 + i * 30).withHeight (26)
                                         .withRight (getExtrasArea().getX() - 24));
        }

        void paint (juce::Graphics& g) override
        {
            g.fillAll (theme::background);
            const auto playBeat = getPlayBeat();
            const auto& pattern = song.patterns[(size_t) selectedPattern];
            const auto colour = theme::forIndex (selectedPattern);

            for (int c = 0; c < numChannels; ++c)
            {
                g.setColour (theme::text);
                g.setFont (15.0f);
                g.drawText (song.channels[(size_t) c].name, getStepArea().getX(), getStepBounds (c, 0).getY(),
                            labelWidth - 8, getStepBounds (c, 0).getHeight(), juce::Justification::centredLeft);

                for (int step = 0; step < numSteps; ++step)
                {
                    const auto on = hasStep (pattern, c, step);
                    const auto offColour = theme::panel.brighter (step / 4 % 2 == 0 ? 0.12f : 0.02f);
                    g.setColour (on ? colour : offColour);
                    g.fillRoundedRectangle (getStepBounds (c, step).toFloat().reduced (2.0f), 4.0f);
                }
            }

            if (playBeat >= 0.0 && getPatternAtBar ((int) (playBeat / 4.0)) == selectedPattern)
            {
                const auto step = (int) (std::fmod (playBeat, 4.0) * 4.0);
                g.setColour (juce::Colours::white.withAlpha (0.16f));
                g.fillRect (getStepBounds (0, step).getUnion (getStepBounds (numChannels - 1, step)));
            }

            const auto playlist = getPlaylistArea();
            drawHeading (g, juce::CharPointer_UTF8 ("Playlist: klikk for å plassere eller fjerne"), playlist);

            for (int p = 0; p < numPatterns; ++p)
            {
                const auto row = getBarBounds (p, 0);
                g.setColour (theme::text);
                g.setFont (15.0f);
                g.drawText (song.patterns[(size_t) p].name, playlist.getX(), row.getY(), labelWidth - 8, row.getHeight(),
                            juce::Justification::centredLeft);

                for (int bar = 0; bar < numBars; ++bar)
                {
                    const auto on = getPlacement (p, bar) != song.playlist.end();
                    g.setColour (on ? theme::forIndex (p) : theme::panel);
                    g.fillRoundedRectangle (getBarBounds (p, bar).toFloat().reduced (2.0f), 4.0f);
                }
            }

            if (playBeat >= 0.0)
            {
                const auto first = getBarBounds (0, 0);
                const auto x = first.getX() + playBeat / 4.0 * first.getWidth();
                g.setColour (juce::Colours::white);
                g.fillRect (juce::Rectangle<double> (x, first.getY(), 2.0, first.getHeight() * numPatterns).toFloat());
            }

            drawHeading (g, "Mixer", getMixerArea());
            drawHeading (g, "Plugin og opptak", getExtrasArea());

            g.setColour (theme::text);
            g.setFont (14.0f);
            g.drawFittedText (status, getExtrasArea().withTrimmedTop (62), juce::Justification::topLeft, 3);

            for (int i = 0; i < 3; ++i)
            {
                g.setColour (theme::text);
                g.setFont (15.0f);
                g.drawText (song.inserts[(size_t) i].name, getMixerArea().getX(), faders[i].getY(), labelWidth - 8,
                            faders[i].getHeight(), juce::Justification::centredLeft);
            }
        }

        void mouseDown (const juce::MouseEvent& e) override
        {
            for (int c = 0; c < numChannels; ++c)
                for (int step = 0; step < numSteps; ++step)
                    if (getStepBounds (c, step).contains (e.getPosition()))
                        return toggleStep (c, step);

            for (int p = 0; p < numPatterns; ++p)
                for (int bar = 0; bar < numBars; ++bar)
                    if (getBarBounds (p, bar).contains (e.getPosition()))
                        return togglePlacement (p, bar);
        }

    private:
        static constexpr int labelWidth = 92;

        juce::Rectangle<int> getStepArea() const        { return getLocalBounds().reduced (16).withTrimmedTop (48).removeFromTop (getStepHeight() * numChannels); }
        juce::Rectangle<int> getPlaylistArea() const    { return { 16, getStepArea().getBottom() + 18, getWidth() - 32, 26 + 2 * 38 }; }
        juce::Rectangle<int> getMixerArea() const       { return { 16, getPlaylistArea().getBottom() + 18, getWidth() - 32, 26 + 3 * 30 }; }
        juce::Rectangle<int> getExtrasArea() const      { return getMixerArea().removeFromRight (getMixerArea().getWidth() / 2 - 12); }
        int getStepHeight() const                       { return juce::jlimit (20, 44, (getHeight() - 48 - 32 - 36 - 102 - 116) / numChannels); }

        juce::Rectangle<int> getStepBounds (int channel, int step) const
        {
            const auto area = getStepArea().withTrimmedLeft (labelWidth);
            const auto w = area.getWidth() / numSteps;
            return { area.getX() + step * w, area.getY() + channel * getStepHeight(), w, getStepHeight() };
        }

        juce::Rectangle<int> getBarBounds (int pattern, int bar) const
        {
            const auto area = getPlaylistArea().withTrimmedLeft (labelWidth).withTrimmedTop (26);
            const auto w = area.getWidth() / numBars;
            return { area.getX() + bar * w, area.getY() + pattern * 38, w, 38 };
        }

        static void drawHeading (juce::Graphics& g, const juce::String& title, juce::Rectangle<int> area)
        {
            g.setColour (theme::dim);
            g.setFont (14.0f);
            g.drawText (title, area.removeFromTop (22), juce::Justification::centredLeft);
        }

        static bool isAtStep (const song::Note& n, int step)    { return std::abs (n.startBeat - step * 0.25) < 0.001; }

        static bool hasStep (const song::Pattern& p, int channel, int step)
        {
            const auto it = p.notesByChannel.find (channel);
            return it != p.notesByChannel.end()
                    && std::any_of (it->second.begin(), it->second.end(), [step] (auto& n) { return isAtStep (n, step); });
        }

        std::vector<song::Placement>::const_iterator getPlacement (int pattern, int bar) const
        {
            return std::find_if (song.playlist.begin(), song.playlist.end(), [=] (auto& p)
                                 { return p.pattern == pattern && std::abs (p.startBeat - bar * 4.0) < 0.001; });
        }

        int getPatternAtBar (int bar) const
        {
            return getPlacement (selectedPattern, bar) != song.playlist.end() ? selectedPattern : -1;
        }

        double getPlayBeat() const
        {
            auto& t = edit->getTransport();
            return t.isPlaying() ? edit->tempoSequence.toBeats (t.getPosition()).inBeats() : -1.0;
        }

        void toggleStep (int channel, int step)
        {
            auto& notes = song.patterns[(size_t) selectedPattern].notesByChannel[channel];

            if (std::erase_if (notes, [step] (auto& n) { return isAtStep (n, step); }) == 0)
                notes.push_back ({ step * 0.25, 0.25, 60, 100 });

            songChanged();
        }

        void togglePlacement (int pattern, int bar)
        {
            if (auto it = getPlacement (pattern, bar); it != song.playlist.end())
                song.playlist.erase (it);
            else
                song.playlist.push_back ({ nextPlacementId++, pattern, bar * 4.0 });

            songChanged();
        }

        void songChanged()
        {
            compiler->sync (song);
            repaint();
        }

        void showAudioSettings()
        {
            auto selector = std::make_unique<juce::AudioDeviceSelectorComponent> (engine.getDeviceManager().deviceManager,
                                                                                  0, 2, 2, 2, false, false, true, false);
            selector->setSize (480, 340);

            juce::DialogWindow::LaunchOptions options;
            options.content.setOwned (selector.release());
            options.dialogTitle = "Lydenhet";
            options.dialogBackgroundColour = theme::panel;
            options.useNativeTitleBar = true;
            options.resizable = false;
            options.launchAsync();
        }

        void setStatus (const juce::String& text)
        {
            status = text;
            repaint();
        }

        juce::AudioPluginFormat* getVst3Format() const
        {
            for (auto* format : engine.getPluginManager().pluginFormatManager.getFormats())
                if (format->getName() == "VST3")
                    return format;

            return nullptr;
        }

        void showPluginMenu()
        {
            auto* format = getVst3Format();

            if (format == nullptr)
                return;

            // This only lists files. No plugin code runs until one is chosen.
            const auto files = format->searchPathsForPlugins (format->getDefaultLocationsToSearch(), true, false);

            if (files.isEmpty())
                return setStatus (utf8 ("Fant ingen VST3-plugins på denne maskinen."));

            juce::PopupMenu menu;

            for (int i = 0; i < files.size(); ++i)
                menu.addItem (i + 1, juce::File (files[i]).getFileNameWithoutExtension());

            menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (choosePlugin),
                                [safe = juce::Component::SafePointer<PatternPage> (this), files] (int result)
                                {
                                    if (safe != nullptr && result > 0)
                                        safe->loadPlugin (files[result - 1]);
                                });
        }

        void removePlugin()
        {
            pluginWindow = nullptr;
            openPlugin.setEnabled (false);

            if (plugin != nullptr)
                plugin->removeFromParent();

            if (replacedInstrument != nullptr)
                compiler->getChannelTrack (numChannels - 1)->pluginList.insertPlugin (replacedInstrument, 0, nullptr);

            plugin = nullptr;
            replacedInstrument = nullptr;
        }

        /** An instrument takes over the Bass channel. An effect goes on the drum insert. */
        void loadPlugin (const juce::String& file)
        {
            edit->getTransport().stop (false, false);
            removePlugin();

            juce::OwnedArray<juce::PluginDescription> found;
            engine.getPluginManager().knownPluginList.scanAndAddFile (file, true, found, *getVst3Format());

            if (found.isEmpty())
                return setStatus (utf8 ("Klarte ikke å lese ") + juce::File (file).getFileName());

            const auto& description = *found[0];
            auto& list = description.isInstrument ? compiler->getChannelTrack (numChannels - 1)->pluginList
                                                  : compiler->getInsertTrack (0)->pluginList;

            if (description.isInstrument)
            {
                replacedInstrument = list[0];
                replacedInstrument->removeFromParent();
            }

            auto inserted = list.insertPlugin (te::ExternalPlugin::create (engine, description), 0);
            plugin = dynamic_cast<te::ExternalPlugin*> (inserted.get());

            if (plugin == nullptr || plugin->getAudioPluginInstance() == nullptr)
            {
                const auto error = plugin != nullptr ? plugin->getLoadError() : juce::String();
                removePlugin();
                return setStatus (utf8 ("Kunne ikke starte ") + description.name + ". " + error);
            }

            openPlugin.setEnabled (true);
            setStatus (description.name + (description.isInstrument ? utf8 (" spiller Bass-raden.") : utf8 (" ligger på Trommer i mixeren.")));
        }

        void showPluginWindow()
        {
            if (plugin == nullptr || plugin->getAudioPluginInstance() == nullptr)
                return;

            if (pluginWindow != nullptr)
                return pluginWindow->toFront (true);

            pluginWindow = std::make_unique<PluginWindow> (*plugin->getAudioPluginInstance(),
                                                           [safe = juce::Component::SafePointer<PatternPage> (this)]
            {
                // The window cannot delete itself while it is handling the click.
                juce::MessageManager::callAsync ([safe] { if (safe != nullptr) safe->pluginWindow = nullptr; });
            });
        }

        void toggleRecording()
        {
            auto& transport = edit->getTransport();

            if (transport.isRecording())
                return stopRecording();

            const auto inputs = engine.getDeviceManager().getWaveInputDevices();

            if (inputs.empty())
                return setStatus (utf8 ("Ingen input er valgt. Trykk Lydenhet og velg mikrofonen."));

            transport.stop (false, false);

            for (auto* clip : juce::Array<te::Clip*> (recordTrack->getClips()))
                clip->removeFromParent();

            // Enabling an input rebuilds the device list later, which would throw away a recording
            // that had already started. Finish that first, then fetch the input again.
            inputs[0]->setEnabled (true);
            engine.getDeviceManager().dispatchPendingUpdates();
            const auto updatedInputs = engine.getDeviceManager().getWaveInputDevices();

            if (updatedInputs.empty())
                return setStatus (utf8 ("Inputen forsvant. Sjekk Lydenhet."));

            auto* input = updatedInputs[0];
            input->setMonitorMode (te::InputDevice::MonitorMode::off);   // avoids feedback through the speakers
            transport.ensureContextAllocated();

            for (auto* instance : transport.getCurrentPlaybackContext()->getAllInputs())
                if (&instance->owner == input)
                    if (instance->setTarget (recordTrack->itemID, true, nullptr, 0))
                        instance->setRecordingEnabled (recordTrack->itemID, true);

            transport.looping = false;
            transport.setPosition (tracktion::TimePosition());
            transport.record (false, false);
            expectingRecording = transport.isRecording();
            setStatus (transport.isRecording() ? "Tar opp fra " + input->getName() + utf8 (". Trykk Stopp opptak når du er ferdig.")
                                               : utf8 ("Opptaket startet ikke. Sjekk Lydenhet."));
        }

        void stopRecording()
        {
            expectingRecording = false;
            auto& transport = edit->getTransport();
            transport.stop (false, false);
            transport.looping = true;

            for (auto* clip : recordTrack->getClips())
            {
                auto* wave = dynamic_cast<te::WaveAudioClip*> (clip);

                if (wave == nullptr)
                    continue;

                std::unique_ptr<juce::AudioFormatReader> reader (te::AudioFileUtils::createReaderFor (engine, wave->getCurrentSourceFile()));

                if (reader == nullptr)
                    continue;

                juce::Range<float> levels[2];
                reader->readMaxLevels (0, reader->lengthInSamples, levels, juce::jmin (2, (int) reader->numChannels));
                const auto peak = juce::jmax (std::abs (levels[0].getStart()), std::abs (levels[0].getEnd()));

                return setStatus ("Tok opp " + juce::String ((double) reader->lengthInSamples / reader->sampleRate, 1) + " s, topp "
                                    + juce::Decibels::toString (peak, 1) + utf8 (". Trykk Spill av for å høre det sammen med beaten."));
            }

            setStatus (utf8 ("Fikk ikke noe opptak. Sjekk Lydenhet."));
        }

        void timerCallback() override
        {
            const auto recording = edit->getTransport().isRecording();

            // The engine drops the take if an audio or MIDI device appears or disappears.
            if (expectingRecording && ! recording)
            {
                expectingRecording = false;
                edit->getTransport().looping = true;
                setStatus (utf8 ("Opptaket ble avbrutt og er tapt, trolig fordi en lyd- eller MIDI-enhet ble koblet til eller fra."));
            }

            record.setButtonText (recording ? "Stopp opptak" : "Ta opp");
            choosePlugin.setEnabled (! recording);
            const auto playing = edit->getTransport().isPlaying();
            play.setButtonText (playing ? "Stopp" : "Spill av");

            for (int i = 0; i < numPatterns; ++i)
                patternButtons[i].setToggleState (i == selectedPattern, juce::dontSendNotification);

            if (playing || wasPlaying)
                repaint();

            wasPlaying = playing;
        }

        te::Engine& engine;
        song::Song song;
        juce::File samples = juce::File::getSpecialLocation (juce::File::tempDirectory)
                                 .getNonexistentChildFile ("DawPrototype", {});
        std::unique_ptr<te::Edit> edit;
        std::unique_ptr<SongCompiler> compiler;
        te::AudioTrack::Ptr recordTrack;
        te::ExternalPlugin::Ptr plugin;
        te::Plugin::Ptr replacedInstrument;
        std::unique_ptr<PluginWindow> pluginWindow;
        juce::String status { utf8 ("Last en VST3 eller ta opp fra mikrofonen.") };
        juce::TextButton play, audioSettings, patternButtons[numPatterns], choosePlugin, openPlugin, record;
        juce::Slider faders[3];
        int selectedPattern = 0, nextPlacementId = 1000;
        bool wasPlaying = false, expectingRecording = false;
    };
}

std::unique_ptr<juce::Component> createPatternPage (te::Engine& engine)
{
    return std::make_unique<PatternPage> (engine);
}
