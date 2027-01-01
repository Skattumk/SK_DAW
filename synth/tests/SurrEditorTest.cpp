// SPDX-License-Identifier: AGPL-3.0-only
/*  The window, and the VST3. Needs a screen, also a simulated one. `SurrEditorTest shots <folder> [percent]`
    saves pictures of every page instead. Give it a name to run one part, for example `SurrEditorTest random`. */
#include "ui/Editor.h"

#include <juce_audio_utils/juce_audio_utils.h>

#include <iostream>
#include <set>
#include <thread>

using namespace surr;
using ui::Editor;

namespace
{
int failures = 0;

void check (bool ok, const juce::String& what)
{
    if (! ok)
    {
        ++failures;
        std::cout << "  FAILED: " << what << "\n";
    }
}

void pump (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }

struct Window
{
    explicit Window (int percent = 100)
    {
        synth->prepareToPlay (48000, 512);
        open();
        resize (percent);       // whatever fits on the screen of the machine that runs this
    }
    ~Window() { editor.reset(); }
    void open()
    {
        editor.reset (dynamic_cast<Editor*> (synth->createEditor()));
        editor->addToDesktop (0);
        editor->setVisible (true);
    }
    void resize (int percent) { editor->setSize (int (ui::layout::width) * percent / 100, int (ui::layout::height) * percent / 100); }
    /** True if the window used the key itself, so that the host does not get it. */
    bool key (int code, int mods = 0, juce::juce_wchar letter = 0) { return editor->getPeer()->handleKeyPress (juce::KeyPress (code, juce::ModifierKeys (mods), letter)); }
    bool undo() { return key ('Z', juce::ModifierKeys::ctrlModifier); }
    void rightClick (juce::Point<float> p) { mouse (p, {}); mouse (p, juce::ModifierKeys::rightButtonModifier); mouse (p, {}); time += 1000; pump (60); }
    /** Right-clicks and takes an item in the menu with the keys. */
    void choose (juce::Point<float> p, int item)
    {
        const auto now = [&] { return synth->nextUndo() + editor->context.message; };
        const auto before = now();
        const auto isOpen = [] { return juce::Component::getCurrentlyModalComponent() != nullptr; };
        rightClick (p);
        for (int i = 0; i < 100 && ! isOpen(); ++i) pump (20);
        pump (100);
        while (--item >= 0) key (juce::KeyPress::downKey);
        key (juce::KeyPress::returnKey);
        for (int i = 0; i < 200 && now() == before; ++i) pump (20);     // the answer comes some time after the menu is gone
    }
    void play (int blocks, juce::MidiBuffer midi = {})
    {
        juce::AudioBuffer<float> b (2, 512);
        for (int i = 0; i < blocks; ++i) { synth->processBlock (b, midi); midi.clear(); }
    }
    /** As the window system would send it. Positions are in the window at 100 %. */
    void mouse (juce::Point<float> p, juce::ModifierKeys mods)
    {
        juce::ModifierKeys::currentModifiers = mods;
        time += 15;
        if (auto* peer = editor->getPeer())
            peer->handleMouseEvent (juce::MouseInputSource::InputSourceType::mouse, p * (float (editor->getWidth()) / ui::layout::width), mods,
                                    juce::MouseInputSource::defaultPressure, juce::MouseInputSource::defaultOrientation, time);
    }
    void wheel (juce::Point<float> p, float amount)
    {
        juce::MouseWheelDetails w { 0, amount, false, false, false };
        time += 15;
        if (auto* peer = editor->getPeer())
            peer->handleMouseWheel (juce::MouseInputSource::InputSourceType::mouse, p * (float (editor->getWidth()) / ui::layout::width), time, w);
    }
    void click (juce::Point<float> p) { mouse (p, {}); mouse (p, juce::ModifierKeys::leftButtonModifier); mouse (p, {}); time += 1000; }
    void drag (juce::Point<float> from, juce::Point<float> to, bool letGo = true)
    {
        mouse (from, {});
        mouse (from, juce::ModifierKeys::leftButtonModifier);
        for (int i = 1; i <= 5; ++i) mouse (from + (to - from) * (float (i) / 5), juce::ModifierKeys::leftButtonModifier);
        if (letGo) { mouse (to, {}); time += 1000; }
    }
    juce::Image picture() { return editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f); }

