// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "Params.h"

#include <atomic>
#include <memory>

namespace surr
{
constexpr int tableBits = 11, tableSize = 1 << tableBits;
constexpr int maxHarmonic = 512;        // in the fullest table
constexpr int numLevels = 10;           // each has half the harmonics of the one before
constexpr int numShades = 14;           // from only the fundamental to everything
constexpr int bankSize = 48;            // partials that can be moved one by one

/** What decides the sound of one operator: the level of every harmonic. */
struct Recipe
{
    float tilt = -6, oddEven = 0, comb = 0, combSize = 3, formant = 0, formantAt = 6;
    std::array<float, numBars> bars {};

    bool operator== (const Recipe&) const = default;
    static Recipe from (const Values&, int op);
    /** Fills levels[1 .. maxHarmonic], so that the sum of their squares is 1. All zero if there is nothing left. */
    void levels (float* levels) const;
};

/** One operator's waveform, ready to play: a table for every shade of brightness and every pitch range. */
struct Tables
{
    std::vector<float> data;                    // [shade][level][tableSize + 1]
    std::array<float, bankSize + 1> partials {};
    float purity = 1;                           // 1 is a sine, 0 has nothing but overtones
    float reach = 1;                            // roughly the highest harmonic that matters, for limiting aliasing

    Tables();                                   // silent until something is made
    const float* at (int shade, int level) const { return data.data() + size_t ((shade * numLevels + level) * (tableSize + 1)); }
    float* at (int shade, int level) { return data.data() + size_t ((shade * numLevels + level) * (tableSize + 1)); }
};

/** How much a shade lets through of a harmonic. Shades lie between 0 and numShades - 1. */
float shadeGain (float shade, float harmonic);
/** The frequency of a partial compared to the fundamental, when stretch and skew are used. */
float partialRatio (int partial, float stretch, float skew, int copy);

/** Makes tables. It has its own memory, so that nothing is allocated while it works. Takes about 2 ms. */
class TableMaker
{
public:
    TableMaker();
    void make (const Recipe&, Tables&);
private:
    void inverseTransform();
    std::vector<float> re, im, cosine, sine, level;
    std::vector<int> reversed;
};

/** Three sets of tables for one operator. One thread makes them and the audio thread plays them, without locks. */
class TableSwap
{
public:
    TableSwap();

    // The making thread. Returns false if the audio thread has not taken the last set yet.
    bool make (TableMaker&, const Recipe&);

    // The audio thread.
    // Once at the start of each control step, in this order. Between two calls the sets do not change, and neither
    // the current nor the old one is written to.
    void advance (float step);          // how much of the fade the last step played. Lets go of the old set at the end
    void take();                        // starts on a new set, if there is one
    const Tables& current() const { return *sets[size_t (now.load (std::memory_order_relaxed))]; }
    const Tables* fadingOut() const { const int o = old.load (std::memory_order_relaxed); return o < 0 ? nullptr : sets[size_t (o)].get(); }
    float fade() const { return position; }

private:
    std::array<std::unique_ptr<Tables>, 3> sets;
    std::atomic<int> now { 0 }, old { -1 }, ready { -1 };
    float position = 1;
};
}
