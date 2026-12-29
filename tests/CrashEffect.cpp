// SPDX-License-Identifier: AGPL-3.0-only
/*  A VST3 that ends its process as soon as it is opened, as a broken one can do. In a folder named "hang" it never
    answers instead. The search for plugins must survive both. */
#include <juce_audio_utils/juce_audio_utils.h>

#include <cstdlib>

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    if (juce::File::getSpecialLocation (juce::File::currentExecutableFile).getFullPathName().replaceCharacter ('\\', '/').contains ("/hang/"))
        juce::Thread::sleep (600000);

    std::_Exit (3);
}
