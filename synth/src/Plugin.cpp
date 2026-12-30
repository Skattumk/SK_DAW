// SPDX-License-Identifier: AGPL-3.0-only
// The thin wrapper that makes SURR a VST3.
#include <surr/Surr.h>

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return surr::createSynth().release(); }
