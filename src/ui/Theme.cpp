// SPDX-License-Identifier: AGPL-3.0-only
#include "Theme.h"
#include "BinaryData.h"

namespace theme
{
namespace
{
    Colour currentAccent { 0xffff8a3c };

    /** OKLCH keeps the same lightness across hues, so no clip colour shouts louder than another. */
    Colour oklch (double lightness, double chroma, double hueDegrees)
    {
        const auto h = juce::degreesToRadians (hueDegrees);
        const auto a = chroma * std::cos (h), b = chroma * std::sin (h);
        const auto l = std::pow (lightness + 0.3963377774 * a + 0.2158037573 * b, 3.0),
                   m = std::pow (lightness - 0.1055613458 * a - 0.0638541728 * b, 3.0),
                   s = std::pow (lightness - 0.0894841775 * a - 1.2914855480 * b, 3.0);

        const auto toByte = [] (double c)
        {
            c = c <= 0.0031308 ? 12.92 * c : 1.055 * std::pow (c, 1.0 / 2.4) - 0.055;
            return (juce::uint8) juce::roundToInt (255.0 * juce::jlimit (0.0, 1.0, c));
        };

        return { toByte (4.0767416621 * l - 3.3077115913 * m + 0.2309699292 * s),
                 toByte (-1.2684380046 * l + 2.6097574011 * m - 0.3413193965 * s),
                 toByte (-0.0041960863 * l - 0.7034186147 * m + 1.7076147010 * s) };
    }

    Tone makeTone (double hue, double strength)
    {
        return { oklch (0.87, 0.082 * strength, hue), oklch (0.47, 0.080 * strength, hue), oklch (0.355, 0.060 * strength, hue),
                 oklch (0.325, 0.056 * strength, hue), oklch (0.96, 0.022 * strength, hue), oklch (0.75, 0.108 * strength, hue),
                 oklch (0.70, 0.088 * strength, hue), oklch (0.63, 0.086 * strength, hue) };
    }

    const std::vector<Tone>& tones()
    {
        static const std::vector<Tone> all { makeTone (80, 0.74), makeTone (122, 0.62), makeTone (18, 1.1), makeTone (256, 1.08),
                                             makeTone (202, 0.86), makeTone (328, 0.84), makeTone (152, 0.74), makeTone (292, 1.0),
                                             makeTone (260, 0.08) };
        return all;
    }

    /** Geist comes with the app, so that the text is the same on every computer. */
    const juce::Font& baseFont (bool strong)
    {
        static const auto load = [] (const char* data, int size)
        {
            // Digits of the same width, so that numbers stand still while they change.
            return juce::Font (juce::FontOptions (juce::Typeface::createSystemTypefaceFor (data, (size_t) size)).withFeatureEnabled ("tnum"));
        };
        static const auto regular = load (BinaryData::GeistRegular_ttf, BinaryData::GeistRegular_ttfSize);
        static const auto semibold = load (BinaryData::GeistSemiBold_ttf, BinaryData::GeistSemiBold_ttfSize);
        return strong ? semibold : regular;
    }

    struct IconShape { const char* stroke; const char* fill; };

