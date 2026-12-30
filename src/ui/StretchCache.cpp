// SPDX-License-Identifier: AGPL-3.0-only
#include "StretchCache.h"

#include <set>

namespace ui
{
using Copy = stretcher::Copy;

constexpr juce::int64 maxBytes = 1024 * 1024 * 1024;

StretchCache::StretchCache (const juce::File& parent)
    : juce::Thread ("Stretching"), folder (parent.getChildFile ("strekk-" + juce::Uuid().toDashedString()))
{
    formats.registerBasicFormats();

    // After a crash. A session that is still open has written something more recently.
    for (auto& old : parent.findChildFiles (juce::File::findDirectories, false, "strekk-*"))
        if (old.getLastModificationTime() < juce::Time::getCurrentTime() - juce::RelativeTime::days (3.0))
            old.deleteRecursively();
}

StretchCache::~StretchCache()
{
    cancelPendingUpdate();
    signalThreadShouldExit();
    notify();
    stopThread (10000);
    folder.deleteRecursively();
}

std::shared_ptr<const Copy> StretchCache::get (const juce::File& source, double speed)
{
    // The same path can have another sound later.
    const auto key = source.getFullPathName() + "|" + juce::String (source.getSize()) + "|" + juce::String (source.getLastModificationTime().toMilliseconds()) + "|" + juce::String (speed, 9);
    const std::lock_guard lock (mutex);

    if (auto copy = copies[key].lock(); copy != nullptr && copy->state != Copy::State::failed)
        return copy;

    // A file of its own every time, because the engine may still hold on to an old one.
    auto copy = std::shared_ptr<Copy> (new Copy, [] (Copy* c)
    {
        c->file.deleteFile();
        delete c;
    });
    copy->file = folder.getChildFile (juce::String (++lastNumber) + ".wav");
    copies[key] = copy;
    std::erase_if (copies, [] (auto& entry) { return entry.second.expired(); });
    jobs.push_back ({ key, source, speed, copy });
    startThread (juce::Thread::Priority::low);
    notify();
    return copy;
}

bool StretchCache::isBusy()
{
    const std::lock_guard lock (mutex);
    return isWorking || ! jobs.empty() || isUpdatePending();
}

void StretchCache::waitFor (const Copy& copy)
{
    while (copy.state == Copy::State::waiting)
        juce::Thread::sleep (5);
}

void StretchCache::run()
{
    while (! threadShouldExit())
    {
        Job job;

        {
            const std::lock_guard lock (mutex);
            isWorking = ! jobs.empty();

            if (isWorking)
            {
                job = jobs.front();
                jobs.pop_front();
            }
        }

        if (job.key.isEmpty())
        {
            wait (-1);
            continue;
        }

        juce::File target;

        if (const auto copy = job.copy.lock())
            target = copy->file;
        else
            continue;

        folder.createDirectory();
        const auto result = stretcher::render (formats, job.source, target, job.speed, [&] { return threadShouldExit() || job.copy.expired(); });

        if (const auto copy = job.copy.lock())
        {
            copy->state = result.wasOk() ? Copy::State::ready : Copy::State::failed;
            const std::lock_guard lock (mutex);
            recent.emplace_back (copy, target.getSize());
            juce::int64 total = 0;

            for (auto& [c, size] : recent)
                total += size;

            // The last one is always there, however large it is.
            for (; recent.size() > 16 || (recent.size() > 1 && total > maxBytes); recent.pop_front())
                total -= recent.front().second;

            triggerAsyncUpdate();
        }

        removeUnused();
    }
}

/** Windows does not delete a file that the engine still has open, so it is tried again later. */
void StretchCache::removeUnused()
{
    std::set<juce::String> used;

    {
        const std::lock_guard lock (mutex);

        for (auto& [key, weak] : copies)
            if (const auto copy = weak.lock())
                used.insert (copy->file.getFileName());
    }

    // Only this thread writes here, and new copies get higher numbers.
    for (auto& file : folder.findChildFiles (juce::File::findFiles, false, "*.wav"))
        if (used.count (file.getFileName()) == 0)
            file.deleteFile();
}

void StretchCache::handleAsyncUpdate()
{
    if (onReady != nullptr)
        onReady();
}
}
