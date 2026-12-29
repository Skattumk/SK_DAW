// SPDX-License-Identifier: AGPL-3.0-only
/*  A VST3 instrument that plays a square wave at a fixed level while a key is held. Used by ProjectTest. */
#include <juce_audio_utils/juce_audio_utils.h>

namespace
{
    class TestSynth : public juce::AudioProcessor
    {
    public:
        TestSynth() : AudioProcessor (BusesProperties().withOutput ("Out", juce::AudioChannelSet::stereo()))
        {
            addParameter (level = new juce::AudioParameterFloat (juce::ParameterID { "level", 1 }, "Level", 0.0f, 1.0f, 0.25f));
        }

        const juce::String getName() const override                     { return "SK Test Synth"; }
        bool acceptsMidi() const override                               { return true; }
        bool producesMidi() const override                              { return false; }
        double getTailLengthSeconds() const override                    { return 0.0; }
        int getNumPrograms() override                                   { return 1; }
        int getCurrentProgram() override                                { return 0; }
        void setCurrentProgram (int) override                           {}
        const juce::String getProgramName (int) override                { return {}; }
        void changeProgramName (int, const juce::String&) override      {}
        bool hasEditor() const override                                 { return true; }
        juce::AudioProcessorEditor* createEditor() override             { return new juce::GenericAudioProcessorEditor (*this); }
        void prepareToPlay (double, int) override                       { numHeld = 0; }
        void releaseResources() override                                {}

        void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override
        {
            auto next = midi.begin();

            for (int i = 0; i < buffer.getNumSamples(); ++i)
            {
                // To the sample, so that it sounds the same whatever the size of the blocks is
                for (; next != midi.end() && (*next).samplePosition <= i; ++next)
                    numHeld = (*next).getMessage().isNoteOn() ? numHeld + 1 : (*next).getMessage().isNoteOff() ? juce::jmax (0, numHeld - 1) : numHeld;

                for (int c = 0; c < buffer.getNumChannels(); ++c)
                    buffer.setSample (c, i, numHeld == 0 ? 0.0f : (position + i) / 50 % 2 == 0 ? level->get() : -level->get());
            }

            position = (position + buffer.getNumSamples()) % 100;
        }

        void getStateInformation (juce::MemoryBlock& data) override     { juce::MemoryOutputStream (data, false).writeFloat (level->get()); }

        void setStateInformation (const void* data, int size) override
        {
            if (size >= (int) sizeof (float))
                *level = juce::jlimit (0.0f, 1.0f, juce::MemoryInputStream (data, (size_t) size, false).readFloat());
        }

    private:
        juce::AudioParameterFloat* level = nullptr;
        int numHeld = 0, position = 0;
    };
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new TestSynth();
}
