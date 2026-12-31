# The render hardware interface

`badger/rhi.h` is the one interface the renderer draws through, whichever
graphics API runs underneath. It is shaped after the explicit APIs (D3D12,
Vulkan and Metal), as Unreal's RHI is, and each backend implements it behind
a function table. See [the rendering section of the vision](../AGENTS.md#rendering)
for the backends planned on each platform.

```c
tb_rhi_device *device = NULL;
tb_rhi_error error = TB_RHI_ERROR_INIT;
if (tb_rhi_device_create(&(tb_rhi_device_options){.backend = TB_RHI_BACKEND_AUTOMATIC},
                         &device, &error) != TB_RHI_OK)
{
    report(error.message); /* "no backend of Linux can make a device; ..." */
}
```

## Backends

| Backend | Status |
| --- | --- |
| `null` | Accepts every call and draws nothing, as Unreal's null RHI does: for servers, tools, and tests of what sits above the RHI. Buffers keep their bytes, and the GPU finishes each submission at once. |
| `d3d12` | Windows. Direct3D 12 through its COM C bindings, with `d3d12.dll` and `dxgi.dll` loaded at run time. Bindless where the device has Shader Model 6.6 and resource binding tier 3; the debug layer, its messages written to the log, with validation; flip-model swap chains that tear without vsync where the system allows, and show their images unscaled, so that a window dragged larger never stretches the last frame. Tested on WARP. |
| `d3d11` | Windows, for GPUs and drivers without D3D12. Direct3D 11 through its COM C bindings, with `d3d11.dll` and `dxgi.dll` loaded at run time, at feature level 11_0 or 11_1. It imitates the explicit model (see [D3D11](#d3d11-what-it-imitates)): its own command lists, replayed when they are submitted; bindless resources for heap indices the same for a whole draw; constants copied into constant buffers of its own. Flip-model swap chains as D3D12's; the debug layer, its messages written to the log, where it is installed. Tested on WARP. |
| `metal` | macOS. Draws and presents the studio using the cooked Metal shaders. See [Metal on macOS](#metal-on-macos). |
| `opengl` | Native raster device on Windows (WGL), Linux (Wayland and X11) and macOS (Cocoa), using cooked GLSL shaders. |
| `vulkan` | Windows and Linux, and the Steam Deck's native path. Vulkan 1.3 through `vulkan-1.dll` or `libvulkan.so.1`, loaded at run time, with the compiler's own SPIR-V. Bindless through descriptor indexing; validation where its layer is installed. Presents to Win32, Wayland and X11 windows. See [Vulkan](#vulkan-on-windows-and-linux). |
| `software` | Every platform. Draws on the CPU with no graphics API, on every core, with the engine's shaders as C built into the engine. See [the software renderer](#the-software-renderer). |

### OpenGL on Windows

Select WGL with `badger --renderer=opengl`. Automatic selection prefers D3D12
and D3D11. WGL requests a 4.6 core context and falls back to 4.1. Both use the
20 cooked GLSL raster entries in `Shaders/opengl.tbsl` and CPU skinning and
mip generation. The engine loads opengl32.dll and gdi32.dll from System32.
A driver that only supports legacy OpenGL reports the missing core profile.

Resources are staged on a hidden drawable. On attachment WGL creates a child
window with its own double-buffered pixel format. The game keeps its top-level
window, focus and input across a switch to or from Direct3D. Resizing matches
the child to the client area. The driver controls pacing when swap control is
unavailable. For driver diagnostics, `TB_OPENGL_DRIVER` accepts the absolute
path to a standalone WGL driver. Use `--software` to exercise software
adapters, including WARP when the game switches to Direct3D.

WGL cannot choose an adapter. On a laptop with hybrid graphics, NVIDIA
Optimus and AMD switchable graphics run OpenGL on the integrated GPU unless
the executable exports `NvOptimusEnablement` and
`AmdPowerXpressRequestHighPerformance`. The build links
`src/platform/win32/gpu_preference.c`, which exports both, into each of the
project's executables (`cmake/GpuPreference.cmake`), so OpenGL draws on the
GPU Direct3D's high-performance adapter names. A game that consumes the SDK
exports the same pair from its own executable; in a DLL the drivers ignore
them.

The window system makes the process per-monitor DPI aware, not only its own
thread. A vendor driver can size its back buffer on a thread of its own, and
a thread that saw logical pixels would have the compositor stretch every
frame by the display scale.

With validation, WGL asks for a debug context, and the driver's
`GL_KHR_debug` messages are written to the log: errors and undefined behavior
as errors, other high- and medium-severity reports as warnings, and
performance notes as information. Vendor drivers report where they move a
buffer's memory as they learn how it is used, which is not misuse.

### OpenGL on Linux

`badger` selects OpenGL with `--renderer=opengl` or `auto`. It uses desktop EGL on
Wayland and X11, with GLX as the X11 fallback. For driver diagnosis set
`TB_OPENGL_X11=egl` or `TB_OPENGL_X11=glx` to force one X11 transport.
The adapter requests OpenGL 4.6 first, then the 4.1 raster baseline. Both run the same GLSL
410 raster pipeline. Compute-based skinning and mip generation use their
CPU implementations. The Linux game carries `Shaders/opengl.tbsl`.
With validation, EGL and GLX ask for a debug context, and its
`GL_KHR_debug` messages are logged as on Windows.

A driver without a 4.1 core context is an unavailable capability. The
Raspberry Pi 5's V3D offers desktop OpenGL 3.1 and OpenGL ES 3.1, so the
renderer says `OpenGL: desktop GL 4.1 or later required (found 3.1 Mesa …
on V3D 7.1.7.0)`, and the tests that need a context skip with that message.

RHI clients use `tb_rhi_device_create_for_window()` to create a presenting device. The window system owns the display connection and must outlive the
device. Offscreen devices can use surfaceless EGL. A replacement device can
stage resources before acquiring the existing window. Each context restores
the previous native binding on exit. The adapter loads versioned system
libraries at runtime, including `libwayland-egl.so.1` for Wayland drawables.
GLX uses swap control where the server advertises it; otherwise the server
controls presentation pacing.

**Timestamps**, here and on Windows, are queries of OpenGL's own clock, in nanoseconds,
each moved to its buffer when the CPU reads that.

**What a submission costs** is mostly calls to the driver, so the backend, on every
system, makes few. The push constants of all a submission's draws go up at once, in one
buffer that each draw binds a part of. Upload memory lives in the CPU's memory, and what
was written of it goes up as a submission begins. Constant buffers keep a copy there too:
an index read from one names the texture a draw binds, and asking the GPU for it would
wait for all it has yet to do. Framebuffers are kept while their textures live, and what
is bound already is not bound again. A submission ends with a fence, and nothing waits for
it but `tb_rhi_wait()`. The driver is asked for errors once a submission, or, with
validation, after every command, which names the one that failed and is slower.

### OpenGL on macOS

The Mac adapter loads CGL and GL entry points from the system OpenGL
framework through `tb_library`. It requests a 4.1 core context. A caller
enters it on one thread and restores the previous context before releasing
it. An offscreen test compiles GLSL 410 vertex and fragment shaders, draws a
triangle to RGBA8, and checks pixels inside and outside the triangle.

For windowed drawing, the adapter wraps the same CGL context in an
`NSOpenGLContext`, enables backing-pixel resolution on the content view,
and swaps the double-buffered drawable. Detaching restores the view’s
resolution preference. A second test releases a Metal swap chain, checks
the pixels OpenGL drew into that window, then presents through Metal again.

Run the driver checks with `ctest --preset debug -R rhi_opengl --output-on-failure`.
The test skips when the machine cannot supply a core context. Metal remains
the default on macOS. The OpenGL RHI records independent command lists and
submits raster passes on its native context. The shader compiler cooks the
20 raster entries from the engine manifest as GLSL 410. It binds resources
whose indices are uniform across a draw. Skinning and mip generation run on
the CPU on this backend, including color-space filtering and normal
renormalization. Compute pipelines are unavailable.

At a frame boundary, `tb_renderer_switch_device()` opens an explicitly named
destination, restores scene assets from their CPU descriptions, and rebuilds each
active pipeline from the destination's cooked shader library. A destination
that makes mipmaps in a compute pass makes them so even when the source made
them on the CPU, as OpenGL does: it loads the pass from its own library, so a
round trip through OpenGL returns the image the game drew before. It releases the
source swap chain only after staging succeeds. If the destination cannot attach,
the source reacquires the window and can draw the same scene again. A successful
switch starts fresh frame submissions, glyph uploads and temporal history.
Renderer-owned meshes, materials, images and lights keep their game handles.
Callers release extra swap chains and raw resources before switching and reacquire
the borrowed device and graph afterward.

Players can switch the running game in **Options → Graphics**.

**Checking a change of the device.** `tb_renderer_check_device()` proves that
a change keeps what the renderer draws: it draws a frame through the caller's
function, makes the change (recreate, switch to a backend and back, stage the
scene on a second device, or lose the device and recover it), draws the frame
again, and compares the two with temporal anti-aliasing off. A switch also
draws the frame on the destination and reports how near it is to the first;
the play tests hold it to one pixel in 200, except on Apple's software OpenGL,
whose background differs from Metal's (#566). Hardware requires an exact
return image. Apple's software
OpenGL renderer varies even on repeat draws of a frozen scene; after a switch
back to it, the comparison permits at most one pixel in 10,000 to differ by
over four levels and a mean absolute channel difference of 0.05 on the 0–255
scale. badger makes the check at a demo's first pause with
`--switch-renderer-on-pause=NAME`, `--recreate-renderer-on-pause`,
`--stage-scene-on-pause` or `--lose-device-on-pause`, prints the frames'
hashes, and fails unless they match; the play tests (`metal_play_test.py`,
`windows_gl_play_test.py`, `linux_gl_play_test.py`) run it on every backend,
and CI runs them on the extracted exports.

## Choosing a backend

The `graphics.renderer` setting names the backend, or `auto`
([settings](settings.md#graphics)); badger's `--renderer=NAME` is a shorthand
for it. `tb_engine_settings_device_options()` turns the setting into a
device's options:

```c
tb_rhi_device_options options = {.log = log, .validation = developer};
tb_engine_settings_device_options(&engine, &options);
tb_rhi_device_create(&options, &device, &error);
```

Each platform lists the backends that belong on it in its order of
preference, in a source the build selects as it selects the platform adapter
(`src/rhi/win32/rhi_backends.c` and its siblings), so shared code holds no
platform's order:

| Platform | Order of preference | Written |
| --- | --- | --- |
| Windows | D3D12, D3D11, Vulkan, OpenGL, software | All |
| Linux and the Steam Deck | Vulkan, OpenGL, software | All |
| macOS | Metal, OpenGL, software | All |
| Any other | software | All |

The null backend is in no list: every platform has it, and `auto` never
takes it. The three outcomes of [the platform model](../AGENTS.md#three-outcomes-never-confused)
are kept apart:

- **`auto`** tries the list in order, passes over each backend that is not
  written yet or that is unavailable on this machine (no GPU, no driver, a
  library missing), and takes the first that makes a device. The options'
  log says why it passed over each, and which it used:
  `d3d12 is unavailable: ...`, `using
  d3d12 on NVIDIA GeForce RTX 4090, as graphics.renderer auto chose`. When
  none can, the result is `TB_RHI_UNAVAILABLE`.
- **A backend named outright** is the only one tried. Unavailable on this
  machine, it is `TB_RHI_UNAVAILABLE` with the reason, and the caller decides
  whether to try `auto`.
- **A backend named outright that the platform does not build, or has not
  written yet,** is "not implemented": `tb_fatal()` ends the process, naming
  the backend, the platform and the next step: `rhi: tb_rhi_device_create:
  the metal backend is not implemented on Windows, which does not build it; set
  graphics.renderer to auto, or run with --renderer=auto`.

## Objects and handles

| Object | Made by | What a shader reaches it by |
| --- | --- | --- |
| Buffer | `tb_rhi_buffer_create` | `tb_rhi_buffer_index` (read), `tb_rhi_buffer_storage_index` (write) |
| Texture | `tb_rhi_texture_create` | `tb_rhi_texture_index` (sample), `tb_rhi_texture_storage_index` and `tb_rhi_texture_storage_mip_index` (write a level) |
| Sampler | `tb_rhi_sampler_create` | `tb_rhi_sampler_index` |
| Shader | `tb_rhi_shader_create` | — |
| Pipeline | `tb_rhi_graphics_pipeline_create`, `tb_rhi_compute_pipeline_create` | — |
| Swap chain | `tb_rhi_swap_chain_create` | its images are textures |

Objects are named by handles, a slot and a generation, not by pointers. The
device keeps each object's description apart from the backend, so that every
object is rebuilt on another backend while the game's handles stay valid. A destroyed object's handle is stale at once, and
its slot is reused under a new generation, so a stale handle never names
another object. Using one is a contract violation caught in every build.

**Lifetimes.** Destroying an object takes its handle away at once; the
backend's object, and its bindless indices, go when the GPU has finished
every submission made up to then. Destroy an object only after submitting
the command lists that use it. A shader handle can go as soon as its pipelines
are made. Each pipeline retains the compiled bytes, entry point and debug name
of each stage. Pipelines using the same shader share one copy. A graphics
pipeline also owns its input attributes and their semantic names, so the
caller can release those arrays and strings after creation.

### Rebuilding a pipeline on a second device

Create portable shader stages with `tb_rhi_shader_create_compiled` from
`badger/rhi_shader_library.h`. Pass the exact compile request and the
compiled bytes. Each pipeline retains the stage's virtual path, entry point,
and library keys for the same permutation on Metal, D3D11 and D3D12. The
renderer uses this path for its built-in shaders. The source files and shader
handles can be released after pipeline creation.

`tb_rhi_pipeline_create_from_library` takes a live pipeline, a destination
device and its open shader library. It resolves every stage before creating
a graphics or compute pipeline on the destination. The new pipeline owns
its code and graphics state and survives closing the library or destroying
the source device. A missing variant returns `TB_RHI_UNAVAILABLE` with its
backend, path, entry and stage. A pipeline created from raw native shader
bytes also reports unavailable. The source pipeline remains usable if lookup
or native pipeline creation fails. The caller owns the destination handle.

### Staging scene resources on a second device

Call `tb_renderer_stage_resources()` between frames. It opens the requested
device, allocates static and skinned mesh buffers, owned material textures,
canvas images and scene samplers, and uploads their retained CPU data. Canvas
updates are included. For mipmapped textures, the destination's cooked
shader library supplies the compute pipeline that regenerates the mip chain.
A same-backend transfer can use the active renderer's open library.

The returned device owns the completed snapshot. Buffer, texture and sampler
handles keep their slots and generations, and every sampled or storage view
keeps its heap index, including each writable mip. An allocation, shader
lookup or upload failure destroys the candidate and leaves the active
renderer drawing on its original swap chain. Destroy a successful candidate
with `tb_rhi_device_destroy()` when finished.

At the RHI level, `tb_rhi_device_stage_resources()` accepts a selection of
live handles and allocates their descriptions on a new device. The caller
supplies buffer and texture contents. Unselected slots and descriptor indices
are available for subsequent allocations. Swap-chain images belong to the
presentation window. Raw resources and borrowed material textures remain
their owner's responsibility.

## Binding: bindless, with one layout

There are no binding layouts. Every pipeline shares one, which follows
Shader Model 6.6:

| Register | What |
| --- | --- |
| `b0` | Push constants: up to 128 bytes per draw or dispatch (`tb_rhi_cmd_push_constants`) |
| `b1`, `b2` | Constant buffers (`tb_rhi_cmd_constant_buffer`), at offsets that are multiples of 256 |
| `ResourceDescriptorHeap[i]` | Every buffer and texture, by its index |
| `SamplerDescriptorHeap[i]` | Every sampler, by its index |

A draw gives its shaders the indices of what they read in its push
constants:

```hlsl
struct DrawConstants { uint Albedo; uint Sampler; uint Instances; };
ConstantBuffer<DrawConstants> Draw : register(b0);

float4 MainPS(float2 uv : TEXCOORD0) : SV_Target
{
    Texture2D albedo = ResourceDescriptorHeap[Draw.Albedo];
    SamplerState linear = SamplerDescriptorHeap[Draw.Sampler];
    return albedo.Sample(linear, uv);
}
```

The heaps' sizes are set when the device is made: 65,536 resources and 2,048
samplers unless the options say otherwise. A full heap is
`TB_RHI_OUT_OF_MEMORY`.

Vertex buffers and input layouts remain for meshes that use them; a pipeline
with no attributes pulls its vertices by index instead.

**Storage textures** have an index for each mip level, so a compute shader
reads one level and writes the next without views of its own: the
renderer makes mip chains that way. A texture in sRGB is written as the
same channels in linear (D3D12 writes no sRGB view), so the shader encodes
what it writes. `tb_rhi_mip_count()` and `tb_rhi_mip_size()` give a chain's
levels and their sizes.

## Recording and submitting

A command list records on one thread; many threads record different lists
at once. `tb_rhi_submit()` runs lists in order after every submission before,
says whether the backend took them (a lost device, or a list Vulkan could
not finish recording, runs none of their work), and gives a number that
grows with each. `tb_rhi_completed()` says how far
the GPU has come, `tb_rhi_wait()` waits for a number, and
`tb_rhi_wait_idle()` for everything.

```c
tb_rhi_command_list *list = tb_rhi_command_list_begin(device);
tb_rhi_cmd_barrier(list, &(tb_rhi_barrier){.texture = target,
                                           .before = TB_RHI_STATE_PRESENT,
                                           .after = TB_RHI_STATE_RENDER_TARGET});
tb_rhi_cmd_begin_pass(list, &(tb_rhi_pass){
    .color_count = 1,
    .colors = {{.texture = target, .load = TB_RHI_LOAD_CLEAR, .clear = {0, 0, 0, 1}}}});
tb_rhi_cmd_pipeline(list, pipeline);
tb_rhi_cmd_push_constants(list, &constants, sizeof(constants));
tb_rhi_cmd_draw(list, 3, 1, 0, 0);
tb_rhi_cmd_end_pass(list);
tb_rhi_cmd_barrier(list, &(tb_rhi_barrier){.texture = target,
                                           .before = TB_RHI_STATE_RENDER_TARGET,
                                           .after = TB_RHI_STATE_PRESENT});
uint64_t submission = 0;
const tb_rhi_result result = tb_rhi_submit(device, &list, 1, &submission);
```

**Barriers** state each resource's change of state, before and after, as
D3D12's and Vulkan's do. The RHI does not track states: the render graph
(#270) works them out. A new resource starts in `TB_RHI_STATE_COMMON`, and a
swap chain's image in `TB_RHI_STATE_PRESENT`.

**Passes** name their color and depth targets, what to do with their
contents first (keep, clear, or anything), and set the viewport and scissor
to the targets' size. Draws happen inside a pass; dispatches, copies and
barriers outside one.

**Copies** between buffers and textures use offsets that are multiples of
512 bytes and row pitches that are multiples of 256, D3D12's rules, which the
other APIs accept.

Every command's contract is checked before it reaches the backend: a draw
outside a pass, a pass of targets of different sizes, a copy past an edge.

### Acceleration structures

`badger/rhi_rays.h` makes what the GPU traces rays through. A **bottom**
structure holds a mesh's triangles; a **top** one holds instances of bottom
ones, each with a transform, an id and a mask, and is a scene. A shader of any
stage finds a top one by its index, as it finds a buffer, and traces with
`RayQuery`.

- **Made, then built.** `tb_rhi_acceleration_sizes()` says what a structure
  and its scratch memory take, `tb_rhi_acceleration_create()` makes it empty,
  and `tb_rhi_cmd_build_accelerations()` builds it on the GPU from buffers,
  in scratch memory its caller gives.
- **Instances are a buffer.** `tb_rhi_ray_instances_write()` writes them to
  upload memory as the GPU reads them, one call's after one another. A scene holds at least one: one of
  nothing is an instance of a mask of 0, which no ray meets.
- **Updated or built again.** One made with `TB_RHI_ACCELERATION_UPDATABLE` is
  moved to where its vertices or instances are now, which is faster than
  building it and makes tracing slower the farther they go. One that changes
  nearly every frame is made `TB_RHI_ACCELERATION_DYNAMIC`.
- **Ordered by one barrier.** `tb_rhi_cmd_acceleration_barrier()` has what
  comes after see every build before: between the bottom ones and the top, and
  between the top and what traces it. Vertices and indices that rays and draws
  both read stay in `TB_RHI_STATE_GEOMETRY`.

D3D12 has them where the device has ray tracing tier 1.1, WARP included; Vulkan where
it has `VK_KHR_acceleration_structure` and `VK_KHR_ray_query`, as a Steam Deck's does,
but of the drivers that run on the CPU only one whose vectors have eight lanes, since
Mesa's lavapipe crashes building a structure with four, its default on ARM, and with
sixteen (`LP_NATIVE_VECTOR_WIDTH=256` gives it eight); and Metal on an Apple GPU with macOS 14. `TB_RHI_FEATURE_RAY_QUERY` says so, and
`rays_in_shaders` of `tb_rhi_device_info` that a Mac's GPU before the M3's has no hardware
for them, which makes them slow; elsewhere making one
is `TB_RHI_UNAVAILABLE`. The engine traces with ray queries alone, so there are
no ray-tracing pipelines and no shader tables.

### The graphics API's own objects

A swap chain's images are sRGB, or HDR10 (BT.2020 and PQ, in
`TB_RHI_FORMAT_R10G10B10A2_UNORM`) with the `color_space`
`TB_RHI_COLOR_SPACE_HDR10`. `tb_rhi_display_of()` says whether the display a
window is on is in such a mode, and how bright; it is false for a backend that
shows none, which is OpenGL and the software renderer, and there such a swap
chain is `TB_RHI_UNAVAILABLE`. On Windows DXGI is asked, for Vulkan too; on Linux the
window's surface is, by whether it offers HDR10 (`VK_EXT_swapchain_colorspace`), which
leaves the brightness unknown. macOS has no mode: a display that has room above white
shows it, white is always 100 nits, and the peak is what the display's brightness leaves
room for now.

`badger/rhi_native.h` is the way beneath the RHI, for a vendor's library or a
feature the RHI does not have. It gives a device's own objects, a texture's,
and what the API calls a state; and
`tb_rhi_cmd_begin_native()` gives a command list's, to record into until
`tb_rhi_cmd_end_native()`, which puts back the heaps and root signatures the
RHI's commands rely on. `tb_rhi_device_hook_swap_chains()` lets a library that
must see every present stand in front of the swap chains. D3D12 gives them all, and
Metal all but a state, which it has none of, and that hook; elsewhere each function
says so by what it returns.

## Capabilities

`tb_rhi_device_info_of()` says what a device is (backend, adapter, vendor,
memory) and has: bindless resources, heap indices, inline ray queries,
ray-tracing pipelines, mesh shaders, enhanced barriers, tearing and
timestamps, the highest shader model and the largest texture.

**Bindless resources and heap indices.** `TB_RHI_FEATURE_BINDLESS` is
Shader Model 6.6's descriptor heaps whole: a shader may compute an index,
or read it from anywhere. `TB_RHI_FEATURE_HEAP_INDICES` is what the
engine's shaders need of them: indices the same for a whole draw or
dispatch, read as they are from the push constants or a constant buffer in
upload memory. Every device with bindless resources has heap indices; D3D11
has heap indices alone, which it binds before each draw. The renderer
needs heap indices for its raster lighting mode, its canvas and its
skinning. A missing feature is never a
failure: the renderer reads these and falls back. A texture larger than the
device allows is `TB_RHI_UNAVAILABLE`.

**Textures of blocks.** `TB_RHI_FEATURE_BLOCK_COMPRESSION` says that a device samples
`TB_RHI_FORMAT_BC5_UNORM`, `TB_RHI_FORMAT_BC7_UNORM` and `TB_RHI_FORMAT_BC7_SRGB`, which hold 4
by 4 texels in 16 bytes (`tb_rhi_format_block_side()`). Such a texture has sides of whole
blocks, is only sampled, and is filled by copies of rows of blocks. D3D12, D3D11 and the null
backend always have it; Vulkan, Metal and OpenGL where the driver does; the software renderer
does not. On OpenGL it is an image or a cube, not an array of images. Making one elsewhere is
`TB_RHI_UNAVAILABLE`. Staging resources on a device without it gives them plain texels under
the same handles, which their description says, and blocks again on the next device with it.

## Threading

Everything is thread-safe but these: a command list is recorded by one
thread at a time; a swap chain belongs to the thread that presents it; and
`tb_rhi_device_destroy()` runs on the thread that made the device, once no
other uses it.

## D3D11: what it imitates

D3D11 is not an explicit API. Its backend (`src/rhi/d3d11/`) gives the RHI
what it expects, or says it cannot:

| What the RHI has | On D3D11 |
| --- | --- |
| Command lists recorded on many threads | The backend's own: each records its commands into memory, from any thread, and a submission replays them, in order, on the immediate context under one lock. D3D11's deferred contexts, which drivers emulate, are not used |
| Submissions, `tb_rhi_completed`, `tb_rhi_wait` | An event query after each submission; waiting flushes and polls them |
| Barriers | Nothing: D3D11 tracks every resource's state, and orders what reads after what writes. The backend unbinds what the stages read before a pass draws to it or a dispatch writes it, so D3D11 never takes a view away |
| Bindless resources | Emulated for heap indices the same for a whole draw (`TB_RHI_FEATURE_HEAP_INDICES`, not `TB_RHI_FEATURE_BINDLESS`). The shader compiler gives each resource a shader takes from a heap a register, and says where its index is in the constants ([Compiling for D3D11](shaders.md#compiling-for-d3d11-dxbc)); before each draw or dispatch, the backend reads the index from the push constants or the constant buffer bound, and binds the view the index names, of the shape the shader declares. An index the shader computes is refused when it compiles |
| Acceleration structures | Each is a range of a buffer of its own. On a device that has them every buffer has an address, since any may hold geometry or scratch |
| Push constants (`b0`) and constant buffers (`b1`, `b2`) | Constant buffers of the backend's own, filled before each draw that reads them, as much as the shaders read: the push constants from the list, a constant buffer from the CPU copy of its buffer. A constant buffer in the GPU's memory has a CPU copy of what is copied into it; one a shader writes is not seen |
| Upload memory | A CPU copy and a GPU buffer, which each submission brings up to date where the CPU wrote, before it runs. Upload memory only read as constants is the CPU copy alone |
| Readback memory | CPU memory. A copy into it is a copy into a staging resource, read into the CPU memory when the CPU reads the buffer, once the GPU has made it; a depth texture is copied whole, as D3D11 copies depth |
| Copies into a texture | From upload memory, by `UpdateSubresource`; from the GPU's memory, or into depth, D3D11 makes none, and the backend says so once |
| Storage textures | Unordered-access views of each level, written by compute shaders. A shader that loads typed values from them, as mip generation does, needs `TypedUAVLoadAdditionalFormats`; without, its pipeline is unavailable, and textures have one level. Pixel shaders that write resources from a heap are not bound yet |
| Swap chains | DXGI's flip model, unscaled, tearing where the system allows, as D3D12's. DXGI turns D3D11's buffers behind the first, so each RHI image is that first buffer, and the current one is the next in turn after each present |
| Shaders | DXBC of Shader Model 5 behind the compiler's table (`TB_SHADER_TARGET_DXBC`); anything else is refused |
| Ray tracing, mesh shaders, enhanced barriers | Unavailable |
| Timestamps | A query each, moved to its buffer when the CPU reads that. Each submission that has them says what the clock ticked at, and they are given in ticks of the frequency the device was described by. A submission whose clock was disturbed, as by a change of the GPU's power, has the last time known for all of them, and so took none |
| Validation | The debug layer (`D3D11_CREATE_DEVICE_DEBUG`) where Windows's Graphics Tools are installed, its messages written to the log; without them the device is made without it, saying so |

## Tests

`tests/rhi/rhi_test.c` holds the device to its contracts on the null backend.
`tests/rhi/rhi_choice_test.c` checks the choice of a backend on every
platform, against made-up platforms whose backends are missing, unavailable
or working, and against the platform's own list.
`tests/rhi/rhi_draw_test.c` holds D3D12, D3D11, Vulkan, Metal and OpenGL to one suite, a
case a backend: clears, copies, a triangle, indexed vertices with depth, a texture sampled
by index, a compute shader writing a buffer by index, what is no shader refused, and
timestamps, each read back. `tests/rhi/rhi_rig.h` is what they draw with: WARP for
Direct3D, the GPU Windows runs on the CPU, so that every machine and runner draws the same
pixels, and the machine's GPU for the rest. The shaders are `tests/data/rhi/*.hlsl`,
compiled for the backend as a case runs; D3D12's come compiled to DXIL by
`tools/make_rhi_test_shaders.py` with the Windows SDK's DXC, and are committed.
What a backend has of its own is in its own file: `rhi_vulkan_test.c` also makes a pipeline
of every shader of the engine's manifest, so that the driver checks what the shader
compiler wrote. The software renderer's shaders are C, and its cases are in
`tests/rhi/software`.

## Not yet

- Indirect draws, and queries of kinds other than timestamps.
- Async compute and copy queues: one queue does everything for now.

### Vulkan on Windows and Linux

The backend (`src/rhi/vulkan/`) declares the part of Vulkan it calls in
`vk_types.h`, from the specification, and finds every entry point through
the loader at run time; it needs no Vulkan SDK to build. The platform's part
(`src/rhi/win32/vk_platform.c`, `src/rhi/linux/vk_platform.c`) names the
loader, opened from the system's libraries: `vulkan-1.dll`, which GPU drivers
install, or `libvulkan.so.1`. Vulkan is not a macOS backend, where Metal is.

**What a device needs.** Vulkan 1.3, for dynamic rendering, synchronization2
and timeline semaphores, and the descriptor indexing the bindless heaps need:
runtime descriptor arrays, partially bound, updated after binding while
unused; and 128 bytes of push constants. A device without them is passed
over, the log saying what it lacks, and a machine with none has Vulkan
unavailable. Among those that qualify, the adapter preference chooses:
discrete GPUs first for high performance, integrated ones for low power,
and with `TB_RHI_ADAPTER_SOFTWARE` a CPU device such as Mesa's lavapipe.

| What the RHI has | On Vulkan |
| --- | --- |
| Bindless heaps | One descriptor set of arrays of the heap's size, indexed by the same heap index: sampled images, storage images (each level of a storage texture), storage buffers, samplers, and, on a device that traces rays, acceleration structures ([Compiling for Vulkan](shaders.md#compiling-for-vulkan-spir-v)). Each object's descriptors are written when it is made |
| Push constants (`b0`) and constant buffers (`b1`, `b2`) | Push constants of 128 bytes; two uniform buffers in a descriptor set the command list allocates from pools of its own whenever a draw or dispatch follows a new binding |
| States and barriers | Every image is in the general layout from the submission after it is made, so a barrier is one memory dependency of the stages and accesses its states name |
| Passes | Dynamic rendering. The viewport is flipped, of negative height, so that clip space and the target's origin are D3D's; a pipeline's winding is D3D's |
| Submissions | One queue of graphics and compute; a timeline semaphore signalled with each submission's number |
| Memory | The backend's own sub-allocator: 64 MiB blocks of each memory type, first fit, buffers and images in blocks of their own; a request of half a block or more has memory of its own. Upload and readback memory is host-coherent and stays mapped |
| Stages | Vertex attributes reach the vertex shader's inputs by semantic, and a pixel shader's inputs the vertex shader's outputs, by the names the compiler gives them |
| Validation | `VK_LAYER_KHRONOS_validation` and `VK_EXT_debug_utils` where they are installed, their messages written to the log; never required |

**Presentation.** A device made for a window takes only a queue that
presents to the window's surface: `VK_KHR_win32_surface` on Windows,
`VK_KHR_wayland_surface` or `VK_KHR_xlib_surface` on Linux, as the window
system connected. The RHI draws into images of the backend's own, which
keep their handles while the chain lives; presenting copies the current
one into the image the Vulkan swap chain gives and presents that. So the
RHI never waits to acquire an image, the surface may be of any format, and
a chain Vulkan calls out of date or suboptimal is made again at the next
present, without the RHI seeing it; a minimized window's frames are
dropped until it has pixels again. With `display.vsync` the chain presents
FIFO; without it, immediately where the surface can, else by mailbox, else
FIFO. Resizing makes the RHI's images at the new size, the window's when
it is given none.

**badger on Vulkan.** `badger --renderer=vulkan` draws with the cooked
SPIR-V of `Shaders/vulkan.tbsl`, which Windows and Linux exports carry; on
Linux `auto` chooses it first. Options → Graphics switches to and from it
while a demo runs, and `--switch-renderer-on-pause=NAME` checks it, as for
the other backends: the paused scene drawn on the destination, then the
source again with the restored frame exact. CI plays the extracted badger on
lavapipe: on Windows switching between Vulkan and Direct3D 11 (WARP), on
Linux between Vulkan and OpenGL (llvmpipe) on Wayland and on X11.

`TB_VULKAN_DRIVER` names, by an absolute path, a driver to load in the
loader's place, through its own `vk_icdGetInstanceProcAddr`: for driver
diagnostics, and for CI's Windows runners, which have no Vulkan driver and
load Mesa's lavapipe from a pinned, checksum-verified archive. Linux runners
install lavapipe from the distribution (`mesa-vulkan-drivers`). Neither is
shipped with the game.

### Metal on macOS

The macOS backend loads Metal and the Objective-C runtime through the engine's
system-library loader. The backend compiles MSL, records
render passes into a command buffer, and copies a color target into a shared
readback buffer. A submission returns once Metal has its command buffers;
`tb_rhi_completed()` and `tb_rhi_wait()` say what the GPU has finished, and a
command buffer that failed is a lost device at the next of them, or the next
submission or present. GPU tests run on an
available device and report the reason when no device is available. Both `auto` and `--renderer=metal` use Metal on a compatible GPU.
Tier 2 argument buffers hold indexed buffer addresses and texture and sampler
IDs. A render pass is told of every resource they name before its first draw, and
of one made since at the next. On a Tier 1 GPU, including virtual GPUs, the compiler also supplies the
constant-buffer offset of each draw-uniform index. The encoder reads those
indices from CPU-visible constants and binds the named resources directly to
the stage. A shader that computes its own index requires Tier 2. Raster and compute pipelines support the deferred renderer, the canvas,
mesh skinning and mip generation. Set `MTL_DEBUG_LAYER=1` to turn on Metal
API validation. Multisampling is unavailable.

An acceleration structure is an `MTLAccelerationStructure`, and a scene takes its
instances from a buffer, which macOS 14 brought. A scene has an index in a table of its
own; the bottom structures have none, so the backend tells every encoder that may trace
of them all, as it does of the resources that have one.

Apple's own GPUs have timestamps. They read their clock only where an encoder
begins or ends, and run encoders beside each other, so each encoder samples its
end, and a timestamp is the latest end of those before it: the times of a list's
passes add up to the whole, and work done side by side is counted once. A
timestamp in a pass is that pass's end. The samples cost a few hundredths of the
frame (#875).

A Metal swap chain attaches a CAMetalLayer to the window's Cocoa view.
It uses the window's backing-pixel size for its images and the display's
content scale for the layer. The render targets have stable handles until
resize. Presentation copies the current target to a freshly acquired drawable
on the same command queue. A hidden window can temporarily have no drawable.
Destroying the chain restores the view's previous layer.

### The software renderer

`--renderer=software` draws on the CPU, on every platform and with no
graphics API: for fun, for comparison, and to bring a new platform to where
testing can begin (decision
[0053](decisions/0053-a-software-renderer-in-c.md)). `auto` comes to it last,
so that a machine with no GPU still draws. It needs a window that shows an
image the processor drew (`tb_window_present_pixels()`), the job system, and
nothing else of a system's.

- **Its shaders are the engine's**, written as C by the shader compiler and
  built into the engine
  ([compiling for the software renderer](shaders.md#compiling-for-the-software-renderer)).
  `Shaders/software.tbsl` names them. A shader that was not built in, such as
  one a program compiles as it runs, is unavailable, with the reason.
- **A pass is drawn in tiles.** The draws of a pass are kept until it ends.
  Their triangles are then shaded, clipped and sorted into tiles of 32 by 32
  pixels, and the tiles are drawn, each step on every core. A tile's
  triangles are drawn in the order they were given, so a frame is the same
  whatever the threads do.
- **An opaque pixel is shaded once.** A tile's opaque triangles first settle
  which of them each pixel shows, and only that one's shader runs for it.
  What blends, and what discards, is shaded in its turn over what is there.
- **Four pixels at a time**, a quad, with SSE2 on x64, NEON on ARM and
  portable C elsewhere, chosen by the build. All three draw the same picture.
- **A submission runs as it is made**, on the thread that makes it and the
  job system's, and is done when `tb_rhi_submit()` returns.
- **Textures are read more simply than a GPU does**: from the one nearest
  mip level, with no more texels for anisotropy, and an sRGB color becomes
  light after its texels are blended. Far floors are a little blurred.

It has bindless resources and timestamps, whose times are the CPU's. It has
no compute shaders, multisampling, rays, HDR swap chains or native objects,
and says so by its features and with a reason. Being a device that runs on the
CPU, it is given the renderer's low profile
([quality and profiles](renderer.md#quality-and-profiles)), and begins with the
performance preset, of 20 frames a second and the scene drawn at down to a quarter of the
window's size each way ([graphics presets](settings.md#graphics)).

### Recovering a lost Vulkan device

Vulkan advertises `TB_RHI_FEATURE_DEVICE_RECOVERY`. Recovery makes a new
logical device on the same physical device, sharing the loader and the
instance, whose timeline goes on from the last submission; the RHI makes
every object again on it under the same handles and heap indices, and the
renderer restores their contents from its CPU copies, as on Metal. badger's
`--lose-device-on-pause` checks it in CI on lavapipe on Windows and Linux.

### Recreating a healthy device

Vulkan, Metal and the null backend advertise `TB_RHI_FEATURE_DEVICE_RECREATE`.
Call `tb_rhi_device_recreate()` on the presentation thread between frames,
with exclusive access to the device and all command lists submitted or
discarded. The call waits for the GPU, creates a queue and resource tables
on the same adapter, rebuilds pipelines from their retained shaders, and
copies live buffers and textures. Swap chains keep their windows and images.
Existing handles, heap indices, and submission numbers stay valid.

Vulkan copies buffers and every level, layer and aspect of single-sample
textures through host staging. It preserves the window surfaces and the
swap-chain target handles, and opens the new native swap chain on the next
present. Recreating a device with an initialized multisampled texture
returns `TB_RHI_UNAVAILABLE`. The paused recreation play test checks the
frame before and after on Vulkan on both Windows and Linux.

Rebuilding temporarily needs enough memory for both sets of resources.
If allocation or copying fails, the caller can resume on the original
device or retry. An already lost device returns `TB_RHI_DEVICE_LOST`.

### Recovering a lost device

Vulkan, Metal and null advertise `TB_RHI_FEATURE_DEVICE_RECOVERY`. Once a submission,
wait, or presentation reports device loss, release all swap chains and call
`tb_rhi_device_recover()` between frames with exclusive access. Recovery
rebuilds objects on the same physical adapter. It keeps resource handles
and heap indices, retires abandoned submissions, and starts every buffer
and texture with undefined contents. Restore the data before drawing.
The recovery path never waits on the old queue or copies from its resources.
If the original Metal adapter is unavailable, recovery returns an error.

At renderer level, `tb_renderer_recover_device()` reopens the window's swap
chain and uploads meshes, skinned meshes, material textures (including cube
faces), and canvas images from CPU copies retained by the renderer.
It regenerates mipmaps and the glyph atlas and restarts temporal history.
A failure can be retried before drawing. Custom RHI resources and textures
passed to `tb_texture_from_rhi()` still belong to their caller, who restores
their contents. `tb_renderer_switch_device()` goes to a different adapter or
graphics API.
