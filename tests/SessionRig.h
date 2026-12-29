// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "TestUtils.h"
#include "ui/Session.h"

namespace test
{
    /** A folder that is gone afterwards. */
    struct TemporaryFolder
    {
        TemporaryFolder()       { folder.createDirectory(); }
        ~TemporaryFolder()      { folder.deleteRecursively(); }

        juce::File getChildFile (const juce::String& name) const    { return folder.getChildFile (name); }

        const juce::File folder { juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("skdaw-test", {}) };
    };

    /** A session with the demo song, and what it needs around it. Its settings are gone afterwards. */
    struct SessionRig
    {
        explicit SessionRig (te::Engine& engine) : library (engine, settings), session (engine, library) {}

        static juce::PropertiesFile::Options getOptions()
        {
            juce::PropertiesFile::Options o;
            o.millisecondsBeforeSaving = -1;
            return o;
        }

        TemporaryFolder data;
        juce::PropertiesFile settings { data.getChildFile ("test.settings"), getOptions() };
        ui::PluginLibrary library;
        ui::Session session;
    };

    struct ScanningBehaviour : Behaviour
    {
        bool canScanPluginsOutOfProcess() override                                  { return true; }
        std::optional<std::chrono::milliseconds> getPluginScanTimeout() override    { return std::chrono::seconds (30); }
    };

    /** The search for plugins starts the test program again, with a special argument. True when this was that. */
    inline bool isPluginSearch (const juce::StringArray& arguments)
    {
        if (! te::PluginManager::startChildProcessPluginScan (arguments.joinIntoString (" ")))
            return false;

        juce::MessageManager::getInstance()->runDispatchLoop();
        return true;
    }

    inline void pump (int ms = 40)       { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }

    template <typename Done>
    bool waitFor (Done&& done, int ms)
    {
        for (const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) ms; juce::Time::getMillisecondCounter() < end; pump (10))
            if (done())
                return true;

        return done();
    }
}
