// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "Effects.h"

#include <mutex>

namespace surr
{
/** The whole instrument, without JUCE. One thread calls the audio part. set() can be called from any thread. */
class Synth
{
public:
    static constexpr int polyphony = 16;

    Synth();

    //============================================================================== Any thread
    /** A new value for a setting. Out-of-range and broken numbers are put right. */
    void set (int param, float value) { wanted[size_t (param)].store (params()[size_t (param)].clamp (value), std::memory_order_relaxed); }
    float get (int param) const { return wanted[size_t (param)].load (std::memory_order_relaxed); }
    /** Makes new tables for the operators that need them. Not on the audio thread: it takes a few ms.
        Returns true if something was made. */
    bool updateTables();
    /** Fades out everything that sounds, for when a whole new preset has been loaded. */
    void quieten() { shouldQuieten.store (true, std::memory_order_release); }

    //============================================================================== Before playing starts
    /** Nothing sounds before this has been called. */
    void prepare (double sampleRate);
    int latency() const { return delay; }           // in samples

    //============================================================================== The audio thread
    void noteOn (int channel, int note, float velocity);
    void noteOff (int channel, int note);
    void allNotesOff (bool atOnce);
    /** Stops everything this instant, also echo and room. */
    void silence();
    void pitchBend (float amount) { bendWheel = clampf (amount, -1, 1); }       // -1..1
    void modWheel (float amount) { wheel = clampf (amount, 0, 1); }
    void pressure (float amount) { channelPressure = clampf (amount, 0, 1); }
    void polyPressure (int note, float amount);
    void sustainPedal (bool down);
    void setTempo (double bpm) { if (bpm > 1 && bpm < 2000) tempo = float (bpm); }
    /** Where in the song the next sample is, in quarter notes. */
    void setSong (bool plays, double beat)
    {
        songPlays = plays && std::abs (beat) < 1.0e9;       // also false for NaN
        songBeat = songPlays ? beat : 0;
    }
    /** Takes in the settings. Call it at the start of a block. */
    void beginBlock();
    /** Writes the next samples. right may be null for mono. */
    void render (float* left, float* right, int numSamples);

    int activeVoices() const { return numActive.load (std::memory_order_relaxed); }
    float outputLevel() const { return meter.load (std::memory_order_relaxed); }
    /** The last samples that were played, for the display. */
    void copyScope (float* destination, int numSamples) const;
    static constexpr int scopeSize = 1024;

private:
    void setUp (double sampleRate);         // everything but the tables
    void control (int samples);
    void updateShared (int samples);
    Voice* freeVoice();
    int countCopies() const;
    void startVoice (int note, float velocity);
    bool held (int note) const;

    std::array<std::atomic<float>, P::count> wanted;
    Values now {}, position {};                 // smoothed, and where that is on the knob
    std::array<bool, P::count> smooth {};
    std::vector<int> moving;                    // settings on their way to a new value
    std::atomic<bool> shouldQuieten { false };

    std::array<TableSwap, numOps> swaps;
    TableMaker maker;
    std::array<Recipe, numOps> made;
    std::array<bool, numOps> everMade {};
    std::mutex making;                          // never taken by the audio thread while it plays live

    double rate = 48000;
    int oversampling = 2, step = 32, stepAt = 0, delay = 0;
    double songBeat = 0;
    bool songPlays = false;
    float lastStep = 0;                         // how far the last control step faded the tables
    float tempo = 120, bendWheel = 0, wheel = 0, channelPressure = 0;
    bool pedal = false;

    static constexpr int numVoices = polyphony + 12;    // the extra ones let stolen notes fade out
    // Not in the object itself: they take half a megabyte, and a thread on Windows has one.
    std::vector<Voice> all { size_t (numVoices) };
    uint32_t counter = 0;
    std::array<int, 32> keysDown {};            // for mono, the newest last
    std::array<float, 32> keyVelocity {};
    int numKeysDown = 0;
    float lastPitch = 60;
    Random random;

    Shared shared;
    float ratios[numOps][maxCopies][bankSize + 1] {};
    std::array<float, numOps> ratioStretch {}, ratioSkew {};
    float wobblePhase = 0, wobbleA = 0, wobbleB = 0, flatness = 0;

    Effects effects;
    std::array<HalfRate, 4> halvers;            // left and right, twice for low sample rates
    float busL[maxChunk] {}, busR[maxChunk] {};
    std::atomic<int> numActive { 0 };
    std::atomic<float> meter { 0 };
    std::array<std::atomic<float>, scopeSize> scope {};
    std::atomic<int> scopeAt { 0 };
};
}
