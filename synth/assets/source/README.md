# Making the pictures again

You need Blender as a Python module (`pip install bpy==5.3.1`), numpy, OpenCV and Pillow. No graphics card is used.

```
npm pack aframe-enviropacks@0.10.0 && tar xzf aframe-enviropacks-0.10.0.tgz -C /tmp/pack   # the few textures we use, see ../README.md
export SURR_EXT=/tmp/pack/package/asset SURR_GEN=/tmp/gen
python3 textures.py $SURR_GEN
python3 bake.py /tmp/bake list                    # the names of all the jobs
for j in $(python3 bake.py /tmp/bake list); do python3 bake.py /tmp/bake $j 48; done
python3 bake.py /tmp/bake pack ../img
```

Two processor cores need a few hours for all of it. While you try something, render one job with few samples.

| File | What |
|---|---|
| `layout.py` | Where everything is. Run it to make `src/ui/Layout.h` as well |
| `kit.py` | Shapes, materials, light and camera |
| `front.py`, `inside.py` | The front, the trays and the small parts |
| `textures.py` | Our own texture maps |
| `bake.py` | Renders, and packs into `assets/img` |

To use another texture, change the material in `kit.py` (`plastic`, `metal`, `wood`), and write where it came from in `../README.md`.
