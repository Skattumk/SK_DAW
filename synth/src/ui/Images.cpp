// SPDX-License-Identifier: AGPL-3.0-only
#include "Images.h"

#include "SurrAssets.h"

namespace surr::ui
{
float pixelScaleOf (juce::Graphics& g)
{
    const float s = g.getInternalContext().getPhysicalPixelScaleFactor();
    // Rounded, so that a tiny error in the scale does not make us draw everything again.
    return std::round (juce::jlimit (0.25f, 4.0f, s) * 512) / 512;
}

Images::Images()
    : handwriting (juce::Typeface::createSystemTypefaceFor (SurrAssets::CaveatBrushRegular_ttf, size_t (SurrAssets::CaveatBrushRegular_ttfSize)))
{
}

juce::Image Images::decode (const char* name)
{
    const auto load = [] (const juce::String& resource)
    {
        int size = 0;
        const auto* data = SurrAssets::getNamedResource (resource.toRawUTF8(), size);
        return data == nullptr ? juce::Image() : juce::ImageFileFormat::loadFrom (data, size_t (size));
    };
    const juce::String base (name);
    auto colour = load (base + "_jpg");
    jassert (colour.isValid());
    auto alpha = load (base + "_alpha_png");
    if (! colour.isValid())
        return {};
    if (! alpha.isValid())
        return colour.convertedToFormat (juce::Image::RGB).createCopy();

    // The transparency may be one frame that all the frames share.
    juce::Image out (juce::Image::ARGB, colour.getWidth(), colour.getHeight(), false, juce::SoftwareImageType());
    colour = juce::SoftwareImageType().convert (colour.convertedToFormat (juce::Image::RGB));
    alpha = juce::SoftwareImageType().convert (alpha.convertedToFormat (juce::Image::ARGB));
    const juce::Image::BitmapData c (colour, juce::Image::BitmapData::readOnly), a (alpha, juce::Image::BitmapData::readOnly);
    juce::Image::BitmapData o (out, juce::Image::BitmapData::writeOnly);
    for (int y = 0; y < o.height; ++y)
        for (int x = 0; x < o.width; ++x)
        {
            const auto p = c.getPixelColour (x, y);
            const auto m = a.getPixelColour (juce::jmin (x, a.width - 1), y % a.height).getRed();
            o.setPixelColour (x, y, p.withAlpha (m));
        }
    return out;
}

juce::Image Images::resize (const juce::Image& original, int w, int h)
{
    if (! original.isValid() || w < 1 || h < 1)
        return {};
    const auto source = juce::SoftwareImageType().convert (original);
    if (source.getWidth() == w && source.getHeight() == h)
        return source;
    const bool transparent = source.hasAlphaChannel();
    const int channels = transparent ? 4 : 3, sw = source.getWidth(), sh = source.getHeight();

    // Catmull-Rom, widened when making things smaller, so that every original pixel counts. In two passes.
    struct Weights { std::vector<int> first; std::vector<float> weight; int taps = 0; };
    const auto weigh = [] (int from, int to)
    {
        Weights r;
        const float ratio = float (from) / float (to), stretch = std::max (1.0f, ratio), reach = 2 * stretch;
        r.taps = int (std::ceil (2 * reach)) + 1;
        for (int i = 0; i < to; ++i)
        {
            const float centre = (float (i) + 0.5f) * ratio - 0.5f;
            const int first = int (std::floor (centre - reach)) + 1;
            r.first.push_back (first);
            float sum = 0;
            const auto start = r.weight.size();
            for (int k = 0; k < r.taps; ++k)
            {
                const float x = std::abs (float (first + k) - centre) / stretch;
                const float v = x < 1 ? 1 + x * x * (1.5f * x - 2.5f) : (x < 2 ? 2 + x * (-4 + x * (2.5f - 0.5f * x)) : 0);
                r.weight.push_back (v);
                sum += v;
            }
            for (auto k = start; k < r.weight.size(); ++k)
                r.weight[k] /= sum;
        }
        return r;
    };
    const auto across = weigh (sw, w), down = weigh (sh, h);
    std::vector<float> middle (size_t (w) * size_t (sh) * size_t (channels));
    {
        const juce::Image::BitmapData in (source, juce::Image::BitmapData::readOnly);
        std::vector<float> line (size_t (sw * channels));
        for (int y = 0; y < sh; ++y)
        {
            const auto* p = in.getLinePointer (y);
            for (int x = 0; x < sw; ++x)
                for (int c = 0; c < channels; ++c)
                    line[size_t (x * channels + c)] = float (p[x * in.pixelStride + c]);
            auto* o = middle.data() + size_t (y) * size_t (w * channels);
            for (int x = 0; x < w; ++x)
            {
                const auto* weights = across.weight.data() + size_t (x * across.taps);
                float sum[4] {};
                for (int k = 0; k < across.taps; ++k)
                {
                    const auto* s = line.data() + size_t (juce::jlimit (0, sw - 1, across.first[size_t (x)] + k) * channels);
                    for (int c = 0; c < channels; ++c)
                        sum[c] += s[c] * weights[k];
                }
                for (int c = 0; c < channels; ++c)
                    *o++ = sum[c];
            }
        }
    }
    juce::Image result (transparent ? juce::Image::ARGB : juce::Image::RGB, w, h, false, juce::SoftwareImageType());
    juce::Image::BitmapData out (result, juce::Image::BitmapData::writeOnly);
    std::vector<float> line (size_t (w * channels));
    for (int y = 0; y < h; ++y)
    {
        std::fill (line.begin(), line.end(), 0.0f);
        for (int k = 0; k < down.taps; ++k)
        {
            const float weight = down.weight[size_t (y * down.taps + k)];
            if (weight == 0)
                continue;
            const auto* s = middle.data() + size_t (juce::jlimit (0, sh - 1, down.first[size_t (y)] + k)) * size_t (w * channels);
            for (size_t i = 0; i < line.size(); ++i)
                line[i] += s[i] * weight;
        }
        auto* p = out.getLinePointer (y);
        for (int x = 0; x < w; ++x)
        {
            const auto* s = line.data() + size_t (x * channels);
            // Colours are stored multiplied by their transparency, so none may be larger than it.
            const float most = transparent ? juce::jlimit (0.0f, 255.0f, s[juce::PixelARGB::indexA]) : 255.0f;
            for (int c = 0; c < channels; ++c)
                p[x * out.pixelStride + c] = juce::uint8 (juce::jlimit (0.0f, most, s[c]) + 0.5f);
        }
    }
    return result;
}

void Images::write (juce::Image& picture, const Part& part, const std::vector<Ink>& inks, float scale) const
{
    for (const auto& ink : inks)
    {
        const auto font = marker (ink.size * scale);
        juce::GlyphArrangement glyphs;
        if (ink.width > 0)
            glyphs.addJustifiedText (font, ink.text, (ink.x - part.x) * scale, (ink.y - part.y) * scale + font.getAscent(), ink.width * scale, juce::Justification::left);
        else
            glyphs.addLineOfText (font, ink.text, 0, 0);
        auto place = juce::AffineTransform();
        if (ink.width <= 0)
        {
            const auto box = glyphs.getBoundingBox (0, -1, true);
            // Centred on the capitals, so that a g or a j does not push the word upwards.
            place = juce::AffineTransform::translation (-box.getCentreX(), font.getAscent() * 0.33f)
                        .rotated (juce::degreesToRadians (-ink.angle)).translated ((ink.x - part.x) * scale, (ink.y - part.y) * scale);
        }
        juce::Path outline;
        glyphs.createPath (outline);
        outline.applyTransform (place);
        const auto area = outline.getBounds().getSmallestIntegerContainer().expanded (2).getIntersection (picture.getBounds());
        if (area.isEmpty())
            continue;
        juce::Image mask (juce::Image::SingleChannel, area.getWidth(), area.getHeight(), true, juce::SoftwareImageType());
        {
            juce::Graphics g (mask);
            g.setColour (juce::Colours::white);
            g.fillPath (outline, juce::AffineTransform::translation (float (-area.getX()), float (-area.getY())));
        }
        // Ink takes on the texture below: thinner on the ridges, and never quite covering.
        const juce::Image::BitmapData m (mask, juce::Image::BitmapData::readOnly);
        juce::Image::BitmapData p (picture, area.getX(), area.getY(), area.getWidth(), area.getHeight(), juce::Image::BitmapData::readWrite);
        double total = 0;
        for (int y = 0; y < p.height; ++y)
            for (int x = 0; x < p.width; ++x)
                total += p.getPixelColour (x, y).getPerceivedBrightness();
        const float usual = float (total / double (p.width * p.height)) + 0.01f;
        for (int y = 0; y < p.height; ++y)
            for (int x = 0; x < p.width; ++x)
                if (const float a = float (*m.getPixelPointer (x, y)) / 255.0f; a > 0)
                {
                    const auto under = p.getPixelColour (x, y);
                    const float light = juce::jlimit (0.6f, 1.5f, under.getPerceivedBrightness() / usual);
                    const auto wet = ink.colour.withMultipliedBrightness (0.55f + 0.45f * light);
                    p.setPixelColour (x, y, under.interpolatedWith (wet, a * juce::jlimit (0.80f, 0.97f, 1.12f - 0.18f * light)));
                }
    }
}

const juce::Image& Images::page (const Part& part, const juce::String& key, const std::vector<Ink>& inks, float scale)
{
    auto& e = made["page " + key];
    if (e.frames.empty() || (e.scale != scale && ! inHurry))
    {
        auto picture = resize (decode (part.name), juce::roundToInt (part.width * scale), juce::roundToInt (part.height * scale));
        if (picture.isValid())
        {
            picture = picture.convertedToFormat (juce::Image::ARGB).createCopy();
            write (picture, part, inks, scale);
        }
        e.scale = scale;
        e.frames = { juce::NativeImageType().convert (picture) };
    }
    return e.frames.front();
}

const juce::Image& Images::frame (const Part& part, int index, float scale)
{
    auto& e = made[part.name];
    if (e.frames.empty() || (e.scale != scale && ! inHurry))
    {
        e.scale = scale;
        e.frames.clear();
        const auto strip = decode (part.name);
        const int w = juce::roundToInt (part.width * scale), h = juce::roundToInt (part.height * scale), each = strip.getHeight() / part.frames;
        for (int i = 0; i < part.frames; ++i)
            e.frames.push_back (juce::NativeImageType().convert (resize (strip.getClippedImage ({ 0, i * each, strip.getWidth(), each }).createCopy(), w, h)));
    }
    return e.frames[size_t (juce::jlimit (0, part.frames - 1, index))];
}

void Images::draw (juce::Graphics& g, const juce::Image& image, const Part& part, float x, float y, juce::Point<int> origin, float scale, float opacity)
{
    if (! image.isValid())
        return;
    auto place = juce::AffineTransform();
    if (std::abs (image.getWidth() - juce::roundToInt (part.width * scale)) <= 1)
        // Whole pixels, so that the picture is copied and not drawn a little beside itself.
        place = juce::AffineTransform::translation (std::round (x * scale), std::round (y * scale)).scaled (1 / scale);
    else
        place = juce::AffineTransform::scale (part.width / float (image.getWidth()), part.height / float (image.getHeight())).translated (x, y);
    g.setOpacity (opacity);
    g.drawImageTransformed (image, place.translated (origin.toFloat() * -1.0f));
}
}
