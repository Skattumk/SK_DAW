// SPDX-License-Identifier: AGPL-3.0-only
#include "Widgets.h"

namespace surr::ui
{
juce::String utf8 (const char* s) { return juce::String::fromUTF8 (s); }

int Context::find (const char* param) const
{
    const std::string id = param[0] == 'k' && param[1] == '_' ? "k" + std::to_string (kloss + 1) + (param + 1) : std::string (param);
    const int i = findParam (id);
    jassert (i >= 0);
    return std::max (i, 0);
}

void Context::undo (bool redo)
{
    const auto what = redo ? synth.nextRedo() : synth.nextUndo();
    if (redo ? synth.redo() : synth.undo())
        say ((redo ? "Gjort om igjen: " : "Angret: ") + what, 1800);
    else if (what.isEmpty())
        say (utf8 (redo ? "Det er ingenting å gjøre om igjen" : "Det er ingenting å angre"), 1800);
}

//==============================================================================
Control::Control (Context& c, std::function<int()> param) : context (c), which (std::move (param))
{
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
    setTitle (utf8 (target().info.name));
}

void Control::refresh()
{
    const float now = target().getValue();
    if (now != lastDrawn || which() != lastParam)
    {
        lastDrawn = now;
        lastParam = which();
        repaint();
    }
}

juce::String Control::getTooltip()
{
    const auto& t = target();
    return utf8 (t.info.name) + ": " + context.textOf (param()) + "\n" + utf8 (t.info.help);
}

float Control::snapped (float position, bool fine) const
{
    const auto& info = target().info;
    const auto near = [&] (float value, float within)
    {
        const float p = info.toPosition (value);
        return std::abs (p - position) < within ? std::optional<float> (p) : std::nullopt;
    };
    if (fine)
        return position;
    // Ratios want to be whole or half, and what goes both ways wants to stop in the middle.
    if (info.unit == Unit::times && info.exponential && info.max < 40)
    {
        const float v = info.fromPosition (position);
        const float grid = v < 1 ? 0.125f : (v < 4 ? 0.5f : 1.0f);
        return info.toPosition (std::round (v / grid) * grid);
    }
    if (info.min < 0 && info.max > 0)
        if (const auto p = near (0, 0.018f))
            return *p;
    return position;
}

void Control::set (float position)
{
    context.synth.turn (param(), position);
    context.touch (param());
    refresh();
}

void Control::setOnce (float position, bool wheel)
{
    context.synth.turnOnce (param(), position, wheel);
    context.touch (param());
    refresh();
}

void Control::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
        return showMenu();
    held = param();
    dragging = true;
    dragPosition = target().getValue();
    lastY = e.getPosition().y - e.getPosition().x;
    context.synth.beginEdit (held);
    context.touch (held);
    context.showValue (*this, held);
}

void Control::mouseDrag (const juce::MouseEvent& e)
{
    if (! dragging || held != param())
        return;
    const bool fine = e.mods.isShiftDown() || e.mods.isCommandDown();
    // Up and right are more. 200 pixels go from one end to the other.
    const int y = e.getPosition().y - e.getPosition().x;
    dragPosition = juce::jlimit (0.0f, 1.0f, dragPosition + float (lastY - y) / (fine ? 1600.0f : 200.0f));
    lastY = y;
    set (snapped (dragPosition, fine));
    context.showValue (*this, param());
}

void Control::mouseUp (const juce::MouseEvent&)
{
    if (! dragging)
        return;
    dragging = false;
    context.synth.endEdit (held);
    if (! hover)
        context.hideValue();
}

void Control::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (! e.mods.isPopupMenu())
    {
        setOnce (target().getDefaultValue());
        context.showValue (*this, param());
    }
}

void Control::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (dragging)
        return;
    auto& t = target();
    const float move = (std::abs (w.deltaY) > std::abs (w.deltaX) ? w.deltaY : -w.deltaX) * (w.isReversed ? -1.0f : 1.0f);
    if (move == 0)
        return;
    if (t.info.discrete() || (t.info.unit == Unit::times && t.info.exponential && t.info.max < 40))
    {
        // One step for each notch, also with a touchpad that sends many small moves.
        wheelLeft += move;
        if (std::abs (wheelLeft) < 0.12f)
            return;
        const float direction = wheelLeft > 0 ? 1.0f : -1.0f;
        wheelLeft = 0;
        if (t.info.discrete())
            setOnce (t.info.toPosition (t.real() + (t.info.unit == Unit::choice ? -direction : direction)), true);
        else
        {
            const float v = t.real(), grid = v + 0.01f * direction < 1 ? 0.125f : (v + 0.01f * direction < 4 ? 0.5f : 1.0f);
            setOnce (t.info.toPosition ((direction > 0 ? std::floor (v / grid + 0.001f) + 1 : std::ceil (v / grid - 0.001f) - 1) * grid), true);
        }
    }
    else
        setOnce (t.getValue() + move * (e.mods.isShiftDown() || e.mods.isCommandDown() ? 0.012f : 0.10f), true);
    context.showValue (*this, param());
}

