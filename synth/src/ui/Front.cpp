// SPDX-License-Identifier: AGPL-3.0-only
#include "Front.h"

namespace surr::ui
{
using namespace layout;

namespace
{
const juce::Colour paint { 0xfff2ead8 };
constexpr float undoX = 664, undoY = 77;

std::vector<Ink> frontInk (float buttonShift)
{
    std::vector<Ink> v;
    static constexpr const char* names[] { "<", ">", "LISTE", "LAGRE", "TERNING" };
    for (size_t i = 0; i < 5; ++i)
        v.push_back ({ names[i], 0.5f * (buttons[i].x0 + buttons[i].x1), 238.5f + buttonShift, i < 2 ? 30.0f : 23.0f, 0, i == 4 ? paint : juce::Colour (0xff1b1a1c) });
    if (buttonShift > 0)
        return v;
    v.push_back ({ "SURR", 150, 250, 54, 2.4f });
    static constexpr const char* macros[] { "SKARP", "RAR", "FEIT", "HALE", "ROM", "BATTERI" };
    static constexpr float angles[] { 1, -1, 0.5f, -1.5f, 1.2f, 0.4f };
    for (size_t i = 0; i < 6; ++i)
        v.push_back ({ macros[i], macroX[i], 437.5f, 31, angles[i] });
    v.push_back ({ "VOLUM", volumeX, 204, 25, -1.4f });
    v.push_back ({ "LOKK", lidX, 204, 25, 1.6f });
    v.push_back ({ utf8 ("ikke et leketøy (lenger)"), 926, 246.5f, 26, 1.1f });
    return v;
}

/** The lamp by the volume knob: lit while something sounds. */
class Lamp : public juce::Component
{
public:
    explicit Lamp (Context& c) : context (c)
    {
        setBounds (896, 32, 60, 52);
        setInterceptsMouseClicks (false, false);
    }
    void refresh()
    {
        const float wanted = juce::jlimit (0.0f, 1.0f, 2.2f * std::sqrt (context.synth.synth.outputLevel()));
        const float next = wanted < 0.03f ? 0.0f : std::round (wanted * 12) / 12;
        if (next != level)
        {
            level = next;
            repaint();
        }
    }
    void paint (juce::Graphics& g) override
    {
        const float scale = pixelScaleOf (g);
        if (level > 0)
            Images::draw (g, context.images.page (parts::lampOn, "lamp", {}, scale), parts::lampOn, parts::lampOn.x, parts::lampOn.y, getPosition(), scale, level);
    }
private:
    Context& context;
    float level = 0;
};
}

//==============================================================================
Page::Page (Context& c, const Images::Part& p, std::vector<Ink> i) : context (c), picture (p), ink (std::move (i))
{
    setSize (int (layout::width), int (layout::height));
    setOpaque (true);
}

void Page::paint (juce::Graphics& g)
{
    const float scale = context.pixelScale = pixelScaleOf (g);
    Images::draw (g, context.images.page (picture, picture.name, ink, scale), picture, 0, 0, {}, scale);
}

void Page::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu() && context.showSizeMenu != nullptr)
        context.showSizeMenu();
}

void Page::refresh()
{
    for (auto* c : controls) c->refresh();
    for (auto* b : buttons) b->refresh();
    for (auto* b : undoButtons) b->refresh();
}

//==============================================================================
FrontDisplay::FrontDisplay (Context& c) : context (c)
{
    setBounds (juce::Rectangle<float>::leftTopRightBottom (layout::display.x0 + 14, layout::display.y0 + 14, layout::display.x1 - 14, layout::display.y1 - 8).toNearestInt());
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
    setTooltip ("Klikk for hele lydlista");
}

void FrontDisplay::refresh()
{
    // A line of text that says everything the display shows, to see whether it must be drawn again.
    juce::String now;
    if (context.telling())
        now = context.touched >= 0 ? juce::String (context.touched) + context.textOf (context.touched) : context.message;
    else
    {
        const auto p = context.synth.current();
        now = utf8 (p.id) + utf8 (p.name) + (context.synth.edited() ? "*" : "") + juce::String (juce::roundToInt (20 * p.values[P::battery]));
    }
    if (now != shown)
    {
        shown = now;
        repaint();
    }
    const bool loud = context.synth.synth.outputLevel() > 0.0005f;
    if (loud || wasLoud)
        repaint (getLocalBounds().removeFromBottom (32));
    wasLoud = loud;
}