    /** Our own icons: a 20 px grid, 1.5 px lines, round ends. */
    IconShape shapeOf (Icon icon)
    {
        switch (icon)
        {
            case Icon::pencil:    return { "M4 16 L4.9 12.3 L13.3 3.9 A1.5 1.5 0 0 1 15.4 3.9 L16.1 4.6 A1.5 1.5 0 0 1 16.1 6.7 L7.7 15.1 Z M11.7 5.5 L14.5 8.3", "" };
            case Icon::magnet:    return { "M4.5 4 V10 A5.5 5.5 0 0 0 15.5 10 V4 H12 V10 A2 2 0 0 1 8 10 V4 Z M4.5 7 H8 M12 7 H15.5", "" };
            case Icon::loop:      return { "M3.5 9.5 V8.7 A2.7 2.7 0 0 1 6.2 6 H16 M13.5 3.5 L16 6 L13.5 8.5 M16.5 10.5 V11.3 A2.7 2.7 0 0 1 13.8 14 H4 M6.5 11.5 L4 14 L6.5 16.5", "" };
            case Icon::search:    return { "M9 3.8 A5.2 5.2 0 1 0 9 14.2 A5.2 5.2 0 1 0 9 3.8 Z M12.8 12.8 L16.5 16.5", "" };
            case Icon::zoomIn:    return { "M9 3.8 A5.2 5.2 0 1 0 9 14.2 A5.2 5.2 0 1 0 9 3.8 Z M12.8 12.8 L16.5 16.5 M9 6.8 V11.2 M6.8 9 H11.2", "" };
            case Icon::zoomOut:   return { "M9 3.8 A5.2 5.2 0 1 0 9 14.2 A5.2 5.2 0 1 0 9 3.8 Z M12.8 12.8 L16.5 16.5 M6.8 9 H11.2", "" };
            case Icon::left:      return { "M12 5 L7 10 L12 15", "" };
            case Icon::right:     return { "M8 5 L13 10 L8 15", "" };
            case Icon::down:      return { "M5 8 L10 13 L15 8", "" };
            case Icon::plus:      return { "M10 4.5 V15.5 M4.5 10 H15.5", "" };
            case Icon::close:     return { "M6 6 L14 14 M14 6 L6 14", "" };
            case Icon::more:      return { "", "M5 8.7 A1.3 1.3 0 1 0 5 11.3 A1.3 1.3 0 1 0 5 8.7 Z M10 8.7 A1.3 1.3 0 1 0 10 11.3 A1.3 1.3 0 1 0 10 8.7 Z M15 8.7 A1.3 1.3 0 1 0 15 11.3 A1.3 1.3 0 1 0 15 8.7 Z" };
            case Icon::play:      return { "", "M6.5 4.6 C6.5 3.7 7.4 3.2 8.2 3.6 L16.2 8.8 C16.9 9.3 16.9 10.3 16.2 10.7 L8.2 15.9 C7.4 16.4 6.5 15.9 6.5 15 Z" };
            case Icon::stop:      return { "", "M6 5 H14 A1 1 0 0 1 15 6 V14 A1 1 0 0 1 14 15 H6 A1 1 0 0 1 5 14 V6 A1 1 0 0 1 6 5 Z" };
            case Icon::velocity:  return { "M4 16 V10 M8 16 V4 M12 16 V11.5 M16 16 V7", "" };
            case Icon::folder:    return { "M3 6 A1.5 1.5 0 0 1 4.5 4.5 H7.5 L9.3 6.3 H15.5 A1.5 1.5 0 0 1 17 7.8 V14 A1.5 1.5 0 0 1 15.5 15.5 H4.5 A1.5 1.5 0 0 1 3 14 Z", "" };
            case Icon::sound:     return { "M3.5 8.5 V11.5 M6.7 6 V14 M10 3.5 V16.5 M13.3 6.5 V13.5 M16.5 8.5 V11.5", "" };
            case Icon::maximise:  return { "M4.5 8 V4.5 H8 M12 4.5 H15.5 V8 M15.5 12 V15.5 H12 M8 15.5 H4.5 V12", "" };
            case Icon::window:    return { "M8 4.5 H5 A1.5 1.5 0 0 0 3.5 6 V15 A1.5 1.5 0 0 0 5 16.5 H14 A1.5 1.5 0 0 0 15.5 15 V12 M11.5 3.5 H16.5 V8.5 M16.5 3.5 L9.5 10.5", "" };
            case Icon::brush:     return { "M15.9 4.1 L9.2 10.8 M9.2 10.8 C10.4 11.2 11 12.4 10.6 13.7 C10 15.8 7 16.5 4.1 15.7 C5.5 14.9 5.2 13.6 5.7 12.4 C6.3 11 7.8 10.3 9.2 10.8 Z", "" };
            case Icon::eraser:    return { "M11.3 4.6 L15.9 9.2 L10.2 14.9 H7 L4.1 12 Z M7.7 8.2 L12.3 12.8 M10.2 14.9 H16", "" };
            case Icon::mute:      return { "M3.8 8 H6.3 L9.8 5 V15 L6.3 12 H3.8 Z M12.8 8 L16.4 12 M16.4 8 L12.8 12", "" };
            case Icon::slice:     return { "M4 16 L11.5 8.5 M11.5 8.5 L15.6 3.9 C17 6.4 16.3 9.2 14 11 Z", "" };
            case Icon::record:    return { "", "M10 5 A5 5 0 1 0 10 15 A5 5 0 1 0 10 5 Z" };
            case Icon::metronome: return { "M7.6 3.8 H12.4 L15.4 16.2 H4.6 Z M5.6 12.4 H14.4 M10 12.4 L14.6 4.6", "" };
            case Icon::keyboard:  return { "M3.5 5.5 H16.5 V14.5 H3.5 Z M7.8 5.5 V10.5 M12.2 5.5 V10.5 M7.8 10.5 V14.5 M12.2 10.5 V14.5", "M6.8 5.5 H8.8 V10.6 H6.8 Z M11.2 5.5 H13.2 V10.6 H11.2 Z" };
            case Icon::select:    return { "M4 7 V5.2 A1.2 1.2 0 0 1 5.2 4 H7 M9 4 H11 M13 4 H14.8 A1.2 1.2 0 0 1 16 5.2 V7 M16 9 V11 M16 13 V14.8 A1.2 1.2 0 0 1 14.8 16 H13 M11 16 H9 M7 16 H5.2 A1.2 1.2 0 0 1 4 14.8 V13 M4 11 V9", "" };
        }

        return { "", "" };
    }