void Control::showMenu()
{
    juce::PopupMenu m;
    const auto& info = target().info;
    m.addSectionHeader (utf8 (info.name));
    if (! info.discrete() || info.unit == Unit::whole)
        m.addItem (1, utf8 ("Skriv inn verdi…"));
    m.addItem (2, "Tilbake til " + utf8 (info.text (info.def)));
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withParentComponent (getParentComponent()),
                     [safe = juce::Component::SafePointer<Control> (this)] (int choice)
                     {
                         if (safe == nullptr) return;
                         if (choice == 1) safe->context.typeValue (safe->param());
                         if (choice == 2) safe->setOnce (safe->target().getDefaultValue());
                     });
}

//==============================================================================
Knob::Knob (Context& c, std::function<int()> p, float x, float y, std::function<const Images::Part&()> s, float g)
    : Control (c, std::move (p)), strip (std::move (s)), middle (x, y), grip (g)
{
    const auto& part = strip();
    setBounds (juce::Rectangle<float> (x + part.x, y + part.y, part.width, part.height).getSmallestIntegerContainer().expanded (1));
}

void Knob::paint (juce::Graphics& g)
{
    const auto& part = strip();
    const float scale = pixelScaleOf (g);
    // The front already shows its knobs in the middle, so the strips for those can wait until the window is up.
    const bool wait = part.width > 100 && target().getValue() == 0.5f && ! context.images.isReady (part);
    if (! wait)
        Images::draw (g, context.images.frame (part, juce::roundToInt (target().getValue() * float (part.frames - 1)), scale), part, middle.x + part.x, middle.y + part.y, getPosition(), scale);
    if (hover || dragging)
    {
        // A soft light on what the mouse can turn.
        const auto at = middle - getPosition().toFloat() - juce::Point<float> (0, grip * 0.28f);
        g.setGradientFill ({ juce::Colours::white.withAlpha (dragging ? 0.16f : 0.10f), at, juce::Colours::transparentWhite, at + juce::Point<float> (grip, 0), true });
        g.fillEllipse (juce::Rectangle<float> (2 * grip, 1.94f * grip).withCentre (at));
    }
}

bool Knob::hitTest (int x, int y)
{
    const auto at = middle - getPosition().toFloat() - juce::Point<float> (0, grip * 0.2f);
    return at.getDistanceFrom ({ float (x), float (y) }) < grip * 1.18f;
}

//==============================================================================
Tile::Tile (Context& c, std::function<int()> p, layout::Box b) : Control (c, std::move (p))
{
    setBounds (juce::Rectangle<float>::leftTopRightBottom (b.x0, b.y0, b.x1, b.y1).toNearestInt());
}

void Tile::paint (juce::Graphics& g)
{
    if (hover)
    {
        g.setColour (juce::Colour (0xfff4ffd0).withAlpha (0.28f));
        g.fillAll();
    }
    const auto text = context.textOf (param());
    const bool nothing = target().real() == 0 && (target().info.choices[0] == "Ingen" || target().info.choices[0] == "Av");
    const auto box = getBounds().toFloat();
    // The smaller letters are only for the narrowest displays.
    const float dot = Dots::widthOf (text, 2) <= box.getWidth() - 10 ? 2.0f : 1.75f;
    Dots d (g, getPosition());
    d.text (Dots::fit (text, box.getWidth() - 8, dot), box.getX() + 6, box.getCentreY() - 3.5f * dot, dot, nothing ? 0.4f : 1.0f);
}

void Tile::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
        return showMenu();
    context.touch (param());
    juce::PopupMenu m;
    const auto& info = target().info;
    const int now = int (target().real()), chosen = param();
    for (int i = 0; i < int (info.choices.size()); ++i)
    {
        if (heading != nullptr)
            if (const auto h = heading (i); h.isNotEmpty())
            {
                if (i > 8) m.addColumnBreak();
                m.addSectionHeader (h);
            }
        m.addItem (i + 1, utf8 (info.choices[size_t (i)]), true, i == now);
    }
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMinimumWidth (getWidth()).withParentComponent (getParentComponent()),
                     [safe = juce::Component::SafePointer<Tile> (this), chosen] (int choice)
                     {
                         if (safe != nullptr && choice > 0 && safe->param() == chosen)
                             safe->setOnce (safe->target().info.toPosition (float (choice - 1)));
                     });
}

