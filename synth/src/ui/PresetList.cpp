// SPDX-License-Identifier: AGPL-3.0-only
#include "PresetList.h"

namespace surr::ui
{
namespace
{
const juce::Colour marker { 0xff1b1a1c }, pen { 0xff2c4270 }, red { 0xffa8391f }, highlight { 0xffffd94a };

juce::StringArray factoryCategories()
{
    juce::StringArray s;
    for (const auto& p : Processor::factory())
        s.addIfNotAlreadyThere (utf8 (p.category));
    return s;
}

void dress (juce::TextEditor& t, Images& images, float size)
{
    t.setFont (images.marker (size));
    t.setColour (juce::TextEditor::backgroundColourId, juce::Colours::transparentBlack);
    t.setColour (juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
    t.setColour (juce::TextEditor::focusedOutlineColourId, juce::Colours::transparentBlack);
    t.setColour (juce::TextEditor::shadowColourId, juce::Colours::transparentBlack);
    t.setColour (juce::TextEditor::textColourId, marker);
    t.setColour (juce::TextEditor::highlightColourId, highlight);
    t.setColour (juce::TextEditor::highlightedTextColourId, marker);
    t.setColour (juce::CaretComponent::caretColourId, red);
    t.setIndents (2, 2);
}

const juce::Rectangle<float> listPaper { 100, 42, 880, 616 }, notePaper { 350, 225, 380, 250 };
const juce::Rectangle<float> yes { 372, 418, 110, 36 }, no { 500, 418, 110, 36 }, kind { 372, 352, 330, 32 };
}

Sheet::Sheet (Context& c, const Images::Part& p, juce::Rectangle<float> r) : context (c), paper (r), picture (p)
{
    setSize (int (layout::width), int (layout::height));
    setWantsKeyboardFocus (true);
}

void Sheet::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colours::black.withAlpha (0.30f));
    const float scale = pixelScaleOf (g);
    Images::draw (g, context.images.frame (picture, 0, scale), picture, picture.x, picture.y, {}, scale);
}

void Sheet::write (juce::Graphics& g, const juce::String& s, float x, float baseline, float size, juce::Colour c, float room) const
{
    g.setColour (c);
    const auto font = context.images.marker (size);
    g.setFont (font);
    g.drawText (s, juce::Rectangle<float> (x, baseline - font.getAscent(), room, font.getHeight()), juce::Justification::topLeft, true);
}

void Sheet::mouseDown (const juce::MouseEvent& e)
{
    if (! paper.contains (e.position) && onClose != nullptr)
        onClose();
}

bool Sheet::keyPressed (const juce::KeyPress& k)
{
    if (k != juce::KeyPress::escapeKey || onClose == nullptr)
        return false;
    onClose();
    return true;
}

//==============================================================================
PresetList::PresetList (Context& c) : Sheet (c, parts::paper, listPaper)
{
    categories.add ("Alle");
    categories.addArray (factoryCategories());
    categories.add ("Mine egne");
    dress (search, c.images, 22);
    search.setBounds (742, 76, 210, 32);
    search.setTextToShowWhenEmpty (utf8 ("Let etter…"), pen.withAlpha (0.6f));
    search.addListener (this);
    addAndMakeVisible (search);
    setTitle ("Lydlista");
    readFolder();
    filter();
}

void PresetList::readFolder()
{
    savedSeen = Processor::numSaved();
    items.clear();
    const auto& bank = Processor::factory();
    for (size_t i = 0; i < bank.size(); ++i)
        items.push_back ({ utf8 (bank[i].name), utf8 (bank[i].category), utf8 (bank[i].about), utf8 (bank[i].id), int (i), {} });
    auto files = Processor::userFolder().findChildFiles (juce::File::findFiles, false, "*.surr", juce::File::FollowSymlinks::no);
    files.sort();
    for (int i = 0; i < std::min (files.size(), 2000); ++i)
    {
        // Only the name is needed here, so a broken file shows up as one that cannot be opened.
        Preset p;
        juce::MemoryBlock data;
        if (files[i].getSize() <= juce::int64 (maxPresetSize) && files[i].loadFileAsData (data)
            && fromText ({ static_cast<const char*> (data.getData()), data.getSize() }, p))
            items.push_back ({ p.name.empty() ? files[i].getFileNameWithoutExtension() : utf8 (p.name), categories[categories.size() - 1], utf8 (p.category), {}, -1, files[i] });
    }
}

void PresetList::filter()
{
    shown.clear();
    const auto text = search.getText().trim();
    for (size_t i = 0; i < items.size(); ++i)
        if ((text.isNotEmpty() || category == 0 || items[i].category == categories[category])
            && (text.isEmpty() || (items[i].name + " " + items[i].category + " " + items[i].about).containsIgnoreCase (text)))
            shown.push_back (int (i));
    scroll = juce::jlimit (0, std::max (0, int (shown.size()) - rows), scroll);
    repaint();
}

