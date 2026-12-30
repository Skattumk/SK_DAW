// SPDX-License-Identifier: AGPL-3.0-only
#include "Synth.h"

#include <algorithm>

namespace surr
{
namespace
{
constexpr float smoothingMs = 6, fadeSeconds = 0.008f;
}

Synth::Synth()
{
    moving.reserve (P::count);
    for (size_t i = 0; i < size_t (P::count); ++i)
    {
        wanted[i].store (params()[i].def);
        now[i] = params()[i].def;
        smooth[i] = ! params()[i].discrete();
    }
    // Lengths of time only matter from one moment to the next, so they need no smoothing.
    for (int o = 0; o < numOps; ++o)
        for (int e = P::attack; e <= P::release; ++e)
            smooth[size_t (P::op (o, e))] = false;
    for (int e = P::ampEnv; e < P::lfo1; ++e)
        smooth[size_t (e)] = false;
    setUp (48000);
}

bool Synth::updateTables()
{
    const std::lock_guard lock (making);
    Values v;
    for (size_t i = 0; i < v.size(); ++i)
        v[i] = wanted[i].load (std::memory_order_relaxed);
    bool any = false;
    for (int o = 0; o < numOps; ++o)
    {
        const auto recipe = Recipe::from (v, o);
        if (everMade[size_t (o)] && recipe == made[size_t (o)])
            continue;
        if (swaps[size_t (o)].make (maker, recipe))
        {
            made[size_t (o)] = recipe;
            everMade[size_t (o)] = true;
            any = true;
        }
    }
    return any;
}

void Synth::prepare (double sampleRate)
{
    setUp (sampleRate);
    updateTables();
    for (auto& s : swaps) { s.advance (1); s.take(); s.advance (1); }
    updateTables();
}

void Synth::setUp (double sampleRate)
{
    rate = std::clamp (std::isfinite (sampleRate) ? sampleRate : 48000.0, 8000.0, 768000.0);
    oversampling = rate < 44000 ? 4 : (rate < 88000 ? 2 : 1);
    // About 0.7 ms between control steps, and never more than what fits in the buffers.
    step = 8;
    while (step * 2 * oversampling <= maxChunk && step * 2 / rate < 0.0011)
        step *= 2;
    stepAt = 0;
    delay = oversampling == 1 ? 0 : int (std::lround (oversampling == 2 ? HalfRate::delay() / 2 : HalfRate::delay() / 2 + HalfRate::delay() / 4));

    for (auto& v : all) v.reset();
    for (auto& h : halvers) h.reset();
    effects.prepare (rate, oversampling);
    for (size_t i = 0; i < now.size(); ++i)
    {
        now[i] = wanted[i].load (std::memory_order_relaxed);
        position[i] = params()[i].toPosition (now[i]);
    }
    moving.clear();

    random = Random();
    counter = 0;
    numKeysDown = 0;
    pedal = false;
    bendWheel = wheel = channelPressure = 0;
    wobblePhase = wobbleA = wobbleB = 0;
    lastPitch = 60;
    lastStep = 0;
    songPlays = false;
    songBeat = 0;
    shared = Shared();
    shared.v = now.data();
    ratioStretch.fill (-1);
    for (auto& l : shared.commonLfo) l.start (random);
    shouldQuieten = false;
    numActive = 0;
    meter = 0;
}

//==============================================================================
bool Synth::held (int note) const { return std::find (keysDown.begin(), keysDown.begin() + numKeysDown, note) != keysDown.begin() + numKeysDown; }

Voice* Synth::freeVoice()
{
    int playing = 0;
    Voice* unused = nullptr;
    Voice* oldestReleased = nullptr;
    Voice* oldest = nullptr;
    Voice* faintest = nullptr;
    for (auto& v : all)
    {
        if (! v.active()) { unused = unused == nullptr ? &v : unused; continue; }
        if (faintest == nullptr || v.loudness() < faintest->loudness()) faintest = &v;
        if (v.dying()) continue;
        ++playing;
        if (oldest == nullptr || v.order < oldest->order) oldest = &v;
        if (v.released() && (oldestReleased == nullptr || v.order < oldestReleased->order)) oldestReleased = &v;
    }
    if (playing >= polyphony)
        (oldestReleased != nullptr ? oldestReleased : oldest)->kill();
    return unused != nullptr ? unused : faintest;
}

int Synth::countCopies() const
{
    const float fat = now[P::fat];
    const int copies = int (now[P::unison]);
    return fat > 0.02f ? std::min (maxCopies, std::max (copies, 1 + int (std::ceil (fat * 4)))) : copies;
}

void Synth::startVoice (int note, float velocity)
{
    auto* v = freeVoice();
    const bool glides = now[P::glide] >= 1 && now[P::voices] != float (legato);
    shared.copies = countCopies();
    v->start (shared, note, velocity, glides ? lastPitch : float (note), ++counter, random);
    if (stepAt != 0)
        v->control (shared, (step - stepAt) * oversampling);
    lastPitch = float (note);
}

void Synth::noteOn (int, int note, float velocity)
{
    if (note < 0 || note > 127)
        return;
    velocity = clampf (velocity, 0, 1);
    if (velocity <= 0)
        return noteOff (0, note);

    noteOff (0, note);          // The same key again ends the first one.
    const int mode = int (now[P::voices]);
    if (mode == poly)
        for (auto& v : all)     // Also when it is the pedal that holds it, as when a string is struck again.
            if (v.active() && v.heldByPedal && v.note == note)
            {
                v.heldByPedal = false;
                v.release();
            }
    if (numKeysDown == int (keysDown.size()))
    {
        std::copy (keysDown.begin() + 1, keysDown.end(), keysDown.begin());
        std::copy (keyVelocity.begin() + 1, keyVelocity.end(), keyVelocity.begin());
        --numKeysDown;
    }
    keysDown[size_t (numKeysDown)] = note;
    keyVelocity[size_t (numKeysDown++)] = velocity;

    if (mode != poly)
    {
        Voice* playing = nullptr;
        for (auto& v : all)
            if (v.active() && ! v.dying())
            {
                if (playing != nullptr)     // left over from poly
                    (playing->order < v.order ? playing : &v)->kill();
                if (playing == nullptr || playing->order < v.order)
                    playing = &v;
            }
        if (playing != nullptr && ! playing->released())
        {
            playing->change (shared, note, velocity, ++counter, mode == mono);
            lastPitch = float (note);
            return;
        }
        if (playing != nullptr)
            playing->kill();
    }
    startVoice (note, velocity);
}

void Synth::noteOff (int, int note)
{
    int kept = 0;
    bool wasDown = false;
    for (int i = 0; i < numKeysDown; ++i)
    {
        if (keysDown[size_t (i)] == note) { wasDown = true; continue; }
        keysDown[size_t (kept)] = keysDown[size_t (i)];
        keyVelocity[size_t (kept++)] = keyVelocity[size_t (i)];
    }
    numKeysDown = kept;
    if (! wasDown)
        return;

    const int mode = int (now[P::voices]);
    for (auto& v : all)
    {
        if (! v.active() || v.note != note || v.released() || v.dying())
            continue;
        if (mode != poly && numKeysDown > 0)
        {
            // Back to the key that is still down.
            const auto last = size_t (numKeysDown - 1);
            v.change (shared, keysDown[last], keyVelocity[last], ++counter, mode == mono);
            lastPitch = float (keysDown[last]);
        }
        else if (pedal)
            v.heldByPedal = true;
        else
            v.release();
    }
}

void Synth::sustainPedal (bool down)
{
    pedal = down;
    if (! down)
        for (auto& v : all)
            if (v.active() && v.heldByPedal)
            {
                v.heldByPedal = false;
                if (! held (v.note))
                    v.release();
            }
}

void Synth::allNotesOff (bool atOnce)
{
    numKeysDown = 0;
    pedal = false;
    for (auto& v : all)
        if (v.active())
        {
            v.heldByPedal = false;
            if (atOnce) v.kill();
            else if (! v.released()) v.release();
        }
}

void Synth::silence()
{
    allNotesOff (true);
    for (auto& v : all)
        if (v.active())
            v.reset();
    for (auto& h : halvers)
        h.reset();
    effects.reset();
}

void Synth::polyPressure (int note, float amount)
{
    for (auto& v : all)
        if (v.active() && v.note == note)
            v.pressure = clampf (amount, 0, 1);
}

//==============================================================================
void Synth::beginBlock()
{
    if (shouldQuieten.exchange (false, std::memory_order_acquire))
        allNotesOff (true);
    for (size_t i = 0; i < now.size(); ++i)
    {
        const float w = wanted[i].load (std::memory_order_relaxed);
        if (w == now[i])
            continue;
        if (! smooth[i])
        {
            now[i] = w;
            position[i] = 0;
        }
        else if (std::find (moving.begin(), moving.end(), int (i)) == moving.end())
            moving.push_back (int (i));         // reserved in the constructor
    }
}

void Synth::updateShared (int samples)
{
    // Settings that are on their way.
    const float seconds = float (samples / rate);
    const float follow = 1 - std::exp (-1000 * seconds / smoothingMs);
    for (size_t m = 0; m < moving.size();)
    {
        const auto i = size_t (moving[m]);
        const auto& p = params()[i];
        const float w = wanted[i].load (std::memory_order_relaxed), goal = p.toPosition (w);
        position[i] += (goal - position[i]) * follow;
        if (std::abs (goal - position[i]) < 0.0004f)
        {
            now[i] = w; position[i] = goal;
            moving[m] = moving.back();
            moving.pop_back();
            continue;
        }
        now[i] = p.fromPosition (position[i]);
        ++m;
    }

    auto& s = shared;
    const auto& v = now;
    s.v = v.data();
    s.rate = float (rate) * float (oversampling);
    s.oversampling = oversampling;
    s.bend = bendWheel * v[P::bend];
    s.wheel = wheel;
    s.pressure = channelPressure;

    const float weird = v[P::weird], fat = v[P::fat], bright = v[P::bright];
    s.brighter = bright * 0.45f;
    s.fat = fat;
    s.tailFactor = exp2f4 (2.3f * v[P::tail]);
    s.detune = v[P::detune] * (1 + std::min (fat, 0.0f)) + std::max (fat, 0.0f) * 14;
    s.spread = v[P::spread] * (1 + std::min (fat, 0.0f));

    s.anyRing = false;
    for (int from = 0; from < numOps; ++from)
        for (int to = 0; to < numOps; ++to)
        {
            const auto i = size_t (from * numOps + to);
            const float a = v[size_t (P::fm) + i], b = v[size_t (P::ring) + i];
            float index = a * a * (from == to ? 0.42f : 2.0f);
            const float ringing = b;
            const float heard = v[size_t (P::op (to, P::out))];
            index *= 1 + 1.6f * weird;
            // Something odd happens in every preset, also those that use no modulation.
            if (from == (to + 1) % numOps) index += 0.40f * weird * weird * std::min (heard * 2, 1.0f);
            if (from == to)                index += 0.10f * weird * std::min (heard * 2, 1.0f);
            // A sine has no overtones to bring out, so give it some.
            if (from == to && bright > 0)
                index += 0.16f * bright * swaps[size_t (to)].current().purity * std::min (heard * 2, 1.0f);
            s.fm[i] = index;
            s.ring[i] = ringing;
            s.anyRing = s.anyRing || ringing > 0.0005f;
        }

    for (int o = 0; o < numOps; ++o)
    {
        const auto i = size_t (o);
        auto& swap = swaps[i];
        // The step that used the old tables has been played now, so this is where they can be let go.
        swap.advance (lastStep);
        swap.take();
        s.tables[i] = &swap.current();
        s.oldTables[i] = swap.fadingOut();
        s.tableFade[i] = swap.fade();
        s.tableFadeEnd[i] = std::min (1.0f, swap.fade() + seconds / fadeSeconds);
        s.noise[i] = v[size_t (P::op (o, P::type))] > 0.5f;
        const float stretch = v[size_t (P::op (o, P::stretch))], skew = v[size_t (P::op (o, P::skew))];
        s.bank[i] = ! s.noise[i] && (stretch > 0.001f || skew > 0.001f);
        if (s.bank[i] && (stretch != ratioStretch[i] || skew != ratioSkew[i]))
        {
            ratioStretch[i] = stretch; ratioSkew[i] = skew;
            for (int c = 0; c < maxCopies; ++c)
                for (int h = 1; h <= bankSize; ++h)
                    ratios[o][c][h] = partialRatio (h, stretch, skew, c);
        }
        s.opSemitones[i] = 12 * std::log2 (v[size_t (P::op (o, P::ratio))]) + v[size_t (P::op (o, P::fine))] * 0.01f;
    }
    lastStep = seconds / fadeSeconds;
    s.ratios = ratios;

    for (int l = 0; l < 2; ++l)
    {
        const int at = l == 0 ? P::lfo1 : P::lfo2;
        const float length = syncLength (int (v[size_t (at + P::sync)]));
        const float hz = length > 0 ? tempo / (60 * length) : v[size_t (at + P::rate)];
        s.lfoCycles[size_t (l)] = hz / 1000;
        auto& common = s.commonLfo[size_t (l)];
        if (songPlays && length > 0)
            common.follow ((songBeat + samples / rate * tempo / 60) / length, 1000 * seconds, uint32_t (l));
        else
            common.advance (hz * seconds, 1000 * seconds, random);
    }
    s.filterType = int (v[P::filter + P::filterType]);
    s.numActiveSlots = 0;
    for (int i = 0; i < numSlots; ++i)
    {
        Shared::Slot slot { int (v[size_t (P::slot (i, 0))]), int (v[size_t (P::slot (i, 1))]), v[size_t (P::slot (i, 2))] };
        if (slot.source == srcNone || slot.target == dstNone || slot.amount == 0)
            continue;
        if (slot.target <= dstPitch4)
            slot.amount *= 48 * slot.amount * slot.amount;      // small amounts are for vibrato, large for kick drums
        s.slots[size_t (s.numActiveSlots++)] = slot;
    }

    // A flat battery cannot hold the pitch.
    flatness = 1 - v[P::battery];
    wobblePhase += seconds * 0.9f;
    if (wobblePhase >= 1)
    {
        wobblePhase -= 1;
        wobbleA = wobbleB;
        wobbleB = random.bipolar();
    }
    const float x = wobblePhase * wobblePhase * (3 - 2 * wobblePhase);
    s.wobble = flatness * (0.30f * (wobbleA + (wobbleB - wobbleA) * x) + 0.07f * std::sin (6.2832f * 5.3f * wobblePhase)) - 0.25f * flatness * flatness;
}

void Synth::control (int samples)
{
    updateShared (samples);
    int count = 0;
    for (auto& v : all)
        if (v.active())
        {
            v.control (shared, samples * oversampling);
            count += v.active() ? 1 : 0;
        }
    numActive.store (count, std::memory_order_relaxed);

    const auto* v = now.data();
    const auto* f = v + P::fx;
    const float room = v[P::room];
    Effects::Settings e;
    e.bright = v[P::bright];
    e.weird = v[P::weird];
    e.drive = f[P::drive];
    e.battery = v[P::battery];
    e.chorus = f[P::chorus];
    e.chorusHz = f[P::chorusRate];
    e.delay = std::min (1.0f, f[P::delay] * (room < 0 ? 1 + room : 1 + 0.5f * room));
    const float length = syncLength (int (f[P::delaySync]));
    e.delayMs = length > 0 ? 60000 * length / tempo : f[P::delayTime];
    while (e.delayMs > Effects::longestEcho)
        e.delayMs *= 0.5f;      // still in time
    e.feedback = clampf (f[P::delayFeedback] + 0.22f * v[P::tail], 0, 0.95f);
    e.delayTone = f[P::delayTone];
    e.reverb = room < 0 ? f[P::reverb] * (1 + room) : std::min (1.0f, f[P::reverb] + 0.7f * room);
    e.size = clampf (f[P::reverbSize] + 0.3f * std::max (room, 0.0f) + 0.3f * v[P::tail], 0, 1);
    e.tone = f[P::reverbTone];
    e.lowCut = v[P::lowCut];
    e.thin = std::max (-v[P::fat], 0.0f);
    e.volume = v[P::volume] <= params()[P::volume].min ? 0.0f : std::pow (10.0f, v[P::volume] / 20);
    effects.control (e, samples);
}

void Synth::render (float* left, float* right, int n)
{
    [[maybe_unused]] const NoDenormals quick;
    float loudest = 0;
    while (n > 0)
    {
        if (stepAt == 0)
            control (step);
        const int m = std::min (n, step - stepAt), high = m * oversampling;
        std::fill_n (busL, high, 0.0f);
        std::fill_n (busR, high, 0.0f);
        bool any = false;
        for (auto& v : all)
            if (v.active())
            {
                v.render (shared, busL, busR, high);
                any = true;
            }
        if (any || ! effects.silent())
            effects.drive (busL, busR, high, int (now[P::fx + P::driveType]));
        for (int k = oversampling, stage = 0; k > 1; k /= 2, ++stage)
        {
            halvers[size_t (2 * stage)].process (busL, busL, m * k / 2);
            halvers[size_t (2 * stage + 1)].process (busR, busR, m * k / 2);
        }
        if (any || ! effects.silent())
            effects.process (busL, busR, m);
        else
        {
            std::fill_n (busL, m, 0.0f);
            std::fill_n (busR, m, 0.0f);
        }

        float check = 0;
        for (int i = 0; i < m; ++i)
        {
            check += busL[i] + busR[i];
            loudest = std::max (loudest, std::max (std::abs (busL[i]), std::abs (busR[i])));
        }
        if (! std::isfinite (check))
        {
            // Should never happen. Start again in silence rather than send noise to somebody's ears.
            std::fill_n (busL, m, 0.0f);
            std::fill_n (busR, m, 0.0f);
            loudest = 0;
            silence();
        }
        for (int i = 0; i < m; ++i)
        {
            left[i] = right != nullptr ? busL[i] : 0.5f * (busL[i] + busR[i]);
            if (right != nullptr)
                right[i] = busR[i];
        }
        int at = scopeAt.load (std::memory_order_relaxed);
        for (int i = 0; i < m; ++i)
        {
            scope[size_t (at)].store (0.5f * (busL[i] + busR[i]), std::memory_order_relaxed);
            at = (at + 1) % scopeSize;
        }
        scopeAt.store (at, std::memory_order_relaxed);

        songBeat += m / rate * tempo / 60;
        left += m;
        if (right != nullptr) right += m;
        n -= m;
        stepAt = (stepAt + m) % step;
    }
    const float before = meter.load (std::memory_order_relaxed);
    meter.store (loudest > before ? loudest : before * 0.9f, std::memory_order_relaxed);
}

void Synth::copyScope (float* destination, int num) const
{
    const int at = scopeAt.load (std::memory_order_relaxed);
    for (int i = 0; i < num; ++i)
        destination[i] = scope[size_t ((at - num + i + 2 * scopeSize) % scopeSize)].load (std::memory_order_relaxed);
}
}