    void drawShadowBelow (juce::Graphics& g, juce::Rectangle<float> r, float radius)
    {
        g.setColour (juce::Colours::black.withAlpha (0.16f));
        g.fillRoundedRectangle (r.expanded (1.5f).translated (0.0f, 2.0f), radius + 1.5f);
        g.setColour (juce::Colours::black.withAlpha (0.26f));
        g.fillRoundedRectangle (r.expanded (0.5f).translated (0.0f, 1.0f), radius + 0.5f);
        g.setColour (Colour (0xff101113));
        g.drawRoundedRectangle (r.expanded (0.5f), radius + 0.5f, 1.0f);
    }

    void drawTopEdge (juce::Graphics& g, juce::Rectangle<float> r, float radius, float alpha)
    {
        // A one pixel light line that follows the rounded top.
        juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (r.withHeight (juce::jmax (1.0f, radius)).getSmallestIntegerContainer());
        g.setColour (juce::Colours::white.withAlpha (alpha));
        g.drawRoundedRectangle (r.reduced (0.5f), radius, 1.0f);
    }

    void fillVertical (juce::Graphics& g, juce::Rectangle<float> r, float radius, Colour top, Colour bottom)
    {
        g.setGradientFill (juce::ColourGradient::vertical (top, r.getY(), bottom, r.getBottom()));
        g.fillRoundedRectangle (r, radius);
    }

