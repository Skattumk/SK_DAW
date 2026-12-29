// SPDX-License-Identifier: AGPL-3.0-only
/*  A VST3 that ends its process as soon as it is opened, as a broken one can do. The search for plugins must survive it. */
#include <juce_audio_utils/juce_audio_utils.h>

#include <cstdlib>

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    std::_Exit (3);
}