    std::unique_ptr<Processor> synth = std::make_unique<Processor>();
    std::unique_ptr<Editor> editor;
    juce::int64 time = juce::Time::currentTimeMillis();
};

void forAll (juce::Component& c, const std::function<void (juce::Component&)>& f)
{
    f (c);
    for (auto* child : c.getChildren()) forAll (*child, f);
}

bool visible (juce::Component& c, juce::Component& top)
{
    for (auto* p = &c; p != nullptr && p != &top; p = p->getParentComponent())
        if (! p->isVisible()) return false;
    return true;
}

template <typename Type> std::vector<Type*> findAll (Editor& e)
{
    std::vector<Type*> v;
    forAll (e, [&] (juce::Component& c) { if (auto* t = dynamic_cast<Type*> (&c); t != nullptr && visible (c, e)) v.push_back (t); });
    return v;
}

//==============================================================================
void testControls()
{
    Window w;
    w.synth->load (Processor::factory()[8]);
    std::set<int> reached;
    for (int page = 0; page < 4; ++page)
        for (int kloss = 0; kloss < (page == 1 ? numOps : 1); ++kloss)
            for (bool ringing : { false, true })
            {
                w.editor->showPage (page);
                w.editor->context.kloss = kloss;
                w.editor->context.ringing = ringing;
                for (auto* c : findAll<ui::Control> (*w.editor))
                {
                    if (! reached.insert (c->param()).second) continue;
                    auto& p = w.synth->parameter (c->param());
                    const juce::String who = p.info.id;
                    check (c->getTooltip().length() > 5 && c->getTitle().isNotEmpty(), who + " has a hint and a name");
                    const auto box = c->getBounds().toFloat();
                    auto at = box.getCentre();
                    if (dynamic_cast<ui::Knob*> (c) != nullptr) at.y -= 1;
                    // The wheel changes it, and the display tells about it.
                    p.setValue (p.info.toPosition (p.info.discrete() ? p.info.min : p.info.fromPosition (0.4f)));
                    float before = p.getValue();
                    w.wheel (at, p.info.unit == Unit::choice ? -0.25f : 0.25f);
                    check (p.getValue() != before, who + ": the mouse wheel changes it");
                    check (w.editor->context.telling() && w.editor->context.touched == c->param(), who + ": the display shows it");
                    if (dynamic_cast<ui::Knob*> (c) != nullptr)
                    {
                        before = p.getValue();
                        w.drag (at, at.translated (0, before > 0.6f ? 60.0f : -60.0f));
                        check (p.getValue() != before, who + ": dragging changes it");
                        w.time += 2000;
                        w.click (at); w.time -= 950; w.click (at);
                        check (std::abs (p.getValue() - p.getDefaultValue()) < 1.0e-5f, who + ": a double click resets it");
                    }
                }
                for (auto* b : findAll<ui::Bars> (*w.editor))
                {
                    const auto box = b->getBounds().toFloat();
                    w.drag ({ box.getX() + 17, box.getY() + 30 }, { box.getRight() - 17, box.getBottom() - 30 });
                    for (int i = 0; i < numBars; ++i)
                    {
                        reached.insert (P::bar (kloss, i));
                        const float v = w.synth->synth.get (P::bar (kloss, i)), wanted = 1 - float (i) / 15;
                        check (std::abs (v - wanted) < 0.12f, "drawing across the bars, bar " + juce::String (i + 1) + " is " + juce::String (v, 2));
                    }
                }
            }
    for (int i = 0; i < P::count; ++i)
        check (reached.count (i) == 1, juce::String (params()[size_t (i)].id) + " can be reached in the window");

    // The parts that open something.
    w.editor->showPage (0);
    w.click ({ ui::layout::lidX, ui::layout::lidY });
    check (findAll<ui::Tray> (*w.editor).size() == 1, "the orange button opens the lid");
    w.click ({ ui::layout::innerLidX, ui::layout::innerLidY });
    check (findAll<ui::Front> (*w.editor).size() == 1, "and closes it");
    const auto first = w.synth->current().id;
    w.click ({ 380, 240 });
    const auto second = w.synth->current().id;
    w.click ({ 330, 240 });
    check (first != second && w.synth->current().id == first, "next and previous");
    w.click ({ 530, 120 });
    check (findAll<ui::PresetList> (*w.editor).size() == 1, "the display opens the list");
    w.click ({ 180, 170 });         // the first category has one sound
    w.click ({ 400, 140 });
    check (w.synth->current().id != first, "a click in the list loads a sound");
    w.click ({ 30, 690 });
    check (findAll<ui::PresetList> (*w.editor).empty(), "a click beside the list closes it");
    // The keys.
    findAll<ui::Front> (*w.editor)[0]->refresh();       // the keys move to suit the sound
    w.mouse ({ 105, 640 }, {}); w.mouse ({ 105, 640 }, juce::ModifierKeys::leftButtonModifier);
    w.play (2);
    check (w.synth->isNoteOn (48), "the keys play");
    w.mouse ({ 170, 640 }, juce::ModifierKeys::leftButtonModifier); w.play (2);
    check (w.synth->isNoteOn (50) && ! w.synth->isNoteOn (48), "and slide");
    w.mouse ({ 170, 640 }, {}); w.play (2);
    check (! w.synth->isNoteOn (50), "and let go");
}