//==============================================================================
Toggle::Toggle (Context& c, std::function<int()> p, float x, float y) : Control (c, std::move (p)), middle (x, y)
{
    setBounds (juce::Rectangle<float> (x - 24, y - 34, 48, 60).toNearestInt());
}

void Toggle::paint (juce::Graphics& g)
{
    const bool on = target().real() > 0.5f;
    const auto& part = parts::toggles[on ? 1 : 0];
    const float scale = pixelScaleOf (g);
    Images::draw (g, context.images.frame (part, 0, scale), part, middle.x + part.x, middle.y + part.y, getPosition(), scale);
}

void Toggle::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
        return showMenu();
    setOnce (target().real() > 0.5f ? 0.0f : 1.0f);
}

//==============================================================================
Bars::Bars (Context& c) : context (c)
{
    using namespace layout;
    setBounds (juce::Rectangle<float>::leftTopRightBottom (barX - 16, barTop - 18, barX + 15 * barPitch + 16, barBottom + 18).toNearestInt());
    setTitle ("Overtoner");
    setTooltip (utf8 ("Overtonene klossen er bygd av. Den første er grunntonen.\nHold museknappen nede og tegn på tvers"));
    drawn.fill (-1);
}

int Bars::barAt (float x) const { return juce::jlimit (0, numBars - 1, int (std::floor ((x + float (getX()) - layout::barX) / layout::barPitch + 0.5f))); }

void Bars::refresh()
{
    bool changed = drawnKloss != context.kloss;
    drawnKloss = context.kloss;
    for (int b = 0; b < numBars; ++b)
        if (const float v = context.synth.parameter (paramOf (b)).getValue(); v != drawn[size_t (b)])
        {
            drawn[size_t (b)] = v;
            changed = true;
        }
    if (changed)
        repaint();
}

void Bars::paint (juce::Graphics& g)
{
    using namespace layout;
    const float scale = pixelScaleOf (g);
    const auto& part = parts::caps[context.kloss];
    const auto& cap = context.images.frame (part, 0, scale);
    for (int b = 0; b < numBars; ++b)
    {
        const float v = context.synth.parameter (paramOf (b)).getValue();
        Images::draw (g, cap, part, barX + float (b) * barPitch + part.x, barBottom + (barTop - barBottom) * v + part.y, getPosition(), scale);
    }
}

void Bars::drawTo (const juce::MouseEvent& e)
{
    using namespace layout;
    const int bar = barAt (e.position.x);
    const float level = juce::jlimit (0.0f, 1.0f, (barBottom - (e.position.y + float (getY()))) / (barBottom - barTop));
    const int from = lastBar < 0 ? bar : lastBar;
    // The mouse can jump past bars, so fill in those in between.
    for (int b = from;; b += bar > from ? 1 : -1)
    {
        const float part = bar == from ? 1.0f : float (b - from) / float (bar - from);
        if (! std::exchange (touched[size_t (b)], true))
            context.synth.beginEdit (paramOf (b));
        if (b != from || bar == from || lastBar < 0)
            context.synth.turn (paramOf (b), lastBar < 0 ? level : lastLevel + (level - lastLevel) * part);
        if (b == bar)
            break;
    }
    lastBar = bar;
    lastLevel = level;
    context.touch (paramOf (bar));
    context.showValue (*this, paramOf (bar));
    refresh();
}

void Bars::endGestures()
{
    for (int b = 0; b < numBars; ++b)
        if (std::exchange (touched[size_t (b)], false))
            context.synth.endEdit (paramOf (b));
    lastBar = -1;
}

void Bars::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
    {
        const int param = paramOf (barAt (e.position.x));
        juce::PopupMenu m;
        m.addSectionHeader (utf8 (params()[size_t (param)].name));
        m.addItem (1, utf8 ("Skriv inn verdi…"));
        m.addSeparator();
        m.addItem (2, "Bare grunntonen");
        m.addItem (3, "Alle opp");
        m.addItem (4, "Bare odde");
        m.addItem (5, "Orgel");
        m.showMenuAsync (juce::PopupMenu::Options().withParentComponent (getParentComponent()), [safe = juce::Component::SafePointer<Bars> (this), param] (int choice)
        {
            if (safe == nullptr || choice == 0) return;
            if (choice == 1) return safe->context.typeValue (param);
            static constexpr float organ[numBars] { 0.95f, 0.85f, 0.7f, 0.6f, 0, 0.45f, 0, 0.5f };
            const auto from = safe->context.synth.current().values;
            auto values = from;
            for (int b = 0; b < numBars; ++b)
                values[size_t (safe->paramOf (b))] = choice == 2 ? (b == 0 ? 1.0f : 0.0f) : (choice == 3 ? 1.0f : (choice == 4 ? (b % 2 == 0 ? 1.0f : 0.0f) : organ[b]));
            safe->context.synth.change ("overtonene", from, values);
        });
        return;
    }
    lastBar = -1;
    drawTo (e);
}

