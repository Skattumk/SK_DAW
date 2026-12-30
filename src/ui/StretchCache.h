// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "song/Stretcher.h"
#include <juce_events/juce_events.h>

#include <deque>
#include <map>
#include <mutex>

namespace ui
{
/** Makes copies of the sounds that follow the tempo, on a thread of its own. They are thrown away when the app closes. */
class StretchCache : private juce::Thread,
                     private juce::AsyncUpdater
{
public:
    /** The copies go into a new folder in this one. What other sessions have left there is removed when it is old. */
    explicit StretchCache (const juce::File& parentFolder);
    ~StretchCache() override;

    /** A copy that is ready, or will be. If everybody lets go of it before that, it is not made after all. */
    std::shared_ptr<const stretcher::Copy> get (const juce::File& source, double speed);

    /** True while there is something to do. */
    bool isBusy();

    /** Waits until this one is ready or has failed. For an export, which cannot go on without it. */
    static void waitFor (const stretcher::Copy&);

    /** On the message thread, when one or more copies have become ready. */
    std::function<void()> onReady;

    static juce::File getDefaultFolder()        { return juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("SK_DAW"); }

private:
    struct Job
    {
        juce::String key;
        juce::File source;
        double speed = 1.0;
        std::weak_ptr<stretcher::Copy> copy;
    };

    void run() override;
    void handleAsyncUpdate() override;
    void removeUnused();

    juce::AudioFormatManager formats;
    juce::File folder;
    std::mutex mutex;                                               ///< for what is below. The audio thread never comes here.
    std::deque<Job> jobs;
    std::map<juce::String, std::weak_ptr<stretcher::Copy>> copies;
    std::deque<std::pair<std::shared_ptr<stretcher::Copy>, juce::int64>> recent;    ///< and their size. So that undo and going back to a tempo is quick.
    int lastNumber = 0;
    bool isWorking = false;
};
}
