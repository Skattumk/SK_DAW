// SPDX-License-Identifier: AGPL-3.0-only
#include "Inside.h"

namespace surr::ui
{
using namespace layout;

namespace
{
const juce::Colour ink { 0xff1b1a1c }, paint { 0xfff4eddd };
constexpr float labelDrop = 38, labelSize = 18;

template <typename Tapes, typename Notes, typename Knobs, typename Tiles, typename Toggles>
void write (std::vector<Ink>& v, const Tapes& tapes, const Notes& notes, const Knobs& knobs, const Tiles& tiles, const Toggles& toggles, bool light = false)
{
    for (const auto& t : tapes)  v.push_back ({ utf8 (t.text), t.x, t.y + 0.5f, t.size * 1.15f, t.angle });
    for (const auto& n : notes)  v.push_back ({ utf8 (n.text), n.x, n.y, n.size * 1.15f, 0, ink, n.width });
    for (const auto& k : knobs)  if (k.label[0] != 0) v.push_back ({ utf8 (k.label), k.x, k.y + (k.large ? 51 : labelDrop), labelSize, 0, light && k.x < 870 && k.y < 350 ? paint : ink });
    for (const auto& t : tiles)  if (t.label[0] != 0) v.push_back ({ utf8 (t.label), 0.5f * (t.box.x0 + t.box.x1), t.box.y1 + 16, labelSize, 0, light && t.box.x1 < 690 ? paint : ink });
    for (const auto& t : toggles) v.push_back ({ utf8 (t.label), t.x, t.y + 40, labelSize });
}

/** The three buttons at the top. */
void writeTabs (std::vector<Ink>& v, float shift)
{
    static constexpr const char* names[] { "KLOSSER", "FORM", "LEDNINGER" };
    for (size_t i = 0; i < 3; ++i)
        v.push_back ({ names[i], 0.5f * (tabs[i].x0 + tabs[i].x1), 0.5f * (tabs[i].y0 + tabs[i].y1) - 3 + shift, 21 });
}

void writeBlocks (std::vector<Ink>& v, float shift)
{
    for (int i = 0; i < numOps; ++i)
        v.push_back ({ "KLOSS " + juce::String (i + 1), 0.5f * (blocks[size_t (i)].x0 + blocks[size_t (i)].x1), 0.5f * (blocks[size_t (i)].y0 + blocks[size_t (i)].y1) - 5 + shift, 25, 0, i == 1 || i == 3 ? ink : paint });
}

void writeModes (std::vector<Ink>& v, float shift)
{
    v.push_back ({ "FM", 0.5f * (modes[0].x0 + modes[0].x1), 113 + shift, 21 });
    v.push_back ({ "RING", 0.5f * (modes[1].x0 + modes[1].x1), 113 + shift, 21 });
}

std::vector<Ink> trayInk (int index)
{
    std::vector<Ink> v;
    v.push_back ({ "UNDER LOKKET", 134, 50.5f, 28, -1.2f });
    writeTabs (v, 0);
    if (index == 0)
    {
        write (v, klosser::tapes, klosser::notes, klosser::knobs, klosser::tiles, klosser::toggles);
        writeBlocks (v, 0);
        writeModes (v, 0);
        for (int i = 0; i < numBars; ++i)
            v.push_back ({ i == numBars - 1 ? "16+" : juce::String (i + 1), barX + float (i) * barPitch, barBottom + 22, 16 });
        for (int i = 0; i < numOps; ++i)
        {
            v.push_back ({ juce::String (i + 1), matrixX + float (i) * matrixDx, 151.5f, 19, 0, i == 1 || i == 3 ? ink : paint });
            v.push_back ({ juce::String (i + 1), 728, matrixY + float (i) * matrixDy - 1.5f, 19, 0, i == 1 || i == 3 ? ink : paint });
        }
        v.push_back ({ "UT", matrixX + 4 * matrixDx, 153.5f, 20, 1.5f });
    }
    else if (index == 1)
        write (v, form::tapes, form::notes, form::knobs, form::tiles, form::toggles);
    else
        write (v, ledninger::tapes, ledninger::notes, ledninger::knobs, ledninger::tiles, ledninger::toggles, true);
    return v;
}

//==============================================================================
/** The name and value of what was touched last, or the name of the sound. */
class TopDisplay : public Graph
{
public:
    explicit TopDisplay (Context& c) : Graph (c, topDisplay) {}
    void refresh() override
    {
        const auto wanted = lines();
        if (wanted != shown) { shown = wanted; repaint(); }
    }
    void paint (juce::Graphics& g) override
    {
        Dots d (g, getPosition());
        const float room = box().getWidth() - 12 - 72;       // the undo buttons are at the end
        d.text (Dots::fit (shown[0], room), topDisplay.x0 + 12, 31, 2, 0.7f);
        d.text (Dots::fit (shown[1], room), topDisplay.x0 + 12, 53);
    }
private:
    void inputs (std::vector<float>&) const override {}
    juce::StringArray lines() const
    {
        if (context.telling() && context.touched >= 0)
            return { utf8 (context.synth.parameter (context.touched).info.name), context.textOf (context.touched) };
        if (context.telling())
            return { "SURR", context.message };
        const auto p = context.synth.current();
        return { utf8 (p.category) + (context.synth.edited() ? "  (endret)" : ""), utf8 (p.name) };
    }
    juce::StringArray shown;
};

/** One round of the waveform, and the partials it is made of. */
class WaveGraph : public Graph
{
public:
    WaveGraph (Context& c, Box b) : Graph (c, b), level (size_t (maxHarmonic + 1))
    {
        setTooltip (utf8 ("Øverst bølgen til klossen, nederst overtonene den er bygd av"));
    }
    void inputs (std::vector<float>& v) const override
    {
        v.push_back (float (context.kloss));
        v.push_back (at (P::op (context.kloss, P::type)));
        for (int i = P::tilt; i <= P::skew; ++i) v.push_back (at (P::op (context.kloss, i)));
        for (int i = 0; i < numBars; ++i)        v.push_back (at (P::bar (context.kloss, i)));
    }
    void paint (juce::Graphics& g) override
    {
        Values values = defaultValues();
        for (int i = 0; i < P::opStride; ++i)
            values[size_t (P::op (context.kloss, i))] = value (P::op (context.kloss, i));
        const auto recipe = Recipe::from (values, context.kloss);
        recipe.levels (level.data());
        const float shade = value (P::op (context.kloss, P::sharp)) * float (numShades - 1);
        const bool noise = value (P::op (context.kloss, P::type)) > 0.5f;
        const auto b = box();
        const int columns = int (b.getWidth() / 2);
        std::vector<float> y;
        float most = 0.01f;
        if (noise)
        {
            juce::Random r (4);
            for (int i = 0; i < columns; ++i) y.push_back (r.nextFloat() * 2 - 1);
            most = 1;
        }
        else
            for (int i = 0; i < columns; ++i)
            {
                float sum = 0;
                for (int h = 1; h <= 40; ++h)
                    if (level[size_t (h)] > 0.002f)
                        sum += level[size_t (h)] * shadeGain (shade, float (h)) * std::sin (6.2831853f * float (h) * float (i) / float (columns));
                y.push_back (sum);
                most = std::max (most, std::abs (sum));
            }
        const float middle = b.getY() + 34;
        for (auto& v : y) v = middle - 28 * v / most;
        Dots d (g, getPosition());
        d.curve (y, b.getX(), 2, middle, true);
        const float stretch = value (P::op (context.kloss, P::stretch)), skew = value (P::op (context.kloss, P::skew));
        const float floor = b.getBottom() - 4;
        for (int h = 1; h <= 40; ++h)
        {
            const float x = noise ? float (h) : partialRatio (h, stretch, skew, 0);
            if (x > 40) break;
            const float db = noise ? -14.0f : 20 * std::log10 (level[size_t (h)] * shadeGain (shade, float (h)) + 1.0e-5f);
            const float tall = juce::jlimit (1.0f, 58.0f, 58 * (1 + db / 48));
            d.block (b.getX() + (x - 0.6f) * b.getWidth() / 40.5f, floor - tall, 2, tall, tall > 1 ? 1.0f : 0.3f);
        }
    }
private:
    std::vector<float> level;
};

/** Attack, decay, sustain and release, with corners that can be dragged. */
class EnvelopeGraph : public Graph
{
public:
    EnvelopeGraph (Context& c, Box b, std::function<int()> f) : Graph (c, b), first (std::move (f))
    {
        setTooltip (utf8 ("Dra i hjørnene.\nSom regel er det raskere enn å skru"));
    }
    void inputs (std::vector<float>& v) const override { for (int i = 0; i < 4; ++i) v.push_back (at (first() + i)); }
    void paint (juce::Graphics& g) override
    {
        const auto b = box();
        const auto c = corners();
        std::vector<float> y;
        for (float x = b.getX(); x < b.getRight(); x += 2)
        {
            const float s = c[1].y;
            const auto fall = [] (float t) { return (std::exp (-4 * t) - 0.018f) / 0.982f; };
            if (x < c[0].x)       y.push_back (b.getBottom() - (b.getBottom() - c[0].y) * (x - b.getX()) / std::max (1.0f, c[0].x - b.getX()));
            else if (x < c[1].x)  y.push_back (s + (c[0].y - s) * fall ((x - c[0].x) / std::max (1.0f, c[1].x - c[0].x)));
            else if (x < c[2].x)  y.push_back (s);
            else                  y.push_back (b.getBottom() - (b.getBottom() - s) * fall (juce::jlimit (0.0f, 1.0f, (x - c[2].x) / std::max (1.0f, c[3].x - c[2].x))));
        }
        for (auto& v : y) v = juce::jlimit (b.getY(), b.getBottom() - 2, v);
        Dots d (g, getPosition());
        d.curve (y, b.getX(), 2, b.getBottom() - 1, true);
        for (int i : { 0, 1, 3 })
        {
            const auto p = c[size_t (i)];
            const float r = grabbed == i ? 5.0f : 3.5f;
            d.block (juce::jlimit (b.getX(), b.getRight() - 2 * r, p.x - r), juce::jlimit (b.getY(), b.getBottom() - 2 * r, p.y - r), 2 * r, 2 * r);
        }
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        const auto c = corners();
        const auto p = e.position + getPosition().toFloat();
        grabbed = 0;
        for (int i : { 1, 3 })
            if (p.getDistanceSquaredFrom (c[size_t (i)]) < p.getDistanceSquaredFrom (c[size_t (grabbed)]))
                grabbed = i;
        base = first();
        for (int i : used()) context.synth.beginEdit (base + i);
        offset = c[size_t (grabbed)] - p;
        repaint();
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (grabbed < 0) return;
        const auto b = box();
        const auto c = corners();
        const auto p = e.position + getPosition().toFloat() + offset;
        const auto put = [&] (int i, float v) { context.synth.turn (base + i, v); context.touch (base + i); };
        const float third = 0.30f * b.getWidth();
        if (grabbed == 0) put (0, (p.x - b.getX()) / third);
        if (grabbed == 1) { put (2, 1 - (p.y - b.getY() - 4) / (b.getHeight() - 6)); put (1, (p.x - c[0].x) / third); }
        if (grabbed == 3) put (3, (p.x - c[2].x) / (0.26f * b.getWidth()));
    }
    void mouseUp (const juce::MouseEvent&) override
    {
        if (grabbed < 0) return;
        for (int i : used()) context.synth.endEdit (base + i);
        grabbed = -1;
        repaint();
    }
private:
    std::vector<int> used() const { return grabbed == 0 ? std::vector<int> { 0 } : (grabbed == 1 ? std::vector<int> { 1, 2 } : std::vector<int> { 3 }); }
    std::array<juce::Point<float>, 4> corners() const
    {
        const auto b = box();
        const float third = 0.30f * b.getWidth(), top = b.getY() + 4;
        const float a = b.getX() + at (first()) * third, d = a + at (first() + 1) * third;
        const float s = top + (1 - at (first() + 2)) * (b.getHeight() - 6), r = d + 0.13f * b.getWidth();
        return { { { a, top }, { d, s }, { r, s }, { r + at (first() + 3) * 0.26f * b.getWidth(), b.getBottom() - 2 } } };
    }
    std::function<int()> first;
    int grabbed = -1, base = 0;
    juce::Point<float> offset;
};

/** What the filter lets through. Dragging moves the cutoff and the resonance. */
class FilterGraph : public Graph
{
public:
    FilterGraph (Context& c, Box b) : Graph (c, b) { setTooltip (utf8 ("Bortover er Cutoff, oppover er Resonans")); }
    void inputs (std::vector<float>& v) const override { for (int i = 0; i < 3; ++i) v.push_back (at (P::filter + i)); }
    void paint (juce::Graphics& g) override
    {
        const auto b = box();
        const int type = int (value (P::filter + P::filterType));
        const float cutoff = value (P::filter + P::cutoff), res = value (P::filter + P::resonance);
        std::vector<float> y;
        for (float x = b.getX(); x < b.getRight(); x += 2)
        {
            const float hz = 20 * std::pow (1000.0f, (x - b.getX()) / b.getWidth());
            const float db = 20 * std::log10 (response (type, hz, cutoff, res) + 1.0e-4f);
            y.push_back (juce::jlimit (b.getY(), b.getBottom() - 2, b.getY() + b.getHeight() * (0.32f - db / 60)));
        }
        Dots d (g, getPosition());
        for (int f : { 100, 1000, 10000 })
        {
            const float x = b.getX() + b.getWidth() * std::log10 (float (f) / 20) / 3;
            for (float at = b.getY(); at < b.getBottom(); at += 6) d.block (x, at, 1, 2, 0.3f);
            d.text (f < 1000 ? "100" : (f < 10000 ? "1k" : "10k"), f < 10000 ? x + 4 : x - 38, b.getY() + 2, 2, 0.4f);
        }
        d.curve (y, b.getX(), 2, b.getBottom(), true);
        if (type == filterOff)
        {
            const auto text = utf8 ("Filteret er av");
            d.text (text, b.getCentreX() - Dots::widthOf (text) / 2, b.getCentreY() + 26);
        }
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        dragging = true;
        for (int p : { P::cutoff, P::resonance }) context.synth.beginEdit (P::filter + p);
        startRes = at (P::filter + P::resonance);
        mouseDrag (e);
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! dragging) return;
        const auto b = box();
        context.synth.turn (P::filter + P::resonance, startRes - float (e.getDistanceFromDragStartY()) / b.getHeight());
        context.synth.turn (P::filter + P::cutoff, (e.position.x + float (getX()) - b.getX()) / b.getWidth());
        context.touch (P::filter + P::cutoff);
    }
    void mouseUp (const juce::MouseEvent&) override
    {
        if (std::exchange (dragging, false))
            for (int p : { P::cutoff, P::resonance }) context.synth.endEdit (P::filter + p);
    }
private:
    static float response (int type, float hz, float cutoff, float res)
    {
        const float open = (1 - res) * std::sqrt (1 - res);
        const auto two = [] (float x, float k, int kind)
        {
            const float re = 1 - x * x, im = k * x, size = std::sqrt (re * re + im * im) + 1.0e-6f;
            return (kind == 0 ? 1.0f : (kind == 1 ? k * x : (kind == 2 ? x * x : std::abs (re)))) / size;
        };
        const float x = hz / cutoff, k = 0.05f + 1.364f * open;
        switch (type)
        {
            case filterOff: return 1;
            case lowPass24: return two (x, 1.848f - 0.6f * res, 0) * two (x, 0.05f + 0.715f * open, 0);
            case lowPass12: return two (x, k, 0);
            case bandPass:  return two (x, k, 1);
            case highPass:  return two (x, k, 2);
            case notch:     return two (x, k, 3);
            default: break;
        }
        // The same vowels as in the engine, near enough for a picture.
        static constexpr float f[5][3] { { 310, 760, 2300 }, { 520, 900, 2450 }, { 730, 1150, 2500 }, { 500, 1850, 2550 }, { 280, 2250, 3050 } };
        const float at = juce::jlimit (0.0f, 3.999f, 4 * std::log10 (cutoff / 20) / 3);
        const int a = int (at);
        float sum = 0.03f;
        for (int i = 0; i < 3; ++i)
            sum += two (hz / (f[a][i] * std::pow (f[a + 1][i] / f[a][i], at - float (a))), 0.32f - 0.24f * res, 1) * (i == 0 ? 1.0f : (i == 1 ? 0.8f : 0.45f));
        return sum;
    }
    bool dragging = false;
    float startRes = 0;
};

class LfoGraph : public Graph
{
public:
    LfoGraph (Context& c, Box b, int f) : Graph (c, b), first (f) { setTooltip ("Formen LFO-en svinger i"); }
    void inputs (std::vector<float>& v) const override { v.push_back (at (first + P::shape)); v.push_back (at (first + P::depth)); v.push_back (at (first + P::fade)); }
    void paint (juce::Graphics& g) override
    {
        const auto b = box();
        const int shape = int (value (first + P::shape)), columns = int (b.getWidth() / 2);
        const float depth = 0.12f + 0.88f * value (first + P::depth), fade = value (first + P::fade) / 5000;
        juce::Random r (11);
        std::array<float, 12> steps;
        for (auto& s : steps) s = r.nextFloat() * 2 - 1;
        std::vector<float> y;
        for (int i = 0; i < columns; ++i)
        {
            const float t = float (i) / float (columns), cycles = t * (shape >= 5 ? 8.0f : 2.0f);
            Lfo l;
            l.phase = cycles - std::floor (cycles);
            l.held = steps[size_t (cycles)]; l.nextHeld = steps[size_t (cycles) + 1];
            y.push_back (b.getCentreY() - l.value (shape) * depth * (fade < 0.001f ? 1 : std::min (1.0f, t / (0.1f + 1.4f * std::cbrt (fade)))) * (b.getHeight() * 0.5f - 6));
        }
        Dots d (g, getPosition());
        for (float x = b.getX(); x < b.getRight(); x += 6) d.block (x, b.getCentreY(), 2, 1, 0.3f);
        d.curve (y, b.getX(), 2, b.getCentreY(), false);
    }
private:
    int first;
};

/** What comes out of the synth right now, large. */
class Scope : public Graph
{
public:
    Scope (Context& c, Box b) : Graph (c, b) { setTooltip (utf8 ("Det som kommer ut akkurat nå")); }
    void inputs (std::vector<float>&) const override {}
    void refresh() override
    {
        const bool loud = context.synth.synth.outputLevel() > 0.0005f;
        if (loud || wasLoud) repaint();
        wasLoud = loud;
    }
    void paint (juce::Graphics& g) override
    {
        const auto b = box();
        std::array<float, Synth::scopeSize> wave;
        context.synth.synth.copyScope (wave.data(), int (wave.size()));
        const int columns = int (b.getWidth() / 2);
        size_t start = 0;
        const size_t last = wave.size() - size_t (columns * 2) - 2;
        while (start < last && ! (wave[start] <= 0 && wave[start + 1] > 0)) ++start;
        std::vector<float> y;
        for (int i = 0; i < columns; ++i)
            y.push_back (b.getCentreY() - juce::jlimit (-1.0f, 1.0f, 1.3f * wave[start + size_t (2 * i)]) * (b.getHeight() * 0.5f - 4));
        Dots d (g, getPosition());
        for (float x = b.getX(); x < b.getRight(); x += 8) d.block (x, b.getCentreY(), 2, 1, 0.3f);
        d.curve (y, b.getX(), 2, b.getCentreY(), false);
    }
private:
    bool wasLoud = false;
};
}