void testUndo()
{
    using namespace ui::layout;
    Window w;
    auto& p = *w.synth;
    const auto id = [&] { return p.current().id; };
    const int ctrl = juce::ModifierKeys::ctrlModifier, shift = juce::ModifierKeys::shiftModifier, alt = juce::ModifierKeys::altModifier;
    const juce::Point<float> next { 380, 240 }, skarp { macroX[0], macroY };

    // The keys are ours as soon as somebody has clicked in the window, also when there is nothing to undo.
    w.click ({ 20, 300 });
    check (w.undo() && w.key ('Y', ctrl) && w.key ('Z', ctrl | shift), "undo and redo do not reach the host");
    check (! w.key ('Z', ctrl | alt) && ! w.key ('Z') && ! w.key (juce::KeyPress::spaceKey) && ! w.key ('S', ctrl), "but other keys do");
    check (id() == "keys.funker", "and nothing happened");

    // What this is for: a knob is turned, and then somebody looks at other sounds.
    w.drag (skarp, skarp.translated (0, 50));
    const auto mine = p.current().values;
    const auto isMine = [&] { return id() == "keys.funker" && p.edited() && p.current().values == mine; };
    check (isMine(), "the knob was turned");
    w.click (next); w.click (next);
    check (id() != "keys.funker" && w.undo() && w.undo() && isMine(), "after the arrows");
    w.click ({ 530, 130 });
    pump (30);
    check (findAll<ui::PresetList> (*w.editor).size() == 1, "the list is open");
    w.click ({ 400, 165 + 5 * 28 });
    check (! isMine() && w.undo() && isMine(), "after a click in the list");
    w.key (juce::KeyPress::downKey); w.key (juce::KeyPress::downKey);
    check (! isMine() && w.undo() && w.undo() && isMine(), "after the arrow keys in the list");
    // A text field has its own undo, and must not change the sound.
    if (auto lists = findAll<ui::PresetList> (*w.editor); ! lists.empty())
        for (auto* child : lists[0]->getChildren())
            if (auto* text = dynamic_cast<juce::TextEditor*> (child))
            {
                text->grabKeyboardFocus();
                w.key ('B', 0, 'b'); w.key ('A', 0, 'a');
                check (text->getText() == "ba" && w.undo() && w.undo() && w.undo() && isMine(), "undo in a text field stays there");
            }
    w.key (juce::KeyPress::escapeKey);
    w.click ({ 30, 690 });

    // The two small buttons, and the dice.
    w.click ({ 0.5f * (buttons[4].x0 + buttons[4].x1), 240 });
    pump (60);
    const auto rolled = p.current().values;
    check (rolled != mine, "the dice rolled");
    w.click ({ 664, 77 }); check (isMine(), "the undo button");
    w.click ({ 696, 77 }); check (p.current().values == rolled, "the redo button");
    w.rightClick ({ 0.5f * (buttons[4].x0 + buttons[4].x1), 240 }); check (isMine(), "a right click on the dice");
    check (w.undo() && ! p.edited() && w.key ('Z', ctrl | shift) && isMine() && w.undo() && w.key ('Y', ctrl) && isMine(), "both keys for redo");

    // Under the lid: each of these is one step.
    const auto oneStep = [&] (const juce::String& what, const std::function<void()>& act)
    {
        const auto before = p.current().values;
        act();
        check (p.current().values != before, what + " changes the sound");
        check (w.undo() && p.current().values == before, what + " is one step");
    };
    w.editor->showPage (1);
    if (const auto bars = findAll<ui::Bars> (*w.editor); ! bars.empty())
    {
        const auto box = bars[0]->getBounds().toFloat();
        oneStep ("drawing across the bars", [&] { w.drag ({ box.getX() + 17, box.getY() + 30 }, { box.getRight() - 17, box.getBottom() - 30 }); });
        oneStep ("the wheel on a bar", [&] { for (int i = 0; i < 4; ++i) w.wheel ({ box.getX() + 60, box.getCentreY() }, 0.2f); });
        oneStep ("a bar menu", [&] { w.choose (box.getCentre(), 3); });
    }
    int graphs = 0;
    for (int page : { 1, 2 })
    {
        w.editor->showPage (page);
        for (auto* g : findAll<ui::Graph> (*w.editor))
            if (const auto hint = g->getTooltip(); hint.startsWith ("Drag the corners") || hint.startsWith ("Left and right"))
            {
                ++graphs;
                const auto c = g->getBounds().toFloat().getCentre();
                oneStep ("dragging in graph on page " + juce::String (page) + " at " + g->getPosition().toString(), [&] { w.drag (c, c.translated (-40, 25)); });
            }
    }
    check (graphs == 5, "four envelopes and a filter, not " + juce::String (graphs));
    // A kloss copied to another, with a right click on the tabs.
    w.editor->showPage (1);
    p.load (Processor::factory()[1]);
    const auto tab = [&] (int i) { const auto& b = blocks[size_t (i)]; return juce::Point<float> (0.5f * (b.x0 + b.x1), 0.5f * (b.y0 + b.y1)); };
    w.choose (tab (0), 1);
    const auto from = p.current().values;
    check (! p.edited(), "copying changes nothing");
    oneStep ("pasting", [&]
    {
        w.choose (tab (2), 2);
        const auto now = p.current().values;
        bool right = true;
        for (int i = 0; i < P::count; ++i)
        {
            const int inside = i - P::op (2, 0);
            right = right && now[size_t (i)] == from[size_t (inside >= 0 && inside < P::opStride ? P::op (0, inside) : i)];
        }
        check (right && w.editor->context.kloss == 2, "kloss 3 is now like kloss 1, and nothing else has changed");
    });

    // The window goes away in the middle of a drag. What was turned is still a step.
    w.editor->showPage (0);
    const auto before = p.current().values;
    w.drag (skarp, skarp.translated (0, 50), false);
    w.editor.reset();
    juce::ModifierKeys::currentModifiers = {};
    check (p.current().values != before && p.undo() && p.current().values == before, "a window that is closed in the middle of a drag");
}

