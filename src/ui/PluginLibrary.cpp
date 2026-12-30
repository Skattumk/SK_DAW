// SPDX-License-Identifier: AGPL-3.0-only
#include "BuiltIn.h"
#include "PluginLibrary.h"

namespace ui
{
namespace
{
    constexpr auto foldersKey = "pluginFolders";
}

PluginLibrary::PluginLibrary (te::Engine& e, juce::PropertiesFile& f)
    : Thread ("Plugin search"), engine (e), settings (f)
{
    builtin::install (engine);
    engine.getPluginManager().setUsesSeparateProcessForScanning (true);
    engine.getPluginManager().knownPluginList.addChangeListener (this);
}

PluginLibrary::~PluginLibrary()
{
    stopSearch();
    cancelPendingUpdate();
    engine.getPluginManager().knownPluginList.removeChangeListener (this);
}

std::vector<juce::PluginDescription> PluginLibrary::get (bool instruments) const
{
    std::vector<juce::PluginDescription> result;

    for (auto& d : engine.getPluginManager().knownPluginList.getTypes())
        if (d.pluginFormatName == "VST3" && d.isInstrument == instruments)
            result.push_back (d);

    std::sort (result.begin(), result.end(), [] (auto& a, auto& b) { return a.name.compareNatural (b.name) < 0; });
    return result;
}

song::Plugin PluginLibrary::describe (const juce::PluginDescription& d)
{
    song::Plugin p;
    p.type = "vst3";
    p.name = d.name.substring (0, 90).toStdString();
    p.maker = d.manufacturerName.substring (0, 90).toStdString();
    p.uid = juce::String::toHexString (d.uniqueId).toStdString();
    return p;
}

std::optional<juce::PluginDescription> PluginLibrary::find (const song::Plugin& p) const
{
    if (p.type == "surr")
        return builtin::describeSurr();

    std::optional<juce::PluginDescription> sameId;

    for (auto& d : engine.getPluginManager().knownPluginList.getTypes())
    {
        if (d.pluginFormatName != "VST3" || juce::String::toHexString (d.uniqueId).toStdString() != p.uid)
            continue;

        if (d.name.substring (0, 90).toStdString() == p.name)
            return d;

        sameId = d;
    }

    return sameId;
}

//==============================================================================
juce::StringArray PluginLibrary::getFolders() const
{
    auto folders = juce::StringArray::fromLines (settings.getValue (foldersKey));
    folders.removeEmptyStrings();
    return folders;
}

void PluginLibrary::setFolders (const juce::StringArray& folders)
{
    settings.setValue (foldersKey, folders.joinIntoString ("\n"));
}

juce::AudioPluginFormat* PluginLibrary::getFormat() const
{
    for (auto* format : engine.getPluginManager().pluginFormatManager.getFormats())
        if (format->getName() == "VST3")
            return format;

    return nullptr;
}

void PluginLibrary::startSearch()
{
    if (isThreadRunning())
        return;

    {
        const juce::ScopedLock sl (lock);
        progress = {};
    }

    cancelPendingUpdate();          // from a search that was stopped
    searchFolders = getFolders();
    startThread();
}

void PluginLibrary::stopSearch()
{
    if (! isThreadRunning())
        return;

    // The engine waits for its other process, and does not look at this thread. It has to be told as well.
    signalThreadShouldExit();
    engine.getPluginManager().abortCurrentPluginScan();
    stopThread (20000);
    engine.getPluginManager().knownPluginList.scanFinished();       // or the next search would stop at once
}

PluginLibrary::Progress PluginLibrary::getProgress() const
{
    const juce::ScopedLock sl (lock);
    auto p = progress;
    p.found = engine.getPluginManager().knownPluginList.getNumTypes();
    return p;
}

void PluginLibrary::run()
{
    auto* format = getFormat();

    if (format == nullptr)
        return triggerAsyncUpdate();

    auto path = format->getDefaultLocationsToSearch();

    for (auto& folder : searchFolders)
        if (juce::File::isAbsolutePath (folder))
            path.addIfNotAlreadyThere (juce::File (folder));

    auto& list = engine.getPluginManager().knownPluginList;

    // Plugins that have been removed since last time.
    for (auto& d : list.getTypes())
        if (d.pluginFormatName == "VST3" && ! format->doesPluginStillExist (d))
            list.removeType (d);

    // A file that failed before gets another chance, because the user asked for a search.
    list.clearBlacklistedFiles();
    const auto files = format->searchPathsForPlugins (path, true, false);

    for (int i = 0; i < files.size() && ! threadShouldExit(); ++i)
    {
        {
            const juce::ScopedLock sl (lock);
            progress.done = (float) i / (float) files.size();
            progress.file = juce::File::createFileWithoutCheckingPath (files[i]).getFileNameWithoutExtension();
        }

        juce::OwnedArray<juce::PluginDescription> found;

        // False means that nothing new was looked at, because the file has not changed.
        list.scanAndAddFile (files[i], true, found, *format);

        if (! threadShouldExit() && list.getTypeForFile (files[i]) == nullptr)
        {
            const juce::ScopedLock sl (lock);
            progress.failed.add (progress.file);
        }
    }

    list.scanFinished();

    {
        const juce::ScopedLock sl (lock);
        progress.done = 1.0f;
        progress.file.clear();
    }

    triggerAsyncUpdate();
}

void PluginLibrary::handleAsyncUpdate()
{
    waitForThreadToExit (1000);
    sendChangeMessage();

    if (onSearchDone != nullptr)
        onSearchDone();
}
}