//==============================================================================
Graph::Graph (Context& c, Box b) : context (c)
{
    setBounds (juce::Rectangle<float>::leftTopRightBottom (b.x0, b.y0, b.x1, b.y1).toNearestInt());
}

void Graph::refresh()
{
    now.clear();
    inputs (now);
    if (now != seen)
    {
        std::swap (now, seen);
        repaint();
    }
}

//==============================================================================
Tray::Tray (Context& c, int index) : Page (c, parts::trays[index], trayInk (index))
{
    addCommon (index);
    if (index == 0) addKlosser();
    if (index == 1) addForm();
    if (index == 2) addWires();
}

template <size_t knobs, size_t tiles, size_t toggles>
void Tray::addParts (const std::array<layout::Knob, knobs>& k, const std::array<layout::Tile, tiles>& t, const std::array<layout::Toggle, toggles>& s)
{
    for (const auto& p : k)
    {
        const bool own = p.param[0] == 'k' && p.param[1] == '_';
        add<ui::Knob> (context, [this, id = p.param] { return context.find (id); }, p.x, p.y,
                       [this, own, large = p.large]() -> const Images::Part& { return large ? parts::largeKnob : parts::smallKnobs[own ? context.kloss : 4]; }, p.large ? 30.0f : 20.0f);
    }
    for (const auto& p : t) add<ui::Tile> (context, [this, id = p.param] { return context.find (id); }, p.box);
    for (const auto& p : s) add<ui::Toggle> (context, [this, id = p.param] { return context.find (id); }, p.x, p.y);
}

