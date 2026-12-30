// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "Widgets.h"

namespace surr::ui
{
/** A sheet of paper on top of everything. Click beside it or press Esc to put it away. */
class Sheet : public juce::Component
{
public:
    Sheet (Context&, const Images::Part&, juce::Rectangle<float> paper);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress&) override;
    std::function<void()> onClose;
protected:
    void write (juce::Graphics&, const juce::String&, float x, float baseline, float size, juce::Colour, float room = 1000) const;
    Context& context;
    juce::Rectangle<float> paper;
    juce::Point<float> mouse { -1, -1 };
private:
    const Images::Part& picture;
};

/** Every sound, in handwriting: the factory presets and the user's own. */
class PresetList : public Sheet, private juce::TextEditor::Listener
{
public:
    explicit PresetList (Context&);
    void open();
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override   { mouse = { -1, -1 }; repaint(); }
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool keyPressed (const juce::KeyPress&) override;
    /** Loads the next or previous sound in the whole list. */
    void step (int by);

private:
    struct Item { juce::String name, category, about, id; int factory = -1; juce::File file; };
    void readFolder();
    /** Opens a sound, and tells if it did not work. */
    void load (const Item&);
    void filter();
    void load (int shownIndex);
    bool isLoaded (const Item&) const;
    int rowAt (juce::Point<float>) const;
    void textEditorTextChanged (juce::TextEditor&) override { scroll = 0; filter(); }
    void textEditorEscapeKeyPressed (juce::TextEditor&) override { if (onClose) onClose(); }
    void textEditorReturnKeyPressed (juce::TextEditor&) override { if (! shown.empty()) load (0); }

    static constexpr int rows = 18;
    static constexpr float firstRule = 144, rule = 28, listLeft = 290;
    std::vector<Item> items;
    std::vector<int> shown;
    juce::StringArray categories;
    int category = 0, scroll = 0, savedSeen = 0;
    float wheelLeft = 0;
    juce::TextEditor search;
};

/** A yellow note that asks for a name. */
class SaveNote : public Sheet, private juce::TextEditor::Listener
{
public:
    explicit SaveNote (Context&);
    void open();
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent& e) override { mouse = e.position; repaint(); }
private:
    void save();
    void textEditorReturnKeyPressed (juce::TextEditor&) override { save(); }
    void textEditorEscapeKeyPressed (juce::TextEditor&) override { if (onClose) onClose(); }
    void textEditorTextChanged (juce::TextEditor&) override { sure = false; problem.clear(); repaint(); }
    juce::TextEditor name;
    juce::StringArray categories;
    int category = 0;
    bool sure = false;
    juce::String problem;
};
}