void testSaving()
{
    const auto folder = juce::File::createTempFile ("surr");
    Processor::setUserFolder (folder);
    {
        const auto owner = std::make_unique<Processor>();
        auto& a = *owner;
        a.load (Processor::factory()[3]);
        a.parameter (P::bright).setReal (0.5f);
        const auto values = a.current().values;
        check (a.edited(), "a turned knob is a change");
        check (a.saveUser (juce::String::fromUTF8 ("Æ/ø: \"å\" \\..\\x"), "Bass").wasOk(), "strange names can be saved");
        check (a.saveUser ("  ", "Bass").failed() && a.saveUser ("..", "Bass").failed(), "no name is not a name");
        const auto files = folder.findChildFiles (juce::File::findFiles, true, "*");
        check (files.size() == 1 && files[0].getParentDirectory() == folder, "one file, inside the folder");
        check (! a.edited() && a.current().id.empty(), "what is saved is the user's own");
        a.load (Processor::factory()[5]);
        check (a.loadFile (files[0]) && a.current().values == values, "and it can be read again");
        folder.getChildFile ("broken.surr").replaceWithText ("surr-preset 1\nname \nf_cutoff 1e99\n");
        folder.getChildFile ("rubbish.surr").replaceWithData ("\0\1\2", 3);
        folder.getChildFile ("huge.surr").replaceWithText (juce::String::repeatedString ("surr-preset 1\n", 10000));
        check (! a.loadFile (folder.getChildFile ("rubbish.surr")) && ! a.loadFile (folder.getChildFile ("huge.surr")) && ! a.loadFile (folder.getChildFile ("none.surr")) && ! a.loadFile (folder), "bad files are refused");
        Window w;
        w.editor->showList();
        pump (50);
        for (int i = 0; i < 70; ++i) if (auto* l = findAll<ui::PresetList> (*w.editor)[0]) l->step (1);
        w.picture();
        // The arrows know about a sound that was saved after the list was last open.
        w.click ({ 30, 690 });
        w.synth->load (Processor::factory()[4]);
        check (w.synth->saveUser ("Aller sist", "Bass").wasOk(), "saved");
        w.click ({ 330, 240 });
        const auto before = w.synth->current();
        w.click ({ 380, 240 });
        check (before.id != Processor::factory().front().id && before.name != "Aller sist" && w.synth->current().name == "Aller sist", "the arrows go on from a sound that was just saved");
    }
    folder.deleteRecursively();
    Processor::setUserFolder ({});
}

