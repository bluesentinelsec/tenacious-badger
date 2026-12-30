# Foundry

Corridors and halls of worn steel over lava, lit by lamps that flicker and glow: walk through
them, or let the camera find its way. It is a project in C, made with badger, and a demo that
the studio plays. In this directory:

```sh
badger run       # build it and play it
badger test      # test its map
badger package   # make what people download, in out/dist
```

W, A, S and D walk, Shift runs, the mouse looks, T gives the camera its own way again, and
Escape gives the mouse back.

On Windows, `badger package` puts NVIDIA's libraries in the package where
`tools/fetch_streamline.py` has fetched them, for DLSS and Reflex. Read what
[NVIDIA's license asks](../../../docs/renderer.md#nvidia-dlss) before you publish one.

## Where its pictures come from

The surfaces are from **Poly Haven** (polyhaven.com), released under Creative Commons Zero
(CC0): http://creativecommons.org/publicdomain/zero/1.0/. They are its JPEG files at 1024
by 1024, as it published them: `_diff` is the color, `_nor_gl` the normals, and `_arm` the
occlusion, roughness and metal in red, green and blue.

- https://polyhaven.com/a/metal_plate_02
- https://polyhaven.com/a/rusty_metal_grid
- https://polyhaven.com/a/concrete_slab_wall_02
- https://polyhaven.com/a/metal_plate
- https://polyhaven.com/a/large_grey_tiles
- https://polyhaven.com/a/corrugated_iron_02
- https://polyhaven.com/a/dark_rock
- https://polyhaven.com/a/blue_metal_plate

`smoke.png`, `marks.png` and `marks_normal.png` are the courtyard demo's, made from
Kenney's **Particle Pack** (1.1, www.kenney.nl), also CC0; its README says how.

The lava and the water's ripples are drawn in code, and the map is the project's own.
