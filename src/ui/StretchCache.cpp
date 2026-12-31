// SPDX-License-Identifier: AGPL-3.0-only
#include "StretchCache.h"

#include <set>

namespace ui
{
using Copy = stretcher::Copy;

constexpr juce::int64 maxBytes = 1024 * 1024 * 1024;

StretchCache::StretchCache (const juce::File& parent)
    : folder (parent.getChildFile ("strekk-" + juce::Uuid().toDashedString())),
      pool (juce::ThreadPoolOptions().withThreadName ("Stretching").withNumberOfThreads (juce::jlimit (1, 8, juce::SystemStats::getNumCpus() / 2))
                .withDesiredThreadPriority (juce::Thread::Priority::low))
{
    formats.registerBasicFormats();

    // After a crash. A session that is still open has written something more recently.
    for (auto& old : parent.findChildFiles (juce::File::findDirectories, false, "strekk-*"))
        if (old.getLastModificationTime() < juce::Time::getCurrentTime() - juce::RelativeTime::days (3.0))
            old.deleteRecursively();
}

StretchCache::~StretchCache()
{
    isClosing = true;
    pool.removeAllJobs (true, 10000);
    cancelPendingUpdate();
    recent.clear();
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
    pool.addJob ([this, source, speed, weak = std::weak_ptr (copy)] { make (source, speed, weak); });
    return copy;
}

void StretchCache::make (const juce::File& source, double speed, const std::weak_ptr<Copy>& weak)
{
    juce::File target;

    if (const auto copy = weak.lock())
        target = copy->file;
    else
        return;

    folder.createDirectory();
    const auto result = stretcher::render (formats, source, target, speed, [&] { return isClosing || weak.expired(); });

    if (const auto copy = weak.lock(); copy != nullptr && ! isClosing)
    {
        copy->state = result.wasOk() ? Copy::State::ready : Copy::State::failed;
        const std::lock_guard lock (mutex);

        if (result.wasOk())
        {
            recent.emplace_back (copy, target.getSize());
            juce::int64 total = 0;

            for (auto& [c, size] : recent)
                total += size;

            // The last one is always there, however large it is.
            for (; recent.size() > 16 || (recent.size() > 1 && total > maxBytes); recent.pop_front())
                total -= recent.front().second;
        }

        triggerAsyncUpdate();
    }

    removeUnused();
}

/** Windows does not delete a file that the engine still has open, so it is tried again later. */
void StretchCache::removeUnused()
{
    const auto files = folder.findChildFiles (juce::File::findFiles, false);
    std::set<juce::String> used;

    {
        const std::lock_guard lock (mutex);

        for (auto& [key, weak] : copies)
            if (const auto copy = weak.lock())
                used.insert (copy->file.getFileNameWithoutExtension());
    }

    // "12.wav", and "12_temp1a2b3c4d.wav" while it is written
    for (auto& file : files)
        if (used.count (file.getFileName().initialSectionContainingOnly ("0123456789")) == 0)
            file.deleteFile();
}

void StretchCache::handleAsyncUpdate()
{
    if (onDone != nullptr)
        onDone();
}
}