void PresetList::open()
{
    readFolder();
    search.clear();
    filter();
    // Show where we are.
    for (size_t i = 0; i < shown.size(); ++i)
        if (isLoaded (items[size_t (shown[i])]))
            scroll = juce::jlimit (0, std::max (0, int (shown.size()) - rows), int (i) < scroll || int (i) >= scroll + rows ? int (i) - rows / 2 : scroll);
}

bool PresetList::isLoaded (const Item& item) const
{
    const auto p = context.synth.current();
    return item.factory >= 0 ? item.id == utf8 (p.id) : p.id.empty() && item.name == utf8 (p.name);
}

void PresetList::load (const Item& item)
{
    if (item.factory >= 0) context.synth.load (Processor::factory()[size_t (item.factory)]);
    else if (! context.synth.loadFile (item.file)) context.say (utf8 ("Fikk ikke åpnet den lyden"));
}

void PresetList::load (int index)
{
    if (index < 0 || index >= int (shown.size()))
        return;
    const auto& item = items[size_t (shown[size_t (index)])];
    load (item);
    if (index < scroll) scroll = index;
    if (index >= scroll + rows) scroll = index - rows + 1;
    repaint();
}

void PresetList::step (int by)
{
    // Goes through everything, whatever the list happens to show. Also what was saved a moment ago.
    if (savedSeen != Processor::numSaved())
    {
        readFolder();
        filter();
    }
    int now = -1;
    for (size_t i = 0; i < items.size(); ++i)
        if (isLoaded (items[i]))
            now = int (i);
    const int n = int (items.size());
    context.until = 0;
    load (items[size_t (now < 0 ? 0 : (now + by + n) % n)]);
}

int PresetList::rowAt (juce::Point<float> p) const
{
    const int row = int (std::floor ((p.y - (firstRule - rule + 5)) / rule));
    return row >= 0 && row < rows ? row : -1;
}

void PresetList::paint (juce::Graphics& g)
{
    Sheet::paint (g);
    write (g, "Lydlista", 292, 104, 40, marker);
    g.setColour (pen.withAlpha (0.5f));
    g.fillRect (742.0f, 106.0f, 210.0f, 1.2f);
    const int over = rowAt (mouse);
    const bool searching = search.getText().trim().isNotEmpty();
    for (int i = 0; i < categories.size(); ++i)
    {
        const float y = firstRule + float (i) * rule;
        if (i == category && ! searching)
        {
            g.setColour (highlight.withAlpha (0.65f));
            g.fillRoundedRectangle (118, y - 20, 146, 25, 3);
        }
        write (g, categories[i], 126, y, 24, i == over && mouse.x < 272 ? red : marker);
    }
    const auto link = [&] (int row, const juce::String& s) { write (g, s, 126, firstRule + float (row) * rule, 20, row == over && mouse.x < 272 ? red : pen); };
    link (rows - 2, "Vis mappa mi");
    link (rows - 1, "Lukk");

    for (int row = 0; row < rows && row + scroll < int (shown.size()); ++row)
    {
        const auto& item = items[size_t (shown[size_t (row + scroll)])];
        const float y = firstRule + float (row) * rule;
        const bool here = row == over && mouse.x > 280 && mouse.x < paper.getRight();
        if (isLoaded (item))
        {
            g.setColour (highlight.withAlpha (0.65f));
            g.fillRoundedRectangle (listLeft - 8, y - 20, 266, 25, 3);
        }
        write (g, item.name, listLeft, y, 24, here ? red : marker, 256);
        write (g, item.about, listLeft + 268, y, 19, pen, 392);
    }
    if (shown.empty())
        write (g, searching ? utf8 ("Fant ingenting. Prøv et kortere ord") : utf8 ("Her havner lydene du lagrer selv"), listLeft, firstRule, 24, pen);
    if (int (shown.size()) > rows)
    {
        const float h = rows * rule, size = h * float (rows) / float (shown.size());
        g.setColour (pen.withAlpha (0.35f));
        g.fillRoundedRectangle (962, firstRule - 20 + (h - size) * float (scroll) / float (int (shown.size()) - rows), 5, size, 2.5f);
    }
}

void PresetList::mouseMove (const juce::MouseEvent& e)
{
    const bool changes = rowAt (mouse) != rowAt (e.position) || (mouse.x < 276) != (e.position.x < 276);
    mouse = e.position;
    if (changes)
        repaint();
}

