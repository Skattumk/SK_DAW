// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include <tracktion_engine/tracktion_engine.h>

namespace te = tracktion::engine;

/** What our own small plugins in the engine have in common: they make no sound and have no settings. */
struct SilentPlugin : te::Plugin
{
    using te::Plugin::Plugin;

    juce::String getSelectableDescription() override            { return getName(); }
    void initialise (const te::PluginInitialisationInfo&) override {}
    void deinitialise() override                                {}
    int getNumOutputChannelsGivenInputs (int n) override        { return n; }
    BusLayout getBusses() const override                        { return BusLayout::singleStereoInOut(); }

    /** Makes one. The engine learns about the type the first time. */
    template <typename PluginType>
    static PluginType* create (te::Edit& edit, te::Plugin::Ptr& owner)
    {
        owner = edit.getPluginCache().createNewPlugin (PluginType::xmlTypeName, {});

        if (owner == nullptr)
        {
            edit.engine.getPluginManager().createBuiltInType<PluginType>();
            owner = edit.getPluginCache().createNewPlugin (PluginType::xmlTypeName, {});
        }

        return dynamic_cast<PluginType*> (owner.get());
    }
};
