// SPDX-License-Identifier: AGPL-3.0-only
// Made by assets/source/layout.py. Change that file, not this one.
#pragma once

#include <array>

namespace surr::ui::layout
{
struct Box { float x0, y0, x1, y1; };
struct Knob { const char* param; float x, y; const char* label; bool large; };
struct Tile { const char* param; Box box; const char* label; };
struct Toggle { const char* param; float x, y; const char* label; };
struct Tape { float x, y, width, height, angle; const char* text; float size; };
struct Note { float x, y, width; const char* text; float size; };
struct Screen { const char* name; Box box; };

inline constexpr float width = 1080.0f, height = 700.0f;
inline constexpr std::array<float, 6> macroX { 135.0f, 297.0f, 459.0f, 621.0f, 783.0f, 945.0f };
inline constexpr float macroY = 356.0f;
inline constexpr float keyLeft = 75.0f, keyPitch = 62.0f, keyWidth = 59.0f, keyTop = 490.0f, keyBottom = 662.0f, blackWidth = 38.0f, blackHeight = 104.0f;
inline constexpr Box display { 276.0f, 42.0f, 786.0f, 204.0f }, topDisplay { 236.0f, 24.0f, 612.0f, 74.0f };
inline constexpr float volumeX = 866.0f, volumeY = 126.0f;
inline constexpr float lidX = 986.0f, lidY = 126.0f;
inline constexpr float lampX = 926.0f, lampY = 58.0f;
inline constexpr float innerLidX = 1000.0f, innerLidY = 50.0f;
inline constexpr std::array<Box, 5> buttons { {
    { 276.0f, 219.0f, 374.0f, 261.0f },
    { 379.0f, 219.0f, 477.0f, 261.0f },
    { 482.0f, 219.0f, 580.0f, 261.0f },
    { 585.0f, 219.0f, 683.0f, 261.0f },
    { 688.0f, 219.0f, 786.0f, 261.0f }
} };
inline constexpr std::array<Box, 3> tabs { {
    { 626.0f, 28.0f, 726.0f, 72.0f },
    { 732.0f, 28.0f, 832.0f, 72.0f },
    { 838.0f, 28.0f, 938.0f, 72.0f }
} };
inline constexpr std::array<Box, 4> blocks { {
    { 34.0f, 102.0f, 186.0f, 146.0f },
    { 198.0f, 102.0f, 350.0f, 146.0f },
    { 362.0f, 102.0f, 514.0f, 146.0f },
    { 526.0f, 102.0f, 678.0f, 146.0f }
} };
inline constexpr std::array<Box, 2> modes { {
    { 884.0f, 100.0f, 962.0f, 130.0f },
    { 966.0f, 100.0f, 1044.0f, 130.0f }
} };
inline constexpr float barX = 52.0f, barPitch = 28.6f, barTop = 174.0f, barBottom = 292.0f;
inline constexpr float matrixX = 780.0f, matrixY = 194.0f, matrixDx = 62.0f, matrixDy = 66.0f;
inline constexpr float slotY = 154.0f, slotDy = 44.0f, slotKnobX = 240.0f, sourceLeft = 34.0f, sourceRight = 206.0f, targetLeft = 276.0f, targetRight = 486.0f;

namespace klosser
{
inline constexpr std::array<Knob, 24> knobs { {
    { "k_tilt", 62.0f, 354.0f, "Helling", false },
    { "k_oddeven", 146.0f, 354.0f, "Odde / like", false },
    { "k_comb", 230.0f, 354.0f, "Kam", false },
    { "k_combsize", 314.0f, 354.0f, "Tetthet", false },
    { "k_formant", 398.0f, 354.0f, "Formant", false },
    { "k_formantat", 482.0f, 354.0f, "Sted", false },
    { "k_stretch", 566.0f, 354.0f, "Strekk", false },
    { "k_skew", 650.0f, 354.0f, "Skjev", false },
    { "k_ratio", 62.0f, 440.0f, "Forhold", false },
    { "k_fine", 146.0f, 440.0f, "Fin", false },
    { "k_sharp", 230.0f, 440.0f, "Skarphet", false },
    { "k_vel", 314.0f, 440.0f, "Anslag", false },
    { "k_pan", 398.0f, 440.0f, "Pan", false },
    { "k_a", 408.0f, 556.0f, "Attack", false },
    { "k_d", 488.0f, 556.0f, "Decay", false },
    { "k_s", 568.0f, 556.0f, "Sustain", false },
    { "k_r", 648.0f, 556.0f, "Release", false },
    { "unison", 744.0f, 556.0f, "Unison", false },
    { "detune", 828.0f, 556.0f, "Ustemt", false },
    { "spread", 912.0f, 556.0f, "Bredde", false },
    { "glide", 996.0f, 556.0f, "Glid", false },
    { "tune", 750.0f, 634.0f, "Stemming", false },
    { "bend", 825.0f, 634.0f, "Bend", false },
    { "lowcut", 900.0f, 634.0f, "Bunnkutt", false }
} };
inline constexpr std::array<Tile, 3> tiles { {
    { "k_type", { 446.0f, 428.0f, 542.0f, 452.0f }, "Type" },
    { "voices", { 858.0f, 494.0f, 954.0f, 518.0f }, "" },
    { "phase", { 942.0f, 624.0f, 1050.0f, 648.0f }, "Startfase" }
} };
inline constexpr std::array<Toggle, 1> toggles { {
    { "k_track", 620.0f, 438.0f, "Følg tangent" }
} };
inline constexpr std::array<Tape, 2> tapes { {
    { 766.0f, 113.0f, 116.0f, 28.0f, -1.2f, "MATRISE", 21.0f },
    { 772.0f, 506.0f, 116.0f, 28.0f, 1.0f, "STEMMER", 21.0f }
} };
inline constexpr std::array<Note, 3> notes { {
    { 78.0f, 145.0f, 420.0f, "Overtoner. Dra i dem, eller tegn på tvers med museknappen nede", 14.0f },
    { 408.0f, 632.0f, 270.0f, "Konvolutten styrer både hva du hører, og hvor hardt klossen vrir på de andre", 15.0f },
    { 730.0f, 446.0f, 320.0f, "Raden styrer kolonnen. UT er det du hører", 15.0f }
} };
inline constexpr std::array<Screen, 2> screens { {
    { "wave", { 512.0f, 164.0f, 676.0f, 312.0f } },
    { "env", { 34.0f, 512.0f, 356.0f, 668.0f } }
} };
}

namespace form
{
inline constexpr std::array<Knob, 24> knobs { {
    { "f_cutoff", 446.0f, 186.0f, "Cutoff", true },
    { "f_res", 548.0f, 186.0f, "Resonans", false },
    { "f_drive", 636.0f, 186.0f, "Driv", false },
    { "f_env", 446.0f, 306.0f, "Konvolutt 1", false },
    { "f_key", 548.0f, 306.0f, "Følg tangent", false },
    { "amp_a", 58.0f, 572.0f, "Attack", false },
    { "amp_d", 110.0f, 572.0f, "Decay", false },
    { "amp_s", 162.0f, 572.0f, "Sustain", false },
    { "amp_r", 214.0f, 572.0f, "Release", false },
    { "e1_a", 280.0f, 572.0f, "Attack", false },
    { "e1_d", 332.0f, 572.0f, "Decay", false },
    { "e1_s", 384.0f, 572.0f, "Sustain", false },
    { "e1_r", 436.0f, 572.0f, "Release", false },
    { "e2_a", 502.0f, 572.0f, "Attack", false },
    { "e2_d", 554.0f, 572.0f, "Decay", false },
    { "e2_s", 606.0f, 572.0f, "Sustain", false },
    { "e2_r", 658.0f, 572.0f, "Release", false },
    { "amp_vel", 58.0f, 651.0f, "", false },
    { "l1_rate", 744.0f, 284.0f, "Fart", false },
    { "l1_depth", 828.0f, 284.0f, "Dybde", false },
    { "l1_fade", 912.0f, 284.0f, "Inntoning", false },
    { "l2_rate", 744.0f, 580.0f, "Fart", false },
    { "l2_depth", 828.0f, 580.0f, "Dybde", false },
    { "l2_fade", 912.0f, 580.0f, "Inntoning", false }
} };
inline constexpr std::array<Tile, 5> tiles { {
    { "f_type", { 34.0f, 318.0f, 200.0f, 346.0f }, "" },
    { "l1_shape", { 894.0f, 130.0f, 1046.0f, 156.0f }, "Form" },
    { "l1_sync", { 894.0f, 190.0f, 1046.0f, 216.0f }, "Takt" },
    { "l2_shape", { 894.0f, 426.0f, 1046.0f, 452.0f }, "Form" },
    { "l2_sync", { 894.0f, 486.0f, 1046.0f, 512.0f }, "Takt" }
} };
inline constexpr std::array<Toggle, 2> toggles { {
    { "l1_common", 1000.0f, 284.0f, "Felles" },
    { "l2_common", 1000.0f, 580.0f, "Felles" }
} };
inline constexpr std::array<Tape, 6> tapes { {
    { 84.0f, 111.0f, 100.0f, 28.0f, -1.0f, "FILTER", 21.0f },
    { 92.0f, 410.0f, 116.0f, 27.0f, 1.0f, "VOLUM", 20.0f },
    { 330.0f, 410.0f, 136.0f, 27.0f, -0.8f, "KONVOLUTT 1", 20.0f },
    { 552.0f, 410.0f, 136.0f, 27.0f, 0.7f, "KONVOLUTT 2", 20.0f },
    { 768.0f, 111.0f, 92.0f, 28.0f, -1.2f, "LFO 1", 21.0f },
    { 768.0f, 407.0f, 92.0f, 28.0f, 1.1f, "LFO 2", 21.0f }
} };
inline constexpr std::array<Note, 4> notes { {
    { 90.0f, 642.0f, 150.0f, "Anslag: hvor mye det betyr hvor hardt du slår", 15.0f },
    { 258.0f, 636.0f, 200.0f, "Styrer filteret. Kan også kobles til mer", 15.0f },
    { 480.0f, 636.0f, 200.0f, "Gjør ingenting før du kobler den under LEDNINGER", 15.0f },
    { 214.0f, 326.0f, 170.0f, "Du kan dra i skjermen også", 15.0f }
} };
inline constexpr std::array<Screen, 6> screens { {
    { "filter", { 34.0f, 132.0f, 372.0f, 300.0f } },
    { "env0", { 36.0f, 432.0f, 230.0f, 530.0f } },
    { "env1", { 258.0f, 432.0f, 452.0f, 530.0f } },
    { "env2", { 480.0f, 432.0f, 674.0f, 530.0f } },
    { "lfo0", { 716.0f, 130.0f, 880.0f, 226.0f } },
    { "lfo1", { 716.0f, 426.0f, 880.0f, 522.0f } }
} };
}

namespace ledninger
{
inline constexpr std::array<Knob, 10> knobs { {
    { "x_drive", 599.0f, 196.0f, "Mengde", true },
    { "x_chorus", 781.0f, 190.0f, "Mengde", true },
    { "x_chorusrate", 781.0f, 294.0f, "Fart", false },
    { "x_reverb", 969.0f, 190.0f, "Mengde", true },
    { "x_reverbsize", 924.0f, 294.0f, "Størrelse", false },
    { "x_reverbtone", 1014.0f, 294.0f, "Tone", false },
    { "x_delay", 660.0f, 446.0f, "Mengde", true },
    { "x_delaytime", 850.0f, 446.0f, "Tid", false },
    { "x_delayfb", 930.0f, 446.0f, "Gjentak", false },
    { "x_delaytone", 1010.0f, 446.0f, "Tone", false }
} };
inline constexpr std::array<Tile, 2> tiles { {
    { "x_drivetype", { 554.0f, 282.0f, 644.0f, 308.0f }, "Type" },
    { "x_delaysync", { 718.0f, 432.0f, 808.0f, 458.0f }, "Takt" }
} };
inline constexpr std::array<Toggle, 0> toggles { {} };
inline constexpr std::array<Tape, 5> tapes { {
    { 96.0f, 111.0f, 132.0f, 28.0f, -1.0f, "LEDNINGER", 21.0f },
    { 570.0f, 113.0f, 86.0f, 28.0f, 1.4f, "DRIV", 21.0f },
    { 764.0f, 113.0f, 110.0f, 28.0f, -1.4f, "CHORUS", 21.0f },
    { 940.0f, 113.0f, 96.0f, 28.0f, 1.0f, "KLANG", 21.0f },
    { 566.0f, 386.0f, 82.0f, 28.0f, -1.2f, "EKKO", 21.0f }
} };
inline constexpr std::array<Note, 1> notes { {
    { 240.0f, 100.0f, 246.0f, "Fra, hvor mye, og til", 16.0f }
} };
inline constexpr std::array<Screen, 1> screens { {
    { "scope", { 514.0f, 538.0f, 1060.0f, 682.0f } }
} };
}
}
