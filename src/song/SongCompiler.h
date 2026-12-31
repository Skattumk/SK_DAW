// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "Song.h"
#include "SongFile.h"
#include "Stretcher.h"
#include "WheelPlayer.h"
#include <functional>
#include <map>
#include <optional>
#include <utility>
#include <tracktion_engine/tracktion_engine.h>

namespace te = tracktion::engine;

/** Every engine that plays our songs needs this one. Tracktion's own limits are lower than ours (4 effects on the master,
    for example), and what is above them is left out without a word. */
struct SongEngineBehaviour : te::EngineBehaviour
{
    te::EditLimits getEditLimits() override
    {
        te::EditLimits limits;
        limits.maxNumTracks = (int) (song::maxInserts + song::maxChannels) + 50;        // the engine has some tracks of its own
        limits.maxClipsInTrack = (int) song::maxClips + 1;
        limits.maxPluginsOnTrack = limits.maxNumMasterPlugins = (int) song::maxEffects + 10;
        return limits;
    }

    /** Plugins that are a part of the app, and not on the computer's list. ui::builtin makes them. */
    static constexpr const char* builtInPrefix = "skdaw:";

    std::unique_ptr<juce::PluginDescription> findDescriptionForFileOrIDInEdit (te::Edit&, const juce::String& id) override
    {
        if (! id.startsWith (builtInPrefix))
            return {};

        auto d = std::make_unique<juce::PluginDescription>();
        d->name = id.fromFirstOccurrenceOf (":", false, false).toUpperCase();
        d->pluginFormatName = "SK_DAW";
        d->fileOrIdentifier = id;
        d->isInstrument = true;
        d->numOutputChannels = 2;
        return d;
    }
};

/** Turns our Song into Tracktion tracks and clips, and keeps them in sync.

    Channel -> audio track with an instrument, routed to its insert's track.
    Volume, pan and mute -> the track's own volume plugin and mute. Solo becomes mute on the others.
    Pattern placement x channel -> one MIDI clip. The wheels of all of them -> the channel's WheelPlayer.
    Audio placement -> one audio clip on the track of its insert, before the effects.
    Automation placements with the same target -> the curve of one parameter.
    Effects -> plugins on the insert's track, before its fader. A VST3 instrument replaces the channel's sound.

    It holds references to clips in the edit, so destroy it before the edit.
    This is the only class that translates between the two models.
*/
class SongCompiler
{
public:
    using InstrumentFactory = std::function<te::Plugin::Ptr (te::Edit&, int channel)>;

    struct PluginFactory
    {
        /** Makes an effect or a VST3, which then has everything it remembered. May return nullptr if it is not installed. */
        std::function<te::Plugin::Ptr (te::Edit&, const song::Plugin&)> create;

        /** Writes the settings of one of our own effects. A VST3 keeps its own. */
        std::function<void (te::Plugin&, const song::Plugin&)> apply;

        /** The file with a sound, for audio in the playlist. */
        std::function<juce::File (const std::string& sound)> getFile;

        /** Sees to it that there is a copy of a sound at another speed and the same pitch. It can be ready later. Call sync() again then. */
        std::function<std::shared_ptr<const stretcher::Copy> (const juce::File&, double speed)> getStretched;

        /** What automation of a plugin turns, and what it gives for 0 to 1. The parameter is nullptr if there is no such thing. */
        struct Knob
        {
            te::AutomatableParameter::Ptr parameter;
            std::function<float (double)> getValue;
            bool isStraight = true;         ///< a straight line stays straight
            double normal = 0.0;            ///< 0 to 1, where the knob is without automation
        };

        std::function<Knob (te::Plugin&, const song::Plugin&, const std::string& parameter)> getKnob;

        /** From 0 to 1, where the user has put a knob of a plugin that keeps its own settings. Automation does not change this. */
        std::function<double (te::Plugin&, te::AutomatableParameter&)> getUserValue;

        /** Makes what goes before the instrument of a channel, for playing along. Not needed for an export. */
        std::function<te::Plugin::Ptr (te::Edit&, int channel)> createInput;
    };

    SongCompiler (te::Edit&, InstrumentFactory, PluginFactory = {});

    /** Applies all differences between the song and the edit. Call on the message thread. */
    void sync (const song::Song&);

