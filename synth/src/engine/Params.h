// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include <array>
#include <string>
#include <string_view>
#include <vector>

/** Every setting of the synth, in one table. The engine, the host, the presets and the window all use it.
    The ids are in people's projects. Never change or reuse one; add new settings at the end of a group. */
namespace surr
{
constexpr int numOps = 4, numBars = 16, numSlots = 12, numMacros = 6;

namespace P
{
    enum Global { volume, tune, voices, glide, unison, detune, spread, phase, bend, lowCut, numGlobal };
    enum Macro { bright = numGlobal, weird, fat, tail, room, battery, endMacros };
    // Per operator.
    enum Op { type, ratio, fine, track, out, pan, tilt, oddEven, comb, combSize, formant, formantAt, sharp, stretch, skew,
              attack, decay, sustain, release, velocity, bars, opStride = bars + numBars };
    constexpr int firstOp = endMacros;
    constexpr int fm = firstOp + numOps * opStride;     // fm + from * 4 + to
    constexpr int ring = fm + numOps * numOps;          // ring + from * 4 + to
    constexpr int filter = ring + numOps * numOps;
    enum Filter { filterType, cutoff, resonance, filterDrive, filterEnv, filterKey, numFilter };
    constexpr int ampEnv = filter + numFilter;          // A, D, S, R, velocity
    constexpr int env1 = ampEnv + 5, env2 = env1 + 4;   // A, D, S, R
    constexpr int lfo1 = env2 + 4;
    enum Lfo { shape, rate, sync, fade, common, depth, lfoStride };
    constexpr int lfo2 = lfo1 + lfoStride;
    constexpr int slots = lfo2 + lfoStride;             // source, target, amount
    constexpr int fx = slots + numSlots * 3;
    enum Fx { drive, driveType, chorus, chorusRate, delay, delaySync, delayTime, delayFeedback, delayTone, reverb, reverbSize, reverbTone, numFx };
    constexpr int count = fx + numFx;

    constexpr int op (int o, int what) { return firstOp + o * opStride + what; }
    constexpr int bar (int o, int b) { return firstOp + o * opStride + bars + b; }
    constexpr int slot (int s, int part) { return slots + s * 3 + part; }
}

enum class Unit { none, percent, bipolar, db, dbPerOct, hz, ms, seconds, cents, semitones, times, whole, battery, choice, onOff };

struct ParamInfo
{
    std::string id, name, group;
    float min = 0, max = 1, def = 0;
    float curve = 1;            // value = min + (max - min) * position ^ curve
    bool exponential = false;   // value = min * (max / min) ^ position
    Unit unit = Unit::none;
    std::vector<std::string> choices;
    std::string help;           // Norwegian, for the tooltip

    bool discrete() const { return unit == Unit::choice || unit == Unit::onOff || unit == Unit::whole; }
    float clamp (float value) const;                    // also turns NaN into the default
    float toPosition (float value) const;               // 0..1
    float fromPosition (float position) const;
    std::string text (float value) const;
    bool parse (std::string_view text, float& value) const;
};

const std::array<ParamInfo, P::count>& params();
int findParam (std::string_view id);                    // -1 if there is none

enum Source { srcNone, srcEnv1, srcEnv2, srcAmpEnv, srcLfo1, srcLfo2, srcVelocity, srcKey, srcWheel, srcPressure, srcRandom, numSources };
enum Target { dstNone, dstPitch, dstPitch1, dstPitch2, dstPitch3, dstPitch4, dstLevel1, dstLevel2, dstLevel3, dstLevel4,
              dstSharp, dstSharp1, dstSharp2, dstSharp3, dstSharp4, dstFm, dstCutoff, dstResonance, dstVolume, dstPan, dstDetune,
              dstLfo1Rate, dstLfo2Rate, dstLfo1Depth, dstLfo2Depth, numTargets };
enum FilterType { filterOff, lowPass24, lowPass12, bandPass, highPass, notch, vowel };
enum VoiceMode { poly, mono, legato };

/** Length of a delay or LFO step in quarter notes. 0 means free. */
float syncLength (int choice);

using Values = std::array<float, P::count>;
const Values& defaultValues();
}