void Tray::addCommon (int index)
{
    graphs.push_back (&add<TopDisplay> (context));
    add<UndoButton> (context, false, topDisplay.x1 - 56, 0.5f * (topDisplay.y0 + topDisplay.y1));
    add<UndoButton> (context, true, topDisplay.x1 - 24, 0.5f * (topDisplay.y0 + topDisplay.y1));
    std::vector<Ink> pressed;
    writeTabs (pressed, 2.7f);
    static constexpr const char* hints[] { "Klossene lyden er bygd av, og hvordan de påvirker hverandre", "Filter, konvolutter og LFO", "Hva som styrer hva, og effektene" };
    for (int i = 0; i < 3; ++i)
    {
        auto& b = add<PictureButton> (context, tabs[size_t (i)], parts::tabsDown, "tabs", pressed);
        b.isDown = [i, index] { return i == index; };
        b.onClick = [this, i] { if (onTab) onTab (i); };
        b.setTooltip (utf8 (hints[i]));
        b.setTitle (utf8 (hints[i]));
    }
    auto& lid = add<PictureButton> (context, Box { innerLidX - 34, innerLidY - 28, innerLidX + 34, innerLidY + 30 }, parts::innerLidDown, "lid2", std::vector<Ink>());
    lid.round = true;
    lid.setTooltip (utf8 ("Lokket på igjen"));
    lid.setTitle (utf8 ("Lokket på"));
    lid.onClick = [this] { if (onLid) onLid(); };
}

