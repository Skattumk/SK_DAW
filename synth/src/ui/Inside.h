// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "Front.h"

namespace surr::ui
{
/** A display with a drawing on it, that draws itself again when a setting it shows has changed. */
class Graph : public juce::Component, public juce::SettableTooltipClient
{
public:
    Graph (Context&, layout::Box);
    virtual void refresh();
protected:
    /** The settings that decide what it looks like. */
    virtual void inputs (std::vector<float>&) const = 0;
    juce::Rectangle<float> box() const                  { return getBounds().toFloat().reduced (6); }
    float value (int param) const                       { return context.synth.parameter (param).real(); }
    float at (int param) const                          { return context.synth.parameter (param).getValue(); }
    Context& context;
private:
    std::vector<float> seen, now;
};

/** One of the three trays under the lid. */
class Tray : public Page
{
public:
    Tray (Context&, int index);
    void refresh() override;
    std::function<void (int tray)> onTab;
    std::function<void()> onLid;
private:
    void addCommon (int index);
    template <size_t knobs, size_t tiles, size_t toggles>
    void addParts (const std::array<layout::Knob, knobs>&, const std::array<layout::Tile, tiles>&, const std::array<layout::Toggle, toggles>&);
    void addKlosser();
    void klossMenu (int index, juce::Component& tab);
    void addForm();
    void addWires();
    std::vector<Graph*> graphs;
    Bars* bars = nullptr;
};
}
