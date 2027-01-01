// SPDX-License-Identifier: AGPL-3.0-only
/*  The sound engine and the processor, without a window. Give it a name to run one part, for example
    `SurrSoundTest presets`. Ends with a number above zero if anything is wrong. */
#include "Processor.h"

#include <chrono>
#include <complex>
#include <cstdlib>
#include <iostream>
#include <new>
#include <set>
#include <thread>

#if defined(__SANITIZE_ADDRESS__)
 #define SANITIZED 1
#elif defined(__has_feature)
 #if __has_feature(address_sanitizer)
  #define SANITIZED 1
 #endif
#endif
#ifndef SANITIZED
 #define SANITIZED 0
#endif

//============================================================================== Catches memory and locks on the audio thread
namespace
{
thread_local bool forbidden = false;
std::atomic<int> allocations { 0 }, locksTaken { 0 };

struct Forbid
{
    Forbid() { forbidden = true; }
    ~Forbid() { forbidden = false; }
};
}

#if ! SANITIZED
void* operator new (std::size_t n)
{
    if (forbidden) ++allocations;
    if (auto* p = std::malloc (n == 0 ? 1 : n)) return p;
    throw std::bad_alloc();
}
void operator delete (void* p) noexcept
{
    if (forbidden && p != nullptr) ++allocations;
    std::free (p);
}
void operator delete (void* p, std::size_t) noexcept { operator delete (p); }
#if defined(__linux__)
 #include <dlfcn.h>
 #include <pthread.h>
extern "C" int pthread_mutex_lock (pthread_mutex_t* m)
{
    static const auto real = reinterpret_cast<int (*) (pthread_mutex_t*)> (dlsym (RTLD_NEXT, "pthread_mutex_lock"));
    if (forbidden) ++locksTaken;
    return real (m);
}
#endif
#endif

using namespace surr;