void Tray::addKlosser()
{
    std::vector<Ink> pressed;
    writeBlocks (pressed, 4.3f);
    for (int i = 0; i < numOps; ++i)
    {
        auto& b = add<PictureButton> (context, blocks[size_t (i)], parts::blocksDown, "blocks", pressed);
        b.isDown = [this, i] { return context.kloss == i; };
        b.onClick = [this, i] { context.kloss = i; refresh(); };
        b.onRightClick = [this, i, &b] { klossMenu (i, b); };
        b.setTooltip ("Velg kloss " + juce::String (i + 1) + utf8 (".\nAlt med samme farge gjelder den. Høyreklikk for å kopiere"));
        b.setTitle ("Kloss " + juce::String (i + 1));
    }
    std::vector<Ink> modeInk;
    writeModes (modeInk, 2.2f);
    for (int i = 0; i < 2; ++i)
    {
        auto& b = add<PictureButton> (context, modes[size_t (i)], parts::modesDown, "modes", modeInk);
        b.isDown = [this, i] { return context.ringing == (i == 1); };
        b.onClick = [this, i] { context.ringing = i == 1; refresh(); };
        b.setTooltip (utf8 (i == 0 ? "FM: klossene vrir på tonehøyden til hverandre" : "Ring: klossene ganges med hverandre"));
        b.setTitle (i == 0 ? "FM" : "Ring");
    }
    bars = &add<Bars> (context);
    for (const auto& s : klosser::screens)
        if (juce::String (s.name) == "wave") graphs.push_back (&add<WaveGraph> (context, s.box));
        else                                 graphs.push_back (&add<EnvelopeGraph> (context, s.box, [this] { return P::op (context.kloss, P::attack); }));
    for (int from = 0; from < numOps; ++from)
    {
        const auto strip = [from]() -> const Images::Part& { return parts::smallKnobs[from]; };
        const float y = matrixY + float (from) * matrixDy;
        for (int to = 0; to < numOps; ++to)
            add<ui::Knob> (context, [this, from, to] { return (context.ringing ? P::ring : P::fm) + from * numOps + to; }, matrixX + float (to) * matrixDx, y, strip, 20.0f);
        add<ui::Knob> (context, [from] { return P::op (from, P::out); }, matrixX + 4 * matrixDx, y, strip, 20.0f);
    }
    addParts (klosser::knobs, klosser::tiles, klosser::toggles);
}

