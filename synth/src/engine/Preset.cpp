// SPDX-License-Identifier: AGPL-3.0-only
#include "Preset.h"

#include <algorithm>
#include <charconv>
#include <cmath>

namespace surr
{
namespace
{
constexpr std::string_view header = "surr-preset ";

/** Takes one line off the front. */
std::string_view nextLine (std::string_view& text)
{
    const auto end = text.find ('\n');
    auto line = text.substr (0, end);
    text.remove_prefix (end == std::string_view::npos ? text.size() : end + 1);
    while (! line.empty() && (line.back() == '\r' || line.back() == ' ')) line.remove_suffix (1);
    while (! line.empty() && line.front() == ' ') line.remove_prefix (1);
    return line;
}

/** Text that is safe to show: valid UTF-8 without control characters, and not too long. */
std::string cleanText (std::string_view s, size_t longest)
{
    std::string out;
    for (size_t i = 0; i < s.size();)
    {
        const auto c = static_cast<unsigned char> (s[i]);
        size_t length = c < 0x80 ? 1 : (c >= 0xC2 && c < 0xE0 ? 2 : (c >= 0xE0 && c < 0xF0 ? 3 : (c >= 0xF0 && c < 0xF5 ? 4 : 0)));
        if (length == 0 || i + length > s.size() || c < 0x20 || c == 0x7F) { ++i; continue; }
        bool good = true;
        for (size_t k = 1; k < length; ++k)
            good = good && (static_cast<unsigned char> (s[i + k]) & 0xC0) == 0x80;
        if (length > 1 && good)
        {
            const auto d = static_cast<unsigned char> (s[i + 1]);
            good = ! (c == 0xE0 && d < 0xA0) && ! (c == 0xED && d >= 0xA0) && ! (c == 0xF0 && d < 0x90) && ! (c == 0xF4 && d >= 0x90)
                   && ! (c == 0xC2 && d < 0xA0);
        }
        if (! good) { ++i; continue; }
        if (out.size() + length > longest) break;
        out.append (s.substr (i, length));
        i += length;
    }
    return out;
}

bool readNumber (std::string_view s, float& out)
{
    const auto r = std::from_chars (s.data(), s.data() + s.size(), out);
    return r.ec == std::errc() && r.ptr == s.data() + s.size() && std::isfinite (out);
}

/** The categories had Norwegian names until 2027, and people have sounds of their own in them. */
std::string toEnglish (std::string category)
{
    static constexpr std::pair<const char*, const char*> names[] { { "Tangenter", "Keys" }, { "Klokker", "Bells" }, { "Trommer", "Drums" }, { "Effekter", "FX" } };
    for (const auto& [old, now] : names)
        if (category == old)
            return now;
    return category;
}

void readLine (std::string_view line, Preset& p)
{
    const auto space = line.find (' ');
    if (line.empty() || line.front() == '#' || space == std::string_view::npos)
        return;
    const auto key = line.substr (0, space);
    auto rest = line.substr (space + 1);
    while (! rest.empty() && rest.front() == ' ') rest.remove_prefix (1);
    if (key == "id")            p.id = cleanText (rest, 64);
    else if (key == "name")     p.name = cleanText (rest, 64);
    else if (key == "category") p.category = toEnglish (cleanText (rest, 32));
    else if (key == "about")    p.about = cleanText (rest, 200);
    else if (const int i = findParam (key); i >= 0)
    {
        float v = 0;
        if (readNumber (rest, v))
            p.values[size_t (i)] = params()[size_t (i)].clamp (v);
    }
}
}

std::string toText (const Preset& p)
{
    std::string s = std::string (header) + std::to_string (formatVersion) + "\n";
    const auto line = [&] (const char* key, const std::string& text)
    {
        if (! text.empty())
            s += std::string (key) + " " + cleanText (text, 200) + "\n";
    };
    line ("id", p.id); line ("name", p.name); line ("category", p.category); line ("about", p.about);
    for (size_t i = 0; i < p.values.size(); ++i)
        if (p.values[i] != params()[i].def)
        {
            char number[32];
            const auto r = std::to_chars (number, number + sizeof (number), p.values[i]);
            s += params()[i].id + " " + std::string (number, r.ptr) + "\n";
        }
    return s;
}

bool fromText (std::string_view text, Preset& out)
{
    if (text.size() > maxPresetSize || text.substr (0, header.size()) != header)
        return false;
    int version = 0;
    // The line loses its spaces at the end, so it can be shorter than the header.
    auto first = nextLine (text);
    first.remove_prefix (std::min (first.size(), header.size()));
    const auto r = std::from_chars (first.data(), first.data() + first.size(), version);
    if (r.ec != std::errc() || r.ptr != first.data() + first.size() || version < 1 || version > formatVersion)
        return false;
    Preset p;
    while (! text.empty())
        readLine (nextLine (text), p);
    out = std::move (p);
    return true;
}

std::vector<Preset> readBank (std::string_view text)
{
    std::vector<Preset> bank;
    while (! text.empty())
    {
        const auto line = nextLine (text);
        if (line.substr (0, 3) == "id ")
            bank.emplace_back();
        if (! bank.empty())
            readLine (line, bank.back());
    }
    return bank;
}
}
