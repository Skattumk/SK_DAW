# Assets of SURR

## What ships

| Files | What | Made by | Licence |
|---|---|---|---|
| `img/*` | Every picture in the window | Rendered by the scripts in `source/` | AGPL-3.0-only, like the code |
| `fonts/CaveatBrush-Regular.ttf` | Handwriting | Copyright 2015 Google Inc. From github.com/google/fonts, folder `ofl/caveatbrush`, fetched 29 December 2026 | SIL Open Font License 1.1, see `fonts/CaveatBrush-OFL.txt` |
| `../presets/factory.txt` | The factory presets | Made for SURR | AGPL-3.0-only |
| `../src/ui/DotFont.h` | The dot matrix letters | Drawn for SURR | AGPL-3.0-only |

## What the pictures are made from

The files below are not in this repository. They are only needed to render the pictures again.

All of them come from the npm package **aframe-enviropacks 0.10.0** (`npm pack aframe-enviropacks@0.10.0`), folder `package/asset/`. The code in that package has the MIT licence and is not used. About the textures its `Readme.md` says, word for word:

> - HDRIs from [HDRI Haven](https://hdrihaven.com/) licensed CC0
> - Textures from [Texture Haven](https://texturehaven.com/) and [CC0 Textures](https://cc0textures.com/) licensed CC0. Compressed with [Squoosh](https://squoosh.app/editor)

| File | Used for | First source, by its name | SHA-256 starts with |
|---|---|---|---|
| `Metal035_2K-JPG/Metal035_2K_Roughness.jpg` | Uneven gloss on all plastic | CC0 Textures, Metal035 | `e5b8ecc365f20b1a` |
| `Metal009_2K-JPG/Metal009_2K_Roughness.jpg` | Brushed metal: plates, screws, the radio knob | CC0 Textures, Metal009 | `b769bd775f80e589` |
| `Wood027_2K-JPG/Wood027_2K_Color.jpg` | The table, the wooden knob, the wooden key | CC0 Textures, Wood027 | `96e8d1a110ad638a` |
| `Wood027_2K-JPG/Wood027_2K_Roughness.jpg` | The same | CC0 Textures, Wood027 | `ec672287d6aac371` |
| `hdris/colorful_studio_1k.hdr` | Light and reflections | HDRI Haven, Colorful Studio | `6dbd1b2d43937877` |

Everything else (scratches, fingerprints, dust, masking tape, washi patterns, gaffer weave, cardboard, circuit board, paper) is made by `source/textures.py`.

Nothing comes from a mirror of Poly Haven or ambientCG, and nothing from another synth, plugin or toy.