void FrontDisplay::paint (juce::Graphics& g)
{
    const float left = 304, right = 758, room = right - left;
    const float topRoom = undoX - 20 - left;        // the undo buttons are at the end of the first line
    const auto wrap = [&] (const juce::String& text, float firstRoom)
    {
        juce::StringArray lines;
        for (const auto& word : juce::StringArray::fromTokens (text, " ", ""))
            if (lines.isEmpty() || Dots::widthOf (lines[lines.size() - 1] + " " + word) > (lines.size() == 1 ? firstRoom : room)) lines.add (word);
            else lines.set (lines.size() - 1, lines[lines.size() - 1] + " " + word);
        return lines;
    };
    Dots d (g, getPosition());
    if (context.telling() && context.touched >= 0)
    {
        const auto& p = context.synth.parameter (context.touched);
        d.text (Dots::fit (utf8 (p.info.name).toUpperCase(), topRoom), left, 71);
        const auto value = context.textOf (context.touched);
        d.text (Dots::fit (value, room, 4), left, 93, 4);
        // How far the knob is turned. What goes both ways starts in the middle.
        const float at = p.getValue(), start = p.info.min < 0 && p.info.max > 0 ? p.info.toPosition (0) : 0.0f;
        for (int i = 0; i < 56; ++i)
        {
            const float x = (float (i) + 0.5f) / 56;
            const bool on = x >= std::min (at, start) && x <= std::max (at, start);
            d.block (left + float (i) * 8, 138, 6, 12, on ? 1.0f : 0.1f);
        }
    }
    else if (context.telling())
    {
        const auto lines = wrap (context.message, topRoom);
        for (int i = 0; i < std::min (4, lines.size()); ++i)
            d.text (lines[i], left, 76 + float (i) * 21);
    }
    else
    {
        const auto p = context.synth.current();
        const auto& bank = Processor::factory();
        juce::String place = p.category.empty() ? "EGEN LYD" : utf8 (p.category).toUpperCase();
        for (size_t i = 0; i < bank.size(); ++i)
            if (bank[i].id == p.id && ! p.id.empty())
                place << "  " << int (i + 1) << "/" << int (bank.size());
        if (context.synth.edited())
            place << "  ENDRET";
        d.text (place, left, 71);

        // The battery: a joke and a warning.
        const float charge = p.values[P::battery];
        d.block (right - 34, 70, 30, 2); d.block (right - 34, 82, 30, 2); d.block (right - 34, 72, 2, 10); d.block (right - 6, 72, 2, 10); d.block (right - 4, 74, 3, 6);
        for (int i = 0; i < 4; ++i)
            if (charge * 4 > float (i) + 0.25f)
                d.block (right - 30 + float (i) * 6, 74, 4, 6);

        const auto name = utf8 (p.name.empty() ? "Uten navn" : p.name);
        const float size = Dots::widthOf (name, 4) <= room ? 4.0f : (Dots::widthOf (name, 3) <= room ? 3.0f : 2.0f);
        d.text (Dots::fit (name, room, size), left, 94 + (4 - size) * 3, size);

        const auto lines = wrap (utf8 (p.about), room);
        for (int i = 0; i < std::min (2, lines.size()); ++i)
            d.text (lines[i], left, 134 + float (i) * 19, 2, 0.7f);
    }

    // What comes out right now.
    std::array<float, Synth::scopeSize> wave;
    context.synth.synth.copyScope (wave.data(), int (wave.size()));
    constexpr int columns = 227;
    size_t start = 0;
    while (start + 1 < wave.size() - size_t (columns * 3) && ! (wave[start] <= 0 && wave[start + 1] > 0))
        ++start;
    std::vector<float> y;
    for (int i = 0; i < columns; ++i)
        y.push_back (183 - juce::jlimit (-10.0f, 10.0f, 16 * wave[std::min (start + size_t (i * 3), wave.size() - 1)]));
    d.curve (y, left, 2, 183, false);
}

//==============================================================================
Keyboard::Keyboard (Context& c) : context (c)
{
    setBounds (int (keyLeft) - 6, int (keyTop) - 16, int (15 * keyPitch) + 12, int (keyBottom - keyTop) + 24);
    setTitle ("Tangenter");
    setTooltip (utf8 ("Spill med musa. Lengst ned slår du hardest.\nMusehjulet flytter en oktav"));
}

