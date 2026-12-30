// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "TestUtils.h"
#include "song/SilentPlugin.h"

namespace test
{
    /** Writes down what an instrument gets, and when. */
    struct MidiProbe : SilentPlugin
    {
        explicit MidiProbe (te::PluginCreationInfo info) : SilentPlugin (info) {}
        ~MidiProbe() override                               { notifyListenersOfDeletion(); }

        static constexpr const char* xmlTypeName = "midiProbe";
        static const char* getPluginName()                  { return "Probe"; }
        juce::String getName() const override               { return getPluginName(); }
        juce::String getPluginType() override               { return xmlTypeName; }
        bool takesMidiInput() override                      { return true; }
        bool isSynth() override                             { return true; }

        void applyToBuffer (const te::PluginRenderContext& fc) override
        {
            if (fc.bufferForMidiMessages != nullptr)
                for (auto& m : *fc.bufferForMidiMessages)
                    messages.push_back ({ juce::roundToInt ((fc.editTime.getStart().inSeconds() + m.getTimeStamp()) * sampleRate), m });
        }

        std::vector<std::pair<int, juce::MidiMessage>> messages;
    };
}
