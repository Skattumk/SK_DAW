// SPDX-License-Identifier: AGPL-3.0-only
// Renders presets to raw 32-bit stereo files, so that analyse.py can look at them.
// Lab <bank> <output folder> <seconds> <hold> <note,note,...[@velocity]> [preset id] [param=value ...]
#include "../src/engine/Preset.h"
#include "../src/engine/Synth.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <memory>
#include <sstream>

int main (int argc, char** argv)
{
    if (argc < 6)
        return 1;
    std::ifstream in (argv[1], std::ios::binary);
    std::stringstream text;
    text << in.rdbuf();
    const auto bank = surr::readBank (text.str());
    const double rate = 48000, seconds = atof (argv[3]), hold = atof (argv[4]);
    std::vector<int> notes;
    float velocity = 1;
    for (char* t = strtok (argv[5], ","); t != nullptr; t = strtok (nullptr, ","))
    {
        if (const char* at = strchr (t, '@'))
            velocity = float (atof (at + 1));
        notes.push_back (atoi (t));
    }
    auto synth = std::make_unique<surr::Synth>();
    for (const auto& p : bank)
    {
        if (argc > 6 && strcmp (argv[6], "all") != 0 && p.id != argv[6])
            continue;
        for (int i = 0; i < surr::P::count; ++i)
            synth->set (i, p.values[size_t (i)]);
        for (int a = 7; a < argc; ++a)
            if (char* eq = strchr (argv[a], '='))
                if (const int i = surr::findParam (std::string (argv[a], size_t (eq - argv[a]))); i >= 0)
                    synth->set (i, float (atof (eq + 1)));
        synth->prepare (rate);
        const int total = int (seconds * rate), off = int (hold * rate), block = 256;
        std::vector<float> l (size_t (total) + block), r (l), both;
        const auto start = std::chrono::steady_clock::now();
        for (int at = 0; at < total; at += block)
        {
            synth->beginBlock();
            if (at == 0)
                for (int n : notes) synth->noteOn (1, n, velocity);
            if (at <= off && off < at + block)
                for (int n : notes) synth->noteOff (1, n);
            synth->render (l.data() + at, r.data() + at, std::min (block, total - at));
        }
        const std::chrono::duration<double> took = std::chrono::steady_clock::now() - start;
        for (int i = 0; i < total; ++i) { both.push_back (l[size_t (i)]); both.push_back (r[size_t (i)]); }
        std::string name = std::string (argv[2]) + "/" + (p.id.empty() ? "x" : p.id) + "_" + std::to_string (notes[0]) + ".f32";
        std::ofstream (name, std::ios::binary).write (reinterpret_cast<const char*> (both.data()), std::streamsize (both.size() * sizeof (float)));
        printf ("%s cpu %.2f%%\n", p.id.c_str(), 100 * took.count() / seconds);
    }
}