void testSizes()
{
    for (int percent : { 75, 100, 133, 200 })
    {
        Window w (percent);
        pump (300);
        for (int page = 0; page < 4; ++page)
        {
            w.editor->showPage (page);
            const auto p = w.picture();
            // Not blank anywhere: a grid of points must have many colours.
            std::set<juce::uint32> colours;
            for (int y = 5; y < p.getHeight(); y += p.getHeight() / 20)
                for (int x = 5; x < p.getWidth(); x += p.getWidth() / 20)
                    colours.insert (p.getPixelAt (x, y).getARGB());
            check (colours.size() > 120, "page " + juce::String (page) + " is drawn at " + juce::String (percent) + "%");
        }
    }
    // A song from a large screen that is opened on a small one.
    const auto fits = [] (int percent, int width, int height) { return Editor::fitting (percent, { 0, 0, width, height }); };
    check (fits (200, 3840, 2100) == 200 && fits (100, 1920, 1040) == 100 && fits (75, 1920, 1040) == 75, "a window that fits is left alone");
    check (fits (200, 1920, 1040) == 141 && fits (150, 1366, 728) == 97 && fits (200, 1000, 500) == 75 && fits (130, 0, 0) == 130, "and one that does not is made smaller");
    {
        Window w;
        juce::MemoryBlock state;
        w.synth->windowPercent = 200;
        w.synth->getStateInformation (state);
        w.synth->windowPercent = 75;
        w.synth->setStateInformation (state.getData(), int (state.getSize()));
        w.editor.reset();
        w.open();
        const auto area = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()->userBounds.toNearestInt();
        check (w.editor->getWidth() == 1080 * Editor::fitting (200, area) / 100, "the window has the size it was saved with, or what there is room for: " + juce::String (w.editor->getWidth()) + " on " + area.toString());
        check (w.synth->windowPercent == 200, "and the song still says what it said");
        w.resize (90);
        check (w.synth->windowPercent == 90, "until somebody changes it");
    }
    // No text may be too long for its place, or have letters we have no dots for.
    for (const auto& p : Processor::factory())
        check (ui::Dots::canWrite (ui::utf8 (p.name + p.about + p.category)), juce::String (p.id) + ": the display has all the letters");
    for (const auto& p : params())
    {
        juce::String all = ui::utf8 (p.name + p.text (p.min) + p.text (p.max) + p.text (p.def));
        for (const auto& c : p.choices) all << ui::utf8 (c);
        check (ui::Dots::canWrite (all) && ui::Dots::canWrite (all.toUpperCase()), juce::String (p.id) + ": the display has all the letters");
    }
    for (const auto& p : params())
        if (const auto name = ui::utf8 (p.name); ui::Dots::widthOf (name, 2) > 340) check (false, name + " does not fit beside the undo buttons");
    for (const auto& p : Processor::factory())
        check (ui::Dots::widthOf (ui::utf8 (p.name), 3) <= 454 && ui::Dots::widthOf (ui::utf8 (p.about), 2) <= 454 * 1.9f, juce::String (p.id) + ": the name and the text fit in the display");
}

