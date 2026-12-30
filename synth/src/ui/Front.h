// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "Widgets.h"

namespace surr::ui
{
/** A page of the window: a picture with the parts that move on top. */
class Page : public juce::Component
{
public:
    Page (Context&, const Images::Part&, std::vector<Ink>);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    /** Looks for changes. Called about thirty times a second. */
    virtual void refresh();

protected:
    template <typename Type, typename... Args> Type& add (Args&&... args)
    {
        auto made = std::make_unique<Type> (std::forward<Args> (args)...);
        auto& ref = *made;
        addAndMakeVisible (ref);
        if constexpr (std::is_base_of_v<Control, Type>) controls.push_back (&ref);
        if constexpr (std::is_same_v<PictureButton, Type>) buttons.push_back (&ref);
        if constexpr (std::is_same_v<UndoButton, Type>) undoButtons.push_back (&ref);
        owned.push_back (std::move (made));
        return ref;
    }

    Context& context;

private:
    const Images::Part& picture;
    std::vector<Ink> ink;
    std::vector<std::unique_ptr<juce::Component>> owned;
    std::vector<Control*> controls;
    std::vector<PictureButton*> buttons;
    std::vector<UndoButton*> undoButtons;
};

/** The large display: which sound it is, or what is being changed, and what it sounds like. */
class FrontDisplay : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit FrontDisplay (Context&);
    std::function<void()> onClick;
    void refresh();
    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent& e) override   { if (contains (e.getPosition()) && onClick != nullptr) onClick(); }
private:
    Context& context;
    juce::String shown;
    bool wasLoud = false;
};

/** Two octaves of keys that play, and show what is played. */
class Keyboard : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit Keyboard (Context&);
    ~Keyboard() override;
    void refresh();
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    /** Moves the keys to where this preset sounds best. */
    void setLowest (int note)                           { lowest = juce::jlimit (0, 96, note); }
private:
    static constexpr int numKeys = 25;
    juce::Rectangle<float> boundsOf (int key) const;    // in the window
    int keyAt (juce::Point<float>, float* velocity = nullptr) const;
    void play (int key, float velocity);
    Context& context;
    int lowest = 48, playing = -1, playingNote = -1;
    juce::uint32 down = 0;
    float wheelLeft = 0;
};

class Front : public Page
{
public:
    explicit Front (Context&);
    void refresh() override;
    std::function<void()> onList, onSave, onLid;
    std::function<void (int step)> onStep;
    Keyboard& keyboard;
private:
    FrontDisplay& display;
    juce::Component& lamp;
    std::string category;
};
}