void Tray::klossMenu (int index, juce::Component& tab)
{
    // What was copied can be pasted in every SURR in the program.
    static std::optional<std::array<float, P::opStride>> copied;
    static int copiedFrom = 0;
    const auto name = "kloss " + juce::String (index + 1);
    juce::PopupMenu m;
    m.addSectionHeader ("Kloss " + juce::String (index + 1));
    m.addItem (1, "Kopier " + name);
    m.addItem (2, copied ? "Lim inn kloss " + juce::String (copiedFrom + 1) + " her" : juce::String ("Lim inn"), copied.has_value());
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (tab).withParentComponent (this), [safe = juce::Component::SafePointer<Tray> (this), index, name] (int choice)
    {
        if (safe == nullptr || choice == 0) return;
        auto& c = safe->context;
        auto values = c.synth.current().values;
        if (choice == 1)
        {
            copied.emplace();
            copiedFrom = index;
            for (int i = 0; i < P::opStride; ++i) (*copied)[size_t (i)] = values[size_t (P::op (index, i))];
            c.say ("Kopierte " + name + utf8 (". Høyreklikk på en annen for å lime inn"));
        }
        else if (copied)
        {
            const auto from = values;
            for (int i = 0; i < P::opStride; ++i) values[size_t (P::op (index, i))] = (*copied)[size_t (i)];
            c.synth.change ("innliming i " + name, from, values);
            c.kloss = index;
            c.say ("Limte inn i " + name);
            safe->refresh();
        }
    });
}

