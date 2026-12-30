# SPDX-License-Identifier: AGPL-3.0-only
"""Where everything is, in window pixels at 100 %. The pictures are rendered from this, and
`python3 layout.py > ../../src/ui/Layout.h` tells the program the same thing."""

W, H = 1080, 700
KNOB_X = [135, 297, 459, 621, 783, 945]; KNOB_Y = 356
KEYS = dict(x0=75.0, pitch=62.0, w=59.0, top=490, bottom=662, black_w=38, black_h=104)
DISPLAY = (276, 42, 786, 204)
BUTTONS = [(276 + i * 103, 219, 276 + i * 103 + 98, 261) for i in range(5)]
SPEAKER = (150, 136, 90)
VOLUME = (866, 126); LID = (986, 126); LED = (926, 58)

# Under the lid. Common to the three trays.
TOP_LCD = (236, 24, 612, 74)
TABS = [(626 + i * 106, 28, 626 + i * 106 + 100, 72) for i in range(3)]
LID2 = (1000, 50)

# A knob is (parameter, x, y, label, size). Parameters that start with "k_" belong to the chosen kloss.
# A tile is a small display that shows a choice: (parameter, x0, y0, x1, y1, label).
# A tape is (x, y, width, height, angle, text, letter size).
# A note is handwriting straight on the plate: (x, y, width, text, size).
PAGES = {
    'klosser': dict(
        plates=[('cream', 20, 90, 690, 684), ('alu', 702, 90, 1060, 470), ('card', 702, 482, 1060, 684)],
        blocks=[(34 + i * 164, 102, 34 + i * 164 + 152, 146) for i in range(4)],
        modes=[(884, 100, 962, 130), (966, 100, 1044, 130)],
        sliders=dict(x0=52, pitch=28.6, top=174, bottom=292),
        lcds=[('wave', 512, 164, 676, 312), ('env', 34, 512, 356, 668)],
        knobs=[('k_' + p, 62 + i * 84, 354, t, 'm') for i, (p, t) in enumerate((('tilt', 'Helling'), ('oddeven', 'Odde / like'), ('comb', 'Kam'), ('combsize', 'Tetthet'), ('formant', 'Formant'), ('formantat', 'Sted'), ('stretch', 'Strekk'), ('skew', 'Skjev')))]
            + [('k_' + p, 62 + i * 84, 440, t, 'm') for i, (p, t) in enumerate((('ratio', 'Forhold'), ('fine', 'Fin'), ('sharp', 'Skarphet'), ('vel', 'Anslag'), ('pan', 'Pan')))]
            + [('k_' + p, 408 + i * 80, 556, t, 'm') for i, (p, t) in enumerate((('a', 'Attack'), ('d', 'Decay'), ('s', 'Sustain'), ('r', 'Release')))]
            + [(p, 744 + i * 84, 556, t, 'm') for i, (p, t) in enumerate((('unison', 'Unison'), ('detune', 'Ustemt'), ('spread', 'Bredde'), ('glide', 'Glid')))]
            + [(p, 750 + i * 75, 634, t, 'm') for i, (p, t) in enumerate((('tune', 'Stemming'), ('bend', 'Bend'), ('lowcut', 'Bunnkutt')))],
        matrix=dict(x0=780, y0=194, dx=62, dy=66),
        tiles=[('k_type', 446, 428, 542, 452, 'Type'), ('voices', 858, 494, 954, 518, ''), ('phase', 942, 624, 1050, 648, 'Startfase')],
        toggles=[('k_track', 620, 438, 'Følg tangent')],
        tapes=[(766, 113, 116, 28, -1.2, 'MATRISE', 21), (772, 506, 116, 28, 1.0, 'STEMMER', 21)],
        notes=[(78, 145, 420, 'Overtoner. Dra i dem, eller tegn på tvers med museknappen nede', 14), (408, 632, 270, 'Konvolutten styrer både hva du hører, og hvor hardt klossen vrir på de andre', 15), (730, 446, 320, 'Raden styrer kolonnen. UT er det du hører', 15)]),
    'form': dict(
        plates=[('alu', 20, 90, 690, 376), ('cream', 20, 388, 690, 684), ('card', 702, 90, 1060, 684)],
        lcds=[('filter', 34, 132, 372, 300)] + [(f'env{i}', 36 + i * 222, 432, 36 + i * 222 + 194, 530) for i in range(3)] + [(f'lfo{i}', 716, 130 + i * 296, 880, 226 + i * 296) for i in range(2)],
        knobs=[('f_cutoff', 446, 186, 'Cutoff', 'l'), ('f_res', 548, 186, 'Resonans', 'm'), ('f_drive', 636, 186, 'Driv', 'm'), ('f_env', 446, 306, 'Konvolutt 1', 'm'), ('f_key', 548, 306, 'Følg tangent', 'm')]
            + [(f'{e}_{k}', 58 + c * 222 + i * 52, 572, t, 'm') for c, e in enumerate(('amp', 'e1', 'e2')) for i, (k, t) in enumerate((('a', 'Attack'), ('d', 'Decay'), ('s', 'Sustain'), ('r', 'Release')))]
            + [('amp_vel', 58, 651, '', 'm')]
            + [(f'l{l + 1}_{k}', 744 + i * 84, 284 + l * 296, t, 'm') for l in range(2) for i, (k, t) in enumerate((('rate', 'Fart'), ('depth', 'Dybde'), ('fade', 'Inntoning')))],
        tiles=[('f_type', 34, 318, 200, 346, '')] + [(f'l{l + 1}_{k}', 894, 130 + y + l * 296, 1046, 156 + y + l * 296, t) for l in range(2) for k, y, t in (('shape', 0, 'Form'), ('sync', 60, 'Takt'))],
        toggles=[(f'l{l + 1}_common', 1000, 284 + l * 296, 'Felles') for l in range(2)],
        tapes=[(84, 111, 100, 28, -1.0, 'FILTER', 21), (92, 410, 116, 27, 1.0, 'VOLUM', 20), (330, 410, 136, 27, -.8, 'KONVOLUTT 1', 20), (552, 410, 136, 27, .7, 'KONVOLUTT 2', 20), (768, 111, 92, 28, -1.2, 'LFO 1', 21), (768, 407, 92, 28, 1.1, 'LFO 2', 21)],
        notes=[(90, 642, 150, 'Anslag: hvor mye det betyr hvor hardt du slår', 15), (258, 636, 200, 'Styrer filteret. Kan også kobles til mer', 15), (480, 636, 200, 'Gjør ingenting før du kobler den under LEDNINGER', 15), (214, 326, 170, 'Du kan dra i skjermen også', 15)]),
    'ledninger': dict(
        plates=[('card', 20, 90, 500, 684), ('red', 514, 90, 684, 350), ('blue', 696, 90, 866, 350), ('green', 878, 90, 1060, 350), ('yellow', 514, 362, 1060, 524)],
        lcds=[('scope', 514, 538, 1060, 682)],
        slots=dict(y0=154, dy=44, n=12, src=(34, 206), knob=240, dst=(276, 486)),
        knobs=[('x_drive', 599, 196, 'Mengde', 'l'), ('x_chorus', 781, 190, 'Mengde', 'l'), ('x_chorusrate', 781, 294, 'Fart', 'm'), ('x_reverb', 969, 190, 'Mengde', 'l'), ('x_reverbsize', 924, 294, 'Størrelse', 'm'), ('x_reverbtone', 1014, 294, 'Tone', 'm'),
               ('x_delay', 660, 446, 'Mengde', 'l'), ('x_delaytime', 850, 446, 'Tid', 'm'), ('x_delayfb', 930, 446, 'Gjentak', 'm'), ('x_delaytone', 1010, 446, 'Tone', 'm')],
        tiles=[('x_drivetype', 554, 282, 644, 308, 'Type'), ('x_delaysync', 718, 432, 808, 458, 'Takt')],
        toggles=[],
        tapes=[(96, 111, 132, 28, -1.0, 'LEDNINGER', 21), (570, 113, 86, 28, 1.4, 'DRIV', 21), (764, 113, 110, 28, -1.4, 'CHORUS', 21), (940, 113, 96, 28, 1.0, 'KLANG', 21), (566, 386, 82, 28, -1.2, 'EKKO', 21)],
        notes=[(240, 100, 246, 'Fra, hvor mye, og til', 16)]),
}