void Bars::mouseDrag (const juce::MouseEvent& e)    { if (lastBar >= 0) drawTo (e); }
void Bars::mouseUp (const juce::MouseEvent&)        { endGestures(); context.hideValue(); }

void Bars::mouseDoubleClick (const juce::MouseEvent& e)
{
    const int param = paramOf (barAt (e.position.x));
    context.synth.turnOnce (param, context.synth.parameter (param).getDefaultValue());
    refresh();
}

void Bars::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (lastBar >= 0)
        return;
    const int param = paramOf (barAt (e.position.x));
    context.synth.turnOnce (param, context.synth.parameter (param).getValue() + w.deltaY * (w.isReversed ? -0.1f : 0.1f), true);
    context.touch (param);
    context.showValue (*this, param);
    refresh();
}

//==============================================================================
PictureButton::PictureButton (Context& c, layout::Box b, const Images::Part& p, juce::String k, std::vector<Ink> i)
    : context (c), pressed (p), key (std::move (k)), ink (std::move (i))
{
    setBounds (juce::Rectangle<float>::leftTopRightBottom (b.x0, b.y0 - 8, b.x1, b.y1 + 2).toNearestInt());
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

void PictureButton::refresh()
{
    if (const bool down = held || (isDown != nullptr && isDown()); down != drawnDown)
    {
        drawnDown = down;
        repaint();
    }
}

void PictureButton::paint (juce::Graphics& g)
{
    drawnDown = held || (isDown != nullptr && isDown());
    if (drawnDown)
    {
        const float scale = pixelScaleOf (g);
        Images::draw (g, context.images.page (pressed, key, ink, scale), pressed, pressed.x, pressed.y, getPosition(), scale);
    }
    else if (hover)
    {
        g.setColour (juce::Colours::white.withAlpha (0.10f));
        const auto box = getLocalBounds().toFloat().withTrimmedTop (4).withTrimmedBottom (4).reduced (2, 0);
        round ? g.fillEllipse (box.reduced (box.getWidth() * 0.09f)) : g.fillRoundedRectangle (box, 6);
    }
}

void PictureButton::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
    {
        if (onRightClick != nullptr) onRightClick();
        return;
    }
    held = true;
    refresh();
}

void PictureButton::mouseUp (const juce::MouseEvent& e)
{
    if (! std::exchange (held, false))
        return;
    refresh();
    if (contains (e.getPosition()) && onClick != nullptr)
        onClick();
}

//==============================================================================
UndoButton::UndoButton (Context& c, bool r, float x, float y) : context (c), redo (r), at (x, y)
{
    setBounds (juce::Rectangle<float> (x - width / 2, y - height / 2, width, height).toNearestInt());
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
    setTitle (redo ? utf8 ("Gjør om igjen") : juce::String ("Angre"));
    setTooltip (getTitle());
}

void UndoButton::refresh()
{
    if (auto now = redo ? context.synth.nextRedo() : context.synth.nextUndo(); now != next)
    {
        next = std::move (now);
        setTooltip (next.isEmpty() ? getTitle() : getTitle() + ": " + next + (redo ? "\nCtrl+Y" : "\nCtrl+Z"));
        repaint();
    }
}

void UndoButton::mouseUp (const juce::MouseEvent& e)
{
    if (contains (e.getPosition()) && ! e.mods.isPopupMenu())
        context.undo (redo);
}

void UndoButton::paint (juce::Graphics& g)
{
    // An arrow that turns back, 7 dots wide.
    static constexpr int rows[] { 0b0010000, 0b0110000, 0b1111100, 0b0110010, 0b0010001, 0b0000001, 0b0011110 };
    const float strength = next.isEmpty() ? 0.25f : 1.0f;
    Dots d (g, getPosition());
    const float x = at.x - 12, y = at.y - 11;
    if (hover && next.isNotEmpty())
        d.block (x + 2, y + 2, 20, 18, 0.1f);
    d.block (x + 2, y, 20, 2, strength); d.block (x + 2, y + 20, 20, 2, strength);
    d.block (x, y + 2, 2, 18, strength); d.block (x + 22, y + 2, 2, 18, strength);
    for (int row = 0; row < 7; ++row)
        for (int column = 0; column < 7; ++column)
            if (rows[row] >> (redo ? column : 6 - column) & 1)
                d.block (x + 5 + float (column) * 2, y + 4 + float (row) * 2, 2, 2, strength);
}