namespace
{
int failures = 0;

void check (bool ok, const juce::String& what)
{
    if (! ok)
    {
        ++failures;
        std::cout << "  FAILED: " << what << "\n";
    }
}

struct Sound
{
    std::vector<float> l, r;
    float peak() const { float p = 0; for (size_t i = 0; i < l.size(); ++i) p = std::max ({ p, std::abs (l[i]), std::abs (r[i]) }); return p; }
    bool finite() const { for (size_t i = 0; i < l.size(); ++i) if (! std::isfinite (l[i]) || ! std::isfinite (r[i])) return false; return true; }
    double mean() const { double s = 0; for (size_t i = 0; i < l.size(); ++i) s += l[i] + r[i]; return s / double (2 * std::max<size_t> (1, l.size())); }
    /** Loudness as in ITU-R BS.1770, of the loudest 400 ms. Only for 48 kHz. */
    double loudness() const
    {
        std::vector<double> power (l.size());
        for (const auto* c : { &l, &r })
        {
            double a1 = 0, a2 = 0, b1 = 0, b2 = 0, c1 = 0, c2 = 0;
            for (size_t i = 0; i < c->size(); ++i)
            {
                const double x = (*c)[i], w = x + 1.69065929318241 * a1 - 0.73248077421585 * a2;
                const double y = 1.53512485958697 * w - 2.69169618940638 * a1 + 1.19839281085285 * a2;
                a2 = a1; a1 = w;
                const double z = y - 2 * b1 + b2 + 1.99004745483398 * c1 - 0.99007225036621 * c2;
                b2 = b1; b1 = y; c2 = c1; c1 = z;
                power[i] += z * z;
            }
        }
        const size_t n = std::min<size_t> (19200, l.size());
        double sum = 0, best = 0;
        for (size_t i = 0; i < power.size(); ++i)
        {
            sum += power[i];
            if (i >= n) sum -= power[i - n];
            best = std::max (best, sum / double (n));
        }
        return -0.691 + 10 * std::log10 (best + 1.0e-12);
    }
};

struct Note { int at, note; float velocity; };          // velocity 0 lets go

struct Player
{
    Player() { synth = std::make_unique<Synth>(); }
    void use (const Values& v) { for (int i = 0; i < P::count; ++i) synth->set (i, v[size_t (i)]); }
    Sound play (double rate, int samples, int block, const std::vector<Note>& notes, const std::function<void (int)>& between = {})
    {
        synth->prepare (rate);
        Sound s;
        s.l.resize (size_t (samples)); s.r.resize (size_t (samples));
        for (int at = 0; at < samples; at += block)
        {
            const int n = std::min (block, samples - at);
            if (between) between (at);
            synth->beginBlock();
            int done = 0;
            for (const auto& e : notes)
                if (e.at >= at && e.at < at + n)
                {
                    synth->render (s.l.data() + at + done, s.r.data() + at + done, e.at - at - done);
                    done = e.at - at;
                    e.velocity > 0 ? synth->noteOn (1, e.note, e.velocity) : synth->noteOff (1, e.note);
                }
            synth->render (s.l.data() + at + done, s.r.data() + at + done, n - done);
        }
        return s;
    }
    std::unique_ptr<Synth> synth;
};

Values sine()
{
    auto v = defaultValues();
    for (int b = 1; b < numBars; ++b) v[size_t (P::bar (0, b))] = 0;
    return v;
}

/** The frequency of a steady tone, from how fast its phase turns. Exact to a small part of a cent. */
double frequencyOf (const std::vector<float>& x, size_t from, size_t n, double rate, double guess)
{
    const auto phaseAt = [&] (size_t start, size_t length)
    {
        std::complex<double> sum;
        for (size_t i = 0; i < length; ++i)
        {
            const double w = 0.5 - 0.5 * std::cos (2 * juce::MathConstants<double>::pi * double (i) / double (length));
            sum += w * double (x[start + i]) * std::polar (1.0, -2 * juce::MathConstants<double>::pi * guess * double (start + i) / rate);
        }
        return std::arg (sum);
    };
    const size_t length = n / 4, gap = n - length;
    // First over a short distance, then over the whole, so that no turn is missed.
    for (size_t d : { length / 8, length, gap })
    {
        double turn = phaseAt (from + d, length) - phaseAt (from, length);
        turn -= 2 * juce::MathConstants<double>::pi * std::round (turn / (2 * juce::MathConstants<double>::pi));
        guess += turn * rate / (2 * juce::MathConstants<double>::pi * double (d));
    }
    return guess;
}

double hz (double note) { return 440 * std::pow (2.0, (note - 69) / 12); }
int homeNote (const Preset& p) { return p.category == "Bass" ? 36 : (p.category == "Bells" ? 72 : 60); }

//==============================================================================
const Preset& preset (const char* id)
{
    for (const auto& p : Processor::factory())
        if (p.id == id) return p;
    check (false, juce::String ("no preset called ") + id);
    return Processor::factory().front();
}

void testPresets()
{
    const auto& bank = Processor::factory();
    check (bank.size() >= 48, "at least 48 presets");
    std::set<std::string> ids, names;
    std::map<std::string, int> categories;
    Player player;
    double quietest = 0, loudest = -100;
    for (const auto& p : bank)
    {
        const juce::String who = p.id;
        check (ids.insert (p.id).second && names.insert (p.name).second && ! p.id.empty() && ! p.about.empty(), who + ": id, name and text");
        ++categories[p.category];
        for (int m = P::bright; m < P::battery; ++m) check (p.values[size_t (m)] == 0, who + ": macros in the middle");

        bool wheel = false;
        for (int s = 0; s < numSlots; ++s) wheel = wheel || (int (p.values[size_t (P::slot (s, 0))]) == srcWheel && int (p.values[size_t (P::slot (s, 1))]) != dstNone && p.values[size_t (P::slot (s, 2))] != 0);
        check (wheel || p.category == "Init", who + ": the mod wheel does something");

        player.use (p.values);
        const int root = homeNote (p), hold = 48000 * 5 / 2;
        const auto one = player.play (48000, 48000 * 4, 512, { { 0, root, 1 }, { hold, root, 0 } });
        const double level = one.loudness();
        const bool drum = p.category == "Drums";
        check (one.finite(), who + ": finite");
        // Low notes do not end on a whole period, so a little is left even without DC.
        check (std::abs (one.mean()) < 0.002, who + ": no DC, but " + juce::String (one.mean(), 5));
        check (one.peak() > 0.05f, who + ": can be heard");
        check (level > (drum ? -40 : -28) && level < -13, who + ": level " + juce::String (level, 1) + " LUFS");
        if (! drum) { quietest = std::min (quietest, level); loudest = std::max (loudest, level); }

        for (const auto& chord : { std::array { 0, 3, 7, 12 }, std::array { 0, 4, 7, 11 }, std::array { -12, 0, 5, 9 } })
        {
            std::vector<Note> notes;
            for (int n : chord) notes.push_back ({ 0, root + n, 1 });
            const auto s = player.play (48000, 48000 * 5 / 2, 512, notes);
            check (s.finite() && s.peak() < 0.83f, who + ": chord does not clip, peak " + juce::String (s.peak(), 3));
        }

        // Let go, and it must end. The largest room takes the longest.
        player.synth->prepare (48000);
        std::vector<float> l (48000), r (48000);
        player.synth->beginBlock();
        player.synth->noteOn (1, root, 1); player.synth->render (l.data(), r.data(), 24000); player.synth->noteOff (1, root);
        float left = 1;
        int seconds = 0;
        for (; seconds < 60 && left > 1.0e-4f; ++seconds)
        {
            player.synth->beginBlock();
            player.synth->render (l.data(), r.data(), 48000);
            left = 0;
            for (float x : l) left = std::max (left, std::abs (x));
        }
        check (left <= 1.0e-4f, who + ": falls silent");
        check (player.synth->activeVoices() == 0, who + ": all voices end");
    }
    check (categories.size() >= 6, "at least 6 categories");
    for (const auto& [name, n] : categories) std::cout << "  " << name << " " << n;
    std::cout << "\n  loudness from " << juce::String (quietest, 1) << " to " << juce::String (loudest, 1) << " LUFS, drums not counted\n";
}

void testTuning()
{
    Player player;
    auto v = sine();
    v[P::ampEnv + 1] = 20000;
    double worst = 0;
    for (double rate : { 22050.0, 44100.0, 48000.0, 96000.0, 192000.0 })
        for (int note = 24; note <= 108; note += 7)
        {
            player.use (v);
            const auto s = player.play (rate, int (rate * 1.2), 256, { { 0, note, 1 } });
            const double f = frequencyOf (s.l, size_t (rate * 0.1), size_t (rate), rate, hz (note));
            const double cents = 1200 * std::log2 (f / hz (note));
            worst = std::max (worst, std::abs (cents));
            check (std::abs (cents) < 0.1, "note " + juce::String (note) + " at " + juce::String (rate) + " Hz is " + juce::String (cents, 3) + " cents off");
        }
    // Ratio, fine tuning, bend and master tuning.
    const auto measure = [&] (const Values& values, double expected, const juce::String& what, const std::function<void (int)>& f = {})
    {
        player.use (values);
        const auto s = player.play (48000, 60000, 256, { { 0, 60, 1 } }, f);
        const double cents = 1200 * std::log2 (frequencyOf (s.l, 6000, 48000, 48000, expected) / expected);
        check (std::abs (cents) < 0.2, what + " is " + juce::String (cents, 3) + " cents off");
    };
    auto w = v; w[size_t (P::op (0, P::ratio))] = 3; measure (w, 3 * hz (60), "ratio 3");
    w = v; w[size_t (P::op (0, P::fine))] = 50; measure (w, hz (60.5), "fine 50");
    w = v; w[P::tune] = -25; measure (w, hz (59.75), "tune -25");
    w = v; w[P::bend] = 12; measure (w, hz (72), "bend up", [&] (int) { player.synth->pitchBend (1); });
    w = v; w[size_t (P::op (0, P::track))] = 0; w[size_t (P::op (0, P::ratio))] = 2; measure (w, 2 * hz (60), "fixed pitch");
    // Stretched partials keep the fundamental where it is.
    w = defaultValues(); w[size_t (P::op (0, P::stretch))] = 0.5f; w[size_t (P::op (0, P::tilt))] = -12; measure (w, hz (60), "stretched");

    // The presets that play notes must play them in tune. Drift and flat batteries are part of some of them.
    for (const auto& p : Processor::factory())
    {
        if (p.category == "Drums" || p.category == "FX") continue;
        // One falls while it sounds, and one is a bunch of keys that is never the same twice.
        if (p.id == "pluck.sprett" || p.id == "bell.nokler") continue;
        player.use (p.values);
        const int note = homeNote (p) + 12;
        const auto s = player.play (48000, 48000 * 2, 256, { { 0, note, 0.8f } });
        // The strongest of the nearest octaves, within half a semitone, in fine steps.
        double best = 0, at = 0, all = 0;
        for (double octave : { 0.5, 1.0, 2.0 })
            for (double cents = -50; cents <= 50; cents += 1)
            {
                const double f = hz (note) * octave * std::pow (2.0, cents / 1200);
                std::complex<double> sum;
                for (size_t i = 7200; i < 81600; i += 3)
                    sum += double (s.l[i] + s.r[i]) * (0.5 - 0.5 * std::cos (2 * juce::MathConstants<double>::pi * double (i - 7200) / 74400)) * std::polar (1.0, -2 * juce::MathConstants<double>::pi * f * double (i) / 48000);
                all += std::abs (sum);
                if (std::abs (sum) > best) { best = std::abs (sum); at = cents; }
            }
        check (std::abs (at) <= 30, juce::String (p.id) + ": strongest tone is " + juce::String (at, 0) + " cents off");
    }
    std::cout << "  worst error of a plain note: " << juce::String (worst, 4) << " cents\n";
}

/** The largest jump in how the curve bends. A click is a corner, and a corner bends more than anything else in a low, soft tone. */
float sharpest (const Sound& s, size_t from = 0)
{
    float worst = 0;
    for (size_t i = std::max<size_t> (from, 2); i < s.l.size(); ++i)
        worst = std::max (worst, std::abs (s.l[i] - 2 * s.l[i - 1] + s.l[i - 2]));
    return worst;
}

void testClicks()
{
    Player player;
    auto v = sine();
    v[P::ampEnv] = 20; v[P::ampEnv + 3] = 60;
    player.use (v);
    const auto calm = player.play (48000, 48000, 64, { { 0, 45, 1 } });
    const float usual = sharpest (calm);

    // Forty notes in half a second: most of them are stolen.
    std::vector<Note> many;
    for (int i = 0; i < 40; ++i) many.push_back ({ i * 600 + i % 7, 33 + (i * 5) % 14, 1 });
    v[P::volume] = -24;
    player.use (v);
    const auto stolen = player.play (48000, 48000, 64, many);
    const float limit = usual * std::pow (10.0f, -24 / 20.0f);
    // Sixteen notes together bend more than one, and the shortest fade adds a little.
    check (sharpest (stolen) < limit * 30, "stolen voices do not click: " + juce::String (sharpest (stolen) / limit, 2) + " times one calm note");
    check (player.synth->activeVoices() <= Synth::polyphony, "sixteen notes at most");

    // Everything that can be turned, from end to end in one block, on a low sine. A room answers from many places at once, so it bends more.
    struct Jump { int param; float from, to, allowed; };
    const Jump jumps[] { { P::volume, 0, -30, 2 }, { P::volume, -30, 0, 2 }, { P::op (0, P::out), 0.8f, 0, 2 }, { P::op (0, P::pan), -1, 1, 2 }, { P::filter + P::cutoff, 20000, 60, 3 },
                         { P::filter + P::cutoff, 60, 20000, 3 }, { P::filter + P::resonance, 0, 0.9f, 3 }, { P::room, 0, 1, 10 }, { P::fx + P::chorus, 0, 1, 3 }, { P::fx + P::delay, 0, 1, 3 },
                         { P::fx + P::reverb, 0, 1, 10 }, { P::fx + P::reverb, 1, 0, 3 }, { P::lowCut, 10, 800, 3 }, { P::tune, -100, 100, 2 }, { P::op (0, P::tilt), -24, 0, 3 }, { P::op (0, P::sharp), 0, 1, 3 },
                         { P::fat, 0, 1, 4 }, { P::fat, 0, -1, 3 } };
    for (const auto& j : jumps)
    {
        auto w = sine();
        w[P::ampEnv] = 20;
        w[P::filter + P::filterType] = lowPass24;
        w[size_t (j.param)] = j.from;
        player.use (w);
        const auto s = player.play (48000, 48000, 64, { { 0, 45, 1 } }, [&] (int at) { if (at >= 24000 && at < 24064) { player.synth->set (j.param, j.to); player.synth->updateTables(); } });
        check (sharpest (s) < usual * j.allowed, juce::String (params()[size_t (j.param)].id) + " does not click: " + juce::String (sharpest (s) / usual, 2) + " times a calm note");
    }

    // New tables while a saw plays: the change must not be sharper than the saw itself.
    auto w = defaultValues();
    w[P::ampEnv] = 20;
    w[size_t (P::op (0, P::sharp))] = 0.35f;
    player.use (w);
    const auto plain = player.play (48000, 48000, 64, { { 0, 45, 1 } });
    const auto drawn = player.play (48000, 48000, 64, { { 0, 45, 1 } }, [&] (int at)
    {
        for (int b = 1; b < 6; ++b) player.synth->set (P::bar (0, b), float ((at / 64 + b) % 3) * 0.5f);
        player.synth->updateTables();
    });
    check (sharpest (drawn) < sharpest (plain) * 2.5f, "drawing partials does not click: " + juce::String (sharpest (drawn) / sharpest (plain), 2));

    // Legato and glide keep one voice, without corners.
    auto m = sine();
    m[P::ampEnv] = 20; m[P::voices] = legato; m[P::glide] = 80;
    player.use (m);
    const auto slid = player.play (48000, 48000, 64, { { 0, 45, 1 }, { 9000, 52, 1 }, { 15000, 52, 0 }, { 20000, 40, 1 }, { 21000, 45, 0 } });
    check (sharpest (slid) < usual * 3, "legato does not click: " + juce::String (sharpest (slid) / usual, 2));
    check (player.synth->activeVoices() == 1, "legato is one voice");
}

void testRates()
{
    Player player;
    const auto& bank = Processor::factory();
    for (size_t k : { size_t (0), size_t (9), size_t (16), size_t (25), size_t (44), size_t (60) })
    {
        const auto& p = bank[k % bank.size()];
        player.use (p.values);
        double reference = 0;
        for (double rate : { 48000.0, 22050.0, 32000.0, 44100.0, 88200.0, 96000.0, 176400.0, 192000.0 })
            for (int block : { 1, 7, 64, 512, 4096 })
            {
                if (block == 1 && rate > 50000) continue;
                const auto s = player.play (rate, int (rate * 0.8), block, { { 100, homeNote (p), 1 }, { int (rate * 0.6), homeNote (p), 0 } });
                double power = 0;
                for (float x : s.l) power += x * x;
                const double level = 10 * std::log10 (power / double (s.l.size()) + 1.0e-12);
                if (rate == 48000 && block == 1) reference = level;
                const auto what = juce::String (p.id) + " at " + juce::String (rate) + " Hz in blocks of " + juce::String (block);
                check (s.finite() && s.peak() <= 1.0f, what);
                check (std::abs (level - reference) < (rate < 40000 ? 4 : 2), what + ": level differs by " + juce::String (level - reference, 1) + " dB");
            }
    }
}

void testBlocks()
{
    // The same notes at the same samples must give the same sound, however the host cuts up the time.
    Player player;
    for (const auto& p : Processor::factory())
    {
        const int n = homeNote (p);
        const std::vector<Note> notes { { 13, n, 1 }, { 4001, n + 7, 0.6f }, { 9002, n, 0 }, { 9003, n + 3, 0.9f }, { 15000, n + 7, 0 } };
        player.use (p.values);
        const auto a = player.play (48000, 24000, 512, notes);
        for (int block : { 1, 37, 480, 4096 })
        {
            if (block == 1 && p.id != "keys.funker") continue;
            const auto b = player.play (48000, 24000, block, notes);
            float most = 0;
            for (size_t i = 0; i < a.l.size(); ++i) most = std::max ({ most, std::abs (a.l[i] - b.l[i]), std::abs (a.r[i] - b.r[i]) });
            check (most == 0, juce::String (p.id) + ": blocks of " + juce::String (block) + " differ by " + juce::String (most, 8));
        }
    }
}

Sound render (Processor& p, int samples, int block, juce::MidiBuffer midi = {})
{
    Sound s;
    juce::AudioBuffer<float> buffer (2, block);
    for (int at = 0; at < samples; at += block)
    {
        juce::MidiBuffer now;
        now.addEvents (midi, at, block, -at);
        p.processBlock (buffer, now);
        s.l.insert (s.l.end(), buffer.getReadPointer (0), buffer.getReadPointer (0) + block);
        s.r.insert (s.r.end(), buffer.getReadPointer (1), buffer.getReadPointer (1) + block);
    }
    return s;
}

void testState()
{
    juce::Random r (5);
    // On the heap everywhere: a test thread on Windows has one megabyte of stack.
    const auto first = std::make_unique<Processor>(), second = std::make_unique<Processor>();
    auto& a = *first;
    auto& b = *second;
    a.prepareToPlay (48000, 512); b.prepareToPlay (48000, 512);

    // There and back again.
    for (int round = 0; round < 200; ++round)
    {
        for (int i = 0; i < P::count; ++i)
            a.parameter (i).setValue (r.nextFloat());
        a.windowPercent = 75 + r.nextInt (126);
        juce::MemoryBlock data;
        a.getStateInformation (data);
        b.setStateInformation (data.getData(), int (data.getSize()));
        bool same = a.windowPercent == b.windowPercent;
        for (int i = 0; i < P::count; ++i) same = same && a.synth.get (i) == b.synth.get (i);
        if (! same) { check (false, "state comes back as it was"); break; }
    }
    for (const auto& p : Processor::factory())
    {
        a.load (p);
        juce::MemoryBlock data;
        a.getStateInformation (data);
        b.setStateInformation (data.getData(), int (data.getSize()));
        check (b.current().id == p.id && b.current().name == p.name && b.current().values == p.values && ! b.edited(), juce::String (p.id) + ": state keeps the preset");
    }

    // From before 2027, when the names were Norwegian
    {
        Preset own;
        check (fromText ("surr-preset 1\nname Min\ncategory Klokker\n", own) && own.category == "Bells" && own.name == "Min", "an old sound of the user's own is in an English category");
        const std::string state = "surr-preset 1\nid keys.funker\nname Det funker jo\ncategory Tangenter\n";
        b.setStateInformation (state.data(), int (state.size()));
        check (b.current().category == "Keys" && b.current().name != "Det funker jo", "a preset in an old song has its new name");
    }

    // Damaged ones. Whatever is in them, every setting must stay within its range.
    juce::MemoryBlock good;
    a.load (Processor::factory()[20]);
    a.getStateInformation (good);
    const std::string text (static_cast<const char*> (good.getData()), good.getSize());
    static constexpr const char* poison[] { "nan", "inf", "-inf", "1e39", "-1e39", "99999999999999999999", "0x10", "", "-", "1e-45", "2147483648", "\0", "\n\n", "surr-preset 1\n", "id ", "window 99999" };
    const auto inRange = [&]
    {
        for (int i = 0; i < P::count; ++i)
        {
            const float v = b.synth.get (i), p = b.parameter (i).getValue();
            const auto& info = params()[size_t (i)];
            if (! std::isfinite (v) || v < info.min || v > info.max || ! (p >= 0 && p <= 1) || (info.discrete() && v != std::round (v))) return false;
        }
        return b.windowPercent >= 75 && b.windowPercent <= 200;
    };
    for (int round = 0; round < 12000; ++round)
    {
        auto t = text;
        for (int k = 1 + r.nextInt (8); --k >= 0 && ! t.empty();)
        {
            const auto at = size_t (r.nextInt (int (t.size())));
            switch (r.nextInt (6))
            {
                case 0: t[at] = char (r.nextInt (256)); break;
                case 1: t.erase (at, size_t (r.nextInt (40))); break;
                case 2: t.insert (at, poison[r.nextInt (int (std::size (poison)))]); break;
                case 3: t.resize (at); break;
                case 4: t.insert (at, t.substr (at, size_t (r.nextInt (200)))); break;
                default: if (const auto space = t.find (' ', at); space != std::string::npos) t.insert (space + 1, poison[r.nextInt (int (std::size (poison)))]); break;
            }
        }
        b.setStateInformation (t.data(), int (t.size()));
        if (! inRange()) { check (false, "a damaged state gave a setting out of range"); break; }
        if (round % 100 == 0)
        {
            juce::MidiBuffer midi;
            midi.addEvent (juce::MidiMessage::noteOn (1, 30 + r.nextInt (60), 1.0f), 0);
            const auto s = render (b, 4096, 256, midi);
            check (s.finite() && s.peak() <= 1.0f, "a damaged state stays quiet enough");
        }
    }
    const auto before = b.current().values;
    std::string huge (3000000, 'x');
    b.setStateInformation (huge.data(), int (huge.size()));
    b.setStateInformation (nullptr, 0); b.setStateInformation ("", 0); b.setStateInformation ("surr-preset 2\nk1_out 0\n", 24);
    std::vector<char> noise (5000);
    for (int i = 0; i < 300; ++i) { for (auto& c : noise) c = char (r.nextInt (256)); b.setStateInformation (noise.data(), int (noise.size())); }
    check (b.current().values == before, "what is not a state of ours changes nothing");

    // Every preset file is read the same way.
    Preset p;
    check (! fromText ("", p) && ! fromText ("surr-preset", p) && ! fromText ("surr-preset x\n", p) && ! fromText ("surr-preset 0\n", p), "not a preset");
    check (fromText ("surr-preset 1\nname A\x01\xff\xc3\x28 B\nf_cutoff nan\nk1_out 7\nunknown 3\n", p) && p.name == "A( B" && p.values[P::filter + P::cutoff] == 20000 && p.values[size_t (P::op (0, P::out))] == 1, "a strange preset is cleaned");
}

void testAudioThread()
{
    const auto made = std::make_unique<Processor>();
    auto& p = *made;
    p.prepareToPlay (48000, 512);
    juce::AudioBuffer<float> buffer (2, 512);
    juce::MidiBuffer midi;
    midi.ensureSize (4096);
    juce::Random r (3);
    allocations = locksTaken = 0;
    const auto& bank = Processor::factory();
    const juce::uint8 sysex[] { 0xF0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 0xF7 };
    for (int round = 0; round < 1500; ++round)
    {
        if (round % 20 == 0) p.load (bank[size_t (round / 20) % bank.size()]);
        if (round % 3 == 0) p.parameter (r.nextInt (P::count)).setValue (r.nextFloat());
        if (round % 50 == 0) p.playKey (50 + r.nextInt (20), 0.8f);
        midi.clear();
        for (int i = 0; i < 6; ++i)
        {
            const int note = 36 + r.nextInt (50), at = r.nextInt (512);
            midi.addEvent (r.nextBool() ? juce::MidiMessage::noteOn (1, note, 0.8f) : juce::MidiMessage::noteOff (1, note), at);
        }
        midi.addEvent (juce::MidiMessage::controllerEvent (1, r.nextInt (128), r.nextInt (128)), 5);
        midi.addEvent (juce::MidiMessage::pitchWheel (1, r.nextInt (16384)), 9);
        midi.addEvent (sysex, sizeof (sysex), 20);
        buffer.setSize (2, 1 + r.nextInt (512), false, false, true);
        {
            const Forbid f;
            p.processBlock (buffer, midi);
        }
    }
    p.reset();
    { const Forbid f; p.processBlock (buffer, midi); p.processBlockBypassed (buffer, midi); }
   #if SANITIZED
    std::cout << "  memory and locks are not counted in a sanitizer build\n";
   #else
    check (allocations == 0, "the audio thread allocated or freed memory " + juce::String (allocations.load()) + " times");
    check (locksTaken == 0, "the audio thread took a lock " + juce::String (locksTaken.load()) + " times");
    { const Forbid f; auto* x = new int (3); delete x; }
    check (allocations == 2, "the test sees memory being used");
   #endif
}

void testRandom()
{
    // Settings nobody would choose, for a long time.
    juce::Random r (juce::Time::currentTimeMillis());
    const auto seed = r.getSeed();
    const auto made = std::make_unique<Processor>();
    auto& p = *made;
    p.prepareToPlay (48000, 512);
    float peak = 0;
    bool fine = true;
    const int rounds = SANITIZED ? 250 : 800;
    for (int round = 0; round < rounds && fine; ++round)
    {
        if (round % 97 == 0) p.prepareToPlay (std::array { 22050.0, 44100.0, 48000.0, 96000.0, 192000.0 }[size_t (r.nextInt (5))], 512);
        const bool all = r.nextInt (4) == 0;
        for (int i = 0; i < P::count; ++i)
            if (all || r.nextInt (12) == 0)
                p.parameter (i).setValue (r.nextInt (5) == 0 ? float (r.nextInt (2)) : r.nextFloat());
        juce::MidiBuffer midi;
        for (int i = 0; i < 8; ++i)
        {
            midi.addEvent (juce::MidiMessage::noteOn (1, r.nextInt (128), r.nextFloat()), r.nextInt (6000));
            midi.addEvent (juce::MidiMessage::noteOff (1, r.nextInt (128)), r.nextInt (6000));
        }
        midi.addEvent (juce::MidiMessage::pitchWheel (1, r.nextInt (16384)), r.nextInt (6000));
        midi.addEvent (juce::MidiMessage::controllerEvent (1, 1, r.nextInt (128)), r.nextInt (6000));
        const auto s = render (p, 6144, 512, midi);
        peak = std::max (peak, s.peak());
        fine = s.finite() && s.peak() <= 1.0f;
    }
    check (fine, "random settings, seed " + juce::String (seed) + ", peak " + juce::String (peak));
    p.reset();
    for (auto* q : p.getParameters()) q->setValue (q->getDefaultValue());
    render (p, 48000 * 3, 512);
    const auto after = render (p, 48000, 512);
    check (after.finite(), "back to normal afterwards");
}

void testMacros()
{
    // All six must do something you can hear, in every preset. Compared by level in third octaves and over time.
    Player player;
    const auto shape = [&] (const Values& v, int root)
    {
        player.use (v);
        const auto s = player.play (48000, 48000 * 3 / 2, 512, { { 0, root, 0.9f }, { 0, root + 7, 0.9f }, { 24000, root, 0 }, { 24000, root + 7, 0 } });
        std::vector<double> d;
        for (int part = 0; part < 6; ++part)
            for (double f = 60; f < 14000; f *= 1.7)
            {
                // A resonator for each band is enough to see a difference.
                const double w = 2 * juce::MathConstants<double>::pi * f / 48000, q = 1 - w / 6, a1 = 2 * q * std::cos (w), a2 = -q * q;
                double y1 = 0, y2 = 0, e = 0;
                for (size_t i = size_t (part) * 12000; i < size_t (part + 1) * 12000; ++i)
                {
                    const double y = (1 - q) * (s.l[i] + s.r[i]) + a1 * y1 + a2 * y2;
                    y2 = y1; y1 = y; e += y * y;
                }
                d.push_back (std::max (10 * std::log10 (e / 12000 + 1.0e-12), -75.0));
            }
        return d;
    };
    double least = 1000;
    juce::String where;
    for (const auto& p : Processor::factory())
    {
        const auto middle = shape (p.values, homeNote (p));
        for (int m = P::bright; m <= P::battery; ++m)
            for (float to : { -1.0f, 1.0f })
            {
                if (m == P::battery && to > 0) continue;                                        // full is as it was
                if (m == P::weird && to < 0) continue;                                          // starts at nothing
                // What is almost dry cannot get much drier.
                if (m == P::room && to < 0 && p.values[P::fx + P::reverb] < 0.35f && p.values[P::fx + P::delay] < 0.3f) continue;
                auto v = p.values;
                v[size_t (m)] = params()[size_t (m)].clamp (to);
                const auto now = shape (v, homeNote (p));
                // Only what is loud enough to matter counts.
                const double top = std::max (*std::max_element (now.begin(), now.end()), *std::max_element (middle.begin(), middle.end()));
                double sum = 0, weights = 0;
                for (size_t i = 0; i < now.size(); ++i)
                {
                    const double w = std::max (0.0, std::max (now[i], middle[i]) - top + 45);
                    sum += w * std::abs (now[i] - middle[i]);
                    weights += w;
                }
                sum /= weights;
                if (sum < least) { least = sum; where = juce::String (p.id) + " " + params()[size_t (m)].id + (to > 0 ? " +" : " -"); }
                check (sum > (p.category == "Bass" || p.category == "Drums" ? 0.4 : 0.8), juce::String (p.id) + ": " + params()[size_t (m)].id + (to > 0 ? " right" : " left") + " changes only " + juce::String (sum, 2) + " dB");
            }
    }
    std::cout << "  smallest change: " << juce::String (least, 2) << " dB on average (" << where << ")\n";
}

void testPlaying()
{
    const auto owner = std::make_unique<Processor>();
    auto& p = *owner;
    p.prepareToPlay (48000, 256);
    p.load (preset ("keys.funker"));
    render (p, 4096, 256);
    const auto send = [&] (const juce::MidiMessage& m) { juce::MidiBuffer b; b.addEvent (m, 0); render (p, 1024, 256, b); };
    send (juce::MidiMessage::controllerEvent (1, 64, 127));
    send (juce::MidiMessage::noteOn (1, 60, 0.9f));
    check (p.isNoteOn (60), "a note that is down is shown");
    send (juce::MidiMessage::noteOff (1, 60));
    render (p, 48000, 256);
    check (p.synth.activeVoices() == 1 && ! p.isNoteOn (60), "the pedal holds the note");
    send (juce::MidiMessage::controllerEvent (1, 64, 0));
    render (p, 96000, 256);
    check (p.synth.activeVoices() == 0, "and lets go of it");
    for (int i = 0; i < 30; ++i) send (juce::MidiMessage::noteOn (1, 40 + i, 0.9f));
    check (p.synth.activeVoices() <= Synth::polyphony + 1 && p.synth.activeVoices() >= Synth::polyphony, "sixteen voices, got " + juce::String (p.synth.activeVoices()));
    send (juce::MidiMessage::allSoundOff (1));
    render (p, 2048, 256);
    check (p.synth.activeVoices() == 0, "all sound off");
    p.playKey (64, 0.8f); render (p, 512, 256); check (p.synth.activeVoices() == 1, "the keys on the screen play");
    p.playKey (64, 0); render (p, 96000, 256); check (p.synth.activeVoices() == 0, "and stop");

    // The dice, and back.
    const auto before = p.current().values;
    p.rollDice();
    check (p.current().values != before && p.edited(), "the dice changes the sound");
    check (p.nextUndo() == "dice" && p.undo() && p.current().values == before && ! p.edited(), "and the change can be undone");

    // Offline, new tables must be there at once. Live they come from another thread, a moment later.
    p.load (preset ("keys.funker"));
    p.setNonRealtime (true);
    for (int i = 1; i < numBars; ++i) p.parameter (P::bar (0, i)).setReal (1);
    juce::MidiBuffer b; b.addEvent (juce::MidiMessage::noteOn (1, 48, 1.0f), 0);
    render (p, 512, 256, b);
    p.setNonRealtime (false);

    // Mono output, and nothing at all.
    juce::AudioBuffer<float> mono (1, 300), none (2, 0);
    juce::MidiBuffer empty;
    p.processBlock (mono, empty); p.processBlock (none, empty);
    check (std::isfinite (mono.getMagnitude (0, 300)), "mono");

    // How other programs use it.
    auto made = createSynth();
    check (made != nullptr && factoryPresets().size() == Processor::factory().size(), "createSynth and factoryPresets");
    check (loadPreset (*made, "bass.kjellerbod") && currentPreset (*made) == "bass.kjellerbod" && ! loadPreset (*made, "nothing"), "loadPreset and currentPreset");
    check (made->getParameters().size() == P::count, "every setting is a parameter");
    for (auto* q : made->getParameters())
        for (float x : { 0.0f, 0.31f, 0.77f, 1.0f })
        {
            const auto text = q->getText (x, 100);
            const auto& info = dynamic_cast<Parameter*> (q)->info;
            const float back = q->getValueForText (text);
            check (text.isNotEmpty() && std::abs (info.fromPosition (back) - info.fromPosition (x)) <= 0.006f * (info.max - info.min) + 0.012f * std::abs (info.fromPosition (x)),
                   juce::String (info.id) + ": \"" + text + "\" can be typed back");
        }
}

/** The ids, ranges and defaults that are in people's songs. New lines may be added to the file, but none may change. */
void testParameters()
{
    juce::StringArray now;
    for (const auto& p : params())
    {
        juce::String line (p.id);
        line << " " << p.min << " " << p.max << " " << p.def << " " << p.curve << " " << int (p.exponential);
        for (const auto& c : p.choices) line << " | " << juce::String::fromUTF8 (c.c_str());
        now.add (line);
    }
    const juce::File file (SURR_PARAMETER_FILE);
    if (! file.existsAsFile())
    {
        file.replaceWithText (now.joinIntoString ("\n") + "\n", false, false, "\n");
        std::cout << "  made " << file.getFullPathName() << "\n";
    }
    juce::StringArray kept;
    kept.addLines (file.loadFileAsString());
    kept.removeEmptyStrings();
    for (const auto& line : kept)
        check (now.contains (line), "a saved parameter has changed: " + line.upToFirstOccurrenceOf (" ", false, false));
    check (kept.size() == now.size(), "every parameter is in tests/parameters.txt");
    std::set<std::string> ids;
    for (const auto& p : params()) check (ids.insert (p.id).second && p.def >= p.min && p.def <= p.max && ! p.help.empty(), "parameter " + juce::String (p.id));
}

void testTails()
{
    // One short note with a long echo: the answers must come, although it is silent for a long time in between.
    Player player;
    auto v = sine();
    v[P::ampEnv + 1] = 60; v[P::ampEnv + 2] = 0;
    v[P::fx + P::delay] = 1; v[P::fx + P::delaySync] = 0; v[P::fx + P::delayTime] = 2000; v[P::fx + P::delayFeedback] = 0.6f; v[P::fx + P::delayTone] = 1;
    player.use (v);
    const auto s = player.play (48000, 48000 * 7, 480, { { 0, 81, 1 }, { 2400, 81, 0 } });
    const auto loudest = [&] (double from, double to) { float p = 0; for (auto i = size_t (from * 48000); i < size_t (to * 48000); ++i) p = std::max ({ p, std::abs (s.l[i]), std::abs (s.r[i]) }); return p; };
    check (loudest (1, 1.9) < 1.0e-4f && loudest (3, 3.9) < 1.0e-4f, "quiet between the echoes");
    check (loudest (1.99, 2.4) > 0.03f && loudest (3.99, 4.4) > 0.015f && loudest (5.99, 6.4) > 0.008f, "echoes after two, four and six seconds");
}

/** What the review of 29 December found. Every part of this failed before it was put right. */
void testReview()
{
    // Four bars of echo at 120 beats per minute is eight seconds, not four. Longer ones are halved, so that they stay in time.
    {
        Player player;
        auto v = sine();
        v[P::ampEnv + 1] = 60; v[P::ampEnv + 2] = 0;
        v[P::fx + P::delay] = 1; v[P::fx + P::delaySync] = 1; v[P::fx + P::delayFeedback] = 0; v[P::fx + P::delayTone] = 1;
        player.use (v);
        const auto firstEcho = [&] (double bpm)
        {
            player.synth->setTempo (bpm);
            const auto s = player.play (48000, 48000 * 9, 480, { { 0, 81, 1 }, { 2400, 81, 0 } });
            for (size_t i = 48000; i < s.l.size(); ++i)
                if (std::abs (s.l[i]) > 0.01f || std::abs (s.r[i]) > 0.01f)
                    return double (i) / 48000;
            return 0.0;
        };
        check (std::abs (firstEcho (120) - 8) < 0.02, "an echo of four bars at 120 bpm");
        check (std::abs (firstEcho (90) - 16.0 / 3) < 0.02, "an echo of four bars at 90 bpm is halved");
    }

    // The same key again and again with the pedal down is one string, not six.
    {
        Player player;
        auto v = sine();
        v[P::ampEnv + 3] = 100;
        player.use (v);
        const auto s = player.play (48000, 96000, 64, [] { std::vector<Note> n; for (int i = 0; i < 6; ++i) { n.push_back ({ 9600 * i + 64, 45, 1 }); n.push_back ({ 9600 * i + 4800, 45, 0 }); } return n; }(),
                                    [&] (int at) { if (at == 0) player.synth->sustainPedal (true); });
        check (player.synth->activeVoices() == 1, "one key with the pedal down is one voice, not " + juce::String (player.synth->activeVoices()));
        check (s.peak() < 0.7f, "and does not get louder each time: " + juce::String (s.peak(), 2));
    }

    // Tables that are still being played must not be written over. Here new ones are made between every two samples.
    {
        const auto run = [] (bool often)
        {
            Player player;
            auto v = sine();
            v[P::ampEnv] = 20;
            player.use (v);
            return player.play (32000, 24000, 1, { { 0, 45, 1 } }, [&] (int at)
            {
                // Three waveforms that are far from each other in turn. At this sample rate the change comes while
                // the last bit of the one before is fading out.
                if (at % 250 == 0)
                    for (int b = 0; b < 3; ++b) player.synth->set (P::bar (0, b), at / 250 % 3 == b ? 1.0f : 0.0f);
                if (often || at % 32 == 0) player.synth->updateTables();
            });
        };
        const float calm = sharpest (run (false)), busy = sharpest (run (true));
        check (busy < calm * 1.2f, "tables in use are left alone: " + juce::String (busy / calm, 2) + " times as sharp");
    }

    // The host says stop: no old echo or room afterwards. The same after being bypassed.
    for (bool bypass : { false, true })
    {
        auto p = std::make_unique<Processor>();
        p->prepareToPlay (48000, 480);
        p->parameter (P::fx + P::delay).setReal (1); p->parameter (P::fx + P::delaySync).setReal (0); p->parameter (P::fx + P::delayTime).setReal (1000);
        p->parameter (P::fx + P::reverb).setReal (1); p->parameter (P::fx + P::reverbSize).setReal (1);
        juce::MidiBuffer m;
        m.addEvent (juce::MidiMessage::noteOn (1, 60, 1.0f), 0); m.addEvent (juce::MidiMessage::noteOff (1, 60), 9600);
        check (render (*p, 24000, 480, m).peak() > 0.05f, "it plays");
        if (bypass)
        {
            juce::AudioBuffer<float> b (2, 480);
            juce::MidiBuffer none;
            for (int i = 0; i < 20; ++i) p->processBlockBypassed (b, none);
        }
        else
            p->reset();
        check (render (*p, 96000, 480).peak() < 1.0e-5f, bypass ? "nothing old after a bypass" : "nothing old after a reset");
    }

    // Clicking on the keys before the sound card runs, and the last note must still end.
    {
        auto p = std::make_unique<Processor>();
        for (int i = 0; i < 100; ++i) { p->playKey (60 + i % 12, 0.8f); p->playKey (60 + i % 12, 0); }
        p->playKey (72, 0.8f);
        p->prepareToPlay (48000, 480);
        render (*p, 960, 480);
        check (p->isNoteOn (72) && ! p->isNoteOn (60), "the key that is down plays, and none of the old ones");
        for (int i = 0; i < 100; ++i) { p->playKey (60, 0.8f); p->playKey (60, 0); }
        p->playKey (72, 0);
        render (*p, 480000, 480);
        check (! p->isNoteOn (72) && ! p->isNoteOn (60) && p->synth.activeVoices() == 0, "and every note ends");
    }

    // A changed sound is still a changed sound when the song is opened again.
    {
        auto a = std::make_unique<Processor>(), b = std::make_unique<Processor>();
        const auto again = [&] { juce::MemoryBlock m; a->getStateInformation (m); b->setStateInformation (m.getData(), int (m.getSize())); return b->edited(); };
        a->load (Processor::factory()[5]);
        check (! a->edited() && ! again(), "an unchanged sound stays unchanged");
        // The state from before there was a mark for it.
        auto p = a->current();
        p.values[P::filter + P::cutoff] = 700;
        auto old = toText (p) + "window 100\n";
        b->setStateInformation (old.data(), int (old.size()));
        check (b->edited() && b->current().id == p.id, "an old state of a changed factory sound");
        p.id.clear();
        old = toText (p) + "window 100\n";
        b->setStateInformation (old.data(), int (old.size()));
        check (! b->edited() && b->current().values == p.values, "an old state of the user's own sound opens as before");
    }
}

/** Nothing somebody has made may be lost: everything the window does can be undone and redone. */
void testHistory()
{
    static_assert (sizeof (Processor) < 64 * 1024, "small enough for somebody to put on a stack");
    const auto owner = std::make_unique<Processor>();
    auto& p = *owner;
    const int cutoff = P::filter + P::cutoff, sharp = P::bright;
    check (! p.undo() && ! p.redo() && p.nextUndo().isEmpty(), "a new one has nothing to undo");

    // One drag is one step, however many moves there are in it.
    p.beginEdit (sharp);
    for (int i = 0; i < 30; ++i) p.turn (sharp, 0.5f + 0.01f * float (i));
    check (! p.undo(), "not in the middle of a drag");
    p.endEdit (sharp);
    const auto mine = p.current().values;
    check (p.edited() && p.nextUndo() == "Bright", "a drag is a step: " + p.nextUndo());
    p.beginEdit (sharp); p.endEdit (sharp);
    p.turnOnce (sharp, p.parameter (sharp).getValue());

    // Another sound on top. Going back brings the change, the mark and the name.
    const auto was = p.current();
    p.load (preset ("bass.kjellerbod"));
    p.load (preset ("pad.nordlys"));
    check (! p.edited() && p.current().id == "pad.nordlys", "another sound");
    check (p.undo() && p.current().id == "bass.kjellerbod" && ! p.edited() && p.current().values == preset ("bass.kjellerbod").values, "one sound back");
    check (p.undo() && p.current().id == was.id && p.current().name == was.name && p.edited() && p.current().values == mine, "the changed sound is back, with its name and the mark");
    check (p.undo() && ! p.edited() && p.current().values == preset ("keys.funker").values && ! p.undo(), "and the change can be undone. Clicks that did nothing are not steps");
    check (p.redo() && p.edited() && p.current().values == mine, "redo");
    check (p.redo() && p.redo() && p.current().id == "pad.nordlys" && ! p.edited() && ! p.redo(), "redo all the way");
    p.undo();
    p.turnOnce (cutoff, 0.3f);
    check (p.nextRedo().isEmpty() && p.nextUndo() == "Cutoff", "a new change takes the place of what was undone");

    // The dice, and many settings at once.
    auto many = p.current().values;
    for (int b = 0; b < numBars; ++b) many[size_t (P::bar (0, b))] = 0.25f;
    p.change ("Organ", p.current().values, many);
    p.rollDice();
    check (p.nextUndo() == "dice" && p.undo() && p.current().values == many && p.undo() && p.nextUndo() == "Cutoff", "the dice and many settings are a step each");

    // The mouse wheel sends many small changes. They are one step, until something else happens.
    p.load (preset ("keys.funker"));
    for (int i = 0; i < 10; ++i) p.turnOnce (sharp, 0.5f + 0.02f * float (i + 1), true);
    p.turnOnce (cutoff, 0.6f, true);
    check (p.undo() && p.nextUndo() == "Bright" && p.undo() && p.nextUndo().startsWith ("bytte til"), "turning the wheel is one step");
    p.redo();
    p.turnOnce (sharp, 0.2f, true);
    check (p.undo() && std::abs (p.parameter (sharp).getValue() - 0.7f) < 1.0e-5f, "and a new one after undo");

    // Saving gives it a new name. Undoing a knob after that is a change to the new one.
    const auto folder = juce::File::createTempFile ("surr");
    Processor::setUserFolder (folder);
    const int saves = Processor::numSaved();
    check (p.saveUser ("Min", "Bass").wasOk() && ! p.edited() && Processor::numSaved() == saves + 1, "saved");
    check (p.undo() && p.current().name == "Min" && p.edited() && p.redo() && ! p.edited(), "undo after saving");
    p.load (preset ("bass.kjellerbod"));
    check (p.undo() && p.current().name == "Min" && p.current().id.empty() && ! p.edited(), "back to the user's own sound");
    folder.deleteRecursively();
    Processor::setUserFolder ({});

    // Looking through the whole list twice does not push out the sound somebody was working on.
    p.turnOnce (cutoff, 0.41f);
    const auto work = p.current();
    for (int round = 0; round < 2; ++round)
        for (const auto& f : Processor::factory()) p.load (f);
    int steps = 0;
    bool found = false;
    while (! found && p.undo()) { ++steps; found = p.current().values == work.values && p.edited() && p.current().name == work.name; }
    check (found && steps <= Processor::maxSteps, "the sound from before browsing is still there after " + juce::String (steps) + " steps");
    for (int i = 0; i < 300; ++i) { p.turnOnce (cutoff, float (i % 7) / 7); p.load (Processor::factory()[size_t (i % 60)]); }
    steps = 0;
    while (p.undo()) ++steps;
    check (steps == Processor::maxSteps, "never more than fifty steps, got " + juce::String (steps));

    // Automation from the host is not a change somebody made, but the sound that was heard comes back all the same.
    p.load (preset ("keys.funker"));
    p.parameter (cutoff).setValueNotifyingHost (0.35f);
    check (! p.edited(), "automation is not a change");
    p.turnOnce (sharp, 0.6f);
    p.undo();
    check (! p.edited() && std::abs (p.parameter (cutoff).getValue() - 0.35f) < 1.0e-6f, "undo leaves automation alone");
    p.load (preset ("bass.kjellerbod"));
    p.undo();
    check (! p.edited() && std::abs (p.parameter (cutoff).getValue() - 0.35f) < 1.0e-6f, "and brings back what it was");

    // Where the user has put the knob is not lost, although automation decides what is heard.
    const auto isChosen = [&] (float at) { return std::abs (getChosen (p, cutoff) - at) < 1.0e-5f; };
    const auto automate = [&] (float at) { p.parameter (cutoff).setValue (at); };
    check (isChosen (p.parameter (cutoff).info.toPosition (preset ("keys.funker").values[size_t (cutoff)])), "the user's own place, under automation");
    p.turnOnce (cutoff, 0.57f);
    automate (0.35f);
    p.turnOnce (cutoff, 0.4f);
    automate (0.35f);
    check (isChosen (0.4f) && p.undo() && isChosen (0.57f) && p.redo() && isChosen (0.4f) && p.undo(), "a knob that is turned under automation can be undone");
    automate (0.35f);
    p.load (preset ("bass.kjellerbod"));
    automate (0.35f);
    check (isChosen (p.parameter (cutoff).info.toPosition (preset ("bass.kjellerbod").values[size_t (cutoff)])), "another sound has its own place");
    check (p.undo() && isChosen (0.57f) && p.edited(), "and undo has the old one");
    p.turnOnce (cutoff, 0.35f);
    check (isChosen (0.35f), "also when it is turned to just where automation is");
    p.undo();
    const auto moving = p.current().values;
    automate (0.2f);
    p.change ("Ingenting", moving, moving);
    check (isChosen (0.57f), "many settings at once do not take automation for the user's own");
    juce::MemoryBlock heard;
    p.getStateInformation (heard);
    const auto fromSong = std::make_unique<Processor>();
    fromSong->setStateInformation (heard.getData(), int (heard.getSize()));
    setChosen (*fromSong, cutoff, 0.57f);
    check (std::abs (getChosen (*fromSong, cutoff) - 0.57f) < 1.0e-5f && std::abs (fromSong->parameter (cutoff).getValue() - 0.2f) < 1.0e-5f, "a host that has kept it can say so");
    {
        const auto place = juce::File::createTempFile ("surr");
        Processor::setUserFolder (place);
        const auto ours = createSynth();
        auto& q = dynamic_cast<Processor&> (*ours);
        q.turnOnce (cutoff, 0.57f);
        q.parameter (cutoff).setValue (0.1f);
        check (q.saveUser ("Dempet", "Bass").wasOk() && ! q.edited() && q.loadFile (place.getChildFile ("Dempet.surr")) && std::abs (q.parameter (cutoff).getValue() - 0.57f) < 1.0e-5f, "a saved sound has the user's values, and not those of automation");
        q.parameter (cutoff).setValue (0.1f);
        q.getStateInformation (heard);
        const auto again = createSynth();
        again->setStateInformation (heard.getData(), int (heard.getSize()));
        setChosen (*again, cutoff, 0.57f);
        check (! dynamic_cast<Processor&> (*again).edited() && std::abs (getChosen (*again, cutoff) - 0.57f) < 1.0e-5f, "a sound of the user's own is not marked because of automation");
        dynamic_cast<Processor&> (*again).turnOnce (sharp, 0.9f);
        check (dynamic_cast<Processor&> (*again).edited(), "but when somebody turns a knob it is");
        place.deleteRecursively();
        Processor::setUserFolder ({});
    }
    check (getChosen (p, -1) < 0 && getChosen (p, P::count) < 0, "a setting that is not there");

    // A state from the host. The same one again is nothing; another one can be undone if something was done here.
    juce::MemoryBlock state;
    p.turnOnce (sharp, 0.9f);
    p.getStateInformation (state);
    const auto next = p.nextUndo();
    p.setStateInformation (state.getData(), int (state.getSize()));
    check (p.nextUndo() == next && p.edited(), "the same state again is not a step");
    const auto here = p.current().values;
    p.turnOnce (sharp, 0.1f);
    p.setStateInformation (state.getData(), int (state.getSize()));
    check (p.current().values == here && p.undo() && std::abs (p.parameter (sharp).getValue() - 0.1f) < 1.0e-6f, "another state is a step");
    const auto opened = std::make_unique<Processor>();
    opened->setStateInformation (state.getData(), int (state.getSize()));
    check (opened->edited() && ! opened->undo(), "a song that is opened starts with nothing to undo");
    check (loadPreset (*opened, "bass.kjellerbod") && ! opened->edited() && opened->undo() && opened->edited(), "loadPreset on a changed sound can be undone");

    // A window that is closed in the middle of a drag, and a new sound in the middle of one.
    p.load (preset ("keys.funker"));
    p.beginEdit (cutoff); p.beginEdit (sharp); p.beginEdit (cutoff);
    p.turn (cutoff, 0.2f); p.turn (sharp, 0.8f);
    p.load (preset ("bass.kjellerbod"));
    p.turn (sharp, 0.3f);
    p.endAllEdits();
    p.endEdit (cutoff);
    check (p.undo() && p.current().values == preset ("bass.kjellerbod").values && p.undo() && p.edited() && p.undo() && p.current().values == preset ("keys.funker").values, "a drag that is cut in two");

    // At random, against a plain list of what it was.
    juce::Random r (9);
    std::vector<std::pair<Values, bool>> line { { p.current().values, p.edited() } };
    size_t at = 0;
    while (p.undo()) {}
    line = { { p.current().values, p.edited() } };
    bool right = true;
    for (int i = 0; i < 3000 && right; ++i)
    {
        const int what = r.nextInt (10);
        if (what < 3)      { if (p.undo()) --at; }
        else if (what < 5) { if (p.redo()) ++at; }
        else if (at < 45)
        {
            if (what == 5) p.load (Processor::factory()[size_t (r.nextInt (int (Processor::factory().size())))]);
            else if (what == 6) p.rollDice();
            else p.turnOnce (r.nextInt (P::count), r.nextFloat());
            if (p.current().values != line[at].first || p.edited() != line[at].second)
            {
                line.resize (++at);
                line.push_back ({ p.current().values, p.edited() });
            }
        }
        right = at < line.size() && p.current().values == line[at].first && p.edited() == line[at].second;
    }
    check (right, "three thousand changes, undos and redos at random");
}

/** The empty sound is what it says: a sine and nothing else. And an LFO that follows the song. */
void testStart()
{
    const auto& empty = Processor::factory().front();
    check (empty.id == "start.tomtbord", "the empty sound is the first one");
    auto neutral = sine();
    neutral[P::volume] = empty.values[P::volume];
    check (empty.values == neutral, "and everything but the overtones and the volume has its default value");
    check (std::make_unique<Processor>()->current().id == "keys.funker", "but a new SURR still starts with the electric piano");
    Player player;
    player.use (empty.values);
    const auto s = player.play (48000, 48000, 480, { { 0, 69, 0.8f } });
    // Everything that is left when 440 Hz is taken out.
    double re = 0, im = 0, all = 0;
    for (int i = 24000; i < 48000; ++i)
    {
        const double w = 2 * juce::MathConstants<double>::pi * 440 * i / 48000, x = s.l[size_t (i)];
        re += x * std::cos (w); im += x * std::sin (w); all += x * x;
    }
    const double tone = 2 * (re * re + im * im) / 24000;
    check (tone > 0.1 && (all - tone) / tone < 1.0e-5, "the empty sound is a pure sine, the rest is " + juce::String (10 * std::log10 (std::max (1.0e-12, (all - tone) / tone)), 1) + " dB");

    // One LFO cycle is a bar and moves the pitch. Started in the middle of a bar, it is in the middle of its cycle.
    struct Head : juce::AudioPlayHead
    {
        juce::Optional<PositionInfo> getPosition() const override { PositionInfo i; i.setBpm (120.0); i.setPpqPosition (beat); i.setIsPlaying (plays); return i; }
        double beat = 0;
        bool plays = true;
    } head;
    const auto p = std::make_unique<Processor>();
    for (int shape : { 0, 5, 6 })
    {
        const auto run = [&] (double from, bool plays, int block)
        {
            p->load (empty);
            p->parameter (P::lfo1 + P::shape).setReal (float (shape));
            p->parameter (P::lfo1 + P::sync).setReal (3);
            p->parameter (P::lfo1 + P::common).setReal (1);
            p->parameter (P::slot (0, 0)).setReal (srcLfo1); p->parameter (P::slot (0, 1)).setReal (dstVolume); p->parameter (P::slot (0, 2)).setReal (0.9f);
            p->prepareToPlay (48000, block);
            p->setPlayHead (&head);
            head.plays = plays;
            std::vector<float> level;
            juce::AudioBuffer<float> b (2, block);
            juce::MidiBuffer m;
            m.addEvent (juce::MidiMessage::noteOn (1, 93, 1.0f), 0);
            for (int at = 0; at < 48000 * 2; at += block)
            {
                head.beat = from + at / 24000.0;
                p->processBlock (b, m);
                m.clear();
                level.push_back (b.getMagnitude (0, block));
            }
            p->setPlayHead (nullptr);
            return level;
        };
        const auto apart = [] (const std::vector<float>& a, const std::vector<float>& b, size_t shift, size_t n)
        {
            float most = 0;
            for (size_t i = 20; i < n; ++i) most = std::max (most, std::abs (a[i + shift] - b[i]));
            return most;
        };
        const auto whole = run (8, true, 480), half = run (10, true, 480), again = run (8, true, 480), stopped = run (10, false, 480);
        check (apart (whole, half, 100, 90) < 0.02f, "an LFO that follows the song is where the song is, shape " + juce::String (shape) + ": " + juce::String (apart (whole, half, 100, 90), 3));
        check (apart (whole, again, 0, 190) == 0, "and is the same every time, shape " + juce::String (shape));
        if (shape == 0)
            check (apart (whole, stopped, 0, 190) < 0.05f && apart (half, stopped, 0, 90) > 0.1f, "and starts from the beginning when nothing plays: " + juce::String (apart (whole, stopped, 0, 190), 3) + " " + juce::String (apart (half, stopped, 0, 90), 3));
    }
}

void testThreads()
{
    // The window, the host and the audio thread at the same time.
    const auto made = std::make_unique<Processor>();
    auto& p = *made;
    p.prepareToPlay (48000, 256);
    std::atomic<bool> stop { false };
    std::thread audio ([&]
    {
        juce::Random r (1);
        juce::AudioBuffer<float> buffer (2, 256);
        while (! stop)
        {
            juce::MidiBuffer midi;
            midi.addEvent (juce::MidiMessage::noteOn (1, 40 + r.nextInt (40), 0.7f), r.nextInt (256));
            midi.addEvent (juce::MidiMessage::noteOff (1, 40 + r.nextInt (40)), r.nextInt (256));
            p.processBlock (buffer, midi);
            if (! std::isfinite (buffer.getMagnitude (0, 256)) || buffer.getMagnitude (0, 256) > 1.0f) { check (false, "sound while everything changes"); break; }
        }
    });
    std::thread host ([&] { while (! stop) { juce::MemoryBlock m; p.getStateInformation (m); p.setStateInformation (m.getData(), int (m.getSize())); juce::Thread::sleep (2); } });
    juce::Random r (2);
    for (int i = 0; i < 400; ++i)
    {
        p.parameter (P::bar (r.nextInt (4), r.nextInt (16))).setValue (r.nextFloat());
        p.parameter (r.nextInt (P::count)).setValue (r.nextFloat());
        if (i % 25 == 0) p.load (Processor::factory()[size_t (r.nextInt (int (Processor::factory().size())))]);
        std::array<float, 512> scope; p.synth.copyScope (scope.data(), 512);
        juce::Thread::sleep (2);
    }
    stop = true;
    audio.join(); host.join();
}

void measureChoosing()
{
    // What SK_DAW does each time somebody picks one of the sounds.
    const auto start = std::chrono::steady_clock::now();
    double worst = 0;
    size_t bytes = 0;
    int n = 0;
    for (const auto& info : factoryPresets())
    {
        const auto one = std::chrono::steady_clock::now();
        auto s = createSynth();
        check (loadPreset (*s, info.id), "loadPreset " + info.id);
        juce::MemoryBlock state;
        s->getStateInformation (state);
        bytes = std::max (bytes, state.getSize());
        // Without having been prepared, it must still be a whole state.
        const auto fresh = std::make_unique<Processor>();
        auto& other = *fresh;
        other.setStateInformation (state.getData(), int (state.getSize()));
        check (other.current().id == info.id.toStdString(), "the state of a synth that was never prepared");
        s.reset();
        worst = std::max (worst, std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - one).count() / 2);
        ++n;
    }
    std::cout << "  createSynth, loadPreset, getStateInformation and letting go: " << juce::String (std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - start).count() / n / 2, 1)
              << " ms on average, " << juce::String (worst, 1) << " ms at most. A state is up to " << int (bytes) << " bytes\n";
}