Keyboard::~Keyboard()
{
    if (playingNote >= 0)
        context.synth.playKey (playingNote, 0);
}

juce::Rectangle<float> Keyboard::boundsOf (int key) const
{
    static constexpr int white[12] { 0, 0, 1, 1, 2, 3, 3, 4, 4, 5, 5, 6 };
    static constexpr bool black[12] { false, true, false, true, false, false, true, false, true, false, true, false };
    const int octave = key / 12, n = key % 12;
    const float x = keyLeft + float (octave * 7 + white[n]) * keyPitch;
    if (black[n])
        return { x + keyPitch - blackWidth / 2 - 1, keyTop, blackWidth + 2, blackHeight - 4.5f };      // exactly what you see of it
    return { x + 0.5f, keyTop - 8, keyPitch - 1, keyBottom - keyTop + 8 };
}

int Keyboard::keyAt (juce::Point<float> p, float* velocity) const
{
    p += getPosition().toFloat();
    int found = -1;
    for (int k = 0; k < numKeys; ++k)
        if (const auto b = boundsOf (k); b.contains (p))
        {
            const bool black = b.getWidth() < keyPitch - 5;
            if (found < 0 || black)
            {
                found = k;
                if (velocity != nullptr)
                    *velocity = juce::jlimit (0.35f, 1.0f, 0.35f + 0.75f * (p.y - b.getY()) / b.getHeight());
            }
        }
    return found;
}

void Keyboard::play (int key, float velocity)
{
    if (key == playing)
        return;
    const int before = playingNote;
    playing = key;
    playingNote = key < 0 || lowest + key > 127 ? -1 : lowest + key;
    // The new note first, so that mono sounds glide.
    if (playingNote >= 0) context.synth.playKey (playingNote, velocity);
    if (before >= 0)      context.synth.playKey (before, 0);
}

void Keyboard::mouseDown (const juce::MouseEvent& e)
{
    float velocity = 1;
    const int key = keyAt (e.position, &velocity);
    if (! e.mods.isPopupMenu())
        play (key, velocity);
}

void Keyboard::mouseDrag (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
        return;
    float velocity = 1;
    const int key = keyAt (e.position, &velocity);
    play (key, velocity);
}

void Keyboard::mouseUp (const juce::MouseEvent&) { play (-1, 0); }

void Keyboard::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w)
{
    wheelLeft += w.deltaY;
    if (std::abs (wheelLeft) < 0.12f || playing >= 0)
        return;
    lowest = juce::jlimit (0, 96, lowest + (wheelLeft > 0 ? 12 : -12));
    wheelLeft = 0;
    context.say (utf8 ("Tangentene starter nå på C") + juce::String (lowest / 12), 1500);
}

void Keyboard::refresh()
{
    // Notes outside the two octaves are shown an octave or more away.
    juce::uint32 now = 0;
    for (int n = 0; n < 128; ++n)
        if (context.synth.isNoteOn (n))
        {
            int key = n - lowest;
            while (key < 0) key += 12;
            while (key >= numKeys) key -= 12;
            now |= 1u << key;
        }
    if (playing >= 0)
        now |= 1u << playing;
    if (const auto changed = now ^ down; changed != 0)
    {
        down = now;
        for (int k = 0; k < numKeys; ++k)
            if (changed >> k & 1)
                repaint ((boundsOf (k).expanded (22, 47) - getPosition().toFloat()).getSmallestIntegerContainer());
    }
}

