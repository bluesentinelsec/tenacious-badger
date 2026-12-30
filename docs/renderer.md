# The renderer

`badger/renderer.h` draws frames to a window from a camera: meshes, plain or
with [materials](#materials), [skinned](#skinned-meshes) or not,
[lit](#lighting) by lights and under a [sky](#skies), and debug lines,
through [the render graph](render-graph.md) and [the RHI](rhi.md). It is
the layer games and tools draw through, in 3D and in [2D](#2d-the-canvas);
what it draws grows from here (the hybrid and path-traced lighting
modes).

```c
tb_renderer *renderer = NULL;
tb_rhi_error error = TB_RHI_ERROR_INIT;
if (tb_renderer_create(&(tb_renderer_options){.window = window, .vsync = true}, &renderer,
                       &error) != TB_RHI_OK)
{
    report(error.message);
}
tb_mesh *const sphere = tb_mesh_create_shape(renderer, TB_MESH_SPHERE, 0);

tb_camera camera = tb_camera_perspective(tb_radians(90.0f));
(void)tb_camera_look_at(&camera, (tb_vec3){0, 2, 5}, (tb_vec3){0, 0, 0});
if (tb_renderer_begin_frame(renderer, &camera, (tb_vec4){0.1f, 0.1f, 0.12f, 1}))
{
    tb_renderer_draw_mesh(renderer, sphere, tb_mat4_translation((tb_vec3){0, 1, 0}),
                          (tb_vec4){0.9f, 0.4f, 0.2f, 1});
    tb_debug_grid(renderer, (tb_vec3){0, 0, 0}, 20.0f, 20, (tb_vec4){0.4f, 0.4f, 0.4f, 1}, 0);
    tb_debug_axes(renderer, tb_mat4_identity(), 1.0f, TB_DEBUG_ON_TOP);
    (void)tb_renderer_end_frame(renderer);
}
```

## Frames

A frame begins with a camera and a clear color, gathers what is drawn, and
ends by recording it through the render graph and presenting it. Two frames
are in flight: the CPU fills one while the GPU draws the other. The swap
chain follows the window's size in pixels by itself, and a frame the window
does not show (minimized) is skipped: `tb_renderer_begin_frame()` returns
false. `tb_renderer_set_vsync()` takes effect at the next frame.

The clear color is a color of the scene, as a camera's background is in
Unity and Godot: what the lighting writes where nothing was drawn, which
the output transform (exposure, the ACES filmic curve, sRGB's encoding)
changes as it changes the sky. A program whose ground must be a color it
names, as an interface's window color is, clears with
`tb_renderer_display_clear(renderer, color)`, the inverse of that
transform, which shows as the color given to the rounding of the output's
8 bits. The application runner clears so with its look's window color.
`tb_renderer_graph()` gives the render graph the frames go through, whose
`tb_render_graph_dump()` describes the last of them.

`tb_renderer_capture_next_frame()` keeps the next frame's pixels, which
`tb_renderer_captured()` then gives: what golden-image tests and
screenshots read.

## The viewport

The 3D scene is drawn into the viewport that the app's
[display policy](display.md) gives the frame: a rectangle of whole pixels
of the swap chain, beside which are bars of the policy's color.
`tb_renderer_set_viewport_policy()` sets the policy and the player's aspect
ratio, and the renderer computes the viewport at each
`tb_renderer_begin_frame()`, from the swap chain's size and the display's
scale; `tb_renderer_viewport()` gives it, for the canvas, the GUI and the
mouse. A renderer begins with `TB_VIEWPORT_POLICY_LOGICAL`, whose viewport
is the whole frame, so a renderer an app gives no policy fills its window
as before.

```c
tb_viewport_policy policy = TB_VIEWPORT_POLICY_INIT;
tb_viewport_policy_from_settings(engine, &policy);
tb_renderer_set_viewport_policy(renderer, &policy, tb_viewport_aspect_ratio_from_settings(engine));
```

- **The camera** projects at the viewport's aspect
  (`tb_viewport_aspect_of()`): the rectangle's, or in `ignore` the design's,
  stretched to the rectangle. Its field of view is given at the design's
  aspect, and its [axis constraint](display.md#the-camera) says which
  extent holds at another: by default, it always sees the whole design
  view. The scene, the sky, labels and temporal anti-aliasing's jitter all
  project through that one projection.
- **The scene's targets**, the G-buffer, its depth and its light, are the
  viewport's pixels times the render scale; temporal anti-aliasing writes
  its history at the viewport's size, and the tone mapping pass draws it
  into the rectangle.
- **The bars** are cleared to the policy's color, written to the swap
  chain as it is given (sRGB), by the tone mapping pass, which clears the
  whole image and then draws only the rectangle.
- **Debug lines and labels** are drawn in the rectangle, from the same
  camera.
- **The canvas** draws over the whole frame, in any of its views; the
  design's view (`tb_canvas_view_viewport()`) is in the rectangle.

Without bindless resources, meshes are drawn straight into the swap
chain's rectangle; its clear, of the clear color, covers the bars too.
Throughout the renderer, bindless resources are the RHI's heap indices
(`TB_RHI_FEATURE_HEAP_INDICES`): indices the same for a whole draw, which
every shader of the renderer's reads from its constants, so D3D11, which
binds them before each draw, draws as D3D12 does
([D3D11](rhi.md#d3d11-what-it-imitates)).

### The viewport render mode

In the policy's viewport render mode
([display](display.md#render-modes)), the viewport has a target
(`tb_viewport::target_width` and `target_height`), and the frame is drawn
in two steps:

1. **Into the target**, a transient texture of the render graph of a
   pixel a unit, in the swap chain's format: the 3D scene, whose
   rectangle is the whole target, so its targets are the target's pixels
   times the render scale and its temporal history is the target's size;
   its debug lines; and the canvas's quads of the target
   (`TB_CANVAS_TARGET_VIEWPORT`), the design's view's and the GUI's.
2. **Into the swap chain**: the upscale pass
   (`/Engine/Private/Upscale.hlsl`) clears the image to the bar color and
   draws the target into the viewport's rectangle, sampled nearest in the
   `integer` scale mode and linearly otherwise, each pixel kept half a
   texel inside the units shown. Then the canvas's quads of the frame, at
   its own pixels: overlays, and labels.

The chain of sizes is the render size, then the target, then the
viewport: no copy at the frame's size is made but the upscale's own
writes. The camera projects at the viewport's aspect, as in the canvas
mode, so the scene shows the same in both. Without bindless resources the
viewport has no target, and the canvas mode is drawn.

## Cameras

A `tb_camera` is a position, an orientation, and a projection: perspective,
from a vertical field of view, or orthographic, from the height of the world
it shows. `tb_camera_look_at()` points one at a target. The conventions are
the engine's ([math](math.md)): right-handed, Y up, a camera looking down
−Z, and reversed depth, with no far plane for perspective by default.

### A picture in a rectangle

`tb_renderer_set_camera_rect()` places the camera's picture in a rectangle
of the viewport, in the viewport's units: the scene, its sky and its labels
are projected so that the camera sees through the rectangle, at the
rectangle's aspect and the camera's own vertical extent. The scene is still
drawn over the whole viewport, and what lies outside the rectangle is for
the caller to cover, as a tool's panels cover it around a
[surface](gui.md#surfaces). It is the projection that moves, so every
backend draws it alike. `tb_camera_projection_in()` is the same projection
as a function of a camera, for a caller that draws by itself.

`tb_camera_ray()` gives the ray a camera sees along at a point of its
picture, from (-1, -1) at the bottom left to (1, 1) at the top right: what
the mouse points at in a scene.

## Meshes

Meshes are triangles of positions, normals and texture coordinates, from data
a caller gives (`tb_mesh_create`) or as generated shapes
(`tb_mesh_create_shape`): cube, plane, sphere, cylinder, cone, torus and
capsule, each in a unit box, facing outward. `tb_mesh_generate()` gives a
shape's triangles to a caller that keeps its own. A mesh is drawn with a
transform and a color, lit by the scene's [lights](#lighting) or flat.

**Draw the same mesh as often as a scene needs.** Draws of one mesh with one material, or in
one color, are found and [drawn in one call](#how-it-draws), wherever in the frame they are
made. So a level of many pieces is cheapest made of few meshes in few materials. What is
skinned or blended is drawn a call each. A frame's uploads hold about 85,000 draws; more are
left out.

**Draw what the camera does not see too**, where it may cast a shadow into the view, or be
in a reflection that rays trace: the renderer leaves out of each view what is outside of it.
What a program knows to be far from everything seen it may still leave out itself, which
saves what each draw costs.

### Levels of detail

A mesh that is far away is a few pixels, whose triangles cost what they do near. A mesh can
have levels: fewer triangles between the same vertices, each with its **error**, how far what
it shows is from what the full mesh does. The renderer draws the coarsest whose error, from
where the camera is, is no more than `tb_renderer_quality::mesh_error` pixels of the output.

```c
tb_mesh_levels levels = TB_MESH_LEVELS_INIT;

tb_mesh_levels_make(vertices, vertex_count, indices, index_count, &levels);
mesh = tb_mesh_create_levels(renderer, vertices, vertex_count, levels.levels, levels.count);
tb_mesh_levels_release(&levels);
```

- **A [model's](#models) meshes have levels** unless `tb_render_model_options::full_meshes` is
  set. A mesh made by `tb_mesh_create()` or `tb_mesh_create_shape()` has none.
- **`badger/mesh_levels.h` makes them**, each of half the triangles of the one before.
  `tb_mesh_simplify()` beneath makes one mesh of as many triangles as it is asked for, and
  `tb_mesh_create_levels()` takes levels that an artist made as well.
- **The error is measured**, not estimated: how far each vertex that went is from the surface
  left, how far its texture slid there, or how large the surface is that is lit wrong.
- **Borders, seams of texture coordinates and hard edges stay**, and none opens. A vertex
  where three or more of them meet stays too, so a mesh whose every face has normals of its
  own does not become simpler.
- **Shadows take the camera's level**, so that no surface is in its own shade. Rays meet the
  full mesh; while they trace, a level may be off by no more than half a millimeter for each
  meter it is away, less than a pixel.
- **They are made on the CPU, once**, at about 8 microseconds a triangle on one thread of an
  i9-14900HX: half a second for 65,000. Making them needs no renderer, so it may be done on
  another thread.
- **What a skin moves has none.**

They pay where a scene has many detailed meshes far away. 3,600 spheres, rings and capsules of
about 4,000 triangles, over a field 96 meters deep, take this much of an RTX 4090's time a
frame, at 2559 by 1527:

| | In full | A pixel off | 3 pixels off |
| --- | --- | --- | --- |
| Triangles | 15.1 million | 3.8 million | 1.4 million |
| D3D12 | 10.0 ms | 8.7 ms | 8.2 ms |
| Vulkan | 9.6 ms | 8.3 ms | 7.0 ms |
| D3D11 | 9.3 ms | 8.4 ms | 8.0 ms |
| OpenGL | 10.0 ms | 7.6 ms | 7.0 ms |

On the Steam Deck, 1,600 of them at 1280 by 800, on Vulkan, take 23.2 ms in full, 19.9 ms a
pixel off and 18.2 ms at 3 pixels. On an M1 Max, 3,600 at 3456 by 2000, on Metal, take
29.4 ms, 26.8 ms and 25.5 ms.

The `courtyard` demo, whose models are small and near, has 8% fewer triangles and takes no
less time.

## Materials

`badger/material.h` gives meshes textures, after glTF's metallic-roughness
model: a base color (a texture times a factor), a tangent-space normal map,
and roughness and metallic (green and blue of a texture, times factors).
Each texture is optional; a material without one samples white, or a flat
normal.

```c
tb_texture *const checker = tb_texture_create(
    renderer, &(tb_texture_desc){.width = 256, .height = 256}, pixels, sizeof(pixels));
tb_texture *const bumps = tb_texture_create(
    renderer, &(tb_texture_desc){.width = 256, .height = 256, .content = TB_TEXTURE_NORMAL},
    normals, sizeof(normals));

tb_material_desc desc = TB_MATERIAL_DESC_INIT;
desc.base_color = checker;
desc.normal = bumps;
desc.roughness = 0.6f;
desc.uv_scale = (tb_vec2){4, 4};
tb_material *const tiles = tb_material_create(renderer, &desc);

/* each frame */
tb_renderer_draw_mesh_material(renderer, cube, transform, tiles);
```

**Textures** are RGBA, 8 bits a channel, from pixels in memory
(`tb_texture_create`; loaders come later), or a texture a caller made
through the RHI (`tb_texture_from_rhi`, borrowed). What they hold decides
how they are read: `TB_TEXTURE_COLOR` is sRGB, as images are authored, and
is read as linear (`R8G8B8A8_SRGB`); `TB_TEXTURE_DATA` and
`TB_TEXTURE_NORMAL` are read as they are.

**Mipmaps are made on the GPU** when a texture is created: a compute
shader halves each level into the next, a thread a texel, reading the
level before and writing the next through their storage indices
(`tb_rhi_texture_storage_mip_index`). Colors average in linear light and
are written back in sRGB; normals average and are renormalized. A compute
pass was chosen over drawing each level as a render target: both levels
stay in one state, storage, so the RHI's barriers (which move a whole
texture) need no per-level states, and no pipeline per format is needed. Each
texel averages the 2x2 texels under it, clamped at the edge; a level of
odd size leaves out the last row or column of the one before.

**Compressed textures** take a quarter of the memory: `tb_texture_desc::compressed` makes
one of [blocks](codecs.md#texture-blocks), color and data in BC7 and normals in BC5, its
levels made and compressed on the CPU. A model's textures are compressed unless
`tb_render_model_options::plain_textures` says otherwise. The blocks are also what a lost
device is restored from, in place of the pixels.

- **It costs loading time**: a color texture of 2048 by 2048 with its levels takes about
  0.29 s on one thread of an i9-14900HX, and 0.07 s on all of them, which `jobs` in either
  description gives it. Normals take a quarter of that.
- **It saves memory rather than time.** With a floor of 4096 by 4096 texels the demo's
  courtyard took 23.5 ms of a Steam Deck's GPU in place of 23.6 ms, and no less that could be
  measured on an RTX 4090.
- **It is left plain** where the device samples no blocks (the software renderer, and an
  OpenGL driver without `GL_ARB_texture_compression_bptc`, as Apple's is), where a side is no
  multiple of 4, and for light. `tb_texture_is_compressed()` says which. A renderer that
  switches to such a device reads the blocks back into texels, and has them as blocks again
  on the next one that samples them.
- **What it loses** is least in pictures whose colors go together within 4 by 4 texels, and
  most where red, green and blue each go their own way. The courtyard's textures are off by
  about half a level of 255. Pixel art, and data that must be exact, are better plain.

**Normal maps are read for two channels.** Red and green hold how far a normal leans, and the
shader finds the third part from them, compressed or not. So blue is not read.

**Filtering** is trilinear, repeating, and anisotropic: the renderer's
options and `tb_renderer_set_anisotropy()` take the `graphics.anisotropic_filtering`
setting through `tb_engine_settings_anisotropy()`, and a change takes
effect at the next frame.

**Normal maps** are tangent-space, +X along u and +Y up in the image, as
glTF's are. Meshes carry no tangents: the pixel shader works out each
pixel's tangent frame from the screen-space derivatives of its position
and texture coordinates (Schüler's cotangent frame). That keeps
`tb_mesh_vertex` as it is, works for any caller's mesh, mirrored texture
coordinates included, and costs a few instructions a pixel; precomputed
tangents can come with model loading if profiles ask for them.

**Lighting.** Materials are lit by the scene's [lights](#lighting), their
roughness and metallic shaping Unreal's default lit model. `unlit` draws
the base color alone, through the same output transform. A device without
bindless resources draws a material in its base color factor.

**What else a material says.** An occlusion texture, how much of the sky's
light reaches a place; an emissive color and texture, the light a surface
gives, which may be over 1 and lights nothing else; an `alpha_cutoff`, below
which there is nothing, for leaves and grates; and `double_sided`, seen from
behind and lit there by the normal turned round. A solid material's shader
discards nothing, so that depth is tested before it runs; cutouts have a
pipeline of their own. A transform that mirrors a mesh turns its triangles
over, which the renderer allows for: its front stays its front.

### What is seen through

A `blended` material shows what is behind it as its base color's alpha says:
0 all of it, 1 none. It is for smoke, screens, and what fades in or out.

```c
tb_material_desc desc = TB_MATERIAL_DESC_INIT;
desc.base_color_factor = (tb_vec4){0.2f, 0.4f, 1.0f, 0.5f};
desc.blended = true;
desc.double_sided = true;
tb_material *const shield = tb_material_create(renderer, &desc);
```

- **Drawn after the rest of the scene is lit**, over its light, the farthest
  first by the middles of the meshes' bounds, whatever order the draws came in.
  Meshes are sorted whole, so two that pass through each other, or one that
  folds over itself, may show in the wrong order. Of a material with two sides,
  the far faces are drawn before the near ones, which is right for any mesh
  that is convex.
- **Lit as a solid surface is**, by every light, the sun's shadow map and the
  sky. In the [hybrid mode](#ray-tracing) each of its pixels traces rays of its
  own: one to what it reflects, where `ray_reflections` is on, and one to every
  light that casts shadows, where `ray_shadows` is. No denoiser follows them, so
  its shadows have hard edges, and a rough surface's reflection some noise. Its
  ambient light is the sky's: `ray_bounce` is for solid surfaces.
- **It casts no shadow, and rays do not find it**: it does not show in what they
  reflect (#813).
- **Followed by its own motion** where it covers half of what is behind it or
  more; elsewhere temporal passes follow what is behind it. It writes no depth.
- A device without bindless resources draws it solid.

**Glass and water** let light through them, which bends, blurs and tints what
is behind, and keep their reflections whole. That is `transmission`, with or
without `blended`:

```c
tb_material_desc water = TB_MATERIAL_DESC_INIT;
water.transmission = 1.0f;
water.roughness = 0.03f;
water.index_of_refraction = 1.33f;
water.thickness = 10.0f; /* deeper than the pool: its bed says how deep it is */
water.attenuation_color = (tb_vec3){0.18f, 0.62f, 0.66f};
water.attenuation_distance = 0.6f;
water.normal = ripples;
water.detail_normal = ripples; /* the same again, finer and another way */
water.detail_uv_scale = (tb_vec2){2.0f, 2.0f};
tb_material *const pool = tb_material_create(renderer, &water);

/* Each frame. */
tb_material_set_offsets(pool, (tb_vec2){0.03f * t, 0.01f * t}, (tb_vec2){-0.02f * t, 0.04f * t});
```

| Field | What it does |
| --- | --- |
| `transmission` | How much of the light that is not reflected goes through, in the base color |
| `index_of_refraction` | How much light bends, and how much is reflected: 1.33 for water, 1.5 for glass |
| `thickness` | How far light goes before it leaves, at most: 0 for a pane, which bends nothing |
| `attenuation_color`, `attenuation_distance` | What white light is after that many meters: deep water is darker than shallow |
| `roughness` | Blurs what is behind, more the farther it is: frosted glass |

What is behind is read from a copy of the solid scene. So light that bends past
the view's edge finds the view mirrored there, what something nearer hides is
not known, and one glass does not show another through it, nor [particles](#particles). The rough blur is 16
taps a pixel, turned each frame: with no temporal pass its noise is seen.

## Models

`badger/render_model.h` takes a model file to the screen: the productivity
layer over [the model reader](media.md#models), the
[animation module](animation.md), and the meshes and materials above, which
it is written with.

```c
tb_render_model *hero = NULL;
tb_model_error error = {0};
if (tb_render_model_load(renderer, vfs, "models/hero.glb", NULL, &hero, &error) != TB_MODEL_OK)
{
    tb_log_error(log, "%s", error.message);
}

/* each frame */
tb_renderer_draw_model(renderer, &(tb_render_model_draw){
                                     .model = hero,
                                     .transform = transform,
                                     .clip = tb_render_model_clip(hero, "walk"),
                                     .time = seconds});
```

- **One clip moves everything**: every node of a model is a joint, so the
  parts a node places and the parts a skin moves follow the same clip.
  `layers` blends several, and `pose` takes matrices the caller made.
- **Materials are the file's, unless the caller says.** The options'
  `material` function is given each before it is made, to change: a kit whose
  exporter wrote every surface as metal is made matte there.
- **Its meshes are drawn simpler far away**, by their
  [levels of detail](#levels-of-detail).
- **Read on another thread.** `tb_model_load()` may run on any thread, and
  `tb_render_model_create()` makes what it read ready to draw, on the thread
  that renders.
- **A blended surface is [seen through](#what-is-seen-through)**, by its alpha.

## Skinned meshes

`badger/skinning.h` draws meshes whose vertices follow the joints of a
skeleton, posed by the skinning matrices of [the animation module](animation.md).

```c
tb_skinned_mesh *const arm = tb_skinned_mesh_create(renderer, vertices, vertex_count,
                                                    indices, index_count);

/* each frame */
tb_anim_evaluate(&instance);   /* fills instance.skinning */
tb_renderer_draw_skinned(renderer, &(tb_skinned_draw){.mesh = arm,
                                                      .transform = transform,
                                                      .joints = instance.skinning,
                                                      .joint_count = joint_count,
                                                      .material = sleeve});
```

**Vertices** (`tb_skinned_vertex`, 56 bytes) are a mesh vertex's position,
normal and texture coordinates, with four 16-bit joint indices and four
weights, as glTF's are. The weights ought to sum to 1, and are used as they
are; a joint index past a draw's matrices takes the last.

**A draw** gives its skinning matrices, which are copied into the frame's
upload buffer at once (so they need last only for the call), and a color
and shading, or a material: a skinned mesh is drawn by the same pipelines,
lit and textured, as any mesh.

**How it draws.** At the end of the frame, before the scene pass, a compute
pass, `skinning`, skins every skinned draw of the frame: a thread a vertex
reads the mesh's bound vertices (a `ByteAddressBuffer` of GPU memory) and
its draw's matrices (in the frame's uploads), both by bindless index, sums
the four matrices' columns by weight, and writes the position, the normal
(transformed by the same matrix, normalized) and the texture coordinates,
laid out as a `tb_mesh_vertex`, into a buffer the frame's render graph
makes, each draw at its own offset. The graph moves that buffer from
storage to vertex state before the scene pass, which draws each skinned
mesh from its part of it, with its own index buffer.

**Why a compute pass**, not skinning in the vertex shader: the skinned
vertices are made once a frame however many passes draw them (shadow
maps, a depth prepass, the ray-tracing structures of the hybrid and path
tracing modes, which need the skinned positions in a buffer), and the
mesh and material pipelines need no skinned variant: a skinned mesh is a
vertex buffer like any other by the time it is drawn. The cost is a
frame's buffer of skinned vertices, 32 bytes each, which the graph pools
from frame to frame.

**On the CPU.** Where the GPU cannot skin, the CPU does. A device without
bindless resources (D3D12 below Shader Model 6.6 or resource binding tier 3)
cannot read vertices and matrices by index, and a backend that cannot make
the skinning pipeline cannot run it; there, each skinned draw's vertices are
skinned when the draw is made, by `tb_skin_vertices()`, into the frame's
uploads, laid out as `tb_mesh_vertex`, and the scene pass draws them from
there, through the same mesh and material pipelines. A skinned mesh keeps
its bound vertices in memory beside its GPU buffer for this, so either path
can skin it. The CPU's arithmetic is the shader's: the same weighted sum of
columns, used as the weights are, a joint past the matrices taking the
last, and a normal the sum turns to nothing kept as it was bound; on WARP
the two paths draw the same pixels. What it costs is the CPU's time, and 32
bytes of the frame's 16 MiB of uploads a vertex: a draw that does not fit
is left out, as a draw whose matrices do not fit is on the GPU.

```c
tb_skinning_info skinning = {0};
tb_renderer_skinning_info(renderer, &skinning);   /* where, and why */
/* "GPU: a compute pass", "CPU: the device has no bindless resources", "CPU: forced" */
tb_renderer_force_cpu_skinning(renderer, true);   /* the CPU from the next frame on */
```

Which path skins is a capability, never a failure: the renderer logs it
when it is made, and again whenever it changes, and
`tb_renderer_skinning_info()` reports it with the reason, for an options
screen or [the developer demos' inspector](demo.md#the-inspector).
`tb_renderer_force_cpu_skinning()` takes the CPU path where the GPU's is
there, from the next frame on, so that tests and the developer demos compare the
two on the same machine.

`tb_skin_vertices()` stands on its own: it reads a range of bound vertices
and the joints' matrices and writes skinned vertices, touching nothing
else, so a caller may skin a mesh on the CPU for itself (for picking, or
collision against a posed mesh), and the renderer can later split a large
mesh's vertices into ranges across [the job system](jobs.md).

## Skies

`badger/sky.h` draws a sky behind the scene: a procedural one, computed in
its shader with no texture, or a cube map, a caller's or a photograph's.

```c
tb_sky sky = TB_SKY_PROCEDURAL_INIT;   /* blue overhead, pale at the horizon, a sun */
sky.sun_direction = (tb_vec3){0.4f, 0.5f, -1.0f};
tb_renderer_set_sky(renderer, &sky);

tb_texture *const faces = tb_texture_create_cube(
    renderer, &(tb_texture_desc){.width = 512, .height = 512}, pixels, sizeof(pixels));
tb_renderer_set_sky(renderer, &(tb_sky){.kind = TB_SKY_CUBE, .cube = faces});

tb_renderer_set_sky(renderer, NULL);   /* back to the clear color */
```

**Lasting.** `tb_renderer_set_sky()` sets the sky for every frame from the
next until it is set again, as a level's sky is; a game need not repeat it
each frame. A cube map is borrowed while it is the sky. One a caller draws into
itself (`tb_texture_from_rhi()`) is set again after it is drawn, for what it lights
to follow.

**From a photograph.** `tb_sky_load()` makes a cube map of light of a
panorama, a [Radiance HDR file](media.md#images-of-light), and takes the sun
out of it as a directional light, so that it casts shadows and nothing is lit
by it twice.

```c
tb_sky_image noon = {0};
if (tb_sky_load(renderer, vfs, "skies/noon.hdr", NULL, &noon, &error) == TB_BITMAP_OK)
{
    tb_renderer_set_sky(renderer, &noon.sky);
    if (noon.has_sun)
    {
        sun = tb_renderer_add_light(renderer, &noon.sun);
    }
}
```

`keep_sun` leaves the sun in the picture, for a renderer that finds it by
tracing rays. `tb_sky_unload()` releases the cube map once another sky is set.

**Procedural.** Above the horizon the color runs from the horizon's to the
zenith's, by the square root of the direction's height, so it changes
quickly near the horizon as a sky does; below, it reaches the ground's a few
degrees down. The sun is a disc of an angular radius, toward its direction,
smoothed over a pixel, with a faint glow.

**Cube maps** are six square faces in Direct3D's order (+X, -X, +Y, -Y, +Z,
-Z), each laid out as Direct3D lays it; `tb_texture_create_cube()` names the
direction of each texel. Their mip chains are made as a texture's are, each
face's levels in one dispatch; those of light (`TB_TEXTURE_LIGHT`) on the CPU. The RHI's `TB_RHI_TEXTURE_CUBE` is a texture
of six layers sampled as a `TextureCube`; its faces are filled by a copy to
each layer.

**How it draws.** After the meshes and custom draws, before the debug
lines, one triangle covers the view at depth 0, the far plane (depth is
reversed), tested `GREATER_EQUAL` against the depth the scene wrote and
writing none. Each pixel the scene covered fails before it is shaded, so
the sky costs only what shows, which drawing it first with depth writes off
would not: there every pixel shades the sky, and the scene overdraws it.
Each pixel's direction is the camera's forward plus its place in the view
times the view's edges, so it needs no matrix inverse, which a projection
with no far plane does not have. A device without bindless resources draws
no sky.

## Lighting

`badger/light.h` lights the scene: the raster lighting mode, deferred
physically based shading after Unreal's, on every device with bindless
resources.

```c
tb_light sun = TB_LIGHT_INIT;
sun.kind = TB_LIGHT_DIRECTIONAL;
sun.direction = (tb_vec3){-0.3f, -1.0f, -0.4f};
sun.intensity = 3.0f;
const tb_light_id sun_id = tb_renderer_add_light(renderer, &sun);

tb_light lamp = TB_LIGHT_INIT; /* a point light */
lamp.position = (tb_vec3){0, 2, 0};
lamp.color = (tb_vec3){1.0f, 0.8f, 0.6f};
const tb_light_id lamp_id = tb_renderer_add_light(renderer, &lamp);

/* later */
lamp.position.x += 1.0f;
tb_renderer_set_light(renderer, lamp_id, &lamp);
tb_renderer_remove_light(renderer, sun_id);
```

**Lights** are directional, point or spot, and last from the frame after
they are added until they are removed, as a level's lights do, named by
handles that a removed light's never matches again (a slot and a
generation). The scene holds `TB_RENDERER_MAX_LIGHTS` (1024). Colors are
linear; a light of intensity 1 lights a white, matte surface that faces it
to 1: a directional light anywhere, a point or spot light at a meter.
Point and spot lights fall off with the square of the distance, windowed
smoothly to nothing at their range, `saturate(1 - (d²/r²)²)² / d²`, and a
spot's cone fades between its inner and outer angles, squared, as Unreal's
do. A frame without lights is lit by a default light, so that a scene
without any still shows: toward the procedural sky's sun when there is one,
else from above and a little behind the camera.

**Ambient light** comes from the sky. Each surface takes the sky's light
above it and the ground's below, blended by the way it faces: a procedural
sky's zenith, horizon and ground colors, or what a cube map, filtered, sends it. A
surface's reflection is the sky toward its mirror direction, from the filtered
cube map at its roughness, or blended from the gradient toward
the average of the half it faces, scaled by Karis's analytical fit of the
environment BRDF. [What is on the screen](#reflections-of-the-screen) takes the sky's
place where it is in the way. Without a sky, `tb_renderer_set_ambient(renderer, sky,
ground)` sets the colors of the gradient (0.25 and 0.08 gray by default).
A material's
occlusion texture darkens this ambient light and no other, and so does
[ambient occlusion](#ambient-occlusion).

**A cube map is filtered** when it becomes the sky, into a small one of the
renderer's own, 128 texels a side (`src/render/sky_light.c`). Four of its levels
hold what surfaces reflect at a roughness of 0.25, 0.4, 0.63 and 1, each texel the
average of 128 ways into the sky by GGX's distribution, as Unreal's split-sum
approximation has it; a smoother surface blends from the first toward the sky
itself. The last level holds the light that arrives at a surface facing each way,
by the cosine. A frame reads one texel, or two, of it for a pixel, so what it costs
is paid once for a sky.

**Shadows** are cast by every light whose `casts_shadow` is set, as it is by
default. A material's alpha cutoff cuts its shadow out too. Custom draws and the
canvas cast none.

- **The sun**, the brightest directional light that casts one, or the default light,
  is shadowed by cascaded shadow maps. How fine they are and how far they reach are the
  quality's `shadow_size` and `shadow_distance`; a size of 0 draws none. Other
  directional lights cast some only by [ray tracing](#ray-tracing).
- **Point and spot lights** have maps that share one texture, of `light_shadow_size`
  pixels a side: as many lights as `light_shadows` says, those that are largest in the
  view first, and the larger the finer. A map is kept from frame to frame, and drawn
  again only when something it shows has moved, so a lamp in a room where nothing moves
  costs only its reading. What is within a light's `source_radius` is the lamp itself,
  and casts nothing: give a bulb's light the bulb's radius.
- **Ray tracing** takes the place of both, for every light (`ray_shadows`).

In the courtyard with its fair, where characters walk under every lamp and most maps are
drawn again each frame, 32 lights' shadows take 1.2 ms of an RTX 4090's frame at 3840 by
2064, 3.2 ms of an M1 Max's at 3456 by 2000, and 1.7 ms of a Steam Deck's at 1280 by 800.

A light that needs no shadow, such as one that fills a corner, leaves the maps to the
others with `casts_shadow` false.

**Shading** is Unreal's default lit model: a Lambert diffuse, and a GGX
specular with Smith's joint visibility (approximated) and Schlick's
Fresnel, roughness remapped as Unreal's (α = roughness²). Dielectrics
reflect 4% at normal incidence; metals reflect their base color and have no
diffuse.

**Output.** The scene's light is in linear HDR. The output transform
multiplies it by [an exposure](#exposure) (1), maps each channel through Narkowicz's fit
of the ACES filmic curve, its input scaled by 0.6 as he gives it (a middle
gray of 0.18 shows as about 0.41), and encodes it in sRGB into the
`B8G8R8A8_UNORM` swap chain. So a color of 1 shows as 214 of 255, and
a surface lit to 2 as 236: colors given to the renderer are light, not
pixels. The canvas and debug lines draw after it, and their colors are
written as given.

### Exposure

`tb_renderer_set_exposure()` sets how bright the scene is shown, in stops: each is
twice the light. At first it is 0, and the scene is shown as it is lit.

```c
tb_renderer_exposure exposure = TB_RENDERER_EXPOSURE_INIT;
exposure.automatic = true;             /* found from the scene, as a camera does */
exposure.stops = -0.5f;                /* and half a stop darker than that */
tb_renderer_set_exposure(renderer, &exposure);
```

**Automatic**, it is found on the GPU after anti-aliasing
(`src/render/exposure.c`). One pass meters the scene over a grid of 16 by 16, each
cell the average of the logarithm of the light at 64 places. Another takes the
average of the grid, in which a cell counts for less the further it is from the rest,
and goes toward the stops that show it as a middle gray (0.18). So a lamp or a window
does not darken the room around it.

- `least` and `most` bound how far it goes, two stops each way at first, so that a
  night is still darker than a day.
- `to_bright` and `to_dark` are how fast it follows a change, by the clock and not by
  the frame: faster to a brighter scene, as eyes are. A program that draws at a pace of its
  own says how long a frame is with `tb_renderer_set_frame_seconds()`.
- The first frame, and the first after `tb_renderer_camera_cut()`, is right at once.

The canvas and the debug lines are not exposed. `tb_renderer_display_clear()` knows
the stops that were set, and not those that were found.

### The picture

What a lens and a film do to a scene on its way to the screen is the picture, a
`tb_picture` (`badger/picture.h`), which a game sets for a scene or a mood:

```c
tb_picture picture = TB_PICTURE_FILM_INIT; /* a little of everything, ready to use */
picture.temperature = -0.3f;               /* colder */
tb_renderer_set_picture(renderer, &picture);
```

| Member | From, to | What it does |
| --- | --- | --- |
| `bloom`, `bloom_width` | 0, 1 | The glow about what is bright, [below](#bloom) |
| `aperture`, `focus` | 0, 1000 mm; over 0 m | How wide the lens is open, and how far away what is sharp is, [below](#depth-of-field) |
| `shutter` | 0, 0.1 | The seconds what moves is drawn along its way for, [below](#motion-blur) |
| `temperature` | -1 cold, 1 warm | Balances the colors for another white, along daylight's; a gray stays as bright |
| `tint` | -1 green, 1 magenta | The same, across daylight's |
| `contrast` | -1 flat, 1 harsh | Parts the bright from the dark, about a middle gray |
| `saturation` | -1 gray, 1 twice the color | Moves each color from its gray |
| `shadows`, `highlights` | -1, 1 for each color | Tints the dark, and the bright |
| `vignette` | 0, 1 | Darkens toward the corners, as a wide lens does |
| `film_grain` | 0, 1 | Grain, new each frame, as large at any resolution |
| `chromatic_aberration` | 0, 1 | Parts red from blue toward the corners |

Every member but `bloom_width` and `focus` changes nothing at 0, which is how a renderer begins.
`tb_picture_mix()` goes from one picture to another, as into a cellar, or into what a
wounded player sees.

The output transform does all of it but bloom and the two blurs, on the scene's light
before the filmic curve: a lamp brighter than white keeps its hue through a grade, and a
display in high dynamic range shows the same one. It costs a branch where nothing is asked
for. A player has the last word on what makes some of them unwell: `graphics.motion_blur`,
`graphics.depth_of_field`, `graphics.bloom`, `graphics.chromatic_aberration` and
`graphics.film_grain`, which are members of `tb_renderer_quality`. The low profile leaves
out both blurs, bloom and chromatic aberration.

### Bloom

A lens spreads a small share of every light over the picture, which shows as a glow about
what is much brighter than its surroundings. `tb_renderer_set_picture()`
(`badger/picture.h`) says how much, and how widely:

```c
tb_picture picture = TB_PICTURE_INIT;
picture.bloom = 0.05f;      /* the share spread; 0, as a renderer begins, is none */
picture.bloom_width = 0.8f; /* from close about the light to across the picture */
tb_renderer_set_picture(renderer, &picture);
```

No brightness is chosen over which things glow, and no light is added: what surrounds a
lamp gains what the lamp gives up, so an evenly lit scene looks the same with it. A
surface glows by how far past white it is, which an emissive factor over 1 makes it.

The scene is taken after anti-aliasing and upscaling, before the output transform. It is
drawn into up to eight levels, each half the size of the one before, by 13 places a
pixel, and the levels are blended back from the smallest up, by a tent of nine (Jimenez
2014). In the first level a bright pixel counts for less than its neighbors, so that a
lone glint does not flicker. It needs no compute shaders. The picture is the game's; a
player turns bloom off with `graphics.bloom`, which is `tb_renderer_quality::bloom`, and
the low profile leaves it out. The courtyard's took 0.18 ms of an RTX 4090 at 3840 by
2064, 0.69 ms of an M1 Max at 3456 by 2000, and 0.29 ms of a Steam Deck at 1280 by 800.

### Depth of field

A lens leaves sharp what is as far away as it is focused, and spreads every point nearer or
farther over a disc: what a dialogue, a menu before a scene, or an aimed sight wants. It is
given as a camera's is:

```c
picture.aperture = 25.0f; /* millimeters: a lens of 50 mm at f/2; 0, as at first, is none */
picture.focus = 3.0f;     /* meters away, along the view */
```

What is `d` meters away is spread by how far 1 / `d` is from 1 / `focus`, and more by a
narrow view than by a wide one, as a long lens does. No pixel is spread farther than a
thirty-sixth of the picture's height each way. A camera with no perspective has none.

The scene is taken at half its size, with how far each of its pixels is spread, and what is
about it is found as [motion blur](#motion-blur) finds it, so that a pixel looks only as far
as something near it reaches. Each gathers the light of places in a disc: of what is as far
away or farther within its own disc, and of what is in front where that one's disc covers
it. What is sharp so takes nothing from what is behind it, and a small lamp becomes an even
disc. Nine neighbors look at different places and are averaged. What is seen through glass,
and particles, are as sharp as the solid surface behind them.

It is drawn after anti-aliasing and upscaling, before motion blur, and needs no compute
shaders. `graphics.depth_of_field` is the player's, and `graphics.shading_quality` says how
finely, by `tb_renderer_quality::depth_of_field_samples`. The courtyard's took 0.7 ms of an
RTX 4090 at 3840 by 2064, 1.9 ms of an M1 Max at 3456 by 2000, and 1.3 ms of a Steam Deck
at 1280 by 800.

### Motion blur

A camera's shutter is open for a while, and what moves meanwhile is drawn along its way,
which makes 30 frames a second look smoother and a fast thing look fast.
`tb_picture::shutter` says for how many seconds:

```c
tb_picture picture = TB_PICTURE_INIT;
picture.shutter = 1.0f / 120.0f; /* 1/48 is a film's; 0, as a renderer begins, is none */
tb_renderer_set_picture(renderer, &picture);
```

It is a time and not a share of a frame, so a game looks the same at 30 frames a second and
at 144. The renderer measures how long a frame took; a program that draws frames at a pace
of its own, to record a film or to test, says it with `tb_renderer_set_frame_seconds()`.

Each pixel's way comes from the motion the G-buffer holds, of the camera, of what moves by
its object's number, of bones and of particles, and, where nothing was drawn, from the
camera alone. The farthest way of each tile of pixels and of the tiles about it is found
first, so that a still pixel beside a fast thing knows of it. The scene's light is then
gathered along that way and the pixel's own, each place counting by whether it was in front
and passed over (Jimenez 2014, Guertin 2014): what is still stays sharp before and behind
what moves. No pixel is spread farther than a thirtieth of the picture's height each way. A
frame after `tb_renderer_camera_cut()` has none.

It is drawn after anti-aliasing and upscaling, before bloom, and needs no compute shaders.
The time is the game's; `graphics.motion_blur` is the player's, and says how finely it is
drawn, by `tb_renderer_quality::motion_blur_samples`, or `off`. The courtyard's took 0.55 ms
of an RTX 4090 at 3840 by 2064, 1.4 ms of an M1 Max at 3456 by 2000, and 0.9 ms of a Steam
Deck at 1280 by 800.

### Fog

Mist, dust or smoke that thickens with distance and thins with height, lit by the scene's
lights. `tb_renderer_set_fog()` (`badger/fog.h`) sets it from the next frame on; a renderer
begins with none:

```c
tb_fog fog = TB_FOG_INIT;
fog.density = 0.02f; /* a wall 50 meters away keeps a third of its light */
fog.falloff = 0.2f;  /* thinner by a factor of e each 5 meters up */
tb_renderer_set_fog(renderer, &fog);
```

| Member | At first | What it is |
| --- | --- | --- |
| `density`, `height`, `falloff` | 0, 0, 0 | How thick it is at a height, and how fast it thins above; 0 for the same at every height |
| `start` | 0 | Meters from the camera at which it begins |
| `color` | white | Of the light that falls on it, what it sends on |
| `glow` | none | Light of its own |
| `sky_light` | 1 | How much of the sky's light reaches it: 0 indoors, where nothing else tells it of the roof |
| `forward` | 0.4 | Whether it sends light onward, back, or every way alike: the farther onward, the brighter about a light looked at |
| `over_sky` | 1 | How much of it is before the sky |
| `reach` | 60 | Meters to which beams and lamps show in it |

`TB_FOG_MIST_INIT` is a mist ready to use, and `tb_fog_mix()` goes from one fog to another.

**How thick it is** along a pixel's ray has an exact answer (Wenzel 2006), which every
quality has: it lies before solid surfaces, what is seen through, custom draws and the sky.

**Beams of light** show where `tb_renderer_quality::fog_slices`, which is
`graphics.volumetric_quality`, asks for them. The view is cut into cells, slices of them
away from the camera, thinner near it, and each cell is lit by the lights that reach it,
looked up in the [shadow maps](#lighting), which are drawn for it even where rays trace the
shadows of surfaces. A frame looks at one place in each cell and keeps nine tenths of what
the frames before found, wherever the camera has gone since (Wronski 2014). A second pass
sums the cells from the camera on, and a surface of any kind reads the sum at its own
depth. It needs no compute shaders. Without the slices, and on the low profile, the sky and
the sun light the fog evenly, as if nothing were in the sun's way.

A beam is no sharper than a cell, and a shorter `reach` makes cells finer. Light leaks a
cell's depth past a thin wall. What moves fast is lit in the fog a few frames late. In the courtyard,
among the fair's 112 lanterns, `high` took 0.5 ms of an RTX 4090 at 2559 pixels wide, 1.6
ms of an M1 Max at 3456 by 2000, and 3.8 ms of a Steam Deck at 1280 by 800.

### Particles

`badger/particles.h` draws many small pictures that face the camera, which together are
smoke, fire, sparks, rain or dust, on every backend whose device has bindless resources.

```c
tb_particle_effect smoke = TB_PARTICLE_SMOKE_INIT;
tb_particles *chimney = tb_particles_create(&smoke, NULL);
tb_particles_place(chimney, (tb_vec3){0, 4, 0}, tb_quat_identity());

tb_particles_update(chimney, seconds); // each tick
tb_particles_draw(chimney, renderer);  // each frame
```

**A `tb_particles` is an effect**, the productivity layer: how many are born a second and
where, how they set out, what pulls and drags them, the wind and its eddies, and their size
and color through their lives. `TB_PARTICLE_SMOKE_INIT`, `TB_PARTICLE_FIRE_INIT`,
`TB_PARTICLE_SPARKS_INIT` and `TB_PARTICLE_DUST_INIT` are ready to use, and every member of
them is there to change. It runs on the CPU, needs no renderer until it is drawn, and gives
the same particles for the same seed and updates.

`tb_particles_draw()` draws the part of them that `tb_renderer_quality::particle_share` says,
which `graphics.particle_quality` sets. As many live and move whatever it is, and each is
drawn or not for all its life, so none comes and goes. The primitive draws all it is given.

**`tb_renderer_draw_particles()` is the primitive**: it draws an array of particles that a
caller moves as it likes, and keeps none. How they look is a `tb_particle_look`:

| Member | What it is |
| --- | --- |
| `texture`, `columns`, `rows` | Their picture, of one frame or many, or none for a soft round dot |
| `additive` | From 0, where they cover what is behind, to 1, where they only add light |
| `lit` | From 0, where their color is their light, to 1, where the sky, the sun and the lamps light them, with their shadows |
| `softness` | Meters before a surface over which they fade, so that no edge shows where they meet it |
| `streak` | Seconds of their velocity they are drawn out along |

They are drawn with [what is seen through](#what-is-seen-through), those of one call the
farthest first, and one call among the others by the middle of its particles: draw things
that are apart in calls of their own. Light and [fog](#fog) are found at their corners and
not at each pixel, so a shadow's edge across a large one is soft. Rays do not meet them, and
reflections and glass do not show them. The courtyard's fire, its smoke and 500 motes of
dust took 0.2 ms of an RTX 4090 at 2559 pixels wide, 0.5 ms of an M1 Max at 3456 by 2000,
and 0.3 ms of a Steam Deck at 1280 by 800.

### Decals

`badger/decals.h` projects materials on what a scene is made of, with no change to its
meshes: bullet holes, blood, footprints, scorched ground, puddles, signs and cracks, on
every backend whose device has bindless resources.

```c
// One that a level has, drawn each frame:
tb_decal sign = TB_DECAL_INIT;
sign.material = painted;
sign.transform = tb_decal_on(hit, normal, 0.0f, (tb_vec3){2, 1, 0.2f});
tb_renderer_draw_decal(renderer, &sign);

// Marks that a game makes, of which the oldest go:
tb_decals *holes = tb_decals_create(256, NULL);
tb_decals_add(holes, &hole, 30.0f);
tb_decals_update(holes, seconds); // each tick
tb_decals_draw(holes, renderer);  // each frame
```

**`tb_renderer_draw_decal()` is the primitive**: a box, whose material is seen on every
surface in it, as if a projector shone it from the box's +Z face. It takes the place of the
surface's color, roughness and metal, and bends its normal, as much as its alpha says, and
the light it gives is added. That happens before the scene is lit, so a decal is lit,
shadowed and reflected in as any surface is, in every lighting mode, and costs the same
however many lights there are. `tb_decal_on()` lays one on a surface that a ray hit, upright
on a wall.

**A `tb_decals` is the productivity layer**: a fixed number of marks that last a time and
fade over its last quarter, of which the oldest makes room for a new one.

| Member | What it is |
| --- | --- |
| `transform` | The box: how far it reaches through a surface matters, since it marks all that is in it, and no more |
| `material` | Its base color, normal, metallic and roughness, and emissive light; one texture holds many pictures by the material's `uv_scale` and `uv_offset` |
| `opacity` | Multiplies its alpha |
| `angle` | How far a surface may turn away from it before there is none: what keeps it from smearing down the sides of a step |

**What moves takes none.** A material's `no_decals` keeps them off it, and a
[model](#models) with a skin or clips has it set, so that a character who walks over a stain
does not wear it. Blended and transmissive materials take none either, and rays that meet a
surface do not find the decals on it: a traced reflection shows it clean.

One seen smaller than `tb_renderer_quality::decal_pixels` across is not drawn, and fades
before it is. The courtyard's 7 marks and about 80 footprints took 0.1 ms of an RTX 4090 at
2559 pixels wide, 0.3 ms of an M1 Max at 3456 by 2000, and 0.2 ms of a Steam Deck at 1280
by 800.

### Ray tracing

The hybrid lighting mode draws the G-buffer as the raster mode does, and
traces rays for what a raster frame can only guess at. Each effect is a member
of `tb_renderer_quality`, turned on by itself:

| Member | Setting | Traces |
| --- | --- | --- |
| `ray_shadows` | `graphics.ray_traced_shadows` | the shadows of every light that casts them, in the shadow map's place: by a ray each for the sun and the first three others, or four without a sun, and by [one ray that the rest share](#many-shadowed-lights). The larger a light's `source_radius`, or a directional light's `source_angle`, the softer they are away from what casts them. |
| `ray_reflections` | `graphics.ray_traced_reflections` | the scene in what is smooth: from a roughness of 0.5 the sky's reflection takes over, and from 0.65 it is alone |
| `ray_bounce` | `graphics.ray_traced_bounce` | the light that arrives from every way about a surface: the sky's where nothing is before it, and what other surfaces send on. It takes the ambient light's place. |
| `ray_spacing` | `graphics.ray_spacing` | nothing of its own: at 2, [a ray for each four pixels](#shared-rays) of the soft light |

The settings apply where `graphics.lighting` is `hybrid`.

<a id="shared-rays"></a>
**Rays that pixels share.** Bounced light, and the shadows of the lights past the
first four, change slowly over a surface. With `ray_spacing` at 2 they are traced,
gathered and denoised for one pixel of each square of two by two, and each pixel then
takes the cells about it that lie on its own surface. On the Steam Deck that cut the
two from 16.0 ms to 4.8 of the GPU's time, drawn 853 pixels wide, and the whole frame
from 38.5 ms to 27.6. What is thin or in a corner is lit a little more softly.
Reflections and the first four lights' shadows have a ray for every pixel whatever it
is, and so has everything where the upscaler denoises. The histories begin again in
the frame where it changes.

<a id="many-shadowed-lights"></a>
**Many shadowed lights.** Each pixel follows a ray to each of the first four
lights that cast shadows, the sun first, then in the order they were added; or
the nearest first, where there are more than `max_lights`. All the others
share one more ray, to one of them chosen as often as it would light the pixel.
What they give together is known without a ray, and the part of it that arrives
is what is traced and denoised, so that noise is only where shadows are. A
hundred lamps cost the rays of five, and the arithmetic of a hundred. Give the
lights whose shadows matter most first, and `casts_shadow` false to those whose
do not. The history of the denoisers begins again in the frame where the lights
that cast go from four to five or back.

**Path tracing** is `path_tracing`, or `graphics.lighting=path_tracing`, with
all three effects: the ray of a reflection and of bounced light goes on from
the surface it meets, by its gloss or its matte color as often as each gives,
to up to four surfaces. So mirrors show mirrors, a room lit through a door is
lit as far as light finds its way, and rough surfaces reflect the scene
instead of fading to the ambient light. Each surface on the way is lit by one
light chosen by what it would give, and the first by all of them. It is the
real-time mode, denoised as the hybrid mode is; a reference mode that gathers
paths without a denoiser is #815.

`tb_renderer_capabilities_of()` says whether rays can be traced
(`ray_tracing`), and `ray_tracing_reason` why not: they need D3D12, Vulkan or
Metal, a device with ray queries, and the full profile. Where they cannot be, the quality in
use has the effects off, and the raster mode draws. Nothing is made for rays
until a frame asks for them.

**On a Mac before the M3** the GPU has no hardware for rays and follows them in its
shaders, so they are for a still picture and not for play: the courtyard's fair, drawn
1210 pixels wide on an M1 Max, takes 9 ms of the GPU's time in the raster mode, 60 with
the rays of soft light shared and 91 without. `tb_rhi_device_info::rays_in_shaders` says
so of a device, and a [graphics preset](settings.md#graphics) then leaves rays off;
`graphics.lighting` turns them on all the same.

```c
tb_renderer_quality quality = TB_RENDERER_QUALITY_INIT;
quality.ray_shadows = true;
quality.ray_reflections = true;
quality.ray_bounce = true;
tb_renderer_set_quality(renderer, &quality);
```

Rays meet every mesh drawn in the frame, whether or not the camera sees it. So
a program leaves it to the renderer to leave out what the camera does not see: what
it does not draw is gone from reflections and shadows too. A mesh's [acceleration structure](rhi.md#acceleration-structures)
is built once. A skinned mesh's is fitted each frame to the frame's vertices, which
takes less than building it, and is built again every 64th frame, a different frame
for each, since one that is only fitted grows slower to trace. The scene's is built
each frame. A material's alpha cutoff is asked for at each triangle.
Custom draws, debug lines and the canvas are not met, and in the
hybrid mode a mirror in a mirror shows the sky (#813).

Each effect traces one ray a pixel of the solid surfaces, and a denoiser makes a picture of it: what
the last frames found is followed by the motion of each pixel and kept where
the surface is the same, then filtered with its neighbors, more widely each
time, across what has the same normal and depth. An upscaler that denoises
([Ray Reconstruction](#nvidia-dlss)) does it instead, where one runs. An effect takes a few
frames to settle after a cut.

### Ambient occlusion

The sky's light reaches less of a corner, of the inside of a helmet, or of the
ground under a crate than of an open floor. Ambient occlusion finds how much from
the depth buffer, after Jimenez et al., "Practical Real-Time Strategies for Accurate
Indirect Occlusion" (2016), so it needs no ray tracing and runs on every backend
that draws the full profile.

`tb_renderer_quality::occlusion_slices` is how many directions each pixel looks both
ways along, and 0 turns it off; `occlusion_steps` how many places it looks at each
way; and `occlusion_radius` how far, in meters, 1 by default. More slices and steps
make less noise, which a filter over 4 by 4 pixels and temporal anti-aliasing take
out, and not another picture. On a Steam Deck at 853 by 533 pixels, one slice of four
steps takes 0.75 ms with its filter, and two take 1.1 ms.

- **It darkens the sky's light and no other.** Lamps and the sun have shadows. A
  bright surface is darkened less, as its surroundings send light on, and what a
  smooth one reflects less than what a rough one does.
- **Rays that trace bounced light take its place** (`ray_bounce`), as that light is
  dark in corners by itself.
- **It knows what is on the screen.** What is out of view, or behind something else,
  hides no sky, and a thin thing is taken to be solid behind.
- **What is seen through has none**, as it is not in the depth buffer.

### Reflections of the screen

A smooth surface reflects the sky, and, by `tb_renderer_quality::reflection_steps`,
what else is on the screen. After the lighting pass a ray goes from each surface the
way it reflects the view, and is followed across the depth buffer to the lit scene.
Where it meets something, that light takes the place of the sky's. It needs no ray
tracing and no frame before, so it runs on every backend that draws the full profile,
and under any upscaler.

`reflection_steps` is how many places a ray looks, wider apart the farther it goes,
before the place is found by halving. Fewer miss thin things. A ray of a rough
surface goes one of the ways it spreads light; a filter over 4 by 4 pixels and
temporal anti-aliasing average them. On a Steam Deck, in the courtyard's fair at 853 by
533 pixels, 12 steps take 0.55 ms and 24 take 0.7 ms.

- **It reflects what is seen.** What is out of view, behind something, or seen only
  from the other side is not reflected, and the sky is in its place. Reflections fade
  toward the screen's edge, so that this does not show as a line.
- **It reflects solid surfaces.** The sky is reflected as it was before, and what is
  seen through and custom draws are not.
- **Water and glass reflect it too**, and any lit `blended` material that is smooth, by
  `seen_through_steps`, a number of their own. A
  pixel of theirs follows its ray as it is drawn, across the copy of the scene that
  light goes through, so there is no filter after it: it fades between a roughness of
  0.2 and 0.35, and temporal anti-aliasing smooths what is left. In the courtyard, with
  a pool, panes and bubbles, 24 steps take 0.65 ms of a Steam Deck's frame at 1280 by
  800, and 1 ms of an M1 Max's at 3456 by 2000.
- **A solid surface's fades between a roughness of 0.35 and 0.5**, past which the sky's reflection is
  too blurred to tell.
- **A mirror in a mirror shows the sky.**
- **Rays take its place** (`ray_reflections`), where they trace reflections.

### How it draws

| Pass | Writes | Reads |
| --- | --- | --- |
| `skinning` | the frame's skinned vertices, kept for the next | skinned meshes, joint matrices |
| `shadows` | the sun's shadow map, four cascades in one depth texture | the frame's meshes, skinned vertices, the textures that cut out |
| `light shadows` | the maps of point and spot lights, in one depth texture kept between frames | as `shadows`; only the maps in which something changed |
| `gbuffer` | base color (`R8G8B8A8_SRGB`), normal (`R16G16_FLOAT`, octahedral), surface (`R8G8B8A8_UNORM`: metallic, roughness, occlusion, lit), emissive (`R11G11B10_FLOAT`), motion (`R16G16_FLOAT`), depth | meshes, materials' textures, the last frame's skinned vertices |
| `decal guide` | each surface's normal, and whether it takes decals (`R16G16B16A16_FLOAT`) | the G-buffer; only where [decals](#decals) are drawn, as the next |
| `decals` | the G-buffer, blended, but for its motion | depth, the guide, the decals' textures and what the frame's uploads say of them |
| `ray scene` | the acceleration structures | the frame's meshes and skinned vertices; hybrid only, as the next three |
| `ray history` | each pixel's normal, depth and age | the G-buffer, the last frame's |
| `ray shadows`, `ray reflections`, `ray bounce` | what a ray a pixel found | the scene to trace, the G-buffer, lights, materials' textures |
| `denoise shadows`, `denoise reflections`, `denoise bounce` | each effect, accumulated and filtered | what was traced, the last frames' |
| `ambient occlusion` | how much of the sky each pixel sees (`R8_UNORM`) | depth and normals; only where the quality asks for it and no rays trace bounced light, as the next |
| `occlusion filter` | the same, without its noise | it, depth and normals |
| `lighting` | the scene's light (`R16G16B16A16_FLOAT`) | the G-buffer and depth; the shadow maps; the ambient occlusion; lights and constants from the frame's uploads |
| `screen reflections` | what each smooth surface reflects of the screen, and how sure it is (`R16G16B16A16_FLOAT`) | the scene's light, depth, normal and surface; only where the quality asks for it and no rays trace reflections, as the next |
| `apply reflections` | the scene's light, what was found in the sky's place | what was found, the G-buffer and depth, the ambient occlusion |
| `forward` | the scene's light, and depth | custom draws, then the sky |
| `settle behind` | the scene's light, gathered over the last frames | it, and the last frame's; only for materials that light goes through where an upscaler denoises, which it does after they are drawn |
| `scene behind` | copies of the scene's light and depth | both, for materials that light goes through, and smooth ones that reflect [the screen](#reflections-of-the-screen); only where a frame draws any |
| `transparent` | the scene's light, motion, and what surface was drawn | blended materials and those light goes through, back to front; depth; the copies; the shadow maps, or the scene that rays meet; lights and constants from the frame's uploads |
| `temporal anti-aliasing` | a history, at the output's size | the scene's light, depth and motion, the last history |
| `exposure meter` | the scene's light over a grid (`R16_FLOAT`, 16 by 16) | what `tonemap` reads; only where [the exposure](#exposure) is automatic, as the next |
| `exposure` | the stops to show it at (`R16_FLOAT`, 1 by 1), kept for the next frame | the grid, and the last frame's |
| `bloom down`, `bloom up` | the scene's light, spread (`R11G11B10_FLOAT`), a pass a level | what `tonemap` reads; only where the picture has [bloom](#bloom) |
| `tonemap` | the swap chain's image | the history, or the scene's light without TAA, the exposure and the bloom |
| `debug lines` | the swap chain's image | depth |
| `canvas` | the swap chain's image | the frame's quads |

- **The G-buffer.** Every mesh, plain or with a material, skinned or not,
  is drawn by one pipeline: a mesh of a color is drawn as a material of
  that color with no textures would be (rough, not metal). Unlit meshes
  and materials (`TB_MESH_FLAT`, `unlit`) write their base color and a
  surface the lighting pass passes through. The normal is octahedrally
  encoded in two halves (Cigolle et al. 2014), which keeps it to 4 bytes.
  The color targets are not cleared: the lighting pass reads them only
  where depth says something was drawn. Motion is, as the temporal pass
  reads it everywhere.
- **The shadow map** cuts the view, to the shadows' distance, in four
  slices, each deeper than the last, and gives each a square quarter of one
  depth texture that looks along the light. A quarter is fitted to a sphere
  around its slice, so that its size does not change as the camera turns,
  and moves by whole texels, so that the edges of shadows do not crawl. Its
  depth reaches back to whatever the frame draws nearer the light, and a
  mesh whose bounding sphere misses a quarter is not drawn into it. The
  lighting pass takes the first quarter that holds a pixel, moves the pixel
  off its surface by a texel and a half against shadows of itself, and
  filters nine texels. Shadows fade out at the end of the last quarter.
- **The maps of point and spot lights** (`src/render/light_shadows.c`) are 352 tiles of
  one depth texture: 32 of an eighth of its side, 64 of a sixteenth and 256 of a
  thirty-second. A spot takes one tile; a point light, or a spot whose cone is wider
  than 60 degrees from its axis, takes six, the faces of a cube. Each frame the lights
  whose reach is in the view are put in order of their size in it, and each takes tiles
  of the size that suits it, or of another where those are gone. A light keeps the tiles
  it has while they are from about half to twice what suits it, so that a camera that
  moves does not draw them all again. A tile remembers a hash of its light's view and of
  the place, mesh and cutout of everything that reaches it, and is drawn when that
  changes; a skinned mesh changes it every frame. Depth is stored as the nearest
  distance over the distance, so that its precision is best near the light. A pixel is
  moved off its surface the more the light grazes it, and filters nine texels, as the
  sun's does.
- **Draws that are alike are one call** (`src/render/batches.c`). Each draw has a row in the
  frame's uploads: its transforms, this frame's and the last's, 96 bytes. Draws that share
  mesh, level of detail, material, color, shading and whether they are mirrored make a batch,
  by a hash of those. The camera, each cascade of the sun's and each light's tile that is drawn has a list
  of the rows it sees, batch after batch, by the sphere around each draw; a batch is then one
  instanced call, whose vertex shader finds its row by the instance's place in the list. A
  skinned mesh's sphere holds those that each of its joints moves the mesh's to, so it is
  never too small, whatever the clip. 10,000 meshes of 8 kinds in 4 materials, a part of them
  in view, with the sun's shadows, take this much of the CPU's time a frame on an i9-14900HX,
  beside a call for each:

  | | A call for each | As it is | As it is, with no two alike |
  | --- | --- | --- | --- |
  | D3D12 | 4.9 ms | 1.4 ms | 3.6 ms |
  | Vulkan | 5.2 ms | 1.5 ms | 3.4 ms |
  | D3D11 | 7.9 ms | 1.6 ms | 7.2 ms |
  | OpenGL | 16 ms | 3.8 ms | 9.9 ms |
- **A mesh's levels are parts of one index buffer** (`src/render/mesh_detail.c`), made by
  collapsing edges in the order that quadrics say (`src/render/mesh_simplify.c`). Each frame
  every draw takes its level, by the nearest that the sphere around it comes to the camera.
- **The lighting pass** is one triangle over the view. Each pixel loads
  its depth, and where nothing was drawn writes the frame's clear color;
  elsewhere it rebuilds its place in the world through the inverse of the
  frame's clip transform, loops over the lights that may reach it (64 bytes
  each in the frame's uploads, read as a `ByteAddressBuffer` by bindless
  index), and adds the ambient light.
- **Which lights may reach a pixel** is worked out on the CPU
  (`src/render/light_grid.c`). The view is cut into 32 columns, 18 rows and,
  by depth, 32 slices, each a mask with a bit for each light whose range
  touches it, a narrow spot's by its cone; a pixel loops over the bits that
  its column, its row and its slice all have. The picture is the one that every light
  at every pixel gives. What is seen through is lit so too; what rays meet is
  lit by every light, since it may be out of view. So a light costs the pixels
  its range covers: keep ranges short.
- **After lighting**, what is not lit is drawn into the scene's light, as
  Unreal's translucency and sky are: the custom draws, with the scene's
  depth, and the sky behind everything.
- **Debug lines** are drawn over the tone-mapped image, so that their
  colors are as given and they are neither jittered nor blurred by what
  comes between. A line tested against depth loads the scene's depth at
  its pixel, scaled to the render's size, and is discarded where the scene
  is nearer.
- **Without bindless resources**, there is no raster lighting mode: meshes
  are drawn in one pass straight into the swap chain, lit by the default
  light with a constant ambient, as before it, materials in their base
  color factor, with no sky and no output transform.

## Resolution and anti-aliasing

The scene renders at a share of the [viewport's](#the-viewport)
resolution, the render scale, and temporal anti-aliasing (TAA) upsamples it
to the viewport's, as Unreal's TAAU does: the engine's own upscaler, always
there, which [other upscalers](#other-upscalers) stand beside. The canvas
and the debug lines are drawn at the output's resolution.

```c
tb_renderer_quality quality = TB_RENDERER_QUALITY_INIT; /* scale 1, TAA, 256 lights */
tb_renderer_quality_from_settings(&engine, &quality);   /* or from the graphics settings */
tb_renderer_set_quality(renderer, &quality);            /* from the next frame */

tb_renderer_camera_cut(renderer); /* the next frame does not follow from this one */

/* in a frame: what moves is named, so that its pixels are followed */
tb_renderer_set_object(renderer, ship_id);
tb_renderer_draw_model(renderer, &(tb_render_model_draw){.model = ship, .transform = place});
tb_renderer_set_object(renderer, 0);
```

**Jitter.** With TAA on, each frame's projection moves by a fraction of a
pixel, the points of Halton's sequence of bases 2 and 3 from its second
(its first is the pixel's corner), eight a cycle, as Unreal's default. The
custom draws are given the jittered projection, so that they line up with
the meshes; the lines are drawn without it.

**The temporal pass** runs at the viewport's size after the lighting and
the sky, before tone mapping, into one of two history textures
(`R16G16B16A16_FLOAT`), which the next frame reads:

- Each output pixel finds where its middle falls in the jittered frame, and
  weighs the 3x3 samples around it by their distance, in output pixels. Over a
  cycle each pixel gathers samples from all over its area, which smooths its
  edges and, from a frame rendered smaller, makes up the output's detail. The
  cycle is longer the fewer pixels are drawn: eight samples of each of the
  output's.
- **Motion** says where each pixel was in the last frame. The G-buffer pass
  writes it for every mesh, from where its object was, its vertices as they
  were skinned then, and the last frame's camera; the pass takes the motion
  of the nearest depth of the 3x3 texels around a pixel. Where no mesh was
  drawn, the sky or a custom draw, the camera's motion alone is followed,
  through this frame's unjittered clip transform and the last's.
- **Objects.** The renderer draws meshes as they are given each frame, so a
  caller says which draws are the same object from frame to frame, with
  `tb_renderer_set_object()`. A draw of no object is taken to have stood
  still; its history is held in check by the clamp below.
- **The history counts what it has gathered**, and a frame's share follows: a
  pixel just uncovered is filled at once, and one that has stood still changes
  little. What moves keeps a shorter history, since it is resampled every frame.
  It is read by Catmull and Rom's cubic, which blurs less than a bilinear sample,
  held to the samples beside it.
- **What was uncovered starts again.** A second texture keeps the depth and the
  motion of what each pixel showed: where that was nearer than expected, and
  moved otherwise, it covered what is seen now.
- **Detail that a frame's samples missed is kept**, such as a wire thinner than a
  pixel drawn. The averages around the pixel, in the frame and in the history,
  say whether anything changed: while they agree, the history stands; where they
  do not, it is **clamped** to the colors of the 3x3 neighborhood. A change that
  goes on the same way for a few frames, as a light's does, shortens it.
- Colors are weighed in YCoCg over one plus luma (Karis 2014), which keeps bright
  pixels from flickering.
- **The history is forgotten** when the viewport's size, the kind of projection
  or TAA itself changes, and on `tb_renderer_camera_cut()`. A frame without a history takes the jittered
  frame filtered bilinearly.

**Dynamic resolution** (`tb_renderer_quality::target_frame_rate`,
`graphics.dynamic_resolution`) holds a frame rate by drawing the scene smaller
than the render scale while the GPU takes too long, down to
`lowest_render_scale` (`graphics.lowest_render_scale`):

- It goes by the time the GPU took, averaged over ten frames, and leaves a tenth
  of each frame's time free. It goes down at once as far as is needed, and up a
  step of a twentieth of the output at a time, once there has long been room.
- The history is of the output's size and goes on through a change, so that
  nothing is seen of it but a little more or less detail. The histories of what
  rays trace are of the scene's size, and start again.
- It needs the GPU's clock (`tb_renderer_capabilities::dynamic_resolution`),
  which the D3D12, Vulkan and Metal backends have; the resolution is fixed elsewhere,
  and while an upscaler that was given runs.
- `tb_renderer_render_size()` says what the scene is drawn at.

**Sharpening** (`tb_renderer_quality::sharpening`, `graphics.sharpening`) takes
back the softness that TAA or an upscaler leaves, as the scene is tone mapped:
each pixel goes away from the average of the four beside it, and stays within
the darkest and the brightest of them, so that no edge gains an outline.

**Without TAA** the scene is not jittered, nor sharpened, and the tonemap pass filters it
bilinearly up to the viewport's size.

### Other upscalers

A `tb_upscaler` (`badger/upscaler.h`) is a table of functions that makes the
output's frame from the smaller one: a vendor's, or a program's own. A
renderer is given it, and a quality names it:

```c
tb_renderer_add_upscaler(renderer, &my_upscaler);
quality.upscaler = "mine";                        /* NULL: the engine's own; "auto": whichever runs */
quality.upscaler_mode = TB_UPSCALER_MODE_QUALITY; /* how far it upscales */
tb_renderer_set_quality(renderer, &quality);

tb_renderer_upscaler_status status = {0};
tb_renderer_upscaler_status_of(renderer, &status); /* which ran, or why not */
```

- **It takes the temporal pass's place**, and decides the size the scene is
  drawn at. It reads the scene's light, the depth, and the motion of every
  pixel, which a pass before it (`/Engine/Private/UpscalerMotion.hlsl`) fills
  in where no mesh was drawn, and writes a texture of the viewport's size.
- **The jitter's cycle is longer**, by the output's pixels to one drawn, so
  that each of the output's pixels has as many samples. Materials' textures
  are sampled at the level the output wants, and one sharper.
- **It starts with the first frame that names it** and is kept while the
  engine's own draws, so that switching back and forth costs nothing. It
  stops with its device, and starts again on the next.
- **One that cannot run is an unavailable capability.** The engine's own
  draws, by `render_scale` and `temporal_aa`; the renderer logs why once, and
  the status keeps it. An options menu asks
  `tb_renderer_upscaler_available()`, which starts nothing; and, of the others,
  `tb_renderer_latency_reducer_available()` and
  `tb_renderer_frame_generation_most()`.

An upscaler reaches the graphics API's own objects through
[`badger/rhi_native.h`](rhi.md#the-graphics-apis-own-objects).

#### NVIDIA DLSS

`tb_upscaler_dlss()` is NVIDIA's DLSS Super Resolution, by way of
[Streamline](https://github.com/NVIDIA-RTX/Streamline) 2.14.16. It runs on D3D12 on
64-bit Windows with a GeForce RTX, and is unavailable everywhere else, with the
reason. The application runner and the host give it to their renderers, so there
`graphics.upscaler`, `auto` by default, takes it where it runs; a program that makes
its own renderer adds it with `tb_renderer_add_upscaler()`.

**The engine carries none of NVIDIA's libraries.** It loads them, when DLSS is
first drawn with, from the `streamline` directory beside the executable, and
from nowhere else. Each must be signed by NVIDIA. In a source tree,

```sh
python tools/fetch_streamline.py
```

downloads NVIDIA's release (checked against the digest the script holds) and
keeps the libraries DLSS and [Reflex](#nvidia-reflex) need, with their licenses, in
`vendor/streamline`, which git ignores; the next build of the studio copies them
beside it. Where they are missing the engine's own upscaler draws.

A program that ships DLSS puts the same files in a `streamline` directory beside
its executable, and does what NVIDIA's license asks: read `nvngx_dlss.license.txt`
and `license.txt` there. Among other things it asks for NVIDIA's attribution, for
notice before a commercial release, and that the libraries are not
given out alone.

**Ray Reconstruction** takes DLSS's place where [rays are
traced](#ray-tracing), unless `ray_reconstruction` of the quality, or
`graphics.ray_reconstruction`, is off. It denoises the rays and upscales in one,
so the engine's denoisers are left out, and it is told of each pixel what its
surface sends on of the light about it and of what it reflects, its normal and
its roughness. It costs more of the GPU's time than DLSS and the engine's
denoisers do, and keeps more of the detail in reflections.
`tb_renderer_upscaler_status::denoised` says whether it ran; where its two
libraries (`sl.dlss_d.dll` and `nvngx_dlssd.dll`) are left out, the engine
denoises.

What to know of it:

- The first frame with DLSS starts Streamline, which takes over a second, and
  each change of the size drawn waits for the GPU.
- One renderer of a process runs it at a time. Another says so, and draws with
  the engine's own.
- `graphics.upscaler_mode=native` with it is DLAA: DLSS as anti-aliasing alone.
- With `custom`, the scale is the player's, which DLSS has no mode for, and the
  engine's own upscaler draws.

#### Apple MetalFX

`tb_upscaler_metalfx()` is the temporal scaler of Apple's MetalFX, which is part of
macOS 13 and later, so nothing is fetched or shipped for it. It runs through Metal, and
is unavailable everywhere else, with the reason. The application runner and the host
give it to their renderers.

**It is by name only** (`tb_upscaler::by_name_only`): `graphics.upscaler=metalfx`
draws with it, and `auto` leaves a Mac to the engine's own, which costs less and holds
a dynamic resolution. The two compared on an M1 Max, by the error of a picture from one
of 64 samples a pixel, of 255 (`upscale_quality` tests), and by the whole frame of the
courtyard's fair at 3840 by 2160:

| Scale | Upscaler | Still | Turning | Uncovered | Sun just dimmed | GPU time of the frame |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | the engine's own | 4.4 | 6.8 | 5.5 | 8.2 | 28.5 ms |
| 1 | MetalFX | 3.7 | 7.2 | 7.0 | 5.6 | 31.8 ms |
| 2/3 | the engine's own | 8.5 | 12.0 | 10.9 | 13.4 | 16.0 ms |
| 2/3 | MetalFX | 8.2 | 11.1 | 12.1 | 9.9 | 16.8 ms |
| 1/2 | the engine's own | 12.6 | 17.0 | 15.4 | 17.8 | 12.15 ms |
| 1/2 | MetalFX | 12.2 | 14.6 | 15.5 | 13.4 | 12.5 ms |

What to know of it:

- MetalFX is the better in motion and as the light changes, and the engine's own where
  something has just been uncovered.
- An Apple GPU enlarges by 3 at most each way, which is what `ultra_performance` asks.
- Dynamic resolution does nothing while it runs, as with any upscaler that was given.
- Its passes are not among the renderer's timed ones; the frame's time has them.

## Low latency

A frame that begins too early waits for the GPU with its input already read,
and shows it late. With low latency on, a frame begins when the GPU is about
to be free for it:

```c
tb_renderer_set_latency(renderer, TB_LATENCY_ON);
tb_renderer_wait_for_input(renderer); /* first in a frame: then read its input */

tb_renderer_latency_status status = {0};
tb_renderer_latency_status_of(renderer, &status); /* what runs, and how long a frame takes */
```

- **The engine paces frames on any GPU.** It reckons when the GPU will finish
  what it has, and how long the program takes to make a frame, and begins the
  next so that its work arrives as the GPU turns to it. A margin, which grows
  when a frame came too late, keeps the GPU busy. A GPU without timestamps is
  learned from when it finishes frames.
- **A vendor's library takes its place where one runs.** A
  `tb_latency_reducer` (`badger/latency.h`) is a table of functions, given with
  `tb_renderer_add_latency_reducer()`: it is told each place a frame comes to,
  and says when the next begins. One that cannot run is an unavailable
  capability: the engine paces, and the status says why.
- **The game loop's `begin` callback** is where a program with a loop waits;
  the application runner and the studio do so by themselves, in the mode
  `graphics.low_latency` names, which is `on` unless a player says otherwise.
  `boost` lets a vendor's library draw more power for a shorter wait.
- **The readout is from reading the input to the GPU finishing the frame**, in
  every mode. A display's own time comes on top, and so does the wait in the
  swap chain's queue with vsync on and a GPU faster than the display (#828).

### NVIDIA Reflex

`tb_latency_reflex()` is NVIDIA's, by way of the same Streamline as
[DLSS](#nvidia-dlss), and on the same terms: D3D12 on 64-bit Windows with a
GeForce, its libraries (`sl.reflex.dll` and `sl.pcl.dll`) fetched and never
carried, and `reflex.license.txt` to read before shipping them. The application
runner and the host give it to their renderers. A program that makes its own
renderer adds it with `tb_renderer_add_latency_reducer()`.

- **The driver decides when a frame begins**, from the places the renderer marks
  in every frame, and measures the frame itself: the readout is then the
  driver's, and not the engine's reckoning.
- **`boost`** keeps the GPU's clocks up while the CPU is the slower of the two.
- **NVIDIA's latency tools** learn which frame picked up the input they send, as
  long as the thread that draws is the one that reads the window's events.
- **Starting it takes a moment**, as starting DLSS does, at the first frame with
  low latency on. The two share what they start.
- **One that frames are drawn without is not started**: with
  `graphics.low_latency=off` from the beginning, nothing of NVIDIA's is loaded
  for it.

## Frame generation

A generator shows frames between the rendered ones, made on the GPU from the
two on either side. Motion is smoother, and the game no more responsive, as a
generated frame holds no new input:

```c
tb_renderer_set_frame_generation(renderer, TB_FRAME_GENERATION_2X);

if (menu_is_open) /* each frame of it */
{
    tb_renderer_hold_frame_generation(renderer);
}

tb_renderer_generation_status status = {0};
tb_renderer_generation_status_of(renderer, &status); /* what runs, or why not */
```

- **The engine has none of its own.** A vendor's is a `tb_frame_generator`
  (`badger/frame_generator.h`), a table of functions given with
  `tb_renderer_add_frame_generator()`. Where none runs, the rendered frames are
  shown, and the status says why.
- **It is handed the scene and the interface apart**: the picture before the
  canvas was drawn over it, and how far the canvas covers each pixel, so that
  text and menus are not bent by what moves behind them. It is handed the depth
  and every pixel's motion, too, which take temporal anti-aliasing or an
  upscaler. The two pictures are made only in a frame that generates.
- **It rests, and is kept, where there is nothing to make frames of**: in a
  frame `tb_renderer_hold_frame_generation()` was called for, for the first
  frames after the window's size or vertical sync changed, without temporal
  anti-aliasing, and in a window too small for the generator. `resting` in the status says which. The application runner and the
  studio hold it while their game is paused. A game holds it in a menu, a film
  or a loading screen of its own.
- **Turning it on or off makes the swap chain again**, as a vendor's shows its
  frames through it. That takes a moment, and is for the options menu.
- **Low latency is on while it runs**, whatever was asked for, as a generated
  frame holds the rendered one back.
- **It works at a design's own resolution too**, in the [viewport render
  mode](#the-viewport-render-mode): the scene and the canvas are scaled into the
  window apart, for the generator alone.
- **Two rates**: `rendered` and `shown` in the status count both kinds, and a
  program that reports its speed says which it means.

`graphics.frame_generation` is `off`, `2x` to `6x`, or `auto`, which makes as
many as the display can show. More than the generator can make is as many as it
can.

### NVIDIA DLSS Frame Generation

`tb_frame_generator_dlss()` is NVIDIA's, by way of the same Streamline as
[DLSS](#nvidia-dlss), and on the same terms: D3D12 on 64-bit Windows, its
libraries (`sl.dlss_g.dll` and `nvngx_dlssg.dll`) fetched and never carried. It
takes a GeForce RTX 40 or newer, and Windows' hardware-accelerated GPU
scheduling. The application runner and the host give it to their renderers. A
program that makes its own renderer adds it with
`tb_renderer_add_frame_generator()`.

- **It needs [Reflex](#nvidia-reflex)**, given to the same renderer, and says so
  where that does not run.
- **How many frames it makes is the GPU's to say.** A GeForce RTX 40 makes one
  between two, so that `3x` there shows as many as `2x`.
- **It makes them for the window in front alone.** Behind another window the
  rendered frames are shown, as they are for a moment after it starts.
- **It keeps to the display's rate.** With 2x on a display of 120 Hz, no more
  than 60 frames a second are rendered. A game that renders nearly as many
  frames as its display shows gains little from it, and answers its player
  later than without.
- **`auto` may make none**, where NVIDIA's library finds that they would not
  help.
- **Its work is not among the passes' times**: it runs as the frame is
  presented, after what the render graph measures. The readout of latency ends
  as the rendered frame is drawn, and the wait while the generated one is shown
  first comes on top of it.

### On a Mac

There is none. Apple's own (`MTLFXFrameInterpolator`, macOS 26) takes 11 to 13 ms of an
M1 Max's time for a frame of 4K, over a third of one at 30 a second, and 3.7 ms at 1080p.
The performance preset draws 60 real frames in 4K there, which answer the player sooner.
It is for a faster GPU (#882).

## High dynamic range

On a display in its HDR mode, frames can be shown in high dynamic range: lamps,
the sun and its reflections are brighter than the white of a menu, as they are
brighter than paper. `display.hdr` turns it on, `false` by default, or
`tb_renderer_set_hdr_output()`, with the nits of white and of the brightest:

```c
tb_renderer_set_hdr_output(renderer, &(tb_renderer_hdr_output){.enabled = true});
```

- **The levels are the display's** where they are left at 0: white is where the
  system shows it beside HDR, 203 nits where it does not say, and the peak is what
  the display says it can, or 1,000. `display.hdr_white` and `display.hdr_peak`
  are a player's own.
- **It is the same picture, with highlights.** Up to half of white the tone curve
  is that of standard range; from there it goes on to the peak, where standard
  range ends at white. The canvas looks as it does in standard range.
- **It follows the display.** A window moved to a display out of its HDR mode, or a
  mode turned off, goes back to standard range with the next frame, and on again
  when it can. Each makes the swap chain again. The engine never changes the
  display's mode, which is its owner's.
- **What cannot is said.** `tb_renderer_hdr_output_status_of()` tells whether it
  runs, at what levels, and why not; `tb_renderer_hdr_output_available()` whether
  to offer it. It runs on D3D12, D3D11, Vulkan and Metal, with the raster lighting mode or rays.
  OpenGL and the software renderer draw in standard range.
- **On the Steam Deck** gamescope shows it to a game that Steam starts, where the
  display takes it and the Deck's settings have it on. Its Vulkan layer says so, and
  only in the environment Steam gives; it does not say the levels, so they are 203 nits
  and 1,000 until a player sets them.
- **On a Mac** there is no mode to turn on: a display that can go past white, such as a
  MacBook Pro's, shows it once `display.hdr` is on. White is at 100 nits by macOS's
  count, however bright the display is set, and the peak follows that brightness: the
  dimmer the display, the more room above white.
- **A capture is in standard range**, what is brighter than white being white.

Everything is drawn into half floats encoded as sRGB is, past 1, so that what is
blended looks as in standard range. A last pass, `hdr output`, writes them into
the swap chain as HDR10: BT.2020 and PQ, ten bits a channel, which frame
generation takes too. The primitives are `tb_rhi_display_of()` and
`TB_RHI_COLOR_SPACE_HDR10` ([the RHI](rhi.md)).

## Brightness

`tb_renderer_quality::brightness`, which `display.brightness` sets, is a player's own: from
0.5 to 2, and 1 as the game was made. It is for a display or a room too dark or too bright
for the picture, where the [exposure](#exposure) is the game's. What is shown, encoded as
sRGB is, is raised to a power of one over it: black and white stay, and what is between
grows brighter or darker, the interface with the scene.

At 1 it costs nothing. At any other a frame is drawn into a texture, and a last pass writes
it into the swap chain; the values between are those of 8 bits a channel, so a dark, smooth
gradient made much brighter shows its steps. In high dynamic range the pass that writes
HDR10 does it, and what is brighter than the interface's white is left as it is.

## Color vision

`tb_renderer_quality::color_vision`, which `accessibility.color_blind_mode` sets, corrects
all that is shown for a player who does not tell red from green (protanopia and
deuteranopia) or blue from green (tritanopia). What they do not see of a color, by the
simulation of Machado, Oliveira and Fernandes (2009), is moved into what they do: a red and a
green that looked alike come to differ in blue. Grays, and so most text, stay.
`color_vision_strength`, `accessibility.color_blind_strength`, says how much of it is made.

It is a matrix in linear light, in the same last pass as the [brightness](#brightness), and
costs nothing where it is off. It helps with colors that carry a meaning; a game that says
the same with a shape or a word too serves more players.

## Flashing

`tb_renderer_quality::reduce_flashing`, which `accessibility.reduce_flashing` sets, holds back
what flashes, for a player whom that harms. A flash is what
[WCAG 2.2](https://www.w3.org/TR/WCAG22/#three-flashes-or-below-threshold) calls one: the
picture rises and falls by a tenth of white's luminance or more, or turns to a saturated red
and back. The guideline allows three in any second, and this at most two.

- **Each part of the picture is judged by itself**, in a grid of 16 by 9 cells, each about a
  quarter of the area the guideline lets flash as it likes.
- **A cell has one flash to spend, and gets another in a second.** A cut, a door that opens
  and a single explosion are shown as they are drawn; a strobe is shown once a second.
- **What is held back stays near the last frame shown.** A cell goes only so much of the way
  to the frame drawn that it rises by less than a tenth. What stands still beside a strobe is
  not changed, and what moves there may trail until the cell has its flash again, a second at
  most.
- It is made after the [brightness](#brightness) and the [color vision](#color-vision), of
  what is shown, the interface with the scene. A [frame generator](#frame-generation) rests
  while it is on.

It costs two small passes and one of the output's size, and nothing where it is off. It is a
help and not a certificate: a flash that covers a part of a cell counts for that part, and a
game is still tested by its makers.

## Quality and profiles

A `tb_renderer_quality` holds what the quality settings set, as Unreal's
scalability groups set console variables: the render scale (0.25 to 2),
TAA, the most lights shaded a frame (the directional lights first, then
the nearest to the camera), reflections of the sky (without, the
specular takes the ambient light the surface faces), shadows, and
[ambient occlusion](#ambient-occlusion).
`tb_renderer_quality_from_settings()` reads them from the engine's
settings:

| Setting | Renderer value |
| --- | --- |
| `graphics.upscaler_mode` | the render scale: `native` 1, `quality` 2/3, `balanced` 0.58, `performance` 1/2, `ultra_performance` 1/3, `custom` `graphics.render_scale` |
| `graphics.anti_aliasing` | TAA when `taa`, or whenever the render scale is below 1, since the engine's upscaler is TAA |
| `graphics.texture_quality` | the most texels a side of a texture made with mipmaps from then on (`texture_side`), a larger one being halved until it fits: 512, 1024, 4096, or any |
| `graphics.particle_quality` | the part of an effect's [particles](#particles) that are drawn: 0.35, 0.65, 1, 1 |
| `graphics.water_quality` | reflections of the screen in what is [seen through](#what-is-seen-through), by the places a ray looks: none, 12, 24, 48; none where `graphics.reflection_quality` is `low` |
| `display.brightness` | [the brightness](#brightness) of all that is shown |
| `accessibility.color_blind_mode`, `accessibility.color_blind_strength` | [the correction of colors](#color-vision) of all that is shown |
| `accessibility.reduce_flashing` | [the limit on flashing](#flashing) of all that is shown |
| `graphics.light_quality` | lights: 16, 64, 256 or 1024 |
| `graphics.reflection_quality` | reflections of the sky, unless `low`, and of the screen, by the places a ray looks: none, 12, 24, 48 |
| `graphics.directional_occlusion_quality` | ambient occlusion, by the directions looked along and the places each way: none, 1 by 4, 2 by 4, 4 by 6 |
| `graphics.volumetric_quality` | [beams of light in fog](#fog), by the slices of cells the view is cut in: none, 24, 48, 64 |
| `graphics.geometry_quality` | [levels of detail](#levels-of-detail), by how many pixels one may be off: 3, 1.5, 1, 0.5 |
| `graphics.decal_quality` | [decals](#decals), by how many pixels across the smallest drawn is: 32, 16, 8, 3 |
| `graphics.shadows` | shadows, or none |
| `graphics.shadow_quality` | the sun's shadows, by the pixels a side of each cascade and how far they reach: 1024 to 40 m, 1536 to 70 m, 2048 to 100 m, 4096 to 150 m; and those of point and spot lights: 8 and 16 lights in a texture of 2048, 32 and 64 in one of 4096 |
| `graphics.upscaler` | which upscaler draws: `auto` is the first given to the renderer that runs, or the engine's own; `native` is the engine's own; `dlss` is [NVIDIA's](#nvidia-dlss); `metalfx` is [Apple's](#apple-metalfx), by name only; the engine's own stands in for one that cannot run, and for `fsr` and `xess`, which are not written |

**Presets.** The engine's [graphics presets](settings.md#graphics) set a frame rate
and most of the above together: performance, balanced and quality. The software renderer
is asked for a third of their rates.

**Profiles.** The renderer takes what its profile allows of the quality
asked. A device whose GPU runs on the CPU (WARP) takes the low
profile by itself, as the author's CPU fallback: at most half the output's
resolution, filtered up, with no TAA, reflections, shadows, beams in fog or ambient occlusion
and 16 lights
at most,
so that a software adapter still draws a playable frame. A device without
bindless resources is low too, without the raster lighting mode.
`tb_renderer_options.profile` asks for full or low instead: tests of the
full path on WARP ask for full. `tb_renderer_capabilities_of()` says which
profile the renderer took, what it allows, and why; the renderer logs the
same, at `info`, when it is made. None of it is fatal: a missing capability
is reported and worked around, never an error.

## Debug drawing

`tb_debug_line`, `tb_debug_box`, `tb_debug_sphere`, `tb_debug_grid`,
`tb_debug_axes` and `tb_debug_arrow` add lines to the frame from any thread,
tested against depth or, with `TB_DEBUG_ON_TOP`, drawn over everything.

`tb_debug_text` adds a label at a point in the world, from any thread: at
the end of the frame each point is projected by the frame's camera, and its
text is drawn by the canvas centered on it, on the highest layer, over
everything, at the window's display scale. Labels are drawn in the font
`tb_renderer_set_debug_font()` chooses, at a size in logical units; until
one is chosen, in the font of the UI role of the engine's font catalog
([fonts](fonts.md)) at 14 units, opened the first time a label is drawn. A
build that carries no fonts (`TB_EMBED_FONTS=none`) draws no labels until a
font is chosen. A point behind the camera has no label.

```c
tb_renderer_set_debug_font(renderer, font, 14.0f);
/* each frame */
tb_debug_text(renderer, enemy_position, TB_TEXT("enemy 3: patrolling"),
              (tb_vec4){1, 0.9f, 0.5f, 1});
```

## 2D: the canvas

`badger/canvas.h` draws 2D over a frame, as Unreal's Canvas and Godot's
CanvasItem do: rectangles, rounded rectangles, circles and lines, filled or
outlined; images and sprites. A game's interface and a 2D game draw through
it alike.

```c
uint8_t pixels[64 * 64 * 4] = {0};
tb_image_fill_checkerboard(pixels, sizeof(pixels), 64, 64, 8, (tb_vec4){1, 1, 1, 1},
                           (tb_vec4){0.2f, 0.2f, 0.2f, 1});
tb_image *const checker = tb_image_create(
    renderer, &(tb_image_desc){.width = 64, .height = 64, .filter = TB_IMAGE_NEAREST}, pixels,
    sizeof(pixels));

if (tb_renderer_begin_frame(renderer, &camera, clear))
{
    /* the 3D scene ... */
    const tb_canvas_view ui = tb_canvas_view_logical(renderer);
    tb_canvas_set_view(renderer, &ui);
    tb_canvas_fill_rounded_rect(renderer, (tb_canvas_rect){16, 16, 240, 64}, 8,
                                (tb_vec4){0, 0, 0, 0.6f});
    tb_canvas_set_layer(renderer, 1);
    tb_canvas_draw_sprite(renderer, &(tb_canvas_sprite){.image = checker,
                                                        .source = {0, 0, 16, 16},
                                                        .position = {48, 48},
                                                        .size = {32, 32},
                                                        .pivot = {0.5f, 0.5f},
                                                        .rotation = tb_radians(30.0f),
                                                        .tint = {1, 1, 1, 1}});
    (void)tb_renderer_end_frame(renderer);
}
```

**Where.** The canvas is the frame's last pass, `canvas`, after the scene
and the debug lines on top: it keeps what they drew (`TB_RHI_LOAD_KEEP`)
and blends over it.

**Coordinates.** The origin is the view's top left, x to the right and y
down, as windows, interfaces and image editors have it; the 3D world's Y
up does not apply. Rotations are radians, clockwise on the screen, around a
sprite's pivot (a fraction of its size: (0, 0) its top left, (0.5, 0.5) its
middle).

**Scale.** A `tb_canvas_view` turns units into pixels: `pixel = origin +
scale * unit`, and clips to a rectangle of pixels. Each frame begins in
pixels; a view applies to what is drawn after it, so one frame can mix
them.

| View | One unit is | For |
| --- | --- | --- |
| `tb_canvas_view_pixels()` | a pixel | tools, pixel-exact work |
| `tb_canvas_view_logical(renderer)` | the window's content scale in pixels (1.5 at 150%) | interfaces, which keep their size on every display |
| `tb_canvas_view_viewport(&viewport)` | the [display policy's](display.md) design unit, in the viewport, clipped to it | an app's own drawing, which follows its design resolution |
| `tb_canvas_view_fit(w, h, 320, 180, true)` | a whole number of pixels, letterboxed in the middle | pixel art at a fixed resolution |
| `tb_canvas_view_fit(w, h, 1920, 1080, false)` | any scale that fits, letterboxed | a 2D game at a design resolution |

`tb_canvas_view_from_pixels()` goes the other way, from the mouse to the
canvas. `tb_renderer_size()` gives the frame's pixels. A view stretched one
way more than the other, as `ignore` stretches the design's units, gives
its pixels a unit each way in `stretch`; text, and the radii and widths of
shapes, keep `scale`, so text is never squashed.

**Layers.** `tb_canvas_set_layer()` sets the layer of what is drawn after,
any `int32_t`; higher layers are over lower ones, and within a layer, later
is over earlier. Each frame begins on layer 0.

**Blending and color.** Colors are RGBA from 0 to 1, straight alpha, given
to the frame as they are. The canvas blends premultiplied (`ONE`,
`ONE_MINUS_SOURCE_ALPHA`): colors are premultiplied as they are drawn, and
an image's pixels when it is uploaded, unless `tb_image_desc.premultiplied`
says they are already. Premultiplied alpha filters without dark fringes and
lets text and additive glow share one blend later.

**Anti-aliasing.** Shapes are quads whose pixel shader measures the
signed distance to a rounded box's edge, in pixels, and covers each pixel
by `saturate(0.5 - distance)`: a pixel of smoothing at any scale, rounded
corners for nothing, outlines as a band of that distance. A shape's quad
grows by a pixel on every side for the smoothing. Edges on whole pixels
stay crisp. Images and sprites are not smoothed at their edges; a sprite
sheet read with `TB_IMAGE_LINEAR` may bleed from neighboring frames, which
`TB_IMAGE_NEAREST` at whole scales does not.

**Nine-slice panels.** `tb_canvas_draw_nine_slice(renderer, &slice, rect,
tint)` draws an image cut by four insets (`tb_canvas_nine_slice`), as
Godot's `StyleBoxTexture` and Unity's sliced sprites do: the corners at
their size, the edges stretched along their length, and the middle both
ways, so that a frame or a button of any size keeps its borders. The
insets are texels of the image, or of a `source` rectangle within it, as a
sprite sheet's frame; the borders are drawn `inset * scale` units wide, so
they keep their size in units at any view's scale. Every edge of a slice
lands on a whole pixel, and slices share their edges, with neither gap nor
overlap. With `whole_pixels`, a texel of a border is a whole number of
pixels, the most that fits `scale` units and at least one: pixel art stays
even at 125% as at 200%. Borders wider than the rectangle shrink together
to fit it, and a `hollow` panel leaves its middle out.
`tb_canvas_nine_slice_layout()` gives the slices without drawing them, for
interfaces that build their own commands, as the [GUI](gui.md#styles) does.

**Text.** `tb_canvas_draw_text(renderer, font, text, size, position, color,
options)` draws UTF-8 laid out by the font module ([fonts](fonts.md#laying-out-text)),
its box's top left at `position`, in the canvas's units:

```c
const tb_font_layout_options wrapped = {.wrap_width = 240, .align = TB_FONT_ALIGN_CENTER};
tb_canvas_draw_text(renderer, font, TB_TEXT("Press Start"), 16.0f, (tb_vec2){32, 32},
                    (tb_vec4){1, 1, 1, 1}, &wrapped);
const tb_vec2 size = tb_canvas_measure_text(renderer, font, TB_TEXT("Press Start"), 16.0f,
                                            &wrapped);
```

- **Crisp at any scale.** Text is laid out at `size` times the view's scale
  in pixels, not drawn at one size and scaled: 16 units in a logical view
  is a 24-pixel font at 150%. Each glyph's bitmap lands on whole pixels and
  each baseline on a whole row; the pen's fraction of a pixel is kept by
  the atlas's four subpixel bins.
- **Pixel fonts** (`pixel_size` in the options) are drawn aliased at the
  whole multiple of their size nearest `size` times the view's scale, on
  whole pixels: in a `tb_canvas_view_fit(..., true)` view of a pixel-art
  game, a font of 8 pixels at 8 units is a square of the view's pixels for
  each of the font's.
- **Measuring.** `tb_canvas_measure_text` gives the widest line and the
  lines' height in the view's units, as drawing would lay them out.
- **Fonts' lifetimes.** A font drawn with stays open until the frame ends.
  Before closing one, call `tb_canvas_forget_font`, outside a frame: the
  atlas keeps glyphs by their font's address.

**Images** are RGBA, 8 bits a channel, made from pixels in memory
(`tb_image_create`), changed in regions (`tb_image_update`, submitted at
once, seen by the frame being drawn), and read nearest or linear. Asset
loaders come later; for now `tb_image_fill_checkerboard`,
`tb_image_fill_gradient` and `tb_image_fill_noise` make pixels for samples
and tools.

### How it draws

The quads of a frame are drawn in runs: each run of quads, in the order
they are drawn, that share an image and its filter is one draw, of an
instance for each quad, whatever their layers or shapes. A frame of text
and solid shapes is a few draws, as the glyphs share the atlas and every
solid quad samples one white pixel:

- At the end of the frame the quads are sorted by a key of their layer
  and their place in the order drawn, and written to the frame's upload
  buffer: 96 bytes each, in pixels already (corner, two edges, radius,
  outline, texture coordinates, premultiplied color, clip rectangle, and
  the bindless indices of its texture and sampler). In the viewport render
  mode, the quads of the viewport's target come first, and are drawn into
  it in a draw of their own, before the upscale; the frame's after it.
- The vertex shader reads its quad from that buffer as a
  `ByteAddressBuffer` from `ResourceDescriptorHeap`, by `SV_InstanceID`,
  and its corner by `SV_VertexID`: there is no vertex buffer.
- The pixel shader samples the run's image through
  `ResourceDescriptorHeap` and `SamplerDescriptorHeap`, by the indices the
  run's push constants hold; a solid quad samples a white pixel, so no
  quad branches on whether it has an image. Every index a draw reads is
  the same for the whole draw, which is what D3D11, whose shaders reach
  resources by registers, can bind (see
  [Compiling for D3D11](shaders.md#compiling-for-d3d11-dxbc)).

Views and clips are applied on the CPU, so changing them does not split
a run.

**Glyphs** are quads too. The renderer keeps a glyph atlas
(`tb_font_atlas`, 1024 pixels a side unless `tb_renderer_options.glyph_atlas_size`
says otherwise) and its image on the GPU as an `R8_UNORM` texture. A text
quad samples it nearest, each texel on one pixel, and its pixel shader
multiplies the quad's premultiplied color by the texel's first channel,
the glyph's coverage. At the end of each frame, before the canvas pass:

1. Labels are laid out and drawn.
2. If the atlas cleared partway through the frame, because a glyph did not
   fit, the frame's glyphs placed before are asked for again, and their
   quads' texture coordinates patched. Asking may clear it again when the
   frame's glyphs do not all fit together; after three tries, those still
   missing are given no color, and counted as dropped.
3. The atlas's changed rectangles (`tb_font_atlas_get_dirty`) are packed
   into one staging buffer and copied to the texture by one command list,
   submitted before the frame's, and the list of changes cleared. A frame
   that draws only glyphs it drew before copies nothing. The frame's uploads (16 MiB) hold about 170,000 quads beside the
meshes' constants; past that, the last in order are dropped, and
`tb_canvas_stats_of()` counts them. A device without bindless resources
(below Shader Model 6.6 or resource binding tier 3) draws no 2D, and the
statistics say so.

## Shaders

The renderer's shaders are the engine's own files, `shaders/Engine/Private/*.hlsl`
in the source tree, which the engine library carries
(`tb_shader_engine_loader()`). The build compiles each one that
`shaders/Engine/Shaders.manifest` lists ahead of time, into the shader library
of each backend that needs compiled shaders: `bin/Shaders/d3d12.tbsl` and
`bin/Shaders/d3d11.tbsl` on Windows (see
[badger-shaderc](shader-cache.md#badger-shaderc)). The renderer
finds each shader as `tb_shader_compile_cached()` does:

1. in the library of its device's backend, `Shaders/<backend>.tbsl` in the
   VFS that `tb_renderer_options::shader_vfs` names, by the key of its
   sources: a shipped game needs no compiler for these;
2. in the shader cache that `shader_cache` names, by the key of its sources
   and of the compiler loaded;
3. else it compiles it, through DXC to DXIL for D3D12 or through
   D3DCompiler to DXBC for D3D11, and keeps it in the
   cache, unless `shader_library_only` is set, as `shaders.runtime_compile`
   off asks of a shipped game: then a shader the library lacks makes
   `tb_renderer_create()` fail, saying which.

Without its compiler, a backend draws with the library alone; with neither, the renderer
is unavailable, and says why. The null backend runs no shader, and only checks
each one.

**Adding a shader** is a file under `shaders/Engine/Private/`, a line of the
manifest for each of its entry points, and a call of `tb_renderer_shader()` or
`tb_renderer_pipeline()` that names its path with no source. A call that
passes its source as text, as a game's own shaders may, compiles at run time
the same way, but no library holds it.

## Not yet

- Dual-quaternion skinning, more than four joints a vertex, and normals of non-uniformly
  scaled joints (transformed by the inverse transpose).
- Skinning on the CPU across the job system's workers, rather than on the
  thread that renders.
- Clouds and atmosphere, and light from the surroundings captured at places in a scene.
- High dynamic range on OpenGL.
- Dynamic resolution where the GPU is not timed or a vendor's upscaler
  runs (#850), and FSR and XeSS as [upscalers](#other-upscalers).
- Precomputed tangents, and streaming of mip levels.
- Levels of detail of skinned meshes, and levels made ahead of time.
- Textures compressed ahead of time, and compressed light (BC6H).
- Debug drawing that lasts more than one frame.
- Images with rounded or smoothed edges, gradients and polygons in 2D;
  a 2D pass into targets other than the frame, and 2D in the world.
- Text that scales and turns in 3D (signed distance fields), outlines and
  shadows of text, and markup within a string.
