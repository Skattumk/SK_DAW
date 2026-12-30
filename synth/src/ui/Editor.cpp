// SPDX-License-Identifier: AGPL-3.0-only
#include "Editor.h"

namespace surr
{
juce::AudioProcessorEditor* Processor::createEditor() { return new ui::Editor (*this); }
}

namespace surr::ui
{
ValueTag::ValueTag (Context& c) : context (c)
{
    setSize (136, 44);
    editor.setFont (c.images.marker (21));
    editor.setJustification (juce::Justification::centred);
    for (int id : { juce::TextEditor::backgroundColourId, juce::TextEditor::outlineColourId, juce::TextEditor::focusedOutlineColourId, juce::TextEditor::shadowColourId })
        editor.setColour (id, juce::Colours::transparentBlack);
    editor.setColour (juce::TextEditor::textColourId, juce::Colour (0xff1b1a1c));
    editor.setColour (juce::TextEditor::highlightColourId, juce::Colour (0xffffd94a));
    editor.setColour (juce::TextEditor::highlightedTextColourId, juce::Colour (0xff1b1a1c));
    editor.setColour (juce::CaretComponent::caretColourId, juce::Colour (0xffa8391f));
    editor.setBounds (10, 7, 116, 28);
    editor.setInputRestrictions (20);
    editor.onReturnKey = [this] { finish (true); };
    editor.onFocusLost = [this] { finish (true); };
    editor.onEscapeKey = [this] { finish (false); };
    addChildComponent (editor);
    setVisible (false);
}

void ValueTag::place (juce::Rectangle<int> beside)
{
    auto at = getLocalBounds().withCentre ({ beside.getCentreX(), beside.getY() - 14 });
    if (at.getY() < 4)
        at = at.withCentre ({ beside.getCentreX(), beside.getBottom() + 14 });
    setBounds (at.constrainedWithin ({ 4, 4, int (layout::width) - 8, int (layout::height) - 8 }));
}

void ValueTag::show (juce::Component& control, int p)
{
    if (typing)
        return;
    param = p;
    setInterceptsMouseClicks (false, false);
    auto box = control.getBounds();
    if (control.getWidth() > 200)       // many controls in one: follow the mouse
        box = juce::Rectangle<int> (30, 30).withCentre (control.getPosition() + control.getMouseXYRelative());
    // On the front there is a label of the same size below the knob, so the value goes on top of that.
    const bool onLabel = control.getWidth() > 84 && control.getWidth() < 200;
    size = onLabel ? 28.0f : 21.0f;
    if (onLabel)
        setBounds (getLocalBounds().withCentre ({ box.getCentreX(), int (control.getWidth() > 100 ? layout::macroY + 81 : layout::volumeY + 78) }));
    else
        place (box);
    if (const auto now = context.textOf (p); now != text || ! isVisible())
    {
        text = now;
        repaint();
    }
    setVisible (true);
    toFront (false);
}

void ValueTag::type (int p)
{
    param = p;
    typing = true;
    setInterceptsMouseClicks (true, true);
    setVisible (true);
    toFront (false);
    editor.setText (context.textOf (p), false);
    editor.setVisible (true);
    editor.grabKeyboardFocus();
    editor.selectAll();
    repaint();
}

void ValueTag::finish (bool use)
{
    if (! std::exchange (typing, false))
        return;
    float value = 0;
    auto& target = context.synth.parameter (param);
    if (use && target.info.parse (editor.getText().toStdString(), value))
    {
        target.setReal (value);
        context.touch (param);
    }
    editor.setVisible (false);
    setVisible (false);
}

void ValueTag::paint (juce::Graphics& g)
{
    const float scale = pixelScaleOf (g);
    const auto middle = getBounds().toFloat().getCentre();
    Images::draw (g, context.images.frame (parts::tag, 0, scale), parts::tag, middle.x + parts::tag.x, middle.y + parts::tag.y, getPosition(), scale);
    if (typing)
        return;
    g.setColour (juce::Colour (0xff1b1a1c));
    g.setFont (context.images.marker (size));
    g.drawText (text, getLocalBounds().withTrimmedBottom (3), juce::Justification::centred);
}

//==============================================================================
/** The screen the mouse is on, because that is where somebody just asked for the window. */
static juce::Rectangle<int> screen()
{
    const auto& displays = juce::Desktop::getInstance().getDisplays();
    const auto* d = displays.getDisplayForPoint (juce::Desktop::getMousePosition().toFloat());
    if (d == nullptr) d = displays.getPrimaryDisplay();
    return d != nullptr ? d->userBounds.toNearestInt() : juce::Rectangle<int>();
}

Editor::Editor (Processor& p)
    : AudioProcessorEditor (p), context (p, images), look (images), list (context), note (context), tag (context), tooltips (&root, 900)
{
    setLookAndFeel (&look);
    setOpaque (true);
    addAndMakeVisible (root);
    root.setSize (int (layout::width), int (layout::height));

    context.showValue = [this] (juce::Component& c, int param) { tag.show (c, param); };
    context.hideValue = [this] { tag.hide(); };
    context.typeValue = [this] (int param) { tag.type (param); };
    context.showSizeMenu = [this] { sizeMenu(); };

    auto front = std::make_unique<Front> (context);
    front->onLid = [this] { showPage (1); };
    front->onStep = [this] (int by) { list.step (by); };
    front->onList = [this] { showList(); };
    front->onSave = [this] { note.setVisible (true); note.toFront (true); note.open(); };
    pages[0] = std::move (front);
    root.addAndMakeVisible (*pages[0]);
    for (Sheet* s : { static_cast<Sheet*> (&list), static_cast<Sheet*> (&note) })
    {
        root.addChildComponent (s);
        s->onClose = [s] { s->setVisible (false); };
    }
    root.addChildComponent (tag);

    limits.setFixedAspectRatio (double (layout::width) / layout::height);
    limits.setSizeLimits (810, 525, 2160, 1400);
    setConstrainer (&limits);
    setResizable (true, true);
    setWantsKeyboardFocus (true);
    // The song may have been saved on a larger screen. Its own size is kept until somebody chooses another.
    const int percent = fitting (p.windowPercent, screen());
    setSize (int (layout::width) * percent / 100, int (layout::height) * percent / 100);
    opened = true;
    startTimerHz (30);
}

Editor::~Editor()
{
    stopTimer();
    context.synth.endAllEdits();
    setLookAndFeel (nullptr);
}

void Editor::resized()
{
    const float s = float (getWidth()) / layout::width;
    root.setTransform (juce::AffineTransform::scale (s));
    if (opened)
        context.synth.windowPercent = juce::roundToInt (s * 100);
    images.inHurry = true;
    lastResize = juce::Time::getMillisecondCounter();
}

int Editor::fitting (int percent, juce::Rectangle<int> area)
{
    if (area.isEmpty())
        return percent;
    // Some room for the frame of the window and its title.
    const int most = std::min (100 * (area.getWidth() - 16) / int (layout::width), 100 * (area.getHeight() - 48) / int (layout::height));
    return juce::jlimit (75, 200, std::min (percent, most));
}

/** Undo here must never undo something in the song instead, so these keys stop here, also when there is nothing to undo. */
bool Editor::keyPressed (const juce::KeyPress& k)
{
    const auto mods = k.getModifiers();
    const auto key = juce::CharacterFunctions::toLowerCase (juce::juce_wchar (k.getKeyCode()));
    if (! mods.isCommandDown() || mods.isAltDown() || (key != 'z' && key != 'y'))
        return false;
    // A text field has its own undo, and a menu is about something else.
    if (dynamic_cast<juce::TextEditor*> (getCurrentlyFocusedComponent()) == nullptr && getCurrentlyModalComponent() == nullptr)
    {
        context.undo (key == 'y' || mods.isShiftDown());
        list.repaint();
    }
    return true;
}

void Editor::showPage (int index)
{
    page = juce::jlimit (0, 3, index);
    if (pages[size_t (page)] == nullptr)
    {
        auto tray = std::make_unique<Tray> (context, page - 1);
        tray->onTab = [this] (int i) { showPage (i + 1); };
        tray->onLid = [this] { showPage (0); };
        pages[size_t (page)] = std::move (tray);
        root.addChildComponent (*pages[size_t (page)], 0);
    }
    pages[size_t (page)]->refresh();
    for (size_t i = 0; i < pages.size(); ++i)
        if (pages[i] != nullptr)
            pages[i]->setVisible (int (i) == page);
    tag.hide();
}

void Editor::showList()
{
    list.open();
    list.setVisible (true);
    list.toFront (true);
}

void Editor::sizeMenu()
{
    juce::PopupMenu m;
    m.addSectionHeader (utf8 ("Størrelse på vinduet"));
    const int now = juce::roundToInt (100.0f * float (getWidth()) / layout::width);
    for (int percent : { 75, 100, 125, 150, 175, 200 })
        m.addItem (percent, juce::String (percent) + " %", percent == now || percent == fitting (percent, screen()), percent == now);
    m.showMenuAsync (juce::PopupMenu::Options().withParentComponent (&root), [safe = juce::Component::SafePointer<Editor> (this)] (int percent)
    {
        if (safe != nullptr && percent > 0)
            safe->setSize (int (layout::width) * percent / 100, int (layout::height) * percent / 100);
    });
}

void Editor::timerCallback()
{
    if (images.inHurry && juce::Time::getMillisecondCounter() - lastResize > 160)
    {
        // The size has settled: make the pictures sharp.
        images.inHurry = false;
        repaint();
    }
    pages[size_t (page)]->refresh();

    // Unpack the film strips one at a time, so that the first turn of a knob is as quick as the next one.
    if (! images.inHurry && prepared < std::size (parts::macros) && isShowing())
        images.prepare (parts::macros[prepared++], context.pixelScale);
}
}
