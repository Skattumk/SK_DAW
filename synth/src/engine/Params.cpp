// SPDX-License-Identifier: AGPL-3.0-only
#include "Params.h"

#include <charconv>
#include <cmath>
#include <cstdio>
#include <unordered_map>

namespace surr
{
namespace
{
const std::vector<std::string> syncNames { "Free", "4 bars", "2 bars", "1 bar", "1/2", "1/2T", "1/4.", "1/4", "1/4T", "1/8.", "1/8", "1/8T", "1/16.", "1/16", "1/16T", "1/32" };
constexpr float syncLengths[] { 0.0f, 16.0f, 8.0f, 4.0f, 2.0f, 4.0f / 3, 1.5f, 1.0f, 2.0f / 3, 0.75f, 0.5f, 1.0f / 3, 0.375f, 0.25f, 1.0f / 6, 0.125f };

ParamInfo make (std::string id, std::string name, std::string group, Unit unit, float min, float max, float def, std::string help, float curve = 1)
{
    ParamInfo p;
    p.id = std::move (id); p.name = std::move (name); p.group = std::move (group); p.help = std::move (help);
    p.unit = unit; p.min = min; p.max = max; p.def = def;
    p.exponential = curve == 0; p.curve = curve == 0 ? 1.0f : curve;
    return p;
}

ParamInfo choice (std::string id, std::string name, std::string group, std::vector<std::string> names, int def, std::string help)
{
    auto p = make (std::move (id), std::move (name), std::move (group), Unit::choice, 0, float (names.size() - 1), float (def), std::move (help));
    p.choices = std::move (names);
    return p;
}

ParamInfo onOff (std::string id, std::string name, std::string group, bool def, std::string help)
{
    auto p = make (std::move (id), std::move (name), std::move (group), Unit::onOff, 0, 1, def ? 1.0f : 0.0f, std::move (help));
    p.choices = { "Off", "On" };
    return p;
}

std::array<ParamInfo, P::count> build()
{
    std::array<ParamInfo, P::count> t;

    t[P::volume]  = make ("volume", "Volume", "Main", Unit::db, -60, 6, 0, "Output level", 0.35f);
    t[P::tune]    = make ("tune", "Tune", "Main", Unit::cents, -100, 100, 0, "Fine-tunes the whole synth");
    t[P::voices]  = choice ("voices", "Voices", "Main", { "Poly", "Mono", "Legato" }, poly, "Poly plays chords. Mono plays one note. Legato glides without retriggering");
    t[P::glide]   = make ("glide", "Glide", "Main", Unit::ms, 0, 2000, 0, "Time to glide from the previous note", 3);
    t[P::unison]  = make ("unison", "Unison", "Main", Unit::whole, 1, 8, 1, "Number of stacked copies of the sound");
    t[P::detune]  = make ("detune", "Detune", "Main", Unit::cents, 0, 100, 15, "How far apart the copies are tuned", 2);
    t[P::spread]  = make ("spread", "Spread", "Main", Unit::percent, 0, 1, 0.7f, "Spreads the copies across the stereo field");
    t[P::phase]   = choice ("phase", "Start phase", "Main", { "Fixed", "Random" }, 0, "Fixed gives the same attack every time. Random is softer");
    t[P::bend]    = make ("bend", "Bend range", "Main", Unit::whole, 0, 24, 2, "Pitch bend range in semitones");
    t[P::lowCut]  = make ("lowcut", "Low cut", "Main", Unit::hz, 10, 1000, 10, "Removes everything below this frequency", 0);

    t[P::bright]  = make ("m_bright", "Bright", "Macro", Unit::bipolar, -1, 1, 0, "Darker to the left, brighter to the right");
    t[P::weird]   = make ("m_weird", "Weird", "Macro", Unit::percent, 0, 1, 0, "Adds modulation and tube grit as you turn it up");
    t[P::fat]     = make ("m_fat", "Fat", "Macro", Unit::bipolar, -1, 1, 0, "Thinner to the left, fatter to the right");
    t[P::tail]    = make ("m_tail", "Tail", "Macro", Unit::bipolar, -1, 1, 0, "Shorter to the left, longer to the right");
    t[P::room]    = make ("m_room", "Space", "Macro", Unit::bipolar, -1, 1, 0, "Dry to the left, large space to the right");
    t[P::battery] = make ("m_battery", "Battery", "Macro", Unit::battery, 0, 1, 1, "Turn it down to drain the battery and degrade the sound");

    for (int o = 0; o < numOps; ++o)
    {
        const auto n = std::to_string (o + 1);
        const auto k = "k" + n + "_";
        const auto g = "Block " + n;
        const auto name = [&] (const char* s) { return g + " " + s; };
        auto* b = &t[size_t (P::op (o, 0))];
        b[P::type]      = choice (k + "type", name ("Type"), g, { "Tone", "Noise" }, 0, "Tone is built from harmonics. Noise is noise");
        b[P::ratio]     = make (k + "ratio", name ("Ratio"), g, Unit::times, 0.125f, 32, 1, "Pitch as a multiple of the played note. Whole numbers sound pure", 0);
        b[P::fine]      = make (k + "fine", name ("Fine"), g, Unit::cents, -100, 100, 0, "Fine-tunes this block");
        b[P::track]     = onOff (k + "track", name ("Key track"), g, true, "Off: the same pitch on every key");
        b[P::out]       = make (k + "out", name ("Out"), g, Unit::percent, 0, 1, o == 0 ? 0.8f : 0.0f, "How much of this block is heard directly");
        b[P::pan]       = make (k + "pan", name ("Pan"), g, Unit::bipolar, -1, 1, 0, "Left or right");
        b[P::tilt]      = make (k + "tilt", name ("Tilt"), g, Unit::dbPerOct, -24, 0, -6, "How quickly the harmonics fall off. -6 is a sawtooth");
        b[P::oddEven]   = make (k + "oddeven", name ("Odd/even"), g, Unit::bipolar, -1, 1, 0, "Left: only odd harmonics, hollow like a clarinet. Right: only even");
        b[P::comb]      = make (k + "comb", name ("Comb"), g, Unit::percent, 0, 1, 0, "Removes harmonics at regular intervals");
        b[P::combSize]  = make (k + "combsize", name ("Comb spacing"), g, Unit::times, 2, 24, 3, "Number of harmonics between the notches", 2);
        b[P::formant]   = make (k + "formant", name ("Formant"), g, Unit::percent, 0, 1, 0, "Boosts a group of harmonics, like a vowel");
        b[P::formantAt] = make (k + "formantat", name ("Formant position"), g, Unit::times, 1, 64, 6, "The harmonic that the formant is centered on", 0);
        b[P::sharp]     = make (k + "sharp", name ("Sharpness"), g, Unit::percent, 0, 1, 1, "Removes harmonics from the top. Can be modulated by envelopes");
        b[P::stretch]   = make (k + "stretch", name ("Stretch"), g, Unit::percent, 0, 1, 0, "Pulls the harmonics apart, like in a bell");
        b[P::skew]      = make (k + "skew", name ("Skew"), g, Unit::percent, 0, 1, 0, "Detunes each harmonic slightly for a livelier sound");
        b[P::attack]    = make (k + "a", name ("Attack"), g, Unit::ms, 0, 10000, 0, "Time to reach full level", 4);
        b[P::decay]     = make (k + "d", name ("Decay"), g, Unit::ms, 1, 20000, 600, "Time to fall to the sustain level", 4);
        b[P::sustain]   = make (k + "s", name ("Sustain"), g, Unit::percent, 0, 1, 1, "Level while the key is held");
        b[P::release]   = make (k + "r", name ("Release"), g, Unit::ms, 1, 20000, 600, "Fade-out time after the key is released", 4);
        b[P::velocity]  = make (k + "vel", name ("Velocity"), g, Unit::percent, 0, 1, 0, "How much velocity controls the level");
        for (int i = 0; i < numBars; ++i)
            b[P::bars + i] = make (k + "p" + std::to_string (i + 1), name (i + 1 < numBars ? "Harmonic" : "Harmonics from") + " " + std::to_string (i + 1), g,
                                   Unit::percent, 0, 1, 1, i == 0 ? "The fundamental" : (i + 1 < numBars ? "Level of harmonic " + std::to_string (i + 1) : "Level of harmonic 16 and above"));
    }

    for (int a = 0; a < numOps; ++a)
        for (int b = 0; b < numOps; ++b)
        {
            const auto s = std::to_string (a + 1), d = std::to_string (b + 1);
            t[size_t (P::fm + a * numOps + b)] = make ("fm_" + s + d, "FM " + s + " > " + d, "Matrix", Unit::percent, 0, 1, 0,
                a == b ? "Block " + s + " modulates itself. From round to sharp to noise" : "Block " + s + " modulates the pitch of block " + d + " at audio rate, creating new harmonics");
            t[size_t (P::ring + a * numOps + b)] = make ("ring_" + s + d, "Ring " + s + " > " + d, "Matrix", Unit::percent, 0, 1, 0,
                a == b ? "Multiplies block " + s + " by itself" : "Multiplies block " + d + " by block " + s + ". For metallic and robotic tones");
        }

    auto* f = &t[P::filter];
    f[P::filterType]  = choice ("f_type", "Filter", "Filter", { "Off", "Low-pass 24", "Low-pass 12", "Band-pass", "High-pass", "Notch", "Vowel" }, 0, "What the filter lets through. Vowel turns Cutoff into O, Aw, A, E, I");
    f[P::cutoff]      = make ("f_cutoff", "Cutoff", "Filter", Unit::hz, 20, 20000, 20000, "Where the filter starts to work", 0);
    f[P::resonance]   = make ("f_res", "Resonance", "Filter", Unit::percent, 0, 1, 0.1f, "Boosts the sound around the cutoff");
    f[P::filterDrive] = make ("f_drive", "Filter drive", "Filter", Unit::percent, 0, 1, 0, "Overdrives the filter input");
    f[P::filterEnv]   = make ("f_env", "Filter from envelope 1", "Filter", Unit::bipolar, -1, 1, 0, "How much envelope 1 moves the cutoff");
    f[P::filterKey]   = make ("f_key", "Filter key track", "Filter", Unit::percent, 0, 1, 0, "Opens the filter for higher notes");

    const auto envelope = [&] (int at, std::string id, std::string name, std::string group, float a, float d, float s, float r)
    {
        t[size_t (at)]     = make (id + "a", name + " Attack", group, Unit::ms, 0, 10000, a, "Time to reach the peak", 4);
        t[size_t (at + 1)] = make (id + "d", name + " Decay", group, Unit::ms, 1, 20000, d, "Time to fall to the sustain level", 4);
        t[size_t (at + 2)] = make (id + "s", name + " Sustain", group, Unit::percent, 0, 1, s, "Level while the key is held");
        t[size_t (at + 3)] = make (id + "r", name + " Release", group, Unit::ms, 1, 20000, r, "Fade-out time after the key is released", 4);
    };
    envelope (P::ampEnv, "amp_", "Volume", "Envelopes", 1, 600, 1, 150);
    t[P::ampEnv + 4] = make ("amp_vel", "Volume Velocity", "Envelopes", Unit::percent, 0, 1, 0.6f, "How much velocity controls the volume");
    envelope (P::env1, "e1_", "Envelope 1", "Envelopes", 0, 500, 0, 300);
    envelope (P::env2, "e2_", "Envelope 2", "Envelopes", 0, 500, 0, 300);

    for (int l = 0; l < 2; ++l)
    {
        const auto n = std::to_string (l + 1);
        const auto k = "l" + n + "_", g = "LFO " + n;
        auto* b = &t[size_t (l == 0 ? P::lfo1 : P::lfo2)];
        b[P::shape]  = choice (k + "shape", g + " Shape", g, { "Sine", "Triangle", "Saw down", "Saw up", "Square", "Sample & hold", "Drift" }, 0, "Sample & hold jumps at random. Drift moves smoothly at random");
        b[P::rate]   = make (k + "rate", g + " Rate", g, Unit::hz, 0.02f, 40, 5, "Speed, when Sync is set to Free", 0);
        b[P::sync]   = choice (k + "sync", g + " Sync", g, syncNames, 0, "Follows the project tempo");
        b[P::fade]   = make (k + "fade", g + " Fade-in", g, Unit::ms, 0, 5000, 0, "Time until it reaches full depth", 3);
        b[P::common] = onOff (k + "common", g + " Global", g, false, "On: all notes share one LFO, locked to the song when Sync is on. Off: restarts with every note");
        b[P::depth]  = make (k + "depth", g + " Depth", g, Unit::percent, 0, 1, 1, "How strong it is. Can be controlled by the mod wheel");
    }

    const std::vector<std::string> sources { "None", "Envelope 1", "Envelope 2", "Volume envelope", "LFO 1", "LFO 2", "Velocity", "Key", "Mod wheel", "Aftertouch", "Random" };
    const std::vector<std::string> targets { "None", "Pitch", "Pitch block 1", "Pitch block 2", "Pitch block 3", "Pitch block 4", "Level block 1", "Level block 2", "Level block 3", "Level block 4",
        "Sharpness", "Sharpness block 1", "Sharpness block 2", "Sharpness block 3", "Sharpness block 4", "FM amount", "Cutoff", "Resonance", "Volume", "Pan", "Detune",
        "LFO 1 rate", "LFO 2 rate", "LFO 1 depth", "LFO 2 depth" };
    for (int s = 0; s < numSlots; ++s)
    {
        const auto n = std::to_string (s + 1);
        const auto k = "w" + n + "_", g = "Wire " + n;
        t[size_t (P::slot (s, 0))] = choice (k + "from", g + " From", "Wires", sources, 0, "Modulation source");
        t[size_t (P::slot (s, 1))] = choice (k + "to", g + " To", "Wires", targets, 0, "Modulation target");
        t[size_t (P::slot (s, 2))] = make (k + "amount", g + " Amount", "Wires", Unit::bipolar, -1, 1, 0, "How much, and in which direction");
    }

    auto* x = &t[P::fx];
    x[P::drive]         = make ("x_drive", "Drive", "Effects", Unit::percent, 0, 1, 0, "Distorts the sound");
    x[P::driveType]     = choice ("x_drivetype", "Drive Type", "Effects", { "Soft", "Hard", "Fold" }, 0, "Soft like tape, hard like a pedal, or wavefolding");
    x[P::chorus]        = make ("x_chorus", "Chorus", "Effects", Unit::percent, 0, 1, 0, "Makes the sound wide and lush");
    x[P::chorusRate]    = make ("x_chorusrate", "Chorus Rate", "Effects", Unit::hz, 0.05f, 8, 0.6f, "Modulation speed", 0);
    x[P::delay]         = make ("x_delay", "Delay", "Effects", Unit::percent, 0, 1, 0, "Delay level");
    x[P::delaySync]     = choice ("x_delaysync", "Delay Sync", "Effects", syncNames, 9, "Time between the echoes. More than 8 seconds is halved, so that it stays in time");
    x[P::delayTime]     = make ("x_delaytime", "Delay Time", "Effects", Unit::ms, 10, 2000, 350, "Time between the echoes, when Sync is set to Free", 2);
    x[P::delayFeedback] = make ("x_delayfb", "Delay Feedback", "Effects", Unit::percent, 0, 0.95f, 0.4f, "How many times it repeats");
    x[P::delayTone]     = make ("x_delaytone", "Delay Tone", "Effects", Unit::percent, 0, 1, 0.6f, "Darker or brighter repeats");
    x[P::reverb]        = make ("x_reverb", "Reverb", "Effects", Unit::percent, 0, 1, 0, "Reverb level");
    x[P::reverbSize]    = make ("x_reverbsize", "Reverb Size", "Effects", Unit::percent, 0, 1, 0.5f, "From small room to cathedral");
    x[P::reverbTone]    = make ("x_reverbtone", "Reverb Tone", "Effects", Unit::percent, 0, 1, 0.5f, "Darker or brighter reverb");
    return t;
}
}

const std::array<ParamInfo, P::count>& params()
{
    static const auto table = build();
    return table;
}

int findParam (std::string_view id)
{
    static const auto index = []
    {
        std::unordered_map<std::string, int> m;
        for (int i = 0; i < P::count; ++i)
            m[params()[size_t (i)].id] = i;
        return m;
    }();
    const auto it = index.find (std::string (id));
    return it == index.end() ? -1 : it->second;
}

const Values& defaultValues()
{
    static const auto values = []
    {
        Values v {};
        for (size_t i = 0; i < v.size(); ++i)
            v[i] = params()[i].def;
        return v;
    }();
    return values;
}

float syncLength (int c) { return syncLengths[c < 0 || c >= int (std::size (syncLengths)) ? 0 : c]; }

float ParamInfo::clamp (float v) const
{
    if (! std::isfinite (v))
        return def;
    v = v < min ? min : (v > max ? max : v);
    return discrete() ? std::round (v) : v;
}

float ParamInfo::toPosition (float v) const
{
    v = clamp (v);
    if (exponential)
        return std::log (v / min) / std::log (max / min);
    const float x = (v - min) / (max - min);
    return curve == 1 ? x : std::pow (x, 1 / curve);
}

float ParamInfo::fromPosition (float x) const
{
    x = std::isfinite (x) ? (x < 0 ? 0 : (x > 1 ? 1 : x)) : toPosition (def);
    if (exponential)
        return clamp (min * std::pow (max / min, x));
    return clamp (min + (max - min) * (curve == 1 ? x : std::pow (x, curve)));
}

std::string ParamInfo::text (float v) const
{
    v = clamp (v);
    char s[48];
    const auto print = [&] (const char* format, double x) { std::snprintf (s, sizeof (s), format, x); return std::string (s); };
    const auto signedText = [&] (double x, const char* format) { return x == 0 ? std::string ("0") : print (format, x); };
    switch (unit)
    {
        case Unit::percent:   return print ("%.0f%%", v * 100);
        case Unit::bipolar:   return signedText (std::round (v * 100), "%+.0f") + "%";
        case Unit::battery:   return v < 0.005f ? "Empty" : (v > 0.995f ? "Full" : print ("%.0f%%", v * 100));
        case Unit::db:        return v <= min ? "Off" : signedText (std::round (v * 10) / 10, "%+.1f") + " dB";
        case Unit::dbPerOct:  return print ("%.1f dB/oct", v);
        case Unit::hz:        return v < 10 ? print ("%.2f Hz", v) : (v < 1000 ? print ("%.0f Hz", v) : print ("%.2f kHz", v / 1000));
        case Unit::ms:        return v < 10 ? print ("%.1f ms", v) : (v < 1000 ? print ("%.0f ms", v) : print ("%.2f s", v / 1000));
        case Unit::seconds:   return print ("%.2f s", v);
        case Unit::cents:     return signedText (std::round (v * 10) / 10, min < 0 ? "%+.1f" : "%.1f") + " cents";
        case Unit::semitones: return print ("%.0f semitones", v);
        case Unit::times:     return print (v < 10 ? "%.3g" : "%.4g", v);
        case Unit::whole:     return print ("%.0f", v);
        case Unit::choice:
        case Unit::onOff:     return choices[size_t (v)];
        case Unit::none:      break;
    }
    return print ("%.2f", v);
}

bool ParamInfo::parse (std::string_view s, float& out) const
{
    while (! s.empty() && s.front() == ' ') s.remove_prefix (1);
    while (! s.empty() && s.back() == ' ') s.remove_suffix (1);
    const auto same = [] (std::string_view a, std::string_view b)
    {
        if (a.size() != b.size()) return false;
        for (size_t i = 0; i < a.size(); ++i)
        {
            const auto low = [] (char c) { return c >= 'A' && c <= 'Z' ? char (c + 32) : c; };
            if (low (a[i]) != low (b[i])) return false;
        }
        return true;
    };
    for (size_t i = 0; i < choices.size(); ++i)
        if (same (s, choices[i])) { out = float (i); return true; }
    if (unit == Unit::battery && (same (s, "empty") || same (s, "full"))) { out = same (s, "empty") ? 0.0f : 1.0f; return true; }
    if (unit == Unit::db && same (s, "off")) { out = min; return true; }
    if (unit == Unit::choice || unit == Unit::onOff)
        return false;

    std::string number;
    size_t i = 0;
    if (i < s.size() && s[i] == '+') ++i;
    for (; i < s.size() && ((s[i] >= '0' && s[i] <= '9') || s[i] == '.' || s[i] == ',' || s[i] == '-'); ++i)
        number += s[i] == ',' ? '.' : s[i];
    float v = 0;
    const auto r = std::from_chars (number.data(), number.data() + number.size(), v);
    if (r.ec != std::errc() || r.ptr != number.data() + number.size())
        return false;
    while (i < s.size() && s[i] == ' ') ++i;
    const auto rest = s.substr (i);
    if (unit == Unit::percent || unit == Unit::bipolar || unit == Unit::battery) v /= 100;
    if (unit == Unit::hz && ! rest.empty() && (rest[0] == 'k' || rest[0] == 'K')) v *= 1000;
    if (unit == Unit::ms && ! rest.empty() && (rest[0] == 's' || rest[0] == 'S')) v *= 1000;
    out = clamp (v);
    return true;
}
}