    constexpr std::pair<double, double> scale[] { { 6.0, 1.0 }, { 0.0, 0.8 }, { -6.0, 0.6 }, { -12.0, 0.45 },
                                                  { -24.0, 0.24 }, { -48.0, 0.05 }, { -90.0, 0.0 } };
}

//==============================================================================
Colour accent()                 { return currentAccent; }
void setAccent (Colour c)       { currentAccent = c.withAlpha (1.0f); }
Colour accentHigh()             { return accent().interpolatedWith (juce::Colours::white, 0.22f); }
Colour accentLow()              { return accent().interpolatedWith (juce::Colours::black, 0.10f); }
Colour accentInk()              { return accent().getPerceivedBrightness() > 0.62f ? Colour (0xff17181a) : juce::Colours::white; }

int getNumTones()               { return (int) tones().size(); }
const Tone& tone (int index)    { return tones()[(size_t) (index < 0 ? 0 : index % getNumTones())]; }

juce::Font font (float pixels, bool strong)
{
    return baseFont (strong).withPointHeight (pixels);
}

//==============================================================================
void drawSatin (juce::Graphics& g, juce::Rectangle<int> r)
{
    g.setGradientFill (juce::ColourGradient::vertical (satinTop, (float) r.getY(), satinBottom, (float) r.getBottom()));
    g.fillRect (r);
    g.setColour (juce::Colours::white.withAlpha (0.085f));
    g.fillRect (r.withHeight (1));
}

void drawWell (juce::Graphics& g, juce::Rectangle<float> r, float radius)
{
    g.setColour (juce::Colours::white.withAlpha (0.07f));
    g.fillRoundedRectangle (r.translated (0.0f, 1.0f), radius);
    g.setColour (wellFill);
    g.fillRoundedRectangle (r, radius);

    // The housing throws a short shadow on the glass from above.
    const auto shadow = r.withHeight (juce::jmin (7.0f, r.getHeight()));
    g.setGradientFill (juce::ColourGradient::vertical (juce::Colours::black.withAlpha (0.65f), shadow.getY(),
                                                       juce::Colours::transparentBlack, shadow.getBottom()));
    g.fillRoundedRectangle (shadow, radius);
    g.setColour (wellEdge);
    g.drawRoundedRectangle (r.reduced (0.5f), radius, 1.0f);
}

void drawKey (juce::Graphics& g, juce::Rectangle<float> r, float radius, KeyLook look, Colour litColour)
{
    if (look == KeyLook::sunk)
    {
        g.setColour (juce::Colours::white.withAlpha (0.07f));
        g.fillRoundedRectangle (r.translated (0.0f, 1.0f), radius);
        g.setColour (Colour (0xff141517));
        g.fillRoundedRectangle (r, radius);
        return;
    }

    r = r.reduced (1.0f);
    drawShadowBelow (g, r, radius);

    if (look == KeyLook::lit)
        fillVertical (g, r, radius, litColour.interpolatedWith (juce::Colours::white, 0.22f), litColour.interpolatedWith (juce::Colours::black, 0.10f));
    else if (look == KeyLook::hover)
        fillVertical (g, r, radius, Colour (0xff414247), Colour (0xff36373b));
    else
        fillVertical (g, r, radius, Colour (0xff393a3e), Colour (0xff2f3033));

    drawTopEdge (g, r, radius, look == KeyLook::lit ? 0.45f : 0.13f);
}

void drawStep (juce::Graphics& g, juce::Rectangle<float> r, float level, bool isPlaying, bool oddBeat)
{
    constexpr float radius = 3.0f;
    r = r.reduced (1.5f);
    drawShadowBelow (g, r, radius);

    if (level <= 0.0f)
    {
        fillVertical (g, r, radius, oddBeat ? Colour (0xff313236) : Colour (0xff3b3c40), oddBeat ? Colour (0xff292a2d) : Colour (0xff313236));
        drawTopEdge (g, r, radius, oddBeat ? 0.10f : 0.12f);
        return;
    }

    const auto lit = isPlaying ? accent() : light;
    const auto unlit = isPlaying ? accent().interpolatedWith (Colour (0xff2b2b2d), 0.66f) : lightLow;

    g.setColour (level < 0.999f ? unlit : lit);
    g.fillRoundedRectangle (r, radius);

    if (level < 0.999f)
    {
        juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (r.withTop (r.getBottom() - r.getHeight() * level).toNearestInt());
        g.setColour (lit);
        g.fillRoundedRectangle (r, radius);
    }

    fillVertical (g, r, radius, juce::Colours::white.withAlpha (0.13f), juce::Colours::black.withAlpha (0.12f));
    drawTopEdge (g, r, radius, level > 0.9f ? 0.45f : 0.16f);
}

void drawKnob (juce::Graphics& g, juce::Rectangle<float> area, float value, bool bipolar, bool enabled, bool lit)
{
    const auto size = juce::jmin (area.getWidth(), area.getHeight());
    const auto r = area.withSizeKeepingCentre (size, size);
    const auto c = r.getCentre();
    const auto ring = size * 0.45f, body = size * 0.365f;
    const auto lineWidth = juce::jmax (1.5f, size * 0.062f);
    constexpr float limit = juce::MathConstants<float>::pi * 0.75f;
    const auto angle = juce::jmap (juce::jlimit (0.0f, 1.0f, value), -limit, limit);

    const auto arc = [&] (float from, float to, Colour colour)
    {
        juce::Path p;
        p.addCentredArc (c.x, c.y, ring, ring, 0.0f, juce::jmin (from, to), juce::jmax (from, to), true);
        g.setColour (colour);
        g.strokePath (p, juce::PathStrokeType (lineWidth));
    };

    arc (-limit, limit, Colour (0xff0c0d0e));

    if (const auto start = bipolar ? 0.0f : -limit; std::abs (angle - start) > 0.03f)
        arc (start, angle, (lit ? accent() : Colour (0xff85868c)).withAlpha (enabled ? 1.0f : 0.4f));

    // A soft shadow below, then skirt, a fine bright chamfer, and the satin cap.
    const auto circle = [&] (float radius, float dy = 0.0f) { return juce::Rectangle<float> (radius * 2.0f, radius * 2.0f).withCentre (c.translated (0.0f, dy)); };
    g.setGradientFill (juce::ColourGradient (juce::Colours::black.withAlpha (0.55f), c.x, c.y + size * 0.06f, juce::Colours::transparentBlack,
                                             c.x, c.y + size * 0.06f + body * 1.32f, true));
    g.fillEllipse (circle (body * 1.32f, size * 0.06f));

    g.setGradientFill (juce::ColourGradient::vertical (Colour (0xff4a4b4f), c.y - body, Colour (0xff17181a), c.y + body));
    g.fillEllipse (circle (body));

    const auto cap = body * 0.88f;
    g.setGradientFill (juce::ColourGradient::vertical (Colour (0xffa2a3a8), c.y - cap, Colour (0xff3a3b3f), c.y + cap));
    g.fillEllipse (circle (cap));

    const auto face = cap - juce::jmax (0.7f, size * 0.022f);
    g.setGradientFill (juce::ColourGradient::vertical (Colour (0xff3a3b3f), c.y - face, Colour (0xff28292c), c.y + face));
    g.fillEllipse (circle (face));

    g.setColour (juce::Colours::white.withAlpha (enabled ? 1.0f : 0.6f));
    g.drawLine (juce::Line<float> (c.getPointOnCircumference (face * 0.45f, angle), c.getPointOnCircumference (face * 0.88f, angle)), lineWidth);
}

void drawFaderCap (juce::Graphics& g, juce::Rectangle<float> r)
{
    constexpr float radius = 4.0f;
    g.setColour (juce::Colours::black.withAlpha (0.18f));
    g.fillRoundedRectangle (r.expanded (2.5f).translated (0.0f, 4.0f), radius + 3.0f);
    g.setColour (juce::Colours::black.withAlpha (0.35f));
    g.fillRoundedRectangle (r.expanded (1.0f).translated (0.0f, 2.0f), radius + 1.0f);

    fillVertical (g, r, radius, Colour (0xff8a8b90), Colour (0xff4b4c50));      // the bright chamfer
    const auto face = r.reduced (1.0f);

    // A shallow dip for the finger: dark above the line, lit below it.
    juce::ColourGradient dip (Colour (0xff3d3e42), 0.0f, face.getY(), Colour (0xff343539), 0.0f, face.getBottom(), false);
    dip.addColour (0.46, Colour (0xff1f2023));
    dip.addColour (0.54, Colour (0xff626369));
    g.setGradientFill (dip);
    g.fillRoundedRectangle (face, radius - 1.0f);

    g.setColour (juce::Colours::white);
    g.fillRect (face.withSizeKeepingCentre (face.getWidth(), 2.0f));
}

void drawIcon (juce::Graphics& g, Icon icon, juce::Rectangle<float> area, Colour colour)
{
    const auto shape = shapeOf (icon);
    const auto size = juce::jmin (area.getWidth(), area.getHeight());
    const auto place = juce::AffineTransform::scale (size / 20.0f).translated (area.withSizeKeepingCentre (size, size).getPosition());
    g.setColour (colour);

    if (*shape.stroke != 0)
        g.strokePath (juce::Drawable::parseSVGPath (shape.stroke),
                      juce::PathStrokeType (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded), place);

    if (*shape.fill != 0)
        g.fillPath (juce::Drawable::parseSVGPath (shape.fill), place);
}

//==============================================================================
double dbToPosition (double db)
{
    for (size_t i = 1; i < std::size (scale); ++i)
        if (db >= scale[i].first)
            return juce::jlimit (0.0, 1.0, juce::jmap (db, scale[i].first, scale[i - 1].first, scale[i].second, scale[i - 1].second));

    return 0.0;
}

double positionToDb (double position)
{
    for (size_t i = 1; i < std::size (scale); ++i)
        if (position >= scale[i].second)
            return juce::jlimit (-90.0, 6.0, juce::jmap (position, scale[i].second, scale[i - 1].second, scale[i].first, scale[i - 1].first));

    return -90.0;
}

juce::String describeDb (double db)
{
    if (db <= -89.9)
        return utf8 ("−∞");

    const auto rounded = juce::roundToInt (db * 10.0) / 10.0;
    return (rounded > 0.0 ? "+" : rounded < 0.0 ? utf8 ("−") : juce::String()) + juce::String (std::abs (rounded), 1).replaceCharacter ('.', ',');
}

//==============================================================================
Look::Look()        { refresh(); }

void Look::refresh()
{
    const Colour menu { 0xff232427 };
    setColour (juce::ResizableWindow::backgroundColourId, gap);
    setColour (juce::PopupMenu::backgroundColourId, menu);
    setColour (juce::PopupMenu::textColourId, text);
    setColour (juce::TextButton::buttonColourId, Colour (0xff36373b));
    setColour (juce::TextButton::textColourOffId, text);
    setColour (juce::TextButton::textColourOnId, text);
    setColour (juce::TextEditor::backgroundColourId, wellFill);
    setColour (juce::TextEditor::textColourId, text);
    setColour (juce::TextEditor::outlineColourId, wellEdge);
    setColour (juce::TextEditor::focusedOutlineColourId, accent());
    setColour (juce::TextEditor::highlightColourId, accent().withAlpha (0.35f));
    setColour (juce::CaretComponent::caretColourId, accent());
    setColour (juce::AlertWindow::backgroundColourId, menu);
    setColour (juce::AlertWindow::textColourId, text);
    setColour (juce::AlertWindow::outlineColourId, Colour (0xff3a3b3f));
    setColour (juce::Label::textColourId, text);
    setColour (juce::ComboBox::backgroundColourId, wellFill);
    setColour (juce::ComboBox::textColourId, text);
    setColour (juce::ComboBox::outlineColourId, wellEdge);
    setColour (juce::ComboBox::arrowColourId, textDim);
    setColour (juce::ListBox::backgroundColourId, wellFill);
    setColour (juce::ListBox::textColourId, text);
    setColour (juce::ToggleButton::textColourId, text);
    setColour (juce::ToggleButton::tickColourId, accent());
    setColour (juce::ToggleButton::tickDisabledColourId, textDim);
    setColour (juce::BubbleComponent::backgroundColourId, menu);
    setColour (juce::BubbleComponent::outlineColourId, Colour (0xff3a3b3f));
    setColour (juce::TooltipWindow::textColourId, text);
    setColour (juce::Slider::textBoxTextColourId, text);
}

void Look::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float position, float, float, juce::Slider& s)
{
    // Automation can have it somewhere else, see ui::Knob.
    if (const auto* shown = s.getProperties().getVarPointer ("shown"))
        position = (float) *shown;

    drawKnob (g, juce::Rectangle<int> (x, y, w, h).toFloat(), position, s.getProperties()["bipolar"], s.isEnabled(),
              s.getProperties()["lit"] || s.isMouseOverOrDragging());
}

