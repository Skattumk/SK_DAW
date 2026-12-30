// SPDX-License-Identifier: AGPL-3.0-only
#include "Display.h"

#include "DotFont.h"

namespace surr::ui
{
namespace
{
const Glyph& glyphFor (juce::juce_wchar c)
{
    for (const auto& g : glyphs)
        if (g.letter == char32_t (c))
            return g;
    return c == '?' ? glyphs[0] : glyphFor ('?');
}
}

Dots::Dots (juce::Graphics& graphics, juce::Point<int> o) : g (graphics), origin (o), scale (pixelScaleOf (graphics))
{
    for (auto& l : lists)
        l.ensureStorageAllocated (256);
}

Dots::~Dots()
{
    static constexpr float opacity[] { 0.16f, 0.38f, 0.62f, 0.90f };
    const auto move = juce::AffineTransform::translation (origin.toFloat() * -1.0f);
    // The dots sit a little above the background, so they throw a faint shadow.
    g.setColour (dotColour.withAlpha (0.13f));
    g.fillRectList ([&] { auto l = lists[3]; l.offsetAll (float (-origin.x) + 1.0f, float (-origin.y) + 1.4f); return l; }());
    for (size_t i = 0; i < lists.size(); ++i)
    {
        g.setColour (dotColour.withAlpha (opacity[i]));
        lists[i].transformAll (move);
        g.fillRectList (lists[i]);
    }
}

void Dots::block (float x, float y, float w, float h, float strength)
{
    if (w <= 0 || h <= 0)
        return;
    lists[size_t (juce::jlimit (0, 3, int (strength * 3.999f)))].addWithoutMerging ({ x, y, w, h });
}

float Dots::text (const juce::String& s, float x, float y, float dot, float strength)
{
    // Whole pixels per dot, with a thin line between them where there is room for one.
    float pixels = dot * scale;
    if (pixels >= 1.95f)
        pixels = std::floor (pixels + 0.05f);
    const float gap = pixels >= 2.9f ? std::max (1.0f, std::round (pixels * 0.16f)) : 0.0f;
    const float step = pixels / scale, size = (pixels - gap) / scale;
    x = snap (x); y = snap (y);
    for (auto p = s.getCharPointer(); ! p.isEmpty();)
    {
        const auto& glyph = glyphFor (p.getAndAdvance());
        for (int row = 0; row < 9; ++row)
            for (int column = 0; column < 5; ++column)
                if (glyph.rows[row] & (16 >> column))
                {
                    // Dots that touch are drawn as one, which is quicker.
                    int run = 1;
                    while (gap == 0 && column + run < 5 && (glyph.rows[row] & (16 >> (column + run))))
                        ++run;
                    block (x + float (column) * step, y + float (row) * step, size + float (run - 1) * step, size, strength);
                    column += run - 1;
                }
        x += 6 * step;
    }
    return x;
}

bool Dots::canWrite (const juce::String& s)
{
    for (auto p = s.getCharPointer(); ! p.isEmpty();)
        if (const auto c = p.getAndAdvance(); glyphFor (c).letter != char32_t (c))
            return false;
    return true;
}

juce::String Dots::fit (const juce::String& s, float width, float dot)
{
    if (widthOf (s, dot) <= width)
        return s;
    return s.substring (0, std::max (1, int ((width / dot + 1) / 6) - 2)).trimEnd() + "..";
}

void Dots::curve (const std::vector<float>& heights, float x, float dot, float floor, bool filled)
{
    const float gap = dot * scale >= 2.9f ? 1 / scale : 0;
    float before = heights.empty() ? 0 : heights.front();
    for (size_t i = 0; i < heights.size(); ++i)
    {
        const float at = snap (x + float (i) * dot), wide = snap (at + dot) - at - gap;
        // Tall steps are filled in, so that the line hangs together.
        const float top = std::min (heights[i], before), bottom = std::max (heights[i], before);
        const float y = snap (top), h = std::max (dot, snap (bottom) - y + dot);
        block (at, y, wide, h - gap);
        if (filled)
        {
            const float from = heights[i] < floor ? y + h : floor, to = heights[i] < floor ? floor : y;
            block (at, from, wide, to - from, 0.1f);
        }
        before = heights[i];
    }
}
}