void testDrawing()
{
    // How long until there is something to see, and how long it takes to draw what one turn of a knob changes.
    const auto start = juce::Time::getHighResolutionTicks();
    const auto since = [&] { return juce::roundToInt (1000 * juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - start)); };
    std::make_unique<Processor>();
    const int made = since();
    Window w;
    w.picture();
    std::cout << "  making the synth " << made << " ms, then opening the window " << since() - 2 * made << " ms\n";
    pump (1500);
    const auto time = [&] (juce::Rectangle<int> area)
    {
        juce::Image image (juce::Image::ARGB, 1080, 700, true);
        const auto start = juce::Time::getHighResolutionTicks();
        for (int i = 0; i < 40; ++i)
        {
            w.synth->parameter (P::bright).setValue (float (i % 20) / 20);
            juce::Graphics g (image);
            g.reduceClipRegion (area);
            w.editor->paintEntireComponent (g, false);
        }
        return 1000 * juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - start) / 40;
    };
    const double all = time ({ 0, 0, 1080, 700 }), knob = time ({ 76, 282, 118, 132 });
    std::cout << "  the whole window " << juce::String (all, 2) << " ms, one knob " << juce::String (knob, 2) << " ms\n";
    check (knob < all, "turning a knob does not draw everything");
}

void testRandomClicks()
{
    const auto folder = juce::File::createTempFile ("surr");
    Processor::setUserFolder (folder);
    juce::Random r (juce::Time::currentTimeMillis());
    std::cout << "  seed " << r.getSeed() << "\n";
    for (int round = 0; round < 6; ++round)
    {
        Window w (round % 2 == 0 ? 100 : 75);
        std::atomic<bool> stop { false };
        std::thread audio ([&]
        {
            juce::AudioBuffer<float> b (2, 256);
            juce::Random q (round);
            while (! stop)
            {
                juce::MidiBuffer m;
                if (q.nextInt (4) == 0) m.addEvent (juce::MidiMessage::noteOn (1, 40 + q.nextInt (40), 0.8f), 0);
                if (q.nextInt (4) == 0) m.addEvent (juce::MidiMessage::noteOff (1, 40 + q.nextInt (40)), 100);
                w.synth->processBlock (b, m);
                if (! (b.getMagnitude (0, 256) <= 1.0f)) { check (false, "sound during clicks"); break; }
                juce::Thread::sleep (1);
            }
        });
        juce::ModifierKeys held;
        const int events = 2500;
        for (int i = 0; i < events; ++i)
        {
            const juce::Point<float> p { r.nextFloat() * 1100 - 10, r.nextFloat() * 720 - 10 };
            switch (r.nextInt (12))
            {
                case 0: case 1: case 2: held = held.isAnyMouseButtonDown() ? juce::ModifierKeys() : (r.nextInt (8) == 0 ? juce::ModifierKeys::rightButtonModifier : juce::ModifierKeys::leftButtonModifier); w.mouse (p, held); break;
                case 3: w.wheel (p, r.nextFloat() * 2 - 1); break;
                case 4: if (r.nextInt (6) == 0) w.editor->showPage (r.nextInt (4)); break;
                case 5: if (r.nextInt (25) == 0) w.editor->setSize (810 + r.nextInt (400), 525 + r.nextInt (260)); break;
                case 6: if (auto* c = juce::Component::getCurrentlyFocusedComponent(); c != nullptr && w.editor->isParentOf (c) && w.editor->getPeer() != nullptr)
                            w.editor->getPeer()->handleKeyPress (r.nextInt (6) == 0 ? juce::KeyPress (r.nextBool() ? juce::KeyPress::escapeKey : juce::KeyPress::returnKey) : juce::KeyPress ('a' + r.nextInt (26), {}, juce::juce_wchar ('a' + r.nextInt (26))));
                        break;
                case 7: if (r.nextInt (3) == 0) { if (r.nextInt (3) != 0) w.undo(); else w.key ('Y', juce::ModifierKeys::ctrlModifier); }
                        if (r.nextInt (20) == 0) { juce::MemoryBlock m; w.synth->getStateInformation (m); w.synth->setStateInformation (m.getData(), int (m.getSize())); } break;
                case 8: if (r.nextInt (120) == 0) { held = {}; w.editor.reset(); w.open(); } break;     // closed in the middle of a drag
                default: w.mouse (p, held); break;
            }
            if (i % 12 == 0) pump (3);
        }
        // Closed with the button held down, and with the synth gone right after.
        w.mouse ({ 135, 350 }, juce::ModifierKeys::leftButtonModifier);
        w.editor.reset();
        stop = true;
        audio.join();
        juce::ModifierKeys::currentModifiers = {};
        pump (30);
        for (int i = 0; i < P::count; ++i)
        {
            const float v = w.synth->synth.get (i);
            check (std::isfinite (v) && v >= params()[size_t (i)].min && v <= params()[size_t (i)].max, "settings within range after clicks");
        }
    }
    folder.deleteRecursively();
    Processor::setUserFolder ({});
}