    te::AudioTrack* getInsertTrack (int index) const    { return insertTracks[(size_t) index]; }
    te::AudioTrack* getChannelTrack (int index) const   { return channelTracks[(size_t) index]; }

    /** True if a knob with automation was turned in the window of a VST3. It counts before the first clip, after the next sync(). */
    bool hasUserTurnedKnob() const;

    /** From 0 to 1, where automation has a knob at this beat of the song from the last sync(). Nothing if it does not turn it. */
    std::optional<double> getAutomatedValue (const song::Song&, const song::Target&, double beat) const;

    /** How it goes with the copy that a clip needs to keep its pitch at this tempo. Nothing if it does not need one. */
    std::optional<stretcher::Copy::State> getCopyState (int clip) const;

    /** Whether a wheel is in the hand of whoever plays right now, and not where the song has it. */
    bool isWheelInHand (int channel, song::Wheel) const;

    /** The running plugin with this id, or nullptr if it could not be made. */
    te::Plugin* getPlugin (int id) const;

    /** Tries again at the next sync() to make the plugins that were missing, for example after a scan. */
    void retryMissingPlugins();

    /** Number of clips rewritten by the last sync(). */
    int getNumClipsTouched() const                      { return clipsTouched; }

private:
    struct CompiledClip
    {
        te::MidiClip::Ptr clip;
        std::vector<song::Note> notes;
        double startBeat = 0.0, lengthBeats = 0.0, offset = 0.0;
    };

    struct CompiledAudio
    {
        te::WaveAudioClip::Ptr clip;
        song::Audio audio;
        double startBeat = 0.0, offset = 0.0, lengthBeats = 0.0, bpm = 0.0, fadeIn = 0.0, fadeOut = 0.0;
        double speed = 1.0;
        bool isStretched = false;                           ///< it keeps its pitch at that speed
        std::shared_ptr<const stretcher::Copy> stretched;
        bool playsCopy = false;                             ///< false while the copy is being made
    };

    struct CompiledCurve
    {
        te::Plugin::Ptr owner;                              ///< first, because it has to live longer than the parameter in `knob`
        PluginFactory::Knob knob;
        std::vector<std::pair<double, float>> points;       ///< seconds and the value of the parameter

        /** Where one clip decides, in beats. In order. */
        struct Piece { int item = 0; double toSong = 0.0, from = 0.0, to = 0.0; };
        std::vector<Piece> pieces;
    };

    /** The strip settings a track has now. New tracks start with these values. */
    struct Strip
    {
        double volumeDb = 0.0, pan = 0.0;
        bool mute = false;
    };

    /** What automation turns, or a knob without a parameter if it is not running. */
    PluginFactory::Knob findKnob (const song::Song&, const song::Target&, te::Plugin::Ptr& owner) const;

    te::AudioTrack* addTrack (const std::string& name);
    static void apply (te::AudioTrack&, Strip& current, const Strip& wanted);
    void removeOldInstruments (const song::Song&);
    void addInstrument (const song::Song&, size_t channel);
    void syncPatternClips (const song::Song&);
    void syncWheels (const song::Song&);
    void syncAudioClips (const song::Song&);
    void syncAutomation (const song::Song&);
    void syncChain (te::PluginList&, const std::vector<song::Plugin>&);
    te::Plugin* updatePlugin (const song::Plugin&);

    struct RunningPlugin
    {
        te::Plugin::Ptr plugin;             ///< nullptr if it could not be made
        song::Plugin settings;              ///< as they were last written. The state is not kept here.
    };

    te::Edit& edit;
    InstrumentFactory createInstrument;
    PluginFactory factory;
    std::map<int, RunningPlugin> plugins;   ///< by the id in the song
    std::vector<te::AudioTrack*> insertTracks, channelTracks;
    std::vector<Strip> insertStrips, channelStrips;
    std::optional<double> masterDb;         ///< empty until the first sync, because the engine has a default of its own
    std::vector<te::Plugin::Ptr> wheelPlayers;              ///< a WheelPlayer for each channel
    std::vector<te::Plugin::Ptr> instruments;
    std::vector<std::string> sounds;
    std::map<std::pair<int, int>, CompiledClip> clips;   // key: placement id, channel
    std::map<int, CompiledAudio> audioClips;             // key: placement id
    std::map<song::Target, CompiledCurve> curves;
    int clipsTouched = 0;
};