void PresetList::mouseDown (const juce::MouseEvent& e)
{
    if (! paper.contains (e.position))
        return Sheet::mouseDown (e);
    grabKeyboardFocus();
    const int row = rowAt (e.position);
    if (row < 0)
        return;
    if (e.position.x < 272)
    {
        if (row < categories.size())
        {
            category = row;
            scroll = 0;
            search.clear();
            filter();
        }
        else if (row == rows - 1 && onClose != nullptr)
            onClose();
        else if (row == rows - 2)
        {
            Processor::userFolder().createDirectory();
            Processor::userFolder().revealToUser();
        }
        return;
    }
    const int index = row + scroll;
    if (index >= int (shown.size()))
        return;
    if (const auto item = items[size_t (shown[size_t (index)])]; e.mods.isPopupMenu() && item.factory < 0)
    {
        juce::PopupMenu m;
        m.addSectionHeader (item.name);
        m.addItem (1, "Flytt til papirkurven");
        m.showMenuAsync (juce::PopupMenu::Options().withParentComponent (this), [safe = juce::Component::SafePointer<PresetList> (this), file = item.file] (int choice)
        {
            if (safe == nullptr || choice != 1) return;
            file.moveToTrash();
            safe->readFolder();
            safe->filter();
        });
        return;
    }
    if (! e.mods.isPopupMenu())
        load (index);
}

void PresetList::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (paper.contains (e.position) && e.position.x > 276 && rowAt (e.position) >= 0 && onClose != nullptr)
        onClose();
}

void PresetList::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w)
{
    wheelLeft += w.deltaY * (w.isReversed ? -12.0f : 12.0f);
    const int lines = int (wheelLeft);
    if (lines == 0)
        return;
    wheelLeft -= float (lines);
    scroll = juce::jlimit (0, std::max (0, int (shown.size()) - rows), scroll - lines);
    repaint();
}

bool PresetList::keyPressed (const juce::KeyPress& k)
{
    const bool up = k == juce::KeyPress::upKey, down = k == juce::KeyPress::downKey;
    if (up || down)
    {
        int now = -1;
        for (size_t i = 0; i < shown.size(); ++i)
            if (isLoaded (items[size_t (shown[i])]))
                now = int (i);
        load (juce::jlimit (0, std::max (0, int (shown.size()) - 1), now + (up ? -1 : 1)));
        return true;
    }
    if (k == juce::KeyPress::returnKey && onClose != nullptr)
    {
        onClose();
        return true;
    }
    return Sheet::keyPressed (k);
}

//==============================================================================
SaveNote::SaveNote (Context& c) : Sheet (c, parts::note, notePaper), categories (factoryCategories())
{
    categories.removeString ("Start");      // the empty sound is alone there
    dress (name, c.images, 27);
    name.setBounds (372, 292, 330, 38);
    name.setInputRestrictions (40);
    name.addListener (this);
    addAndMakeVisible (name);
    setTitle ("Lagre lyd");
}

void SaveNote::open()
{
    const auto p = context.synth.current();
    name.setText (utf8 (p.name) + (p.id.empty() ? "" : " 2"), false);
    category = std::max (0, categories.indexOf (utf8 (p.category)));
    sure = false;
    problem.clear();
    name.grabKeyboardFocus();
    name.selectAll();
}

void SaveNote::paint (juce::Graphics& g)
{
    Sheet::paint (g);
    write (g, "Hva skal lyden hete?", 372, 276, 28, marker);
    g.setColour (marker.withAlpha (0.5f));
    g.fillRect (372.0f, 330.0f, 330.0f, 1.4f);
    write (g, "Kategori:  " + categories[category] + "  >", kind.getX(), 374, 23, kind.contains (mouse) ? red : pen);
    if (problem.isNotEmpty())
        write (g, problem, 372, 404, 19, red, 340);
    for (const auto& [box, text] : { std::pair { yes, sure ? "Bytt ut" : "Lagre" }, std::pair { no, "Avbryt" } })
    {
        g.setColour (box.contains (mouse) ? highlight : juce::Colour (0xfffbf3d6));
        g.fillRoundedRectangle (box, 5);
        g.setColour (marker);
        g.drawRoundedRectangle (box, 5, 1.6f);
        g.setFont (context.images.marker (23));
        g.drawText (text, box, juce::Justification::centred);
    }
}

void SaveNote::mouseDown (const juce::MouseEvent& e)
{
    if (yes.contains (e.position)) return save();
    if (no.contains (e.position)) { if (onClose) onClose(); return; }
    if (kind.contains (e.position)) { category = (category + 1) % categories.size(); repaint(); return; }
    Sheet::mouseDown (e);
}

void SaveNote::save()
{
    const auto text = name.getText().trim();
    if (! sure && Processor::userFolder().getChildFile (juce::File::createLegalFileName (text).trim() + ".surr").existsAsFile())
    {
        sure = true;
        problem = utf8 ("Den finnes. Vil du bytte den ut?");
        repaint();
        return;
    }
    if (const auto r = context.synth.saveUser (text, categories[category]); r.failed())
    {
        problem = r.getErrorMessage();
        repaint();
        return;
    }
    context.say (utf8 ("Lagret. Du finner den under Mine egne i lydlista"));
    if (onClose) onClose();
}
}
