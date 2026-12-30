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
const std::vector<std::string> syncNames { "Fri", "4 takter", "2 takter", "1 takt", "1/2", "1/2T", "1/4.", "1/4", "1/4T", "1/8.", "1/8", "1/8T", "1/16.", "1/16", "1/16T", "1/32" };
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
    p.choices = { "Av", "På" };
    return p;
}

std::array<ParamInfo, P::count> build()
{
    std::array<ParamInfo, P::count> t;

    t[P::volume]  = make ("volume", "Volum", "Hoved", Unit::db, -60, 6, 0, "Hvor høyt det hele er", 0.35f);
    t[P::tune]    = make ("tune", "Stemming", "Hoved", Unit::cents, -100, 100, 0, "Finstemmer hele synthen");
    t[P::voices]  = choice ("voices", "Stemmer", "Hoved", { "Poly", "Mono", "Legato" }, poly, "Poly spiller akkorder. Mono spiller én tone. Legato glir uten nytt anslag");
    t[P::glide]   = make ("glide", "Glid", "Hoved", Unit::ms, 0, 2000, 0, "Tiden det tar å gli fra forrige tone", 3);
    t[P::unison]  = make ("unison", "Unison", "Hoved", Unit::whole, 1, 8, 1, "Hvor mange kopier av lyden som spiller samtidig");
    t[P::detune]  = make ("detune", "Ustemt", "Hoved", Unit::cents, 0, 100, 15, "Hvor surt kopiene er stemt mot hverandre", 2);
    t[P::spread]  = make ("spread", "Bredde", "Hoved", Unit::percent, 0, 1, 0.7f, "Sprer kopiene ut mot venstre og høyre");
    t[P::phase]   = choice ("phase", "Startfase", "Hoved", { "Lik", "Tilfeldig" }, 0, "Lik gir samme anslag hver gang. Tilfeldig er mykere");
    t[P::bend]    = make ("bend", "Bend-område", "Hoved", Unit::whole, 0, 24, 2, "Hvor mange halvtoner pitch bend går");
    t[P::lowCut]  = make ("lowcut", "Bunnkutt", "Hoved", Unit::hz, 10, 1000, 10, "Fjerner bass under denne frekvensen", 0);

    t[P::bright]  = make ("m_bright", "Skarp", "Makro", Unit::bipolar, -1, 1, 0, "Mørkere til venstre, skarpere til høyre");
    t[P::weird]   = make ("m_weird", "Rar", "Makro", Unit::percent, 0, 1, 0, "Skru til høyre, så blir lyden rarere. Den vet ikke når den skal stoppe");
    t[P::fat]     = make ("m_fat", "Feit", "Makro", Unit::bipolar, -1, 1, 0, "Tynnere til venstre, feitere til høyre");
    t[P::tail]    = make ("m_tail", "Hale", "Makro", Unit::bipolar, -1, 1, 0, "Kortere lyd til venstre, lengre til høyre");
    t[P::room]    = make ("m_room", "Rom", "Makro", Unit::bipolar, -1, 1, 0, "Tørt til venstre, stort rom til høyre");
    t[P::battery] = make ("m_battery", "Batteri", "Makro", Unit::battery, 0, 1, 1, "Skru ned, så går batteriet tomt. Det høres");

    for (int o = 0; o < numOps; ++o)
    {
        const auto n = std::to_string (o + 1);
        const auto k = "k" + n + "_";
        const auto g = "Kloss " + n;
        const auto name = [&] (const char* s) { return g + " " + s; };
        auto* b = &t[size_t (P::op (o, 0))];
        b[P::type]      = choice (k + "type", name ("Type"), g, { "Toner", "Støy" }, 0, "Toner er bygd av overtoner. Støy er støy");
        b[P::ratio]     = make (k + "ratio", name ("Forhold"), g, Unit::times, 0.125f, 32, 1, "Tonehøyden, ganget med tonen du spiller. Hele tall låter rent", 0);
        b[P::fine]      = make (k + "fine", name ("Fin"), g, Unit::cents, -100, 100, 0, "Finstemmer denne klossen");
        b[P::track]     = onOff (k + "track", name ("Følg tangent"), g, true, "Av: samme tonehøyde på alle tangenter");
        b[P::out]       = make (k + "out", name ("Ut"), g, Unit::percent, 0, 1, o == 0 ? 0.8f : 0.0f, "Hvor mye av denne klossen du hører direkte");
        b[P::pan]       = make (k + "pan", name ("Panorering"), g, Unit::bipolar, -1, 1, 0, "Venstre eller høyre");
        b[P::tilt]      = make (k + "tilt", name ("Helling"), g, Unit::dbPerOct, -24, 0, -6, "Hvor fort overtonene blir svakere oppover. -6 er en sagtann");
        b[P::oddEven]   = make (k + "oddeven", name ("Odde/like"), g, Unit::bipolar, -1, 1, 0, "Venstre: bare odde overtoner, hult som en klarinett. Høyre: bare like");
        b[P::comb]      = make (k + "comb", name ("Kam"), g, Unit::percent, 0, 1, 0, "Klipper bort overtoner med jevne mellomrom");
        b[P::combSize]  = make (k + "combsize", name ("Kamtetthet"), g, Unit::times, 2, 24, 3, "Hvor mange overtoner det er mellom hvert klipp", 2);
        b[P::formant]   = make (k + "formant", name ("Formant"), g, Unit::percent, 0, 1, 0, "Løfter en gruppe overtoner, som en munn");
        b[P::formantAt] = make (k + "formantat", name ("Formantsted"), g, Unit::times, 1, 64, 6, "Hvilken overtone formanten ligger på", 0);
        b[P::sharp]     = make (k + "sharp", name ("Skarphet"), g, Unit::percent, 0, 1, 1, "Fjerner overtoner ovenfra. Kan styres av konvolutter");
        b[P::stretch]   = make (k + "stretch", name ("Strekk"), g, Unit::percent, 0, 1, 0, "Drar overtonene fra hverandre, som i en klokke");
        b[P::skew]      = make (k + "skew", name ("Skjev"), g, Unit::percent, 0, 1, 0, "Stemmer hver overtone litt feil, så lyden lever");
        b[P::attack]    = make (k + "a", name ("Attack"), g, Unit::ms, 0, 10000, 0, "Tiden før klossen er på fullt", 4);
        b[P::decay]     = make (k + "d", name ("Decay"), g, Unit::ms, 1, 20000, 600, "Tiden før klossen har falt til Sustain", 4);
        b[P::sustain]   = make (k + "s", name ("Sustain"), g, Unit::percent, 0, 1, 1, "Nivået mens tangenten holdes");
        b[P::release]   = make (k + "r", name ("Release"), g, Unit::ms, 1, 20000, 600, "Tiden klossen dør ut etter at tangenten slippes", 4);
        b[P::velocity]  = make (k + "vel", name ("Anslag"), g, Unit::percent, 0, 1, 0, "Hvor mye anslaget styrer nivået");
        for (int i = 0; i < numBars; ++i)
            b[P::bars + i] = make (k + "p" + std::to_string (i + 1), name (i + 1 < numBars ? "Overtone" : "Overtoner fra") + " " + std::to_string (i + 1), g,
                                   Unit::percent, 0, 1, 1, i == 0 ? "Grunntonen" : (i + 1 < numBars ? "Nivået på overtone " + std::to_string (i + 1) : "Nivået på overtone 16 og alle over"));
    }

    for (int a = 0; a < numOps; ++a)
        for (int b = 0; b < numOps; ++b)
        {
            const auto s = std::to_string (a + 1), d = std::to_string (b + 1);
            t[size_t (P::fm + a * numOps + b)] = make ("fm_" + s + d, "FM " + s + " > " + d, "Matrise", Unit::percent, 0, 1, 0,
                a == b ? "Kloss " + s + " vrir på seg selv. Fra rund til skarp til støy" : "Kloss " + s + " vrir på tonehøyden til kloss " + d + ", så fort at det blir ny klang");
            t[size_t (P::ring + a * numOps + b)] = make ("ring_" + s + d, "Ring " + s + " > " + d, "Matrise", Unit::percent, 0, 1, 0,
                a == b ? "Ganger kloss " + s + " med seg selv" : "Ganger kloss " + d + " med kloss " + s + ". Gir metall og roboter");
        }

    auto* f = &t[P::filter];
    f[P::filterType]  = choice ("f_type", "Filter", "Filter", { "Av", "Lavpass 24", "Lavpass 12", "Båndpass", "Høypass", "Notch", "Vokal" }, 0, "Hva filteret slipper gjennom. Vokal gjør Cutoff om til O, Å, A, E, I");
    f[P::cutoff]      = make ("f_cutoff", "Cutoff", "Filter", Unit::hz, 20, 20000, 20000, "Hvor filteret begynner å virke", 0);
    f[P::resonance]   = make ("f_res", "Resonans", "Filter", Unit::percent, 0, 1, 0.1f, "Løfter lyden rundt Cutoff");
    f[P::filterDrive] = make ("f_drive", "Filterdriv", "Filter", Unit::percent, 0, 1, 0, "Presser lyden inn i filteret");
    f[P::filterEnv]   = make ("f_env", "Filter fra konvolutt 1", "Filter", Unit::bipolar, -1, 1, 0, "Hvor mye konvolutt 1 flytter Cutoff");
    f[P::filterKey]   = make ("f_key", "Filter følger tangent", "Filter", Unit::percent, 0, 1, 0, "Lysere toner får åpnere filter");

    const auto envelope = [&] (int at, std::string id, std::string name, std::string group, float a, float d, float s, float r)
    {
        t[size_t (at)]     = make (id + "a", name + " Attack", group, Unit::ms, 0, 10000, a, "Tiden opp til toppen", 4);
        t[size_t (at + 1)] = make (id + "d", name + " Decay", group, Unit::ms, 1, 20000, d, "Tiden ned til Sustain", 4);
        t[size_t (at + 2)] = make (id + "s", name + " Sustain", group, Unit::percent, 0, 1, s, "Nivået mens tangenten holdes");
        t[size_t (at + 3)] = make (id + "r", name + " Release", group, Unit::ms, 1, 20000, r, "Tiden det tar å dø ut etter at tangenten slippes", 4);
    };
    envelope (P::ampEnv, "amp_", "Volum", "Konvolutter", 1, 600, 1, 150);
    t[P::ampEnv + 4] = make ("amp_vel", "Volum Anslag", "Konvolutter", Unit::percent, 0, 1, 0.6f, "Hvor mye anslaget styrer volumet");
    envelope (P::env1, "e1_", "Konvolutt 1", "Konvolutter", 0, 500, 0, 300);
    envelope (P::env2, "e2_", "Konvolutt 2", "Konvolutter", 0, 500, 0, 300);

    for (int l = 0; l < 2; ++l)
    {
        const auto n = std::to_string (l + 1);
        const auto k = "l" + n + "_", g = "LFO " + n;
        auto* b = &t[size_t (l == 0 ? P::lfo1 : P::lfo2)];
        b[P::shape]  = choice (k + "shape", g + " Form", g, { "Sinus", "Trekant", "Sag ned", "Sag opp", "Firkant", "Trapp", "Vandring" }, 0, "Trapp hopper tilfeldig. Vandring glir tilfeldig");
        b[P::rate]   = make (k + "rate", g + " Fart", g, Unit::hz, 0.02f, 40, 5, "Hvor fort den svinger, når Takt står på Fri", 0);
        b[P::sync]   = choice (k + "sync", g + " Takt", g, syncNames, 0, "Følger tempoet i prosjektet");
        b[P::fade]   = make (k + "fade", g + " Inntoning", g, Unit::ms, 0, 5000, 0, "Tiden før den virker fullt ut", 3);
        b[P::common] = onOff (k + "common", g + " Felles", g, false, "På: alle toner svinger likt, og følger sangen når Takt er valgt. Av: hver tone starter forfra");
        b[P::depth]  = make (k + "depth", g + " Dybde", g, Unit::percent, 0, 1, 1, "Hvor kraftig den er. Modhjulet kan styre den");
    }

    const std::vector<std::string> sources { "Ingen", "Konvolutt 1", "Konvolutt 2", "Volumkonvolutt", "LFO 1", "LFO 2", "Anslag", "Tangent", "Modhjul", "Trykk", "Tilfeldig" };
    const std::vector<std::string> targets { "Ingen", "Tonehøyde", "Tone kloss 1", "Tone kloss 2", "Tone kloss 3", "Tone kloss 4", "Nivå kloss 1", "Nivå kloss 2", "Nivå kloss 3", "Nivå kloss 4",
        "Skarphet", "Skarphet kloss 1", "Skarphet kloss 2", "Skarphet kloss 3", "Skarphet kloss 4", "FM-mengde", "Cutoff", "Resonans", "Volum", "Panorering", "Ustemt",
        "LFO 1 fart", "LFO 2 fart", "LFO 1 dybde", "LFO 2 dybde" };
    for (int s = 0; s < numSlots; ++s)
    {
        const auto n = std::to_string (s + 1);
        const auto k = "w" + n + "_", g = "Ledning " + n;
        t[size_t (P::slot (s, 0))] = choice (k + "from", g + " Fra", "Ledninger", sources, 0, "Hva som styrer");
        t[size_t (P::slot (s, 1))] = choice (k + "to", g + " Til", "Ledninger", targets, 0, "Hva som blir styrt");
        t[size_t (P::slot (s, 2))] = make (k + "amount", g + " Mengde", "Ledninger", Unit::bipolar, -1, 1, 0, "Hvor mye, og hvilken vei");
    }

    auto* x = &t[P::fx];
    x[P::drive]         = make ("x_drive", "Driv", "Effekter", Unit::percent, 0, 1, 0, "Forvrenger lyden");
    x[P::driveType]     = choice ("x_drivetype", "Driv Type", "Effekter", { "Myk", "Hard", "Brett" }, 0, "Myk som bånd, hard som en pedal, eller brettet");
    x[P::chorus]        = make ("x_chorus", "Chorus", "Effekter", Unit::percent, 0, 1, 0, "Gjør lyden bred og svømmende");
    x[P::chorusRate]    = make ("x_chorusrate", "Chorus Fart", "Effekter", Unit::hz, 0.05f, 8, 0.6f, "Hvor fort chorusen svinger", 0);
    x[P::delay]         = make ("x_delay", "Ekko", "Effekter", Unit::percent, 0, 1, 0, "Hvor høyt ekkoet er");
    x[P::delaySync]     = choice ("x_delaysync", "Ekko Takt", "Effekter", syncNames, 9, "Avstanden mellom ekkoene. Mer enn 8 sekunder halveres, så det fortsatt går i takt");
    x[P::delayTime]     = make ("x_delaytime", "Ekko Tid", "Effekter", Unit::ms, 10, 2000, 350, "Avstanden mellom ekkoene, når Takt står på Fri", 2);
    x[P::delayFeedback] = make ("x_delayfb", "Ekko Gjentak", "Effekter", Unit::percent, 0, 0.95f, 0.4f, "Hvor mange ganger det svarer");
    x[P::delayTone]     = make ("x_delaytone", "Ekko Tone", "Effekter", Unit::percent, 0, 1, 0.6f, "Mørkere eller lysere gjentak");
    x[P::reverb]        = make ("x_reverb", "Klang", "Effekter", Unit::percent, 0, 1, 0, "Hvor mye rom det er rundt lyden");
    x[P::reverbSize]    = make ("x_reverbsize", "Klang Størrelse", "Effekter", Unit::percent, 0, 1, 0.5f, "Fra bøttekott til fjellhall");
    x[P::reverbTone]    = make ("x_reverbtone", "Klang Tone", "Effekter", Unit::percent, 0, 1, 0.5f, "Mørkere eller lysere rom");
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
        case Unit::percent:   return print ("%.0f %%", v * 100);
        case Unit::bipolar:   return signedText (std::round (v * 100), "%+.0f") + " %";
        case Unit::battery:   return v < 0.005f ? "Flatt" : (v > 0.995f ? "Fullt" : print ("%.0f %%", v * 100));
        case Unit::db:        return v <= min ? "Av" : signedText (std::round (v * 10) / 10, "%+.1f") + " dB";
        case Unit::dbPerOct:  return print ("%.1f dB/okt", v);
        case Unit::hz:        return v < 10 ? print ("%.2f Hz", v) : (v < 1000 ? print ("%.0f Hz", v) : print ("%.2f kHz", v / 1000));
        case Unit::ms:        return v < 10 ? print ("%.1f ms", v) : (v < 1000 ? print ("%.0f ms", v) : print ("%.2f s", v / 1000));
        case Unit::seconds:   return print ("%.2f s", v);
        case Unit::cents:     return signedText (std::round (v * 10) / 10, min < 0 ? "%+.1f" : "%.1f") + " cent";
        case Unit::semitones: return print ("%.0f halvtoner", v);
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
    if (unit == Unit::battery && (same (s, "flatt") || same (s, "fullt"))) { out = same (s, "flatt") ? 0.0f : 1.0f; return true; }
    if (unit == Unit::db && same (s, "av")) { out = min; return true; }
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
