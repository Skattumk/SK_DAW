// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "Voice.h"

namespace surr
{
/** Halves the sample rate without letting tones above the new limit fold down. */
class HalfRate
{
public:
    static constexpr int half = 16, length = 4 * half - 1;      // 63 points, every other one is zero
    HalfRate();
    void reset() { history.fill (0); }
    /** Reads 2 * n samples and writes n. In place is fine. */
    void process (const float* in, float* out, int n);
    static constexpr float delay() { return float (length - 1) / 2; }      // in samples at the high rate
private:
    std::array<float, half> taps {};
    alignas (16) std::array<float, 128> history {};
};

struct DelayLine
{
    std::vector<float> data;
    int mask = 0, at = 0, filled = 0;
    void setSize (int samples);
    /** Forgets everything at once, however long the line is: what has not been written since reads as silence. */
    void clear() { filled = 0; }
    void write (float x) { at = (at + 1) & mask; data[size_t (at)] = x; filled += filled <= mask ? 1 : 0; }
    float read (int back) const { return back < filled ? data[size_t ((at - back) & mask)] : 0.0f; }
    float read (float back) const
    {
        const int whole = int (back); const float part = back - float (whole);
        const float a = read (whole), b = read (whole + 1);
        return a + (b - a) * part;
    }
};

/** The part after the voices: drive, flat battery, chorus, echo, room, low cut and volume. Runs in control steps. */
class Effects
{
public:
    static constexpr float longestEcho = 8000;      // ms
    void prepare (double sampleRate, int oversampling);
    void reset();
    /** At the high rate, before the sample rate is halved. */
    void drive (float* l, float* r, int n, int type);
    /** At the normal rate. step is how many samples are left of this control step. */
    struct Settings
    {
        float bright = 0, weird = 0;        // from the macros, so that they do something in every sound
        float drive = 0, battery = 1, chorus = 0, chorusHz = 0.6f, delay = 0, delayMs = 350, feedback = 0.4f, delayTone = 0.6f;
        float reverb = 0, size = 0.5f, tone = 0.5f, lowCut = 10, volume = 1, thin = 0;
    };
    void control (const Settings&, int samples);
    void process (float* l, float* r, int n);
    /** Nothing more will come out. A long echo can be on its way although it is quiet right now. */
    bool silent() const { return tail <= 0 && echoTail <= 0 && roomTail <= 0; }

private:
    void colour (float* l, float* r, int n);
    void worn (float* l, float* r, int n);

    struct Ramp
    {
        float now = 0, step = 0;
        void to (float target, int n) { step = (target - now) / float (n); }
        void set (float x) { now = x; step = 0; }
        float next() { const float x = now; now += step; return x; }
    };
    double rate = 48000;
    int oversampling = 2;
    int tail = 0, echoTail = 0, roomTail = 0;      // samples left
    float heardIn = 0, heardOut = 0, heardEcho = 0, heardRoom = 0;
    bool fresh = true;
    Ramp driveMix, driveGain, excite, exciteCut, dull, dullCut, shelf, odd, flat, crushStep, wornCut, chorusMix, delayMix, feedback, delayCut, reverbMix, decay, damping, inputCut, lowCut, volume;

    float exciteLow[4] {}, dullLow[4] {}, shelfLow[2] {}, ringPhase = 0, tubePhase = 0;
    DelayLine tubeL, tubeR;
    float holdL = 0, holdR = 0, holdAt = 0, wornL = 0, wornR = 0, follow = 0;
    Random hiss;
    DelayLine chorusL, chorusR, echoL, echoR;
    float chorusPhase = 0, chorusStep = 0, echoLength = 0, echoNew = 0, echoFade = 1, echoLowL = 0, echoLowR = 0, echoHighL = 0, echoHighR = 0;

    static constexpr int lines = 8, diffusers = 4;
    std::array<DelayLine, lines> tank;
    std::array<DelayLine, diffusers> diffuse;
    std::array<float, lines> lengths {}, damp {}, low {}, wander {}, wanderStep {}, lineGain {}, lineGainStep {};
    std::array<int, diffusers> diffuseLength {};
    DelayLine before;
    int beforeLength = 0;
    float tankHighL = 0, tankHighR = 0;

    float cutL[2] {}, cutR[2] {}, dcL = 0, dcR = 0, dcInL = 0, dcInR = 0;
};
}
