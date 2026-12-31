# Graphics features by backend

What each of the renderer's features does on each backend. A backend that lacks
something never stops a program: the renderer draws without it, or another way, and
`tb_renderer_capabilities_of()` says what it draws with and why
([quality and profiles](renderer.md#quality-and-profiles)).

| Platform | Its backends, in the order `auto` tries them |
| --- | --- |
| Windows | D3D12, D3D11, Vulkan, OpenGL, software |
| Linux, the Steam Deck | Vulkan, OpenGL, software |
| macOS | Metal, OpenGL, software |

In the tables, **yes** is the feature as [the renderer's page](renderer.md) describes it,
and **no** its absence, for which the last column gives the reason.

## The scene

| Feature | D3D12 | D3D11 | Vulkan | Metal | OpenGL | Software | Notes |
| --- | --- | --- | --- | --- | --- | --- | --- |
| [Materials](renderer.md#materials), [models](renderer.md#models), [skies](renderer.md#skies) | yes | yes | yes | yes | yes | yes | |
| [Lights](renderer.md#lighting), up to 1024 a frame | yes | yes | yes | yes | yes | yes | |
| Shadows of the sun, of point and of spot lights | yes | yes | yes | yes | yes | yes | |
| [What is seen through](renderer.md#what-is-seen-through): glass, water | yes | yes | yes | yes | yes | yes | |
| [Ambient occlusion](renderer.md#ambient-occlusion) | yes | yes | yes | yes | yes | yes | |
| [Reflections of the screen](renderer.md#reflections-of-the-screen) | yes | yes | yes | yes | yes | yes | |
| [Fog](renderer.md#fog), with beams of light | yes | yes | yes | yes | yes | yes | |
| [Particles](renderer.md#particles), [decals](renderer.md#decals) | yes | yes | yes | yes | yes | yes | |
| [Skinned meshes](renderer.md#skinned-meshes) | GPU | GPU | GPU | GPU | CPU | CPU | OpenGL 4.1, the last on macOS, and the software renderer have no compute shaders |
| [Levels of detail](renderer.md#levels-of-detail), culling, batches | yes | yes | yes | yes | yes | yes | |
| Anisotropic filtering | yes | yes | yes | yes | by driver | no | The software renderer reads one mip level, between the sharp one and the smooth, and no more texels |
| [Compressed textures](renderer.md#materials) | yes | yes | by GPU | by GPU | by driver | plain | A texture is left plain where blocks are not sampled |
| [Ray tracing](renderer.md#ray-tracing): shadows, reflections, bounced light, path tracing | by GPU | no | by GPU | by GPU | no | no | D3D11 and OpenGL have no rays. A Mac before the M3 traces them in shaders, slowly, and no preset asks it to |

## The picture

| Feature | D3D12 | D3D11 | Vulkan | Metal | OpenGL | Software | Notes |
| --- | --- | --- | --- | --- | --- | --- | --- |
| [Temporal anti-aliasing and upscaling](renderer.md#resolution-and-anti-aliasing) | yes | yes | yes | yes | yes | yes | The engine's own |
| Dynamic resolution | yes | yes | yes | yes | not on macOS | yes | It goes by the GPU's time, which Apple's OpenGL does not give |
| [Exposure](renderer.md#exposure), [bloom](renderer.md#bloom), [grading, vignette, grain, fringes](renderer.md#the-picture) | yes | yes | yes | yes | yes | yes | |
| [Depth of field](renderer.md#depth-of-field), [motion blur](renderer.md#motion-blur) | yes | yes | yes | yes | yes | yes | |
| [Brightness](renderer.md#brightness) | yes | yes | yes | yes | yes | yes | |
| [Correction for color vision](renderer.md#color-vision) | yes | yes | yes | yes | yes | yes | |
| [Limit on flashing](renderer.md#flashing) | yes | yes | yes | yes | yes | yes | Frame generation rests while it is on |
| [High dynamic range](renderer.md#high-dynamic-range) | yes | yes | yes | yes | no | no | On a display in its HDR mode |
| [2D](renderer.md#2d-the-canvas), text and the GUI | yes | yes | yes | yes | yes | yes | |

## A vendor's

| Feature | D3D12 | D3D11 | Vulkan | Metal | OpenGL | Software | Notes |
| --- | --- | --- | --- | --- | --- | --- | --- |
| [NVIDIA DLSS](renderer.md#nvidia-dlss), Ray Reconstruction | RTX | no | no | no | no | no | Its libraries beside the program |
| [NVIDIA DLSS Frame Generation](renderer.md#nvidia-dlss-frame-generation) | RTX 40 on | no | no | no | no | no | As above, with Reflex |
| [NVIDIA Reflex](renderer.md#nvidia-reflex) | GeForce | no | no | no | no | no | [The engine's own pacing](renderer.md#low-latency) runs on every backend |
| [Apple MetalFX](renderer.md#apple-metalfx) | no | no | no | yes | no | no | Where it is asked for by name |

## The device

| Feature | D3D12 | D3D11 | Vulkan | Metal | OpenGL | Software | Notes |
| --- | --- | --- | --- | --- | --- | --- | --- |
| Switching to another backend while a program runs | yes | yes | yes | yes | yes | yes | Between those of the platform |
| [Recovering a lost device](rhi.md#recovering-a-lost-device) | no | no | yes | yes | no | no | Handles stay valid, on the same GPU |
| Times of each pass | yes | yes | yes | yes | not on macOS | yes | The software renderer's are the processor's |

## A device that is the processor

The software renderer has every feature marked above and is given the low profile, since
it could not draw them all in time: no temporal anti-aliasing, reflections, shadows,
ambient occlusion, beams in fog, bloom, fringes, depth of field or motion blur, and fewer
lights. WARP, D3D12's and D3D11's on the processor, is given it too. A program that has the
time, as a test has, asks for `TB_RENDERER_PROFILE_FULL` in `tb_renderer_options::profile`.

## How it is held

`tests/render/*_frame_test.c` draw each feature on every backend that has it
([golden images](testing.md#golden-images)); `tests/render/rays_*_test.c` trace rays on
D3D12, Vulkan and Metal, and `tests/render/hdr_output_frame_test.c` draws high dynamic
range on the four that show it. A change that gives a backend a feature, or takes one
away, changes its row here.