//==============================================================================
PaperLook::PaperLook (Images& i) : images (i) {}

void PaperLook::drawPopupMenuBackground (juce::Graphics& g, int w, int h)
{
    g.fillAll (juce::Colour (0xfff3ecd8));
    g.setColour (juce::Colour (0xff6f6552));
    g.drawRect (0, 0, w, h);
}

void PaperLook::getIdealPopupMenuItemSize (const juce::String& text, bool separator, int, int& w, int& h)
{
    w = separator ? 50 : juce::GlyphArrangement::getStringWidthInt (getPopupMenuFont(), text) + 44;
    h = separator ? 9 : 25;
}

void PaperLook::drawPopupMenuItem (juce::Graphics& g, const juce::Rectangle<int>& area, bool separator, bool active, bool lit, bool ticked, bool, const juce::String& text, const juce::String&, const juce::Drawable*, const juce::Colour*)
{
    if (separator)
    {
        g.setColour (juce::Colour (0x406f6552));
        g.fillRect (area.reduced (10, 0).withSizeKeepingCentre (area.getWidth() - 20, 1));
        return;
    }
    if (lit && active)
    {
        // Yellow marker pen.
        g.setColour (juce::Colour (0xffffd94a).withAlpha (0.75f));
        g.fillRoundedRectangle (area.toFloat().reduced (6, 2), 3);
    }
    g.setColour (juce::Colour (0xff1b1a1c).withAlpha (active ? 1.0f : 0.45f));
    if (ticked)
        g.fillEllipse (juce::Rectangle<float> (7, 7).withCentre ({ float (area.getX()) + 14, float (area.getCentreY()) }));
    g.setFont (getPopupMenuFont());
    g.drawText (text, area.withTrimmedLeft (26).withTrimmedRight (6), juce::Justification::centredLeft);
}

void PaperLook::drawPopupMenuSectionHeader (juce::Graphics& g, const juce::Rectangle<int>& area, const juce::String& text)
{
    g.setColour (juce::Colour (0xffa8391f));
    g.setFont (images.marker (18));
    g.drawText (text, area.withTrimmedLeft (10), juce::Justification::centredLeft);
}

juce::TextLayout PaperLook::tooltipLayout (const juce::String& text) const
{
    juce::AttributedString s;
    s.setWordWrap (juce::AttributedString::byWord);
    s.append (text.upToFirstOccurrenceOf ("\n", false, false), images.marker (18), juce::Colour (0xffa8391f));
    if (text.containsChar ('\n'))
        s.append (text.fromFirstOccurrenceOf ("\n", true, false), images.marker (17), juce::Colour (0xff1b1a1c));
    juce::TextLayout l;
    l.createLayout (s, 300);
    return l;
}

juce::Rectangle<int> PaperLook::getTooltipBounds (const juce::String& text, juce::Point<int> at, juce::Rectangle<int> area)
{
    const auto l = tooltipLayout (text);
    const int w = int (std::ceil (l.getWidth())) + 20, h = int (std::ceil (l.getHeight())) + 14;
    return juce::Rectangle<int> (at.x > area.getCentreX() ? at.x - w - 14 : at.x + 20, at.y > area.getCentreY() ? at.y - h - 8 : at.y + 18, w, h).constrainedWithin (area);
}

void PaperLook::drawTooltip (juce::Graphics& g, const juce::String& text, int w, int h)
{
    drawPopupMenuBackground (g, w, h);
    tooltipLayout (text).draw (g, juce::Rectangle<float> (10, 7, float (w) - 20, float (h) - 14));
}

void PaperLook::drawCornerResizer (juce::Graphics& g, int w, int h, bool over, bool dragging)
{
    g.setColour (juce::Colour (0xfff2ead8).withAlpha (over || dragging ? 0.9f : 0.35f));
    for (int i = 1; i <= 3; ++i)
        for (int j = 1; j <= i; ++j)
            g.fillEllipse (juce::Rectangle<float> (2.4f, 2.4f).withCentre ({ float (w) - 4.5f * float (4 - i), float (h) - 4.5f * float (j) }));
}
}
