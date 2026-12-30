// SPDX-License-Identifier: AGPL-3.0-only
#include "BuiltIn.h"

#include <surr/Surr.h>

namespace ui::builtin
{
namespace
{
    const juce::String prefix ("surr:");

    /** A parameter of the synth, as the engine wants to see those of a plugin. */
    class SurrParameter : public juce::HostedAudioProcessorParameter,
                          private juce::AudioProcessorParameter::Listener
    {
    public:
        explicit SurrParameter (juce::AudioProcessorParameter& p) : inner (p)   { inner.addListener (this); }
        ~SurrParameter() override                                               { inner.removeListener (this); }

        juce::String getParameterID() const override
        {
            const auto* withId = dynamic_cast<const juce::AudioProcessorParameterWithID*> (&inner);
            return withId != nullptr ? withId->paramID : juce::String (inner.getParameterIndex());
        }

        float getValue() const override                                         { return inner.getValue(); }
        void setValue (float v) override                                        { inner.setValue (v); }
        float getDefaultValue() const override                                  { return inner.getDefaultValue(); }
        juce::String getName (int length) const override                        { return inner.getName (length); }
        juce::String getLabel() const override                                  { return inner.getLabel(); }
        int getNumSteps() const override                                        { return inner.getNumSteps(); }
        bool isDiscrete() const override                                        { return inner.isDiscrete(); }
        bool isBoolean() const override                                         { return inner.isBoolean(); }
        juce::String getText (float v, int length) const override               { return inner.getText (v, length); }
        float getValueForText (const juce::String& t) const override            { return inner.getValueForText (t); }
        juce::StringArray getAllValueStrings() const override                   { return inner.getAllValueStrings(); }
        bool isAutomatable() const override                                     { return inner.isAutomatable(); }

    private:
        // Turned in the window of the synth
        void parameterValueChanged (int, float v) override                      { sendValueChangedMessageToListeners (v); }
        void parameterGestureChanged (int, bool begins) override                { begins ? beginChangeGesture() : endChangeGesture(); }

        juce::AudioProcessorParameter& inner;
    };

    /** The first base of Instance, so that the synth lives longer than the parameters, which listen to it until they go. */
    struct SynthOwner
    {
        const std::unique_ptr<juce::AudioProcessor> synth = surr::createSynth();
    };