void testVst3()
{
   #ifdef SURR_VST3_PATH
    juce::AudioPluginFormatManager formats;
    juce::addDefaultFormatsToManager (formats);
    juce::OwnedArray<juce::PluginDescription> found;
    for (auto* f : formats.getFormats())
        f->findAllTypesForFile (found, SURR_VST3_PATH);
    check (found.size() == 1, "the VST3 is found in " SURR_VST3_PATH);
    if (found.isEmpty()) return;
    check (found[0]->name == "SURR" && found[0]->isInstrument, "it is an instrument called SURR");
    juce::String error;
    auto plugin = formats.createPluginInstance (*found[0], 48000, 512, error);
    check (plugin != nullptr, "it opens: " + error);
    if (plugin == nullptr) return;
    plugin->prepareToPlay (48000, 512);
    const auto render = [&] (juce::AudioPluginInstance& p, int note)
    {
        juce::AudioBuffer<float> b (2, 512);
        juce::MidiBuffer m;
        m.addEvent (juce::MidiMessage::noteOn (1, note, 0.9f), 0);
        std::vector<float> out;
        for (int i = 0; i < 60; ++i)
        {
            b.clear();
            p.processBlock (b, m);
            m.clear();
            if (i == 20) m.addEvent (juce::MidiMessage::noteOff (1, note), 0);
            out.insert (out.end(), b.getReadPointer (0), b.getReadPointer (0) + 512);
        }
        return out;
    };
    const auto loud = [] (const std::vector<float>& x) { float p = 0; for (float v : x) p = std::max (p, std::abs (v)); return p; };
    check (loud (render (*plugin, 60)) > 0.02f, "it plays");
    int ours = 0;
    std::map<juce::String, juce::AudioProcessorParameter*> byName;
    for (auto* p : plugin->getParameters()) { byName[p->getName (100)] = p; if (p->isAutomatable()) ++ours; }
    check (ours >= P::count, "every setting can be automated, " + juce::String (ours));
    auto* cutoff = byName["Cutoff"];
    check (cutoff != nullptr, "Cutoff is in the list");
    if (cutoff == nullptr) return;
    cutoff->setValueNotifyingHost (0.5f);
    render (*plugin, 60);
    check (cutoff->getText (cutoff->getValue(), 100).contains ("Hz"), "and is readable: " + cutoff->getText (cutoff->getValue(), 100));

    // Another preset, by the state of a synth that has it, as a host would restore a song.
    const auto owner = std::make_unique<Processor>();
    auto& other = *owner;
    other.load (Processor::factory()[9]);
    juce::MemoryBlock state;
    plugin->getStateInformation (state);
    check (state.getSize() > 50, "it has a state");
    auto* tail = byName["Tail"];
    tail->setValueNotifyingHost (1.0f);
    render (*plugin, 50);
    juce::MemoryBlock changed;
    plugin->getStateInformation (changed);
    check (changed != state, "a change is in the state");
    auto second = formats.createPluginInstance (*found[0], 44100, 256, error);
    check (second != nullptr, "a second one opens");
    if (second == nullptr) return;
    second->prepareToPlay (48000, 512);
    second->setStateInformation (changed.getData(), int (changed.getSize()));
    pump (100);
    int same = 0, all = 0;
    for (int i = 0; i < plugin->getParameters().size(); ++i)
        if (plugin->getParameters()[i]->isAutomatable())
        {
            ++all;
            same += std::abs (plugin->getParameters()[i]->getValue() - second->getParameters()[i]->getValue()) < 1.0e-4f ? 1 : 0;
        }
    check (same == all, "the state comes back in another one: " + juce::String (same) + " of " + juce::String (all));
    check (loud (render (*second, 60)) > 0.01f, "and that one plays");

    // Its window, opened and closed while it plays.
    for (int i = 0; i < 3; ++i)
    {
        std::unique_ptr<juce::AudioProcessorEditor> e (plugin->createEditorAndMakeActive());
        check (e != nullptr && e->getWidth() >= 810 && e->getWidth() <= 1080, "its window opens");
        if (e == nullptr) break;
        e->addToDesktop (0);
        e->setVisible (true);
        pump (400);
        render (*plugin, 64);
        e.reset();
        pump (30);
    }
   #else
    std::cout << "  no VST3 in this build\n";
   #endif
}