def header():
    o = ['// SPDX-License-Identifier: AGPL-3.0-only', '// Made by assets/source/layout.py. Change that file, not this one.', '#pragma once', '', '#include <array>', '', 'namespace surr::ui::layout', '{',
         'struct Box { float x0, y0, x1, y1; };', 'struct Knob { const char* param; float x, y; const char* label; bool large; };', 'struct Tile { const char* param; Box box; const char* label; };',
         'struct Toggle { const char* param; float x, y; const char* label; };', 'struct Tape { float x, y, width, height, angle; const char* text; float size; };',
         'struct Note { float x, y, width; const char* text; float size; };', 'struct Screen { const char* name; Box box; };', '']
    f = lambda v: (f'{v:g}' if '.' in f'{v:g}' else f'{v:g}.0') + 'f'
    b = lambda q: '{ ' + ', '.join(f(v) for v in q) + ' }'
    s = lambda t: '"' + t + '"'
    def arr(name, typ, items): o.append(f'inline constexpr std::array<{typ}, {len(items)}> {name}' + ' { {' + (('\n    ' + ',\n    '.join(items) + '\n') if items else '') + '} };')
    o += [f'inline constexpr float width = {f(W)}, height = {f(H)};', f'inline constexpr std::array<float, 6> macroX {{ {", ".join(f(x) for x in KNOB_X)} }};', f'inline constexpr float macroY = {f(KNOB_Y)};',
          f'inline constexpr float keyLeft = {f(KEYS["x0"])}, keyPitch = {f(KEYS["pitch"])}, keyWidth = {f(KEYS["w"])}, keyTop = {f(KEYS["top"])}, keyBottom = {f(KEYS["bottom"])}, blackWidth = {f(KEYS["black_w"])}, blackHeight = {f(KEYS["black_h"])};',
          f'inline constexpr Box display {b(DISPLAY)}, topDisplay {b(TOP_LCD)};']
    for n, v in (('volume', VOLUME), ('lid', LID), ('lamp', LED), ('innerLid', LID2)): o.append(f'inline constexpr float {n}X = {f(v[0])}, {n}Y = {f(v[1])};')
    arr('buttons', 'Box', [b(q) for q in BUTTONS]); arr('tabs', 'Box', [b(q) for q in TABS])
    k = PAGES['klosser']; arr('blocks', 'Box', [b(q) for q in k['blocks']]); arr('modes', 'Box', [b(q) for q in k['modes']])
    q = k['sliders']; o.append(f'inline constexpr float barX = {f(q["x0"])}, barPitch = {f(q["pitch"])}, barTop = {f(q["top"])}, barBottom = {f(q["bottom"])};')
    q = k['matrix']; o.append(f'inline constexpr float matrixX = {f(q["x0"])}, matrixY = {f(q["y0"])}, matrixDx = {f(q["dx"])}, matrixDy = {f(q["dy"])};')
    q = PAGES['ledninger']['slots']; o.append(f'inline constexpr float slotY = {f(q["y0"])}, slotDy = {f(q["dy"])}, slotKnobX = {f(q["knob"])}, sourceLeft = {f(q["src"][0])}, sourceRight = {f(q["src"][1])}, targetLeft = {f(q["dst"][0])}, targetRight = {f(q["dst"][1])};')
    for n, p in PAGES.items():
        o += ['', f'namespace {n}', '{']
        arr('knobs', 'Knob', [f'{{ {s(a)}, {f(x)}, {f(y)}, {s(t)}, {"true" if z == "l" else "false"} }}' for a, x, y, t, z in p['knobs']])
        arr('tiles', 'Tile', [f'{{ {s(a)}, {b(q)}, {s(t)} }}' for a, *q, t in p['tiles']])
        arr('toggles', 'Toggle', [f'{{ {s(a)}, {f(x)}, {f(y)}, {s(t)} }}' for a, x, y, t in p['toggles']])
        arr('tapes', 'Tape', [f'{{ {", ".join(f(v) for v in q[:5])}, {s(q[5])}, {f(q[6])} }}' for q in p['tapes']])
        arr('notes', 'Note', [f'{{ {f(x)}, {f(y)}, {f(w)}, {s(t)}, {f(z)} }}' for x, y, w, t, z in p['notes']])
        arr('screens', 'Screen', [f'{{ {s(a)}, {b(q)} }}' for a, *q in p['lcds']])
        o.append('}')
    return '\n'.join(o + ['}'])


if __name__ == '__main__': print(header())