    class Instance : private SynthOwner,
                     public juce::AudioPluginInstance,
                     private juce::AudioProcessorListener
    {
    public:
        using SynthOwner::synth;

        Instance() : AudioPluginInstance (BusesProperties().withOutput ("Out", juce::AudioChannelSet::stereo()))
        {
            for (auto* p : synth->getParameters())
                addHostedParameter (std::make_unique<SurrParameter> (*p));

            synth->addListener (this);
        }

        ~Instance() override                                                    { synth->removeListener (this); }

        void fillInPluginDescription (juce::PluginDescription& d) const override        { d = describeSurr(); }
        const juce::String getName() const override                             { return synth->getName(); }
        bool acceptsMidi() const override                                       { return true; }
        bool producesMidi() const override                                      { return false; }
        double getTailLengthSeconds() const override                            { return synth->getTailLengthSeconds(); }
        bool hasEditor() const override                                         { return true; }
        int getNumPrograms() override                                           { return 1; }
        int getCurrentProgram() override                                        { return 0; }
        void setCurrentProgram (int) override                                   {}
        const juce::String getProgramName (int) override                        { return {}; }
        void changeProgramName (int, const juce::String&) override              {}
        void getStateInformation (juce::MemoryBlock& data) override             { synth->getStateInformation (data); }
        void setStateInformation (const void* data, int size) override          { synth->setStateInformation (data, size); }
        void reset() override                                                   { synth->reset(); }
        void releaseResources() override                                        { synth->releaseResources(); }

        void prepareToPlay (double rate, int size) override
        {
            synth->setPlayConfigDetails (0, 2, rate, size);
            synth->setNonRealtime (isNonRealtime());
            synth->prepareToPlay (rate, size);
            setLatencySamples (synth->getLatencySamples());
        }

        void setNonRealtime (bool b) noexcept override
        {
            AudioPluginInstance::setNonRealtime (b);
            synth->setNonRealtime (b);
        }

        void processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override
        {
            synth->setPlayHead (getPlayHead());         // for the echo, which follows the tempo
            synth->processBlock (audio, midi);
        }

        void processBlockBypassed (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override
        {
            synth->setPlayHead (getPlayHead());
            synth->processBlockBypassed (audio, midi);
        }

        /** In a component of our own, because the editor of the synth belongs to the synth and not to us. */
        juce::AudioProcessorEditor* createEditor() override
        {
            struct Frame : juce::AudioProcessorEditor
            {
                Frame (Instance& i, juce::AudioProcessorEditor* e) : AudioProcessorEditor (i), content (e)
                {
                    addAndMakeVisible (*content);
                    setWantsKeyboardFocus (true);
                    setResizable (content->isResizable(), false);

                    if (auto* limits = content->getConstrainer())
                        setConstrainer (limits);

                    setSize (content->getWidth(), content->getHeight());
                }

                void focusGained (FocusChangeType) override                     { content->grabKeyboardFocus(); }

                ~Frame() override
                {
                    setConstrainer (nullptr);

                    // Both must know that it is gone, or they will not make another one.
                    content->processor.editorBeingDeleted (content.get());
                    processor.editorBeingDeleted (this);
                }

                void resized() override
                {
                    if (content->getBounds() != getLocalBounds())
                        content->setBounds (getLocalBounds());
                }

                /** The synth can change its own size. */
                void childBoundsChanged (juce::Component*) override
                {
                    if (content->getWidth() != getWidth() || content->getHeight() != getHeight())
                        setSize (content->getWidth(), content->getHeight());
                }

                const std::unique_ptr<juce::AudioProcessorEditor> content;
            };

            auto* editor = synth->createEditorAndMakeActive();
            return editor != nullptr ? new Frame (*this, editor) : nullptr;
        }

    private:
        void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override                {}

        void audioProcessorChanged (juce::AudioProcessor*, const juce::AudioProcessorListener::ChangeDetails& d) override
        {
            if (d.latencyChanged)
                setLatencySamples (synth->getLatencySamples());

            updateHostDisplay (d.withLatencyChanged (false));
        }

    };
}

//==============================================================================
juce::PluginDescription describeSurr()
{
    juce::PluginDescription d;
    d.name = d.descriptiveName = "SURR";
    d.pluginFormatName = "SK_DAW";
    d.manufacturerName = "SK_DAW";
    d.category = "Synth";
    d.fileOrIdentifier = SongEngineBehaviour::builtInPrefix + juce::String ("surr");
    d.isInstrument = true;
    d.numOutputChannels = 2;
    return d;
}

void install (te::Engine& engine)
{
    auto& create = engine.getPluginManager().createPluginInstance;
    create = [others = create] (const juce::PluginDescription& d, double rate, int size, juce::String& error) -> std::unique_ptr<juce::AudioPluginInstance>
    {
        if (d.fileOrIdentifier == describeSurr().fileOrIdentifier)
            return std::make_unique<Instance>();

        return others (d, rate, size, error);
    };
}

bool isSurr (const std::string& sound)      { return juce::String::fromUTF8 (sound.c_str()).startsWith (prefix); }

std::optional<float> getChosen (const te::ExternalPlugin& plugin, int index)
{
    if (const auto* instance = dynamic_cast<const Instance*> (plugin.getAudioPluginInstance()))
        return surr::getChosen (*instance->synth, index);

    return {};
}

void setChosen (te::ExternalPlugin& plugin, int index, float position)
{
    if (auto* instance = dynamic_cast<Instance*> (plugin.getAudioPluginInstance()))
        surr::setChosen (*instance->synth, index, position);
}

int getStepPitch (const std::string& sound)
{
    return sound == "synth:bass" || sound.rfind ("surr:bass.", 0) == 0 ? 36 : 60;
}

song::Plugin createSurr (const std::string& sound)
{
    song::Plugin p;
    p.type = "surr";
    p.name = "SURR";

    // The state of a synth that has just loaded the preset
    const auto synth = surr::createSynth();
    juce::MemoryBlock state;

    if (surr::loadPreset (*synth, juce::String::fromUTF8 (sound.c_str()).substring (prefix.length())))
    {
        synth->getStateInformation (state);
        p.state = std::make_shared<const std::string> (state.toBase64Encoding().toStdString());
    }

    return p;
}

juce::File getSurrPreview (const std::string& sound, const juce::File& folder)
{
    const auto id = juce::String::fromUTF8 (sound.c_str()).substring (prefix.length());
    const auto file = folder.getChildFile (juce::File::createLegalFileName (id) + ".surr.wav");

    if (file.existsAsFile())
        return file;

    const auto synth = surr::createSynth();

    if (! surr::loadPreset (*synth, id))
        return {};

    constexpr double rate = 44100.0;
    constexpr int blockSize = 512, held = (int) (rate * 1.2) / blockSize, blocks = (int) (rate * 2.5) / blockSize;
    const auto pitch = getStepPitch (sound);
    juce::AudioBuffer<float> audio (2, blocks * blockSize);
    audio.clear();
    synth->setPlayConfigDetails (0, 2, rate, blockSize);
    synth->setNonRealtime (true);
    synth->prepareToPlay (rate, blockSize);

    for (int i = 0; i < blocks; ++i)
    {
        juce::MidiBuffer midi;

        if (i == 0 || i == held)
            midi.addEvent (i == 0 ? juce::MidiMessage::noteOn (1, pitch, (juce::uint8) 100) : juce::MidiMessage::noteOff (1, pitch), 0);

        juce::AudioBuffer<float> block (audio.getArrayOfWritePointers(), 2, i * blockSize, blockSize);
        synth->processBlock (block, midi);
    }

    synth->releaseResources();
    audio.applyGainRamp (audio.getNumSamples() - 4410, 4410, 1.0f, 0.0f);

    if (std::unique_ptr<juce::OutputStream> stream = file.createOutputStream(); stream != nullptr)
        if (const auto writer = juce::WavAudioFormat().createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (16)))
            writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());

    return file;
}

const std::vector<Group>& getSurrSounds()
{
    static const auto all = []
    {
        std::vector<Group> groups;

        for (auto& preset : surr::factoryPresets())
        {
            if (groups.empty() || groups.back().name != preset.category)
                groups.push_back ({ preset.category, {} });

            groups.back().sounds.emplace_back ((prefix + preset.id).toStdString(), preset.name);
        }

        return groups;
    }();
    return all;
}
}