int saveShots (const juce::File& folder, int percent)
{
    folder.createDirectory();
    Window w (percent);
    const auto save = [&] (const juce::String& name)
    {
        pump (350);
        const auto shot = w.picture();
        const auto f = folder.getChildFile (name + "-" + juce::String (percent) + ".png");
        f.deleteFile();
        juce::FileOutputStream s (f);
        juce::PNGImageFormat().writeImageToStream (shot, s);
    };
    juce::MidiBuffer chord;
    for (int n : { 48, 55, 63, 70 }) chord.addEvent (juce::MidiMessage::noteOn (1, n, 0.9f), 0);
    save ("front-stille");
    w.play (30, chord);
    save ("front");
    w.synth->parameter (P::bright).setReal (0.63f); w.synth->parameter (P::tail).setReal (-0.4f);
    w.editor->context.touch (P::bright);
    save ("front-skrudd");
    w.drag ({ ui::layout::macroX[2], ui::layout::macroY }, { ui::layout::macroX[2] + 6, ui::layout::macroY - 70 }, false);
    save ("front-verdi");
    w.mouse ({ 40, 300 }, {});
    w.editor->showPage (1); w.play (2); w.editor->context.until = 0; save ("klosser");
    w.editor->context.kloss = 1; w.editor->context.ringing = true; w.editor->context.touch (P::op (1, P::ratio)); save ("klosser-2");
    w.editor->context.ringing = false;
    w.synth->load (Processor::factory()[24]); w.play (30, chord);
    w.editor->showPage (2); save ("form");
    w.editor->showPage (3); w.play (3); save ("ledninger");
    w.editor->showPage (0); w.editor->showList(); save ("liste");
    w.click ({ 30, 690 });
    w.synth->undo(); w.editor->context.undo (false); save ("front-angret");
    w.synth->load (Processor::factory()[0]); w.editor->context.until = 0; save ("front-start");
    w.synth->parameter (P::bright).setReal (0.3f);
    w.editor->showPage (1); w.editor->context.kloss = 0; save ("klosser-start");
    w.rightClick ({ 0.5f * (ui::layout::blocks[1].x0 + ui::layout::blocks[1].x1), 0.5f * (ui::layout::blocks[1].y0 + ui::layout::blocks[1].y1) }); save ("klosser-meny");
    w.key (juce::KeyPress::escapeKey); pump (60);
    w.editor->showPage (0);
    w.click ({ 634, 240 }); save ("lagre");
    return 0;
}
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    if (argc > 2 && juce::String (argv[1]) == "shots")
        return saveShots (juce::File::getCurrentWorkingDirectory().getChildFile (argv[2]), argc > 3 ? atoi (argv[3]) : 100);
    const std::pair<const char*, void (*)()> tests[] { { "controls", testControls }, { "undo", testUndo }, { "saving", testSaving }, { "sizes", testSizes }, { "drawing", testDrawing }, { "random", testRandomClicks }, { "vst3", testVst3 } };
    for (const auto& [name, test] : tests)
    {
        if (argc > 1 && juce::String (argv[1]) != name) continue;
        std::cout << name << std::endl;
        test();
    }
    std::cout << (failures == 0 ? "All good\n" : juce::String (failures) + " failures\n") << std::flush;
    return failures == 0 ? 0 : 1;
}
