// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "song/Stretcher.h"
#include <juce_events/juce_events.h>

#include <deque>
#include <map>
#include <mutex>

namespace ui
{
/** Makes copies of the sounds that follow the tempo, on threads of its own. They are thrown away when the app closes. */
class StretchCache : private juce::AsyncUpdater
{
public:
    /** The copies go into a new folder in this one. What other sessions have left there is removed when it is old. */
    explicit StretchCache (const juce::File& parentFolder);
    ~StretchCache() override;

    /** A copy that is ready, or will be. If everybody lets go of it before that, it is not made after all. */
    std::shared_ptr<const stretcher::Copy> get (const juce::File& source, double speed);

    /** True while there is something to do, or to tell. */
    bool isBusy() const                         { return pool.getNumJobs() > 0 || isUpdatePending(); }

    /** On the message thread, when one or more copies are ready or have failed. */
    std::function<void()> onDone;

    static juce::File getDefaultFolder()        { return juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("SK_DAW"); }

private:
    void make (const juce::File& source, double speed, const std::weak_ptr<stretcher::Copy>&);
    void removeUnused();
    void handleAsyncUpdate() override;

    juce::AudioFormatManager formats;
    juce::File folder;
    std::mutex mutex;                                                               ///< for what is below. The audio thread never comes here.
    std::map<juce::String, std::weak_ptr<stretcher::Copy>> copies;
    std::deque<std::pair<std::shared_ptr<stretcher::Copy>, juce::int64>> recent;    ///< and their size. So that undo and going back to a tempo is quick.
    int lastNumber = 0;

    std::atomic<bool> isClosing { false };
    juce::ThreadPool pool;                                                          ///< last, so that it ends first
};
}