void Tray::addForm()
{
    static constexpr int envelopes[] { P::ampEnv, P::env1, P::env2 };
    int e = 0, l = 0;
    for (const auto& s : form::screens)
        if (s.name[0] == 'f')      graphs.push_back (&add<FilterGraph> (context, s.box));
        else if (s.name[0] == 'e') { const int first = envelopes[e++]; graphs.push_back (&add<EnvelopeGraph> (context, s.box, [first] { return first; })); }
        else                       graphs.push_back (&add<LfoGraph> (context, s.box, l++ == 0 ? P::lfo1 : P::lfo2));
    addParts (form::knobs, form::tiles, form::toggles);
}

void Tray::addWires()
{
    for (int i = 0; i < numSlots; ++i)
    {
        const float y = slotY + float (i) * slotDy;
        add<ui::Tile> (context, [i] { return P::slot (i, 0); }, Box { sourceLeft, y - 13, sourceRight, y + 13 });
        add<ui::Knob> (context, [i] { return P::slot (i, 2); }, slotKnobX, y, []() -> const Images::Part& { return parts::smallKnobs[4]; }, 20.0f);
        auto& to = add<ui::Tile> (context, [i] { return P::slot (i, 1); }, Box { targetLeft, y - 13, targetRight, y + 13 });
        to.heading = [] (int choice)
        {
            return choice == dstPitch ? juce::String ("Tone") : (choice == dstLevel1 ? utf8 ("Nivå") : (choice == dstSharp ? juce::String ("Skarphet") : (choice == dstFm ? juce::String ("Resten") : juce::String())));
        };
    }
    graphs.push_back (&add<Scope> (context, ledninger::screens[0].box));
    addParts (ledninger::knobs, ledninger::tiles, ledninger::toggles);
}

void Tray::refresh()
{
    Page::refresh();
    for (auto* g : graphs) g->refresh();
    if (bars != nullptr) bars->refresh();
}
}
