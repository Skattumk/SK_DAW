// SPDX-License-Identifier: AGPL-3.0-only
/*  A VST3 effect that delays its input by exactly 333 samples, reports that latency,
    and applies one gain parameter. Used by EngineTest to check the host. */
#include <juce_audio_utils/juce_audio_utils.h>

namespace
{
    constexpr int latency = 333;

    class TestEffect : public juce::AudioProcessor
    {
    public:
        TestEffect()
            : AudioProcessor (BusesProperties().withInput ("In", juce::AudioChannelSet::stereo())
                                               .withOutput ("Out", juce::AudioChannelSet::stereo()))
        {
            addParameter (gain = new juce::AudioParameterFloat (juce::ParameterID { "gain", 1 }, "Gain", 0.0f, 1.0f, 1.0f));
            setLatencySamples (latency);
        }

        const juce::String getName() const override                     { return "SK Test Effect"; }
        bool acceptsMidi() const override                               { return false; }
        bool producesMidi() const override                              { return false; }
        double getTailLengthSeconds() const override                    { return 0.0; }
        int getNumPrograms() override                                   { return 1; }
        int getCurrentProgram() override                                { return 0; }
        void setCurrentProgram (int) override                           {}
        const juce::String getProgramName (int) override                { return {}; }
        void changeProgramName (int, const juce::String&) override      {}
        bool hasEditor() const override                                 { return true; }
        juce::AudioProcessorEditor* createEditor() override             { return new juce::GenericAudioProcessorEditor (*this); }

        void prepareToPlay (double, int) override
        {
            delay.setSize (2, latency);
            delay.clear();
            position = 0;
        }

        void releaseResources() override                                {}

        void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
        {
            const auto g = gain->get();

            for (int i = 0; i < buffer.getNumSamples(); ++i)
            {
                for (int c = 0; c < juce::jmin (2, buffer.getNumChannels()); ++c)
                {
                    const auto in = buffer.getSample (c, i);
                    buffer.setSample (c, i, delay.getSample (c, position) * g);
                    delay.setSample (c, position, in);
                }

                position = (position + 1) % latency;
            }
        }

        void getStateInformation (juce::MemoryBlock& data) override
        {
            juce::MemoryOutputStream (data, false).writeFloat (gain->get());
        }

        void setStateInformation (const void* data, int size) override
        {
            if (size >= (int) sizeof (float))
                *gain = juce::jlimit (0.0f, 1.0f, juce::MemoryInputStream (data, (size_t) size, false).readFloat());
        }

    private:
        juce::AudioParameterFloat* gain = nullptr;
        juce::AudioBuffer<float> delay;
        int position = 0;
    };
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new TestEffect();
}