void Look::drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float position, float, float,
                             juce::Slider::SliderStyle style, juce::Slider& s)
{
    const auto area = juce::Rectangle<int> (x, y, w, h).toFloat();

    if (style != juce::Slider::LinearVertical)
        return LookAndFeel_V4::drawLinearSlider (g, x, y, w, h, position, 0.0f, 1.0f, style, s);

    if (const auto* shown = s.getProperties().getVarPointer ("shown"))
        position = area.getBottom() - (float) *shown * area.getHeight();

    // Engraved scale, slot, cap. The slider's own range is the mixer scale, so 0 dB lands on its mark.
    const auto cx = (float) juce::roundToInt (area.getCentreX());
    g.setColour (Colour (0xff54555a));

    for (const auto db : { 6, 3, 0, -3, -6, -9, -12, -18, -24, -36, -48 })
    {
        const auto ly = (float) juce::roundToInt (area.getBottom() - (float) dbToPosition (db) * area.getHeight()) - 0.5f;
        const auto length = db == 0 ? 9.0f : (db % 6 != 0 || db == -18 || db == -36) ? 3.0f : 6.0f;
        g.fillRect (juce::Rectangle<float> (cx - 5.0f - length, ly, length, 1.0f));
        g.fillRect (juce::Rectangle<float> (cx + 5.0f, ly, length, 1.0f));
    }

    const juce::Rectangle<float> slot (cx - 2.0f, area.getY() - 2.0f, 4.0f, area.getHeight() + 4.0f);
    g.setColour (juce::Colours::white.withAlpha (0.08f));
    g.fillRoundedRectangle (slot.translated (0.0f, 1.0f), 2.0f);
    g.setColour (wellEdge);
    g.fillRoundedRectangle (slot, 2.0f);
    drawFaderCap (g, juce::Rectangle<float> (22.0f, 40.0f).withCentre ({ cx, position }));
}