void Keyboard::paint (juce::Graphics& g)
{
    if (down == 0)
        return;
    const float scale = pixelScaleOf (g);
    const auto origin = getPosition().toFloat();
    for (int pass = 0; pass < 2; ++pass)        // white keys first
        for (int k = 0; k < numKeys; ++k)
        {
            const auto b = boundsOf (k);
            const bool black = b.getWidth() < keyPitch - 5;
            if ((down >> k & 1) == 0 || black != (pass == 1))
                continue;
            // Cut out in whole pixels, so that no edge shows between this and the picture below.
            const auto pixels = [&] (juce::Rectangle<float> r) { return (r * scale).toNearestIntEdges(); };
            // A black key takes its shadow with it, which falls to the right. Unless the key there is down as well.
            const float shadow = k + 1 < numKeys && (down >> (k + 1) & 1) != 0 ? 2.0f : 21.0f;
            juce::RectangleList<int> shape (pixels (black ? juce::Rectangle<float>::leftTopRightBottom (b.getX() - 2, b.getY() - 5, b.getRight() + shadow, b.getBottom() + 46) : b));
            if (! black)
                for (int other : { k - 1, k + 1 })
                    if (other >= 0 && other < numKeys)
                        if (const auto o = boundsOf (other); o.getWidth() < keyPitch - 5)
                            shape.subtract (pixels (o));        // the black keys that lie on top
            const int which = black ? 2 : juce::roundToInt ((b.getX() - keyLeft) / keyPitch) % 2;
            const auto& part = parts::keys[which];
            const auto& image = context.images.page (part, part.name, {}, scale);
            const juce::Point<int> corner { juce::roundToInt (part.x * scale), juce::roundToInt (part.y * scale) };
            if (std::abs (image.getWidth() - juce::roundToInt (part.width * scale)) > 1)
                continue;       // the window is being dragged to a new size
            for (const auto& r : shape)
                g.drawImageTransformed (image.getClippedImage (r - corner), juce::AffineTransform::translation (r.getTopLeft().toFloat())
                                                                                .scaled (1 / scale).translated (origin * -1.0f));
        }
}

//==============================================================================
Front::Front (Context& c)
    : Page (c, parts::front, frontInk (0)), keyboard (add<Keyboard> (c)), display (add<FrontDisplay> (c)), lamp (add<Lamp> (c))
{
    static constexpr int macro[] { P::bright, P::weird, P::fat, P::tail, P::room, P::battery };
    for (size_t i = 0; i < 6; ++i)
        add<ui::Knob> (c, [p = macro[i]] { return p; }, macroX[i], macroY, [i]() -> const Images::Part& { return parts::macros[i]; }, 50.0f);
    add<ui::Knob> (c, [] { return int (P::volume); }, volumeX, volumeY, []() -> const Images::Part& { return parts::volume; }, 34.0f);

    const auto pressedInk = frontInk (3.4f);
    static constexpr const char* hints[] { "Forrige lyd", "Neste lyd", "Lydlista", "Lagre lyden som din egen", "Kast terningen for en ny variant av lyden.\nHøyreklikk eller Ctrl+Z for å angre" };
    std::array<PictureButton*, 5> b {};
    for (size_t i = 0; i < 5; ++i)
    {
        b[i] = &add<PictureButton> (c, layout::buttons[i], parts::buttonsDown, "buttons", pressedInk);
        b[i]->setTooltip (utf8 (hints[i]));
        b[i]->setTitle (utf8 (hints[i]).upToFirstOccurrenceOf ("\n", false, false));
    }
    b[0]->onClick = [this] { if (onStep) onStep (-1); };
    b[1]->onClick = [this] { if (onStep) onStep (1); };
    b[2]->onClick = [this] { if (onList) onList(); };
    b[3]->onClick = [this] { if (onSave) onSave(); };
    b[4]->onClick = [this] { context.synth.rollDice(); context.say (utf8 ("Terningen er kastet. Høyreklikk på den for å angre")); };
    b[4]->onRightClick = [this] { context.undo (false); };
    add<UndoButton> (c, false, undoX, undoY);
    add<UndoButton> (c, true, undoX + 32, undoY);

    auto& lid = add<PictureButton> (c, Box { lidX - 48, lidY - 40, lidX + 48, lidY + 42 }, parts::lidDown, "lid", std::vector<Ink>());
    lid.round = true;
    lid.setTooltip (utf8 ("Se under lokket.\nDer bestemmer du hvordan lyden er bygd"));
    lid.setTitle ("Lokk");
    lid.onClick = [this] { if (onLid) onLid(); };
    display.onClick = [this] { if (onList) onList(); };
}

void Front::refresh()
{
    Page::refresh();
    // Bass is played low, and bells high.
    if (auto now = context.synth.current().category; now != category)
    {
        category = std::move (now);
        keyboard.setLowest (category == "Bass" ? 24 : (category == "Klokker" ? 60 : 48));
    }
    display.refresh();
    keyboard.refresh();
    static_cast<Lamp&> (lamp).refresh();
}
}
