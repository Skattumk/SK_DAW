// SPDX-License-Identifier: AGPL-3.0-only
#include "Voice.h"

#include <algorithm>

namespace surr
{
namespace
{
constexpr float shortestAttack = 0.7f;      // ms. Shorter than this is a click.
constexpr float silence = 1.0e-5f;

float softClip (float x)
{
    x = clampf (x, -3, 3);
    return x * (27 + x * x) / (27 + 9 * x * x);
}

/** Where copy i of n sits, from -1 to 1. The pitches are not evenly spread, or they would beat in step. */
float copyDetune (int i, int n)
{
    if (n < 2)
        return 0;
    static constexpr float nudge[maxCopies] { 0.0f, 0.03f, -0.045f, 0.02f, -0.025f, 0.04f, -0.03f, 0.0f };
    return float (2 * i) / float (n - 1) - 1 + nudge[i] * (n > 2 ? 1.0f : 0.0f);
}

float copyPan (int i, int n)
{
    if (n < 2)
        return 0;
    // Neighbours in pitch go to opposite sides, so that neither side is the sharp one.
    const float away = float (n - i / 2 * 2 - 1) / float (n - 1);
    return (i % 2 == 0 ? -1.0f : 1.0f) * (n > 2 ? std::max (away, 0.15f) : 1.0f);
}

struct ShadeTable
{
    float gain[numShades + 1][bankSize + 1] {};
    ShadeTable()
    {
        for (int s = 0; s <= numShades; ++s)
            for (int h = 1; h <= bankSize; ++h)
                gain[s][h] = shadeGain (float (s), float (h));
    }
};
const ShadeTable shadeTable;

// Average formants of spoken vowels (o, å, a, e, i), in Hz.
constexpr float vowels[5][3] { { 310, 760, 2300 }, { 520, 900, 2450 }, { 730, 1150, 2500 }, { 500, 1850, 2550 }, { 280, 2250, 3050 } };
}

//==============================================================================
float Envelope::advance (float ms, float a, float d, float s, float r)
{
    if (stage == attacking)
    {
        const float length = std::max (a, shortestAttack);
        const float left = (1 - value) * length;
        if (ms < left)
            return value += ms / length;
        value = 1;
        ms -= std::max (left, 0.0f);
        stage = falling;
    }
    if (stage == falling)
        value = s + (value - s) * expNeg (5 * ms / std::max (d, 0.5f));
    else if (stage == releasing)
    {
        value *= expNeg (5 * ms / std::max (r, 0.5f));
        if (value < silence)
            reset();
    }
    return value;
}

void Lfo::advance (float cycles, float ms, Random& r)
{
    phase += cycles;
    ageMs += ms;
    if (phase >= 1)
    {
        phase -= std::floor (phase);
        held = nextHeld;
        nextHeld = r.bipolar();
    }
}

void Lfo::follow (double cycles, float ms, uint32_t which)
{
    const double whole = std::floor (cycles);
    const auto randomAt = [&] (double cycle)
    {
        Random r;
        r.state = (uint32_t (int64_t (cycle)) * 0x9E3779B1u ^ (which + 1) * 0x85EBCA77u) | 1;
        r.next(); r.next();
        return r.bipolar();
    };
    phase = float (cycles - whole);
    ageMs += ms;
    held = randomAt (whole);
    nextHeld = randomAt (whole + 1);
}

float Lfo::value (int shape) const
{
    switch (shape)
    {
        case 0:  return std::sin (6.28318531f * phase);
        case 1:  return phase < 0.25f ? 4 * phase : (phase < 0.75f ? 2 - 4 * phase : 4 * phase - 4);
        case 2:  return 1 - 2 * phase;
        case 3:  return 2 * phase - 1;
        case 4:  return phase < 0.5f ? 1.0f : -1.0f;
        case 5:  return held;
        default: { const float x = phase * phase * (3 - 2 * phase); return held + (nextHeld - held) * x; }
    }
}

//==============================================================================
void Voice::start (const Shared& s, int newNote, float newVelocity, float fromPitch, uint32_t newOrder, Random& r)
{
    reset();
    isActive = first = true;
    rng.state = r.next() | 1;
    order = newOrder;
    copies = std::clamp (s.copies, 1, maxCopies);
    copyGain = 1 / std::sqrt (float (copies));
    random = r.bipolar();
    const bool anyPhase = s.v[P::phase] > 0.5f || copies > 1;
    for (int c = 0; c < copies; ++c)
        for (int o = 0; o < numOps; ++o)
        {
            phase[c][o] = anyPhase ? r.next() : 0;
            noiseSeed[c][o] = r.next() | 1;
            for (int h = 0; h < bankSize; ++h)
                bankPhase[o][c][h] = anyPhase ? r.next() : 0;
        }
    for (auto& l : lfo)
        l.start (r);
    pitch = fromPitch;
    change (s, newNote, newVelocity, newOrder, true);
}

void Voice::change (const Shared& s, int newNote, float newVelocity, uint32_t newOrder, bool retrigger)
{
    note = newNote;
    order = newOrder;
    isReleased = heldByPedal = false;
    targetPitch = float (newNote);
    const float glide = s.v[P::glide];
    if (glide < 1)
        pitch = targetPitch;
    glidePerMs = glide < 1 ? 0 : std::abs (targetPitch - pitch) / glide;
    if (retrigger)
    {
        velocity = newVelocity;
        amp.start(); env1.start(); env2.start();
        for (auto& e : opEnv)
            e.start();
    }
}

void Voice::release()
{
    isReleased = true;
    amp.stop(); env1.stop(); env2.stop();
    for (auto& e : opEnv)
        e.stop();
}

void Voice::control (const Shared& s, int numSamples)
{
    if (first)
    {
        calculate (s, 0, 0);
        first = false;
    }
    calculate (s, 1000.0f * float (numSamples) / s.rate, numSamples);
}

void Voice::calculate (const Shared& s, float ms, int numSamples)
{
    // With no samples this sets the starting values. Otherwise it makes ramps from where things are now.
    const bool snap = numSamples == 0;
    const float perSample = snap ? 0.0f : 1.0f / float (numSamples);
    const auto ramp = [&] (float& now, float& step, float target)
    {
        if (snap) { now = target; step = 0; }
        else      step = (target - now) * perSample;
    };
    const float* v = s.v;
    const float tail = s.tailFactor;

    // Envelopes, LFOs and the wires between them and the sound.
    const auto adsr = [&] (Envelope& e, int at, bool sustains = true)
    {
        return e.advance (ms, v[at], v[at + 1] * tail, sustains ? v[at + 2] : 0.0f, v[at + 3] * tail);
    };
    const float ampValue = adsr (amp, P::ampEnv);
    const float e1 = adsr (env1, P::env1), e2 = adsr (env2, P::env2);
    float opLevel[numOps];
    for (int o = 0; o < numOps; ++o)
        opLevel[o] = adsr (opEnv[size_t (o)], P::op (o, P::attack));

    float source[numSources] {};
    source[srcEnv1] = e1; source[srcEnv2] = e2; source[srcAmpEnv] = ampValue;
    source[srcVelocity] = velocity; source[srcKey] = clampf (float (note - 60) / 48.0f, -1, 1);
    source[srcWheel] = s.wheel; source[srcPressure] = std::max (s.pressure, pressure); source[srcRandom] = random;

    float target[numTargets] {};
    // First what steers the LFOs, then the rest, so that a wire to an LFO works in the same step.
    for (int i = 0; i < s.numActiveSlots; ++i)
        if (const auto& w = s.slots[size_t (i)]; w.target >= dstLfo1Rate)
            target[w.target] += w.amount * source[w.source];
    for (int l = 0; l < 2; ++l)
    {
        const int at = l == 0 ? P::lfo1 : P::lfo2;
        auto& own = lfo[size_t (l)];
        own.advance (ms * s.lfoCycles[size_t (l)] * exp2f4 (4 * target[dstLfo1Rate + l]), ms, rng);
        const auto& used = v[at + P::common] > 0.5f ? s.commonLfo[size_t (l)] : own;
        const float faded = v[at + P::fade] < 1 ? 1.0f : std::min (own.ageMs / v[at + P::fade], 1.0f);
        source[srcLfo1 + l] = used.value (int (v[at + P::shape])) * faded * clampf (v[at + P::depth] + target[dstLfo1Depth + l], 0, 1);
    }
    for (int i = 0; i < s.numActiveSlots; ++i)
        if (const auto& w = s.slots[size_t (i)]; w.target < dstLfo1Rate)
            target[w.target] += w.amount * source[w.source];

    // Pitch.
    if (glidePerMs > 0)
    {
        const float move = glidePerMs * ms;
        pitch = pitch < targetPitch ? std::min (pitch + move, targetPitch) : std::max (pitch - move, targetPitch);
    }
    const float shift = v[P::tune] * 0.01f + s.wobble + target[dstPitch];
    const float detune = clampf (s.detune + 50 * target[dstDetune], 0, 150) * 0.01f;

    float cyclesOf[numOps];     // per sample, for the middle copy
    const float limit = s.rate - 40000;     // what folds down from here cannot be heard
    for (int o = 0; o < numOps; ++o)
    {
        const float key = v[P::op (o, P::track)] > 0.5f ? pitch + s.bend : 60.0f;
        const float semitones = key + shift + s.opSemitones[size_t (o)] + target[dstPitch1 + o];
        cyclesOf[o] = std::min (440.0f * exp2f4 ((semitones - 69) / 12) / s.rate, 0.45f);
    }

    // Levels and the matrix. Fast modulation makes tones above what the sample rate can hold, so hold it back before that.
    float fmTarget[4][4];
    const float fmAmount = clampf (1 + target[dstFm], 0, 4);
    for (int o = 0; o < numOps; ++o)
    {
        const float sens = v[P::op (o, P::velocity)];
        opLevel[o] *= (1 - sens + sens * velocity * velocity) * clampf (1 + target[dstLevel1 + o], 0, 2);
        ramp (level[o], levelStep[o], opLevel[o]);
    }
    float swing[numOps] {};
    for (int to = 0; to < numOps; ++to)
    {
        for (int from = 0; from < numOps; ++from)
        {
            fmTarget[from][to] = s.fm[size_t (from * numOps + to)] * fmAmount;
            if (fmTarget[from][to] > 0)
            {
                const float reach = s.noise[size_t (from)] ? 4.0f : std::min (s.tables[size_t (from)]->reach, exp2f4 (shade[from] * 0.75f));
                swing[to] += (6.283f * fmTarget[from][to] + 0.7f) * opLevel[from] * cyclesOf[from] * s.rate * std::min (reach, 8.0f);
            }
        }
        const float room = std::max (limit - cyclesOf[to] * s.rate, 2000.0f);
        if (swing[to] > room)
        {
            for (int from = 0; from < numOps; ++from)
                fmTarget[from][to] *= room / swing[to];
            swing[to] = room;
        }
    }
    anyFm = false;
    for (int from = 0; from < numOps; ++from)
        for (int to = 0; to < numOps; ++to)
        {
            anyFm = anyFm || fm[from][to] > 0 || fmTarget[from][to] > 0;
            ramp (fm[from][to], fmStep[from][to], fmTarget[from][to]);
            if (s.anyRing)
                ramp (ring[from][to], ringStep[from][to], s.ring[size_t (from * numOps + to)]);
        }
    if (s.anyRing)
        for (int to = 0; to < numOps; ++to)
        {
            float wet = 0;
            for (int from = 0; from < numOps; ++from)
                wet += s.ring[size_t (from * numOps + to)];
            ramp (ringDry[to], ringDryStep[to], std::max (1 - wet, 0.0f));
        }

    // Brightness: which tables to read.
    for (int o = 0; o < numOps; ++o)
    {
        const auto i = size_t (o);
        float bright = v[P::op (o, P::sharp)] + target[dstSharp] + target[dstSharp1 + o] + s.brighter;
        noiseCoef[o] = 1 - expNeg (6.2832f * std::min (180 * exp2f4 (7 * clampf (bright, 0, 1)), 0.45f * s.rate) / s.rate);
        // Harmonic number h swings h times as far as the fundamental.
        const float top = std::max (limit / (cyclesOf[o] * s.rate + swing[o]), 1.0f);
        const float highest = std::log2 (top) / 0.75f + 0.1f;
        const float wanted = clampf (std::min (bright * float (numShades - 1), swing[o] > 0 ? highest : 99.0f), 0, float (numShades - 1));
        if (snap)
            shade[o] = wanted;
        int low = int (shade[o]);
        if (wanted < shade[o] && float (low) == shade[o])
            --low;
        low = std::clamp (low, 0, numShades - 2);
        const float end = clampf (wanted - float (low), 0, 1);
        shadeMix[o] = shade[o] - float (low);
        shadeMixStep[o] = (end - shadeMix[o]) * perSample;
        shade[o] = float (low) + end;

        const float widest = cyclesOf[o] * s.rate * exp2f4 (detune / 12) * float (maxHarmonic);
        const int range = std::clamp (int (std::ceil (std::log2 (std::max (widest / (0.5f * s.rate), 1.0e-6f)))), 0, numLevels - 1);
        tables[0][o] = s.tables[i]->at (low, range);
        tables[1][o] = s.tables[i]->at (low + 1, range);
        const auto* old = s.oldTables[i] != nullptr ? s.oldTables[i] : s.tables[i];
        tables[2][o] = old->at (low, range);
        tables[3][o] = old->at (low + 1, range);
        fade[o] = s.tableFade[i];
        fadeStep[o] = (s.tableFadeEnd[i] - s.tableFade[i]) * perSample;

        bankCount[o] = 0;
        if (s.bank[i])
        {
            ratios = s.ratios;
            const int most = std::min (bankSize, 96 / copies);
            const float mix = shade[o] - float (int (shade[o]));
            const auto* g0 = shadeTable.gain[int (shade[o])];
            const auto* g1 = shadeTable.gain[int (shade[o]) + 1];
            const float audible = 21500 / s.rate, base = cyclesOf[o];        // above that nobody hears them
            // Switched on in the middle of a note: carry on from where the table was.
            const bool joins = ! snap && ! usedBank[o];
            if (joins)
                for (int c = 0; c < copies; ++c)
                    for (int h = 1; h <= bankSize; ++h)
                        bankPhase[o][c][h - 1] = phase[c][o] * uint32_t (h);
            for (int h = 1; h <= most; ++h)
            {
                const float f = base * s.ratios[o][0][h];
                float a = s.tables[i]->partials[size_t (h)] * (g0[h] + (g1[h] - g0[h]) * mix);
                a *= clampf ((audible - f) * 60, 0, 1);
                if (joins)
                    bankLevel[o][h - 1] = a;
                ramp (bankLevel[o][h - 1], bankLevelStep[o][h - 1], a);
                if (a > 1.0e-4f || bankLevel[o][h - 1] > 1.0e-4f)
                    bankCount[o] = h;
            }
            bankCount[o] = (bankCount[o] + 7) / 8 * 8;
            bankModulated[o] = false;
            for (int from = 0; from < numOps; ++from)
                bankModulated[o] = bankModulated[o] || fm[from][o] > 0 || fmTarget[from][o] > 0;
        }
        usedBank[o] = s.bank[i];
    }

    // Each copy has its own pitch and place.
    const float pan = target[dstPan];
    for (int c = 0; c < copies; ++c)
    {
        const float factor = exp2f4 (copyDetune (c, copies) * detune / 12) * 4294967296.0f;
        const float place = copyPan (c, copies) * s.spread;
        for (int o = 0; o < numOps; ++o)
        {
            const auto next = uint32_t (std::min (cyclesOf[o] * factor, 2.1e9f));
            if (snap) { inc[c][o] = next; incStep[c][o] = 0; }
            else      incStep[c][o] = uint32_t (int32_t (std::lround (double (int64_t (next) - int64_t (inc[c][o])) * double (perSample))));
            const float where = clampf (place + v[P::op (o, P::pan)] + pan, -1, 1);
            const float loud = v[P::op (o, P::out)] * v[P::op (o, P::out)] * copyGain;
            ramp (gainL[c][o], gainLStep[c][o], loud * std::sqrt (0.5f * (1 - where)) * 1.41421356f);
            ramp (gainR[c][o], gainRStep[c][o], loud * std::sqrt (0.5f * (1 + where)) * 1.41421356f);
            if (s.bank[size_t (o)])
                for (int h = 1; h <= bankCount[o]; ++h)
                    bankInc[o][c][h - 1] = uint32_t (std::min (cyclesOf[o] * s.ratios[o][c][h] * factor, 2.1e9f));
        }
    }

    // An extra sine an octave down, from the fat macro. Never lower than speakers can play.
    float sub = 440 * exp2f4 ((pitch + s.bend + shift - 69) / 12);
    if (sub > 65)
        sub *= 0.5f;
    subInc = uint32_t (clampf (sub / s.rate, 0, 0.4f) * 4294967296.0f);
    ramp (subGain, subGainStep, std::max (s.fat, 0.0f) * 0.55f);

    // Filter. Another type starts at its own settings, not with a sweep from those of the old one.
    const bool otherType = filterType != s.filterType;
    filterType = s.filterType;
    const auto glideTo = [&] (float& now, float& step, float wanted) { if (otherType) now = wanted; ramp (now, step, wanted); };
    if (filterType != filterOff)
    {
        const float key = v[P::filter + P::filterKey] * (pitch - 60) / 12;
        const float octaves = 8 * (v[P::filter + P::filterEnv] * e1 + target[dstCutoff]) + key + s.brighter * 5;
        const float hz = clampf (v[P::filter + P::cutoff] * exp2f4 (octaves), 16, std::min (20000.0f, 0.42f * s.rate));
        const float res = clampf (v[P::filter + P::resonance] + target[dstResonance], 0, 1);
        const auto warp = [&] (float f) { return std::tan (3.14159265f * std::min (f, 0.42f * s.rate) / s.rate); };
        if (filterType == vowel)
        {
            const float x = clampf (std::log2 (hz / 20) / 9.9658f, 0, 1) * 3.9999f;
            const int a = int (x); const float m = x - float (a);
            for (int f = 0; f < 3; ++f)
                glideTo (vowelCut[f], vowelCutStep[f], warp (vowels[a][f] * std::pow (vowels[a + 1][f] / vowels[a][f], m)));
            glideTo (damp1, damp1Step, 0.32f - 0.24f * res);
        }
        else
        {
            glideTo (cut, cutStep, warp (hz));
            const float open = (1 - res) * std::sqrt (1 - res);
            glideTo (damp1, damp1Step, filterType == lowPass24 ? 1.848f - 0.6f * res : 0.05f + 1.364f * open);
            glideTo (damp2, damp2Step, 0.05f + 0.715f * open);
        }
        const float d = v[P::filter + P::filterDrive];
        glideTo (drive, driveStep, d * d * 12);
    }

    // Volume.
    if (killGain < 1)
        killGain = std::max (killGain - ms / 4, 0.0f);
    const float sens = v[P::ampEnv + 4];
    const float loud = 0.5f * ampValue * (1 - sens + sens * velocity * velocity) * clampf (1 + target[dstVolume], 0, 2) * killGain;
    ramp (ampGain, ampGainStep, snap ? 0.0f : loud);
    if (! snap && ((amp.stage == Envelope::idle || killGain <= 0) && ampGain < silence))
        isActive = false;
}

//==============================================================================
float Voice::bankSample (int o, int c, float cycles, const float* levels)
{
    // Every partial is its own sine. That is what makes stretching possible.
    F4 sum (0.0f);
    auto* p = bankPhase[o][c];
    const auto* d = bankInc[o][c];
    const auto* r = ratios[o][c] + 1;
    const int n = bankCount[o];
    for (int h = 0; h < n; h += 4)
    {
        const auto next = I4::load (p + h) + I4::load (d + h);
        next.store (p + h);
        sum += sineOf (next + toPhase (F4 (cycles) * F4::load (r + h))) * F4::load (levels + h);
    }
    return sum.sum();
}

/** The same for many samples at once, for an operator that nothing modulates. That is a good deal quicker. */
void Voice::bankBlock (int o, int c, float* out, int n, bool last)
{
    for (int i = 0; i < n; ++i)
        out[4 * i] = 0;
    const int count = bankCount[o];
    for (int h = 0; h < count; h += 8)
    {
        auto p1 = I4::load (bankPhase[o][c] + h), p2 = I4::load (bankPhase[o][c] + h + 4);
        const auto d1 = I4::load (bankInc[o][c] + h), d2 = I4::load (bankInc[o][c] + h + 4);
        auto a1 = F4::load (bankLevel[o] + h), a2 = F4::load (bankLevel[o] + h + 4);
        const auto s1 = F4::load (bankLevelStep[o] + h), s2 = F4::load (bankLevelStep[o] + h + 4);
        for (int i = 0; i < n; ++i)
        {
            p1 += d1; p2 += d2;
            out[4 * i] += (sineOf (p1) * a1 + sineOf (p2) * a2).sum();
            a1 += s1; a2 += s2;
        }
        p1.store (bankPhase[o][c] + h); p2.store (bankPhase[o][c] + h + 4);
        if (last) { a1.store (bankLevel[o] + h); a2.store (bankLevel[o] + h + 4); }
    }
}

template <bool fading, int matrix, int extra>
void Voice::oscillate (const Shared& s, float* left, float* right, int n)
{
    // With modulation every sample of a copy must wait for the one before. Taking the copies in turn for each
    // sample gives the processor something to do while it waits.
    struct Copy { I4 ph, in, inStep, seed; F4 o1, o2, gl, gr, glStep, grStep, hiss; };
    Copy all[maxCopies];
    for (int c = 0; c < copies; ++c)
        all[c] = { I4::load (phase[c]), I4::load (inc[c]), I4::load (incStep[c]), I4::load (noiseSeed[c]), F4::load (out1[c]), F4::load (out2[c]),
                   F4::load (gainL[c]), F4::load (gainR[c]), F4::load (gainLStep[c]), F4::load (gainRStep[c]), F4::load (noiseState[c]) };

    auto lev = F4::load (level), mix = F4::load (shadeMix), newer = F4::load (fade), dry = F4::load (ringDry);
    const auto levStep = F4::load (levelStep), mixStep = F4::load (shadeMixStep), newerStep = F4::load (fadeStep), dryStep = F4::load (ringDryStep);
    F4 m[4] { F4::load (fm[0]), F4::load (fm[1]), F4::load (fm[2]), F4::load (fm[3]) };
    const F4 mStep[4] { F4::load (fmStep[0]), F4::load (fmStep[1]), F4::load (fmStep[2]), F4::load (fmStep[3]) };
    F4 rg[4] { F4::load (ring[0]), F4::load (ring[1]), F4::load (ring[2]), F4::load (ring[3]) };
    const F4 rgStep[4] { F4::load (ringStep[0]), F4::load (ringStep[1]), F4::load (ringStep[2]), F4::load (ringStep[3]) };

    // Which operators come from where. Noise has the same strength per Hz at every sample rate.
    alignas (16) float partials[extra > 1 ? numOps : 1][bankSize];
    alignas (16) float ready[extra > 0 ? maxCopies : 1][extra > 0 ? 4 * maxChunk : 4];
    alignas (16) float fromNoise[4] {}, tableOnly[4] { 1, 1, 1, 1 };
    if constexpr (extra > 0)
        for (int o = 0; o < numOps; ++o)
        {
            const bool noisy = s.noise[size_t (o)], bank = s.bank[size_t (o)];
            tableOnly[o] = noisy || bank ? 0.0f : 1.0f;
            fromNoise[o] = noisy ? 1.2f * std::sqrt (s.rate / 96000) : 0.0f;
            if constexpr (extra > 1)
                if (bank && bankModulated[o])
                    std::copy_n (bankLevel[o], bankCount[o], partials[o]);
            for (int c = 0; c < copies; ++c)
                if (bank && ! bankModulated[o])
                    bankBlock (o, c, ready[c] + o, n, c == copies - 1);
                else
                    for (int i = 0; i < n; ++i)
                        ready[c][4 * i + o] = 0;
        }
    const auto noiseGain = F4::load (fromNoise), coefficient = F4::load (noiseCoef), fromTables = F4::load (tableOnly);

    alignas (16) uint32_t index[4];
    const auto read = [&] (const float* const* dark, const float* const* light, F4 between)
    {
        F4 a, b, x, y;
        lookup (dark, index, a, b);
        lookup (light, index, x, y);
        a = a + (b - a) * between;
        x = x + (y - x) * between;
        return a + (x - a) * mix;
    };

    for (int i = 0; i < n; ++i)
    {
        F4 sumL (0.0f), sumR (0.0f);
        for (int c = 0; c < copies; ++c)
        {
            auto& k = all[c];
            F4 mod (0.0f), push (0.0f);
            k.ph += k.in; k.in += k.inStep;
            auto at = k.ph;
            if constexpr (matrix > 0)
            {
                // The average of the last two samples calms feedback down, and keeps the highest tones out of the matrix.
                mod = (k.o1 + k.o2) * F4 (0.5f);
                push = m[0] * mod.template splat<0>() + m[1] * mod.template splat<1>() + m[2] * mod.template splat<2>() + m[3] * mod.template splat<3>();
                at += toPhase (push);
            }
            at.store (index);
            for (auto& x : index)
                x >>= (32 - tableBits);
            const auto between = fractionOf<tableBits> (at);
            F4 x = read (tables[0], tables[1], between);
            if constexpr (fading)
            {
                const auto was = read (tables[2], tables[3], between);
                x = was + (x - was) * newer;
            }
            if constexpr (extra > 0)
            {
                k.seed = shuffleBits (k.seed);
                k.hiss += (bipolar (k.seed) - k.hiss) * coefficient;
                x = x * fromTables + k.hiss * noiseGain + F4::load (ready[c] + 4 * i);
            }
            if constexpr (extra > 1)
            {
                alignas (16) float lanes[4], cycles[4];
                x.store (lanes); push.store (cycles);
                for (int o = 0; o < numOps; ++o)
                    if (bankModulated[o] && s.bank[size_t (o)])
                        lanes[o] = bankSample (o, c, cycles[o], partials[o]);
                x = F4::load (lanes);
            }
            if constexpr (matrix > 1)
                x = x * (dry + rg[0] * mod.template splat<0>() + rg[1] * mod.template splat<1>() + rg[2] * mod.template splat<2>() + rg[3] * mod.template splat<3>());
            x = x * lev;
            k.o2 = k.o1; k.o1 = x;
            sumL += x * k.gl; sumR += x * k.gr;
            k.gl += k.glStep; k.gr += k.grStep;
        }
        left[i] += sumL.sum();
        right[i] += sumR.sum();
        lev += levStep; mix += mixStep;
        if constexpr (fading) newer += newerStep;
        if constexpr (matrix > 0) for (int j = 0; j < 4; ++j) m[j] += mStep[j];
        if constexpr (matrix > 1)
        {
            dry += dryStep;
            for (int j = 0; j < 4; ++j) rg[j] += rgStep[j];
        }
        if constexpr (extra > 1)
            for (int o = 0; o < numOps; ++o)
                if (bankModulated[o] && s.bank[size_t (o)])
                    for (int h = 0; h < bankCount[o]; h += 4)
                        (F4::load (partials[o] + h) + F4::load (bankLevelStep[o] + h)).store (partials[o] + h);
    }

    for (int c = 0; c < copies; ++c)
    {
        const auto& k = all[c];
        k.ph.store (phase[c]); k.in.store (inc[c]); k.seed.store (noiseSeed[c]);
        k.o1.store (out1[c]); k.o2.store (out2[c]); k.gl.store (gainL[c]); k.gr.store (gainR[c]); k.hiss.store (noiseState[c]);
    }
    lev.store (level); mix.store (shadeMix); newer.store (fade); dry.store (ringDry);
    for (int j = 0; j < 4; ++j) { m[j].store (fm[j]); rg[j].store (ring[j]); }
    if constexpr (extra > 1)
        for (int o = 0; o < numOps; ++o)
            if (bankModulated[o] && s.bank[size_t (o)])
                std::copy_n (partials[o], bankCount[o], bankLevel[o]);
}

void Voice::runFilter (float* left, float* right, int n)
{
    const auto step = [] (float (&z)[2][4], F4 x, F4 g, F4 k, F4& low, F4& band)
    {
        auto z1 = F4::load (z[0]), z2 = F4::load (z[1]);
        const F4 a1 = F4 (1.0f) / (F4 (1.0f) + g * (g + k)), a2 = g * a1;
        const F4 v3 = x - z2, v1 = a1 * z1 + a2 * v3, v2 = z2 + a2 * z1 + g * a2 * v3;
        (v1 + v1 - z1).store (z[0]); (v2 + v2 - z2).store (z[1]);
        low = v2; band = v1;
    };
    for (int i = 0; i < n; ++i)
    {
        float l = left[i], r = right[i];
        if (drive > 0.001f || driveStep != 0)
        {
            const float gain = 1 + drive, back = 1 / std::sqrt (1 + 0.8f * drive);
            l = softClip (l * gain) * back; r = softClip (r * gain) * back;
            drive += driveStep;
        }
        const F4 x (l, r, 0.0f, 0.0f);
        F4 low, band, y;
        if (filterType == vowel)
        {
            y = F4 (0.0f);
            static constexpr float weight[3] { 1.0f, 0.8f, 0.45f };
            for (int f = 0; f < 3; ++f)
            {
                step (state[f], x, F4 (vowelCut[f]), F4 (damp1), low, band);
                y += band * F4 (weight[f] * (0.35f + damp1 * 1.6f));
                vowelCut[f] += vowelCutStep[f];
            }
            y = y + x * F4 (0.03f);
        }
        else
        {
            const F4 g (cut), k (damp1);
            step (state[0], x, g, k, low, band);
            switch (filterType)
            {
                case lowPass24: step (state[1], low, g, F4 (damp2), y, band); break;
                case lowPass12: y = low; break;
                case bandPass:  y = band * F4 (0.4f + 0.6f * damp1); break;
                case highPass:  y = x - k * band - low; break;
                default:        y = x - k * band; break;
            }
            cut += cutStep; damp2 += damp2Step;
        }
        damp1 += damp1Step;
        alignas (16) float o[4];
        y.store (o);
        left[i] = o[0]; right[i] = o[1];
    }
}

void Voice::render (const Shared& s, float* mixL, float* mixR, int n)
{
    float l[maxChunk] {}, r[maxChunk] {};
    bool fading = false;
    int extra = 0;
    for (int o = 0; o < numOps; ++o)
    {
        const auto i = size_t (o);
        fading = fading || s.oldTables[i] != nullptr;
        extra = std::max (extra, s.bank[i] && bankModulated[o] ? 2 : (s.bank[i] || s.noise[i] ? 1 : 0));
    }
    // Every combination is compiled on its own, so that no sample has to ask.
    using Run = void (Voice::*) (const Shared&, float*, float*, int);
    static constexpr Run runs[2][3][3] {
        { { &Voice::oscillate<false, 0, 0>, &Voice::oscillate<false, 0, 1>, &Voice::oscillate<false, 1, 2> },
          { &Voice::oscillate<false, 1, 0>, &Voice::oscillate<false, 1, 1>, &Voice::oscillate<false, 1, 2> },
          { &Voice::oscillate<false, 2, 0>, &Voice::oscillate<false, 2, 1>, &Voice::oscillate<false, 2, 2> } },
        { { &Voice::oscillate<true, 0, 0>, &Voice::oscillate<true, 0, 1>, &Voice::oscillate<true, 1, 2> },
          { &Voice::oscillate<true, 1, 0>, &Voice::oscillate<true, 1, 1>, &Voice::oscillate<true, 1, 2> },
          { &Voice::oscillate<true, 2, 0>, &Voice::oscillate<true, 2, 1>, &Voice::oscillate<true, 2, 2> } } };
    const auto run = runs[fading ? 1 : 0][s.anyRing ? 2 : (anyFm ? 1 : 0)][extra];
    (this->*run) (s, l, r, n);

    if (filterType != filterOff)
        runFilter (l, r, n);

    if (subGain > 1.0e-5f || subGainStep != 0)
        for (int i = 0; i < n; ++i)
        {
            subPhase += subInc;
            const float x = std::sin (float (int32_t (subPhase)) * (6.283185307f / 4294967296.0f)) * subGain;
            l[i] += x; r[i] += x;
            subGain += subGainStep;
        }
    else
        subPhase += subInc * uint32_t (n);

    for (int i = 0; i < n; ++i)
    {
        mixL[i] += l[i] * ampGain;
        mixR[i] += r[i] * ampGain;
        ampGain += ampGainStep;
    }
}
}
