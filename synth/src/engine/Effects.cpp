// SPDX-License-Identifier: AGPL-3.0-only
#include "Effects.h"

#include <algorithm>
#include <utility>

namespace surr
{
namespace
{
constexpr float pi = 3.14159265f;

float softClip (float x)
{
    x = clampf (x, -3, 3);
    return x * (27 + x * x) / (27 + 9 * x * x);
}

float onePole (float hz, double rate) { return 1 - expNeg (2 * pi * std::min (hz, 0.49f * float (rate)) / float (rate)); }

/** Leaves the signal alone up to 0.8, and never lets it past 1. */
float safety (float x)
{
    const float a = std::abs (x);
    if (a <= 0.8f)
        return x;
    const float y = 0.8f + 0.2f * softClip ((a - 0.8f) * 5);
    return x < 0 ? -y : y;
}
}

HalfRate::HalfRate()
{
    // A sinc in a Kaiser window: flat to 0.83 of the new limit, and 80 dB down where it would fold into that.
    const auto bessel = [] (double x)
    {
        double sum = 1, term = 1;
        for (int k = 1; k < 30; ++k) { term *= (x / (2 * k)) * (x / (2 * k)); sum += term; }
        return sum;
    };
    double total = 0;
    std::array<double, half> t {};
    for (int k = 0; k < half; ++k)
    {
        const int m = 2 * k + 1;
        const double r = double (m) / (2 * half);
        t[size_t (k)] = (k % 2 == 0 ? 1 : -1) / (double (pi) * m) * bessel (7.8 * std::sqrt (1 - r * r)) / bessel (7.8);
        total += t[size_t (k)];
    }
    for (int k = 0; k < half; ++k)
        taps[size_t (k)] = float (t[size_t (k)] * 0.25 / total);
}

void HalfRate::process (const float* in, float* out, int n)
{
    alignas (16) float x[length - 1 + maxChunk];
    const int past = length - 1;
    std::copy_n (history.begin(), past, x);
    std::copy_n (in, 2 * n, x + past);
    for (int i = 0; i < n; ++i)
    {
        const float* c = x + 2 * i + past / 2 + 1;
        float y = 0.5f * c[0];
        for (int k = 0; k < half; ++k)
            y += taps[size_t (k)] * (c[-(2 * k + 1)] + c[2 * k + 1]);
        out[i] = y;
    }
    std::copy_n (x + 2 * n, past, history.begin());
}

void DelayLine::setSize (int samples)
{
    int size = 16;
    while (size < samples + 4)
        size *= 2;
    data.assign (size_t (size), 0.0f);
    mask = size - 1;
    at = filled = 0;
}

void Effects::prepare (double sampleRate, int factor)
{
    rate = sampleRate;
    oversampling = factor;
    const auto samples = [&] (double ms) { return int (ms * rate / 1000) + 2; };
    tubeL.setSize (samples (8)); tubeR.setSize (samples (8));
    chorusL.setSize (samples (30)); chorusR.setSize (samples (30));
    echoL.setSize (samples (longestEcho + 50)); echoR.setSize (samples (longestEcho + 50));
    for (auto& t : tank) t.setSize (samples (130));
    static constexpr double diffuseMs[diffusers] { 4.77, 3.59, 12.73, 9.31 };
    for (int i = 0; i < diffusers; ++i)
    {
        diffuse[size_t (i)].setSize (samples (diffuseMs[i]));
        diffuseLength[size_t (i)] = samples (diffuseMs[i]);
    }
    before.setSize (samples (60));
    reset();
}

void Effects::reset()
{
    for (auto* d : { &tubeL, &tubeR, &chorusL, &chorusR, &echoL, &echoR, &before }) d->clear();
    for (auto& d : tank) d.clear();
    for (auto& d : diffuse) d.clear();
    low.fill (0); lineGainStep.fill (0); wanderStep.fill (0); lengths.fill (0);
    for (size_t i = 0; i < wander.size(); ++i) wander[i] = float (i) / float (lines);
    std::fill (std::begin (exciteLow), std::end (exciteLow), 0.0f);
    std::fill (std::begin (dullLow), std::end (dullLow), 0.0f);
    shelfLow[0] = shelfLow[1] = ringPhase = tubePhase = 0;
    holdL = holdR = holdAt = wornL = wornR = follow = 0;
    chorusPhase = 0; echoLength = echoNew = 0; echoFade = 1; echoLowL = echoLowR = echoHighL = echoHighR = tankHighL = tankHighR = 0;
    cutL[0] = cutL[1] = cutR[0] = cutR[1] = dcL = dcR = dcInL = dcInR = 0;
    hiss = Random();
    tail = echoTail = roomTail = 0;
    heardIn = heardOut = heardEcho = heardRoom = 0;
    fresh = true;
}

void Effects::drive (float* l, float* r, int n, int type)
{
    if (excite.now > 0.001f || excite.step != 0)
        for (int i = 0; i < n; ++i)
        {
            // New overtones, made from the sound itself. Only what lies above the middle is added.
            const float amount = excite.next(), cut = exciteCut.next();
            for (int side = 0; side < 2; ++side)
            {
                auto& x = side == 0 ? l[i] : r[i];
                auto* z = exciteLow + 2 * side;
                const float e = softClip (6 * x + 2 * x * x);
                z[0] += (e - z[0]) * cut;
                z[1] += (e - z[0] - z[1]) * cut;
                x += (e - z[0] - z[1]) * amount * 0.7f;
            }
        }
    if (driveMix.now <= 0.001f && driveMix.step == 0)
        return;
    for (int i = 0; i < n; ++i)
    {
        const float mix = driveMix.next(), gain = driveGain.next(), in = 2 * gain, back = 0.5f / std::sqrt (std::sqrt (gain));
        const auto shape = [&] (float x)
        {
            x *= in;
            switch (type)
            {
                case 0:  return softClip (x + 0.12f * x * x / (1 + x * x));
                case 1:  return clampf (x * 1.3f, -0.8f, 0.95f);
                default: return std::sin (1.7f * clampf (x, -40, 40));
            }
        };
        l[i] += (shape (l[i]) * back - l[i]) * mix;
        r[i] += (shape (r[i]) * back - r[i]) * mix;
    }
}

void Effects::control (const Settings& s, int n)
{
    const auto go = [&] (Ramp& ramp, float target) { fresh ? ramp.set (target) : ramp.to (target, n); };
    // How long there is something left to come. Counted here and not in process(), which gets steps in pieces.
    const auto count = [&] (int& left, float heard, double seconds) { left = heard > 1.0e-6f ? int (seconds * rate) : std::max (0, left - n); };
    const float in = std::exchange (heardIn, 0.0f), echo = std::exchange (heardEcho, 0.0f), room = std::exchange (heardRoom, 0.0f);
    count (echoTail, s.delay > 0 ? std::max (in, echo) : echo, 0.001 * longestEcho + 0.2);
    count (roomTail, s.reverb > 0 ? std::max ({ in, echo, room }) : room, 0.4);
    count (tail, std::exchange (heardOut, 0.0f), 0.5);

    const auto goHigh = [&] (Ramp& ramp, float target) { fresh ? ramp.set (target) : ramp.to (target, n * oversampling); };
    goHigh (excite, std::max (s.bright, 0.0f));
    goHigh (exciteCut, 1 - expNeg (2 * pi * 240 / float (rate * oversampling)));
    goHigh (driveMix, s.drive <= 0.001f ? 0.0f : std::min (s.drive * 6, 1.0f));
    goHigh (driveGain, 1 + s.drive * s.drive * 24);
    go (dull, std::min (1.0f, -6 * std::min (s.bright, 0.0f)));
    go (dullCut, onePole (18000 * exp2f4 (6.2f * std::min (s.bright, 0.0f)), rate));
    go (shelf, 1.6f * std::max (s.bright, 0.0f));
    go (odd, s.weird);
    const float worn = 1 - s.battery;
    go (flat, worn);
    go (crushStep, std::min (1.0f, 6500 * std::pow (float (rate) / 6500, 1 - worn) / float (rate)));
    go (wornCut, onePole (3000 * exp2f4 (2.7f * (1 - worn)), rate));

    go (chorusMix, s.chorus);
    chorusStep = s.chorusHz / float (rate);

    go (delayMix, s.delay * s.delay);
    go (feedback, s.feedback);
    go (delayCut, onePole (700 * exp2f4 (4.6f * s.delayTone), rate));
    const float wanted = clampf (s.delayMs, 5, longestEcho) * float (rate) / 1000;
    if (echoLength == 0)
        echoLength = echoNew = wanted;
    else if (echoFade >= 1 && std::abs (wanted - echoLength) > 1)
    {
        echoNew = wanted;
        echoFade = 0;
    }

    go (reverbMix, s.reverb);
    const float seconds = 0.25f * exp2f4 (5.8f * s.size);
    go (damping, onePole (1500 * exp2f4 (3.3f * s.tone), rate));
    static constexpr float ms[lines] { 29.7f, 37.1f, 41.3f, 46.9f, 53.9f, 62.3f, 71.9f, 83.7f };
    const float scale = 0.3f + 1.05f * s.size;
    beforeLength = int ((2 + 26 * s.size) * float (rate) / 1000);
    for (size_t i = 0; i < size_t (lines); ++i)
    {
        const float target = ms[i] * scale * float (rate) / 1000;
        // Slides slowly to a new size, because a jump would click.
        lengths[i] = fresh ? target : lengths[i] + (target - lengths[i]) * std::min (1.0f, 4 * float (n) / float (rate));
        const float gain = std::pow (0.001f, lengths[i] / (seconds * float (rate)));
        if (fresh) { lineGain[i] = gain; lineGainStep[i] = 0; }
        else       lineGainStep[i] = (gain - lineGain[i]) / float (n);
        // The lines move a little, so that the tail does not ring on one tone.
        wander[i] += (0.31f + 0.07f * float (i)) * float (n) / float (rate);
        wander[i] -= std::floor (wander[i]);
        const float next = lengths[i] + (1 + std::sin (2 * pi * wander[i])) * 0.00022f * float (rate);
        if (fresh) damp[i] = next;
        wanderStep[i] = (next - damp[i]) / float (n);
    }

    const float cut = std::max (s.lowCut, s.thin > 0 ? 40 * exp2f4 (4.2f * s.thin) : 0.0f);
    go (lowCut, onePole (cut, rate));
    go (volume, s.volume);
    fresh = false;
}

void Effects::colour (float* l, float* r, int n)
{
    // Darker to the left, lighter to the right.
    if (dull.now > 0 || dull.step != 0)
        for (int i = 0; i < n; ++i)
        {
            const float mix = dull.next(), cut = dullCut.next();
            for (int side = 0; side < 2; ++side)
            {
                auto& x = side == 0 ? l[i] : r[i];
                auto* z = dullLow + 2 * side;
                z[0] += (x - z[0]) * cut;
                z[1] += (z[0] - z[1]) * cut;
                x += (z[1] - x) * mix;
            }
        }
    if (shelf.now > 0 || shelf.step != 0)
    {
        const float cut = onePole (2200, rate);
        for (int i = 0; i < n; ++i)
        {
            const float amount = shelf.next();
            shelfLow[0] += (l[i] - shelfLow[0]) * cut;
            shelfLow[1] += (r[i] - shelfLow[1]) * cut;
            l[i] += (l[i] - shelfLow[0]) * amount;
            r[i] += (r[i] - shelfLow[1]) * amount;
        }
    }
    // Stranger: a tube that changes its length, and a little ring modulation.
    if (odd.now > 0 || odd.step != 0)
        for (int i = 0; i < n; ++i)
        {
            const float o = odd.next(), back = 0.80f * o;
            tubePhase += 0.23f / float (rate);
            tubePhase -= float (int (tubePhase));
            ringPhase += (70 + 210 * o) / float (rate);
            ringPhase -= float (int (ringPhase));
            const float sway = 4 * std::abs (tubePhase - 0.5f) - 1, ringing = 1 - 0.45f * o + 0.75f * o * std::sin (2 * pi * ringPhase);
            const float length = (3.4f + 1.5f * sway * (1.5f - 0.5f * sway * sway)) * float (rate) / 1000;
            l[i] = l[i] * ringing + tubeL.read (length) * back;
            r[i] = r[i] * ringing + tubeR.read (length * 1.07f) * back;
            tubeL.write (softClip (l[i])); tubeR.write (softClip (r[i]));
            l[i] *= 1 - 0.30f * o; r[i] *= 1 - 0.30f * o;
        }
}

void Effects::worn (float* l, float* r, int n)
{
    if (flat.now <= 0.001f && flat.step == 0)
        return;
    for (int i = 0; i < n; ++i)
    {
        const float f = flat.next(), mix = std::min (f * 10, 1.0f), cut = wornCut.next();
        // Fewer samples and fewer steps, like the chip in a cheap toy when the voltage drops.
        holdAt += crushStep.next();
        const float level = std::max (std::abs (l[i]), std::abs (r[i]));
        follow += (level - follow) * (level > follow ? 0.02f : 0.0005f);
        if (holdAt >= 1)
        {
            holdAt -= std::floor (holdAt);
            const float steps = exp2f4 (12 - 6.5f * f);
            const float noise = hiss.bipolar() * f * follow * 0.05f;
            holdL = std::round ((l[i] + noise) * steps) / steps;
            holdR = std::round ((r[i] + noise) * steps) / steps;
        }
        wornL += (softClip (holdL * (1 + f)) - wornL) * cut;
        wornR += (softClip (holdR * (1 + f)) - wornR) * cut;
        l[i] += (wornL - l[i]) * mix;
        r[i] += (wornR - r[i]) * mix;
    }
}

void Effects::process (float* l, float* r, int n)
{
    colour (l, r, n);
    worn (l, r, n);

    const float ms = float (rate) / 1000;
    if (chorusMix.now > 0.0005f || chorusMix.step != 0)
        for (int i = 0; i < n; ++i)
        {
            chorusL.write (l[i]); chorusR.write (r[i]);
            chorusPhase += chorusStep;
            if (chorusPhase >= 1) chorusPhase -= 1;
            const auto wave = [&] (float offset)
            {
                float p = chorusPhase + offset;
                p -= float (int (p));
                const float t = 4 * std::abs (p - 0.5f) - 1;            // triangle
                return t * (1.5f - 0.5f * t * t);                       // rounded
            };
            const float m = chorusMix.next();
            const float a = chorusL.read ((8.5f + 3.1f * wave (0)) * ms) + chorusL.read ((13.0f + 3.7f * wave (0.27f)) * ms);
            const float b = chorusR.read ((8.5f + 3.1f * wave (0.5f)) * ms) + chorusR.read ((13.0f + 3.7f * wave (0.77f)) * ms);
            l[i] = l[i] * (1 - 0.35f * m) + a * 0.55f * m;
            r[i] = r[i] * (1 - 0.35f * m) + b * 0.55f * m;
        }
    else
        for (int i = 0; i < n; ++i) { chorusL.write (l[i]); chorusR.write (r[i]); }

    float dryL[maxChunk], dryR[maxChunk];
    std::copy_n (l, n, dryL);
    std::copy_n (r, n, dryR);

    for (int i = 0; i < n; ++i)
        heardIn = std::max (heardIn, std::max (std::abs (l[i]), std::abs (r[i])));
    if (delayMix.now > 1.0e-5f || delayMix.step != 0 || echoTail > 0)
    {
        const float fadeStep = 1 / (0.05f * float (rate)), highPass = onePole (140, rate);
        for (int i = 0; i < n; ++i)
        {
            const float mix = delayMix.next(), fb = feedback.next(), cut = delayCut.next();
            float a = echoL.read (echoLength), b = echoR.read (echoLength);
            if (echoFade < 1)
            {
                a += (echoL.read (echoNew) - a) * echoFade;
                b += (echoR.read (echoNew) - b) * echoFade;
                echoFade += fadeStep;
                if (echoFade >= 1) { echoFade = 1; echoLength = echoNew; }
            }
            echoLowL += (a - echoLowL) * cut; echoLowR += (b - echoLowR) * cut;
            echoHighL += (echoLowL - echoHighL) * highPass; echoHighR += (echoLowR - echoHighR) * highPass;
            a = echoLowL - echoHighL; b = echoLowR - echoHighR;
            // From side to side.
            echoL.write (softClip ((0.75f * dryL[i] + 0.25f * dryR[i]) * mix + b * fb));
            echoR.write (softClip (a));
            l[i] += a; r[i] += b;
            heardEcho = std::max (heardEcho, std::max (std::abs (a), std::abs (b)));
        }
    }
    else
        for (int i = 0; i < n; ++i) { echoL.write (0); echoR.write (0); }

    if (reverbMix.now > 0.0005f || reverbMix.step != 0 || roomTail > 0)
    {
        const float highPass = onePole (170, rate);
        for (int i = 0; i < n; ++i)
        {
            const float mix = reverbMix.next(), cut = damping.next();
            before.write (l[i] + r[i]);
            float x = before.read (beforeLength) * 0.5f;
            tankHighL += (x - tankHighL) * highPass;
            x = (x - tankHighL) * mix;
            for (size_t d = 0; d < size_t (diffusers); ++d)
            {
                const float g = d < 2 ? 0.72f : 0.6f, z = diffuse[d].read (diffuseLength[d]);
                const float y = x - g * z;
                diffuse[d].write (y);
                x = z + g * y;
            }
            float out[lines], sum = 0;
            for (size_t j = 0; j < size_t (lines); ++j)
            {
                const float y = tank[j].read (damp[j]);
                damp[j] += wanderStep[j];
                low[j] += (y - low[j]) * cut;
                out[j] = low[j] * lineGain[j];
                lineGain[j] += lineGainStep[j];
                sum += out[j];
                heardRoom = std::max (heardRoom, std::abs (out[j]));
            }
            sum *= 2.0f / float (lines);
            const float side = (l[i] - r[i]) * 0.15f * mix;
            for (size_t j = 0; j < size_t (lines); ++j)
                tank[j].write (out[j] - sum + (j % 2 == 0 ? x : -x) * 0.5f + (j < 4 ? side : -side));
            const float dry = 1 - 0.45f * mix * mix;
            l[i] = l[i] * dry + (out[0] - out[2] + out[4] - out[6] + 0.6f * (out[1] + out[5])) * 0.75f;
            r[i] = r[i] * dry + (out[1] - out[3] + out[5] - out[7] + 0.6f * (out[2] + out[6])) * 0.75f;
        }
    }

    for (int i = 0; i < n; ++i)
    {
        const float c = lowCut.next(), v = volume.next();
        cutL[0] += (l[i] - cutL[0]) * c;    const float a = l[i] - cutL[0];
        cutL[1] += (a - cutL[1]) * c;
        cutR[0] += (r[i] - cutR[0]) * c;    const float b = r[i] - cutR[0];
        cutR[1] += (b - cutR[1]) * c;
        l[i] = safety ((a - cutL[1]) * v);
        r[i] = safety ((b - cutR[1]) * v);
        heardOut = std::max (heardOut, std::max (std::abs (a - cutL[1]), std::abs (b - cutR[1])));
    }
}
}
