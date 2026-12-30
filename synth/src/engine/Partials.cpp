// SPDX-License-Identifier: AGPL-3.0-only
#include "Partials.h"

#include <algorithm>
#include <cmath>

namespace surr
{
namespace
{
constexpr double pi = 3.14159265358979323846;

/** The harmonic where a shade starts to fall. */
float shadeCorner (float shade) { return std::exp2 ((shade - 1.0f) * 0.75f); }
}

Recipe Recipe::from (const Values& v, int op)
{
    Recipe r;
    const auto get = [&] (int what) { return v[size_t (P::op (op, what))]; };
    r.tilt = get (P::tilt); r.oddEven = get (P::oddEven); r.comb = get (P::comb); r.combSize = get (P::combSize);
    r.formant = get (P::formant); r.formantAt = get (P::formantAt);
    for (int b = 0; b < numBars; ++b)
        r.bars[size_t (b)] = get (P::bars + b);
    return r;
}

void Recipe::levels (float* a) const
{
    double sum = 0;
    a[0] = 0;
    for (int h = 1; h <= maxHarmonic; ++h)
    {
        const float bar = bars[size_t (std::min (h, numBars) - 1)];
        float g = bar * bar * std::pow (float (h), tilt / 6.0206f);
        if (h % 2 == 0)
            g *= 1 + std::min (oddEven, 0.0f);
        else if (h > 1)
            g *= 1 - std::max (oddEven, 0.0f);
        g *= 1 - comb + comb * float (std::abs (std::sin (pi * h / combSize)));
        const float away = (std::log2 (float (h)) - std::log2 (formantAt)) / 0.33f;
        g *= 1 - 0.85f * formant + 7.0f * formant * std::exp (-away * away);
        a[h] = g;
        sum += double (g) * g;
    }
    const float scale = sum > 1.0e-10 ? float (1.0 / std::sqrt (sum)) : 0.0f;
    for (int h = 1; h <= maxHarmonic; ++h)
        a[h] *= scale;
}

float shadeGain (float shade, float harmonic)
{
    if (shade >= float (numShades - 1))
        return 1;
    // Between two shades the tables are mixed, so do the same here.
    const auto gain = [&] (float s)
    {
        if (s >= float (numShades - 1))
            return 1.0f;
        const float c = shadeCorner (s), x = harmonic / c, one = 1 / c;
        return (1 + one * one * one * one) / (1 + x * x * x * x);
    };
    const float whole = std::floor (std::max (shade, 0.0f)), part = std::max (shade, 0.0f) - whole;
    return gain (whole) * (1 - part) + gain (whole + 1) * part;
}

float partialRatio (int h, float stretch, float skew, int copy)
{
    if (h <= 1 && copy == 0)
        return 1;
    // The same "random" numbers every time, so that a note sounds the same twice.
    uint32_t n = uint32_t (h) * 0x9E3779B1u ^ uint32_t (copy + 1) * 0x85EBCA77u;
    n ^= n >> 15; n *= 0x2C1B3C6Du; n ^= n >> 12; n *= 0x297A2D39u; n ^= n >> 15;
    const float random = float (n & 0xFFFFFF) / float (0x7FFFFF) - 1;
    return std::pow (float (h), 1 + 0.45f * stretch * stretch) * (1 + 0.035f * skew * skew * random);
}

Tables::Tables() : data (size_t (numShades * numLevels * (tableSize + 1)), 0.0f) { partials[1] = 1; }

TableMaker::TableMaker()
    : re (size_t (tableSize)), im (size_t (tableSize)), cosine (size_t (tableSize / 2)), sine (size_t (tableSize / 2)),
      level (size_t (maxHarmonic + 1)), reversed (size_t (tableSize))
{
    for (int i = 0; i < tableSize / 2; ++i)
    {
        cosine[size_t (i)] = float (std::cos (2 * pi * i / tableSize));
        sine[size_t (i)] = float (std::sin (2 * pi * i / tableSize));
    }
    for (int i = 0; i < tableSize; ++i)
        for (int b = 0; b < tableBits; ++b)
            if (i & (1 << b))
                reversed[size_t (i)] |= 1 << (tableBits - 1 - b);
}

void TableMaker::inverseTransform()
{
    for (size_t i = 0; i < size_t (tableSize); ++i)
        if (const auto j = size_t (reversed[i]); j > i)
        {
            std::swap (re[i], re[j]);
            std::swap (im[i], im[j]);
        }
    for (int half = 1; half < tableSize; half *= 2)
    {
        const int step = tableSize / (2 * half);
        for (int start = 0; start < tableSize; start += 2 * half)
        {
            auto* ar = re.data() + start; auto* ai = im.data() + start;
            auto* br = ar + half;         auto* bi = ai + half;
            for (int k = 0; k < half; ++k)
            {
                const float c = cosine[size_t (k * step)], s = sine[size_t (k * step)];
                const float xr = br[k] * c - bi[k] * s, xi = br[k] * s + bi[k] * c;
                br[k] = ar[k] - xr; bi[k] = ai[k] - xi;
                ar[k] += xr; ai[k] += xi;
            }
        }
    }
}

void TableMaker::make (const Recipe& recipe, Tables& t)
{
    recipe.levels (level.data());

    for (int h = 1; h <= bankSize; ++h)
        t.partials[size_t (h)] = level[size_t (h)];
    t.purity = level[1] * level[1];
    float reach = 1;
    for (int h = 1; h <= maxHarmonic; ++h)
        if (level[size_t (h)] > 0.03f)
            reach = float (h);
    t.reach = reach;

    // Two real waveforms fit in one complex transform: the first in the real part, the second in the imaginary part.
    float* waiting = nullptr;
    int waitingShade = 0, waitingTop = 0;
    const auto add = [&] (int shade, int top, bool second)
    {
        for (int h = 1; h <= top; ++h)
        {
            const float a = 0.5f * level[size_t (h)] * shadeGain (float (shade), float (h));
            // sin = (e^ix - e^-ix) / 2i. Times i for the second one.
            const auto k = size_t (h), m = size_t (tableSize - h);
            if (! second) { im[k] -= a; im[m] += a; }
            else          { re[k] += a; re[m] -= a; }
        }
    };
    const auto finish = [&] (float* first, float* second)
    {
        inverseTransform();
        std::copy (re.begin(), re.end(), first);
        first[tableSize] = first[0];
        if (second != nullptr)
        {
            std::copy (im.begin(), im.end(), second);
            second[tableSize] = second[0];
        }
    };
    for (int s = 0; s < numShades; ++s)
        for (int l = 0; l < numLevels; ++l)
        {
            const int top = maxHarmonic >> l;
            if (waiting == nullptr)
            {
                waiting = t.at (s, l); waitingShade = s; waitingTop = top;
                continue;
            }
            std::fill (re.begin(), re.end(), 0.0f);
            std::fill (im.begin(), im.end(), 0.0f);
            add (waitingShade, waitingTop, false);
            add (s, top, true);
            finish (waiting, t.at (s, l));
            waiting = nullptr;
        }
    static_assert (numShades * numLevels % 2 == 0);
}

TableSwap::TableSwap()
{
    for (auto& s : sets)
        s = std::make_unique<Tables>();
}

bool TableSwap::make (TableMaker& maker, const Recipe& recipe)
{
    if (ready.load (std::memory_order_acquire) >= 0)
        return false;
    // Nobody else changes these while nothing is ready, except that "old" can become free.
    const int a = now.load (std::memory_order_acquire), b = old.load (std::memory_order_acquire);
    int unused = 0;
    while (unused == a || unused == b)
        ++unused;
    maker.make (recipe, *sets[size_t (unused)]);
    ready.store (unused, std::memory_order_release);
    return true;
}

void TableSwap::take()
{
    if (old.load (std::memory_order_relaxed) >= 0)
        return;
    const int r = ready.load (std::memory_order_acquire);
    if (r < 0)
        return;
    old.store (now.load (std::memory_order_relaxed), std::memory_order_relaxed);
    now.store (r, std::memory_order_relaxed);
    position = 0;
    ready.store (-1, std::memory_order_release);
}

void TableSwap::advance (float step)
{
    if (old.load (std::memory_order_relaxed) < 0)
        return;
    position += step;
    if (position >= 1)
    {
        position = 1;
        old.store (-1, std::memory_order_release);
    }
}
}
