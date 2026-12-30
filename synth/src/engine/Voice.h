// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "Partials.h"
#include "Simd.h"

namespace surr
{
constexpr int maxCopies = 8;                // unison
constexpr int maxChunk = 256;               // internal samples in one control step, at most

/** A small, quick random generator. The same start gives the same sound, which the tests need. */
struct Random
{
    uint32_t state = 0x1234567;
    uint32_t next() { state ^= state << 13; state ^= state >> 17; state ^= state << 5; return state; }
    float bipolar() { return float (int32_t (next())) * (1.0f / 2147483648.0f); }
};

/** Attack in a straight line, then exponential falls. */
struct Envelope
{
    enum Stage { idle, attacking, falling, releasing };
    Stage stage = idle;
    float value = 0;

    void start() { stage = attacking; }
    void stop() { if (stage != idle) stage = releasing; }
    void reset() { stage = idle; value = 0; }
    /** Moves on by a number of milliseconds. */
    float advance (float ms, float a, float d, float s, float r);
};

struct Lfo
{
    float phase = 0, held = 0, nextHeld = 0, ageMs = 0;
    void start (Random& r) { phase = 0; ageMs = 0; held = r.bipolar(); nextHeld = r.bipolar(); }
    void advance (float cycles, float ms, Random& r);
    /** Goes to a place in the song instead. The random shapes are the same there every time it is played. */
    void follow (double cycles, float ms, uint32_t which);
    float value (int shape) const;
};

/** Everything that is the same for all voices during one control step. The synth fills it in. */
struct Shared
{
    const float* v = nullptr;               // the settings, smoothed
    float rate = 96000;                     // of the oscillators
    int oversampling = 2;
    std::array<const Tables*, numOps> tables {}, oldTables {};
    std::array<float, numOps> tableFade {}, tableFadeEnd {};    // how much of the new tables, at both ends of the step
    std::array<bool, numOps> bank {}, noise {};
    const float (*ratios)[maxCopies][bankSize + 1] = nullptr;   // [op][copy][partial]
    std::array<float, numOps> opSemitones {};
    std::array<float, numOps * numOps> fm {}, ring {};          // in cycles, and 0..1
    bool anyRing = false;
    float bend = 0, wheel = 0, pressure = 0;
    float brighter = 0, fat = 0, tailFactor = 1, wobble = 0;    // from the macros
    float detune = 0, spread = 0;
    int copies = 1;
    std::array<float, 2> lfoCycles {};      // per millisecond
    std::array<Lfo, 2> commonLfo;
    int filterType = 0;
    struct Slot { int source, target; float amount; };
    std::array<Slot, numSlots> slots {};
    int numActiveSlots = 0;
};

/** One note: up to eight detuned copies of the four operators, a filter and the envelopes. */
class Voice
{
public:
    void start (const Shared&, int note, float velocity, float fromPitch, uint32_t order, Random&);
    /** A new note in the same voice. */
    void change (const Shared&, int note, float velocity, uint32_t order, bool retrigger);
    void release();
    void kill() { if (killGain == 1) killGain = 0.9999f; }
    void reset() { *this = Voice(); }

    /** Works out where everything goes during the next samples (internal rate). */
    void control (const Shared&, int numSamples);
    /** Adds samples to the mix. May be called several times for one control step. */
    void render (const Shared&, float* left, float* right, int numSamples);

    bool active() const { return isActive; }
    bool released() const { return isReleased; }
    bool dying() const { return killGain < 1; }
    float loudness() const { return amp.value * killGain; }
    float currentPitch() const { return pitch; }

    int note = -1;
    uint32_t order = 0;
    bool heldByPedal = false;
    float pressure = 0;

private:
    /** matrix: 0 the operators leave each other alone, 1 FM, 2 also ring.
        extra: 0 only tables, 1 also noise or partials that nothing modulates, 2 also partials that are modulated. */
    template <bool fading, int matrix, int extra> void oscillate (const Shared&, float* l, float* r, int n);
    void calculate (const Shared&, float ms, int numSamples);
    float bankSample (int op, int copy, float cycles, const float* levels);
    void bankBlock (int op, int copy, float* out, int n, bool last);       // writes every fourth number
    void runFilter (float* l, float* r, int n);

    bool isActive = false, isReleased = false, first = false;
    float velocity = 1, pitch = 60, targetPitch = 60, glidePerMs = 0, random = 0, killGain = 1;
    Envelope amp, env1, env2;
    std::array<Envelope, numOps> opEnv;
    std::array<Lfo, 2> lfo;
    Random rng;

    int copies = 1;
    float copyGain = 1;
    alignas (16) uint32_t phase[maxCopies][4] {}, inc[maxCopies][4] {}, incStep[maxCopies][4] {};
    alignas (16) float out1[maxCopies][4] {}, out2[maxCopies][4] {}, noiseState[maxCopies][4] {};
    uint32_t noiseSeed[maxCopies][4] {};
    alignas (16) float level[4] {}, levelStep[4] {};
    alignas (16) float gainL[maxCopies][4] {}, gainLStep[maxCopies][4] {}, gainR[maxCopies][4] {}, gainRStep[maxCopies][4] {};
    alignas (16) float fm[4][4] {}, fmStep[4][4] {}, ring[4][4] {}, ringStep[4][4] {}, ringDry[4] { 1, 1, 1, 1 }, ringDryStep[4] {};
    alignas (16) float shadeMix[4] {}, shadeMixStep[4] {}, fade[4] {}, fadeStep[4] {}, noiseCoef[4] {};
    float shade[4] {};
    const float* tables[4][4] {};           // [new dark, new bright, old dark, old bright][op]

    int bankCount[4] {};
    bool bankModulated[4] {}, usedBank[4] {}, anyFm = false;
    alignas (16) uint32_t bankPhase[4][maxCopies][bankSize] {}, bankInc[4][maxCopies][bankSize] {};
    alignas (16) float bankLevel[4][bankSize] {}, bankLevelStep[4][bankSize] {};
    const float (*ratios)[maxCopies][bankSize + 1] = nullptr;

    uint32_t subPhase = 0, subInc = 0;
    float subGain = 0, subGainStep = 0, ampGain = 0, ampGainStep = 0;

    int filterType = 0;
    float cut = 0, cutStep = 0, damp1 = 1, damp1Step = 0, damp2 = 1, damp2Step = 0, drive = 1, driveStep = 0;
    float vowelCut[3] {}, vowelCutStep[3] {};
    alignas (16) float state[3][2][4] {};
};
}