void Look::drawPopupMenuBackgroundWithOptions (juce::Graphics& g, int w, int h, const juce::PopupMenu::Options&)
{
    g.fillAll (Colour (0xff232427));
    g.setColour (Colour (0xff3a3b3f));
    g.drawRect (0, 0, w, h);
}

void Look::drawCallOutBoxBackground (juce::CallOutBox&, juce::Graphics& g, const juce::Path& path, juce::Image&)
{
    g.setColour (Colour (0xff232427));
    g.fillPath (path);
    g.setColour (Colour (0xff3a3b3f));
    g.strokePath (path, juce::PathStrokeType (1.0f));
}

void Look::getIdealPopupMenuItemSize (const juce::String& itemText, bool isSeparator, int, int& w, int& h)
{
    w = isSeparator ? 60 : textWidth (font (13.0f), itemText) + 60;
    h = isSeparator ? 9 : 28;
}

void Look::drawPopupMenuItem (juce::Graphics& g, const juce::Rectangle<int>& area, bool isSeparator, bool isActive, bool isHighlighted,
                              bool isTicked, bool hasSubMenu, const juce::String& itemText, const juce::String& shortcut,
                              const juce::Drawable*, const juce::Colour* colour)
{
    if (isSeparator)
    {
        g.setColour (Colour (0xff3a3b3f));
        g.fillRect (area.reduced (8, 0).withSizeKeepingCentre (area.getWidth() - 16, 1));
        return;
    }

    if (isHighlighted && isActive)
    {
        g.setColour (Colour (0xff36373b));
        g.fillRoundedRectangle (area.toFloat().reduced (4.0f, 1.0f), 4.0f);
    }

    auto r = area.reduced (10, 0);
    const auto mark = r.removeFromLeft (20);

    if (isTicked)
    {
        g.setColour (colour != nullptr ? *colour : accent());
        g.fillEllipse (mark.toFloat().withSizeKeepingCentre (7.0f, 7.0f).translated (-4.0f, 0.0f));
    }
    else if (colour != nullptr)
    {
        g.setColour (*colour);
        g.drawEllipse (mark.toFloat().withSizeKeepingCentre (7.0f, 7.0f).translated (-4.0f, 0.0f), 1.5f);
    }

    if (hasSubMenu)
        drawIcon (g, Icon::right, r.removeFromRight (14).toFloat(), textDim);

    g.setFont (font (13.0f));
    g.setColour (text.withAlpha (isActive ? 1.0f : 0.4f));
    g.drawText (itemText, r, juce::Justification::centredLeft);
    g.setColour (textDim);
    g.drawText (shortcut, r, juce::Justification::centredRight);
}

