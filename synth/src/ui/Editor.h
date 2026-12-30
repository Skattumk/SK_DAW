// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "Inside.h"
#include "PresetList.h"

namespace surr::ui
{
/** The paper tag that shows the value beside a control, and where a value can be typed. */
class ValueTag : public juce::Component
{
public:
    explicit ValueTag (Context&);
    void show (juce::Component& control, int param);
    void type (int param);
    void hide()                                         { if (! typing) setVisible (false); }
    void paint (juce::Graphics&) override;
private:
    void place (juce::Rectangle<int> beside);
    void finish (bool use);
    Context& context;
    juce::TextEditor editor;
    juce::String text;
    float size = 21;
    int param = -1;
    bool typing = false;
};

class Editor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit Editor (Processor&);
    ~Editor() override;
    void paint (juce::Graphics& g) override             { g.fillAll (juce::Colour (0xff2a1c12)); }
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    /** 0 is the front, 1 to 3 the trays under the lid. */
    void showPage (int);
    void showList();
    /** The size nearest to the wanted one that fits on a screen, in percent. */
    static int fitting (int percent, juce::Rectangle<int> screen);

private:
    Images images;                      // first, because the others use it
public:
    Context context;

private:
    void timerCallback() override;
    void sizeMenu();
    void close (juce::Component&);

    PaperLook look;
    juce::Component root;
    std::array<std::unique_ptr<Page>, 4> pages;
    PresetList list;
    SaveNote note;
    ValueTag tag;
    juce::TooltipWindow tooltips;
    juce::ComponentBoundsConstrainer limits;
    int page = 0;
    juce::uint32 lastResize = 0;
    bool opened = false;
    size_t prepared = 0;
};
}