void measureCpu()
{
    Player player;
    const auto run = [&] (const Values& v, int notes, int times)
    {
        player.use (v);
        std::vector<Note> list;
        for (int i = 0; i < notes; ++i) list.push_back ({ 0, 48 + i * 3, 0.9f });
        double best = 1000;
        for (int i = 0; i < times; ++i)
        {
            const auto start = std::chrono::steady_clock::now();
            player.play (48000, 48000 * 2, 256, list);
            best = std::min (best, std::chrono::duration<double> (std::chrono::steady_clock::now() - start).count() / 2 * 100);
        }
        return best;
    };
    const Preset* most = nullptr;
    double worst = 0, sum = 0;
    for (const auto& p : Processor::factory())
    {
        const double c = run (p.values, 8, 1);
        sum += c;
        if (c > worst) { worst = c; most = &p; }
    }
    std::cout << "  8 notes at 48 kHz, share of one core: average preset " << juce::String (sum / double (Processor::factory().size()), 1) << " %, heaviest "
              << juce::String (run (most->values, 8, 5), 1) << " % (" << most->id << "), the first one " << juce::String (run (preset ("keys.funker").values, 8, 5), 1) << " %\n";
    // Everything on: four stretched operators, eight copies, all sixteen voices.
    auto v = defaultValues();
    v[P::unison] = 8;
    for (int o = 0; o < numOps; ++o) { v[size_t (P::op (o, P::out))] = 0.5f; v[size_t (P::op (o, P::stretch))] = 0.3f; v[size_t (P::fm + o * 4 + (o + 1) % 4)] = 0.2f; }
    v[P::filter + P::filterType] = lowPass24; v[P::filter + P::cutoff] = 4000;
    for (int i : { P::chorus, P::delay, P::reverb, P::drive }) v[size_t (P::fx + i)] = 0.5f;
    std::cout << "  the worst that can be set up, 16 notes: " << juce::String (run (v, 16, 2), 1) << " %\n";
}
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI juceIsUp;
    const std::pair<const char*, void (*)()> tests[] { { "parameters", testParameters }, { "presets", testPresets }, { "tuning", testTuning }, { "clicks", testClicks }, { "rates", testRates }, { "blocks", testBlocks },
        { "state", testState }, { "audiothread", testAudioThread }, { "random", testRandom }, { "macros", testMacros }, { "playing", testPlaying }, { "tails", testTails }, { "review", testReview }, { "history", testHistory }, { "start", testStart }, { "threads", testThreads }, { "choosing", measureChoosing }, { "cpu", measureCpu } };
    for (const auto& [name, test] : tests)
    {
        if (argc > 1 && juce::String (argv[1]) != name) continue;
        const auto start = std::chrono::steady_clock::now();
        std::cout << name << std::endl;
        test();
        std::cout << "  " << juce::String (std::chrono::duration<double> (std::chrono::steady_clock::now() - start).count(), 1) << " s\n";
    }
    std::cout << (failures == 0 ? "All good\n" : juce::String (failures) + " failures\n") << std::flush;
    return failures == 0 ? 0 : 1;
}