void Look::drawScrollbar (juce::Graphics& g, juce::ScrollBar&, int x, int y, int w, int h, bool vertical, int thumbStart, int thumbSize,
                          bool over, bool down)
{
    const auto thumb = vertical ? juce::Rectangle<int> (x, thumbStart, w, thumbSize) : juce::Rectangle<int> (thumbStart, y, thumbSize, h);
    g.setColour (juce::Colours::white.withAlpha (down ? 0.34f : over ? 0.26f : 0.16f));
    g.fillRoundedRectangle (thumb.toFloat().reduced (3.0f), 2.0f);
}

juce::Rectangle<int> Look::getTooltipBounds (const juce::String& tip, juce::Point<int> pos, juce::Rectangle<int> parent)
{
    const auto w = textWidth (font (12.0f), tip) + 18;
    return juce::Rectangle<int> (pos.x + 12, pos.y + 18, w, 24).constrainedWithin (parent);
}

void Look::drawTooltip (juce::Graphics& g, const juce::String& tip, int w, int h)
{
    drawPopupMenuBackgroundWithOptions (g, w, h, {});
    g.setColour (text);
    g.setFont (font (12.0f));
    g.drawText (tip, 0, 0, w, h, juce::Justification::centred);
}

void Look::drawProgressBar (juce::Graphics& g, juce::ProgressBar&, int w, int h, double progress, const juce::String&)
{
    const auto r = juce::Rectangle<float> ((float) w, (float) h).withSizeKeepingCentre ((float) w, 8.0f);
    drawWell (g, r, 4.0f);

    if (progress > 0.0)
        fillVertical (g, r.reduced (1.5f).withWidth (juce::jmax (5.0f, (r.getWidth() - 3.0f) * (float) juce::jmin (1.0, progress))), 2.5f, light, light.darker (0.2f));
}

void Look::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down)
{
    drawKey (g, b.getLocalBounds().toFloat(), 4.0f, down ? KeyLook::sunk : over ? KeyLook::hover : KeyLook::up);
}
}
