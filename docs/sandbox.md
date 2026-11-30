# The developer demos and the sandbox

The engine's developer demos show by eye what the tests check by numbers:
whether a triangle turns smoothly, how a window resizes, what validation
says. They were the sandbox's scenes; they are now demos of
[`badger-demo`](demo.md), on its home screen with the rest, each a
directory of `demo/scenes/` drawn with the **demo kit** (`demo/kit/`).
`badger-sandbox` is a command line over the same host and registry, for
the tests that play a demo by name and capture its last frame. Both are
developer programs, built with the engine (`TB_BUILD_DEMO` and
`TB_BUILD_SANDBOX`, on when the engine is the top-level project) and never
shipped with a game.

```
badger-demo                          # the home screen; each demo below is on it
badger-demo --inspector              # the demos' inspector shown from the start
badger-demo --software --validation  # WARP, under the graphics API's validation
badger-sandbox --scene triangle      # one demo by itself: no home screen, no fades
badger-sandbox list                  # the demos it plays
badger-sandbox --renderer null       # no GPU at all
badger-sandbox --frames 120 --capture shapes.bmp   # stop after 120 frames, saving the last
badger-sandbox --scene ui --ui-scale 150             # the interface half as large again
badger-sandbox --scene gui --ui-scale 200            # the GUI twice as large, laid out again
badger-sandbox --scene display                       # the display policy, changed by F1 to F7
badger-sandbox --scene skinning --cpu-skinning       # skin on the CPU, as a weaker device does
badger-sandbox --log-file sandbox.log                # the output in a file, as under Proton
```

`badger-sandbox` takes `--scene NAME` (the shapes by default), `--frames`,
`--capture`, `--renderer`, `--software`, `--validation`, `--inspector`,
`--cpu-skinning`, `--ui-scale`, `--set` and `--log-file`; `badger-demo`
takes the same but `--scene`, which is its `--demo`. The sandbox plays the
demo at once, with no home screen before it and no fades, and exits when
it ends, failing when the demo could not be made. The host's shell is
around it as around every demo: Escape or a gamepad's Start pauses, and
the pause menu returns home, which in the sandbox exits. A capture whose
name ends in `.bmp` is a 32-bit BMP file, and any other a PNG file.

Holding the right mouse button flies the camera, as in Unreal's viewport:
the mouse looks, W A S D move, Q and E go down and up, Shift goes faster,
and the wheel changes the speed. The frame time is drawn in the bottom
left corner of every developer demo.

| Demo | Category | What it shows |
| --- | --- | --- |
| `shapes` | 3D Rendering | Every shape the renderer generates, lit and turning on a floor, with debug boxes, a grid, axes and an arrow |
| `materials` | 3D Rendering | The shapes with materials of textures made in memory (a checkerboard, a gradient, noise), mipmapped on the GPU, on a checkered floor that shows the filtering toward the horizon; behind them, the same with a normal map of beveled tiles, every other one metal |
| `lighting` | 3D Rendering | [The raster lighting mode](renderer.md#lighting): a row of plastic spheres and a row of gold ones, from smooth to rough, and textured shapes, on a checkered floor, lit by a sun, three colored point lights that circle them and a spot light that sweeps across them, under a procedural sky; a window turns each light, their movement and the sky on and off |
| `sky` | 3D Rendering | The shapes under a procedural sky: a gradient from the horizon to the zenith, a ground, and a sun that circles once a minute |
| `sky_cube` | 3D Rendering | The shapes under a cube-map sky made in memory: a dusk, with lines every 15 degrees of latitude and longitude to show its seams and orientation |
| `skinning` | 3D Rendering | A row of tentacles, each a tapered cylinder skinned to a chain of seven joints, played by two clips made in code, a wave that runs up the tentacle and a curl toward the viewer, blended by a weight that drifts at each tentacle's own phase (labeled under it); evaluated on the job system, skinned by the GPU's compute pass (or on the CPU, with `--cpu-skinning` or the inspector's switch), the middle one with a checkered material, and their bones drawn over them |
| `triangle` | 3D Rendering | A triangle of three colored corners, turning, drawn through the RHI itself inside the renderer's scene pass |
| `textured` | 3D Rendering | A checkerboard made in memory, sampled through the texture's and sampler's bindless indices |
| `canvas` | 2D Rendering | The 2D layer over the shapes: rounded panels, circles, rectangles, lines of any thickness, images made in memory, and a turning sprite, in logical units |
| `text` | 2D Rendering | Text over the shapes in the font roles at their own sizes: a heading, a line of monospace, the UI font at sizes from 10 to 48, a paragraph of body text wrapping in three panels (left, centered and right) whose width changes over time, the pixel font at its size and twice it, and labels in the world naming the shapes |
| `input` | Input Devices | [Input](input.md): the actions and mapping contexts of `demo/scenes/input/resources/input.json`, fed the window's events, and each action's state, events and value live as text over the shapes. WASD move, the mouse looks, Space jumps, the left button fires in pulses, F charges when held, Shift and a tap of C dodge, and the wheel zooms; M puts the menu context above gameplay, which takes WASD for itself, or takes it off. The demo runs input once a frame, where a game runs it once a tick |
| `gamepad` | Input Devices | [Gamepads](gamepad.md): every connected pad, its name and whether it rumbles, the buttons down, the sticks and triggers, and the buttons the sticks and triggers make, both as `tb_gamepad_virtual_buttons()` makes them and as the input module's keys; a `(h)` or `(k)` marks one that only the helper or only the keys have. R rumbles every pad for a quarter of a second at half strength, scaled by `controls.gamepad.vibration`. Losing the window's focus stops rumble |
| `audio` | Audio | The output backend, sample format and estimated latency. Press Space to play one quarter-second 440 Hz tone at a peak of 0.025 (about -32 dBFS), scaled by the master and effects levels. Opening the demo plays silence |
| `ui` | GUI | [The interface](ui.md) over the shapes: an inspector of every widget (headers, checkboxes, combos, sliders, dragged numbers, a color, text fields, radio buttons, a swatch, a progress bar, buttons with tooltips, and a tree) and a window of statistics (a heading, wrapped text, a table, and a panel that scrolls) |
| `gui` | GUI | [The GUI](gui.md) over the shapes: a form laid out by grid that follows the window as it is resized (a title in the heading font, a wrapped paragraph, fields with their labels, rows of buttons of one width in nested grids, a row of radio buttons that switches the theme, a status line at the bottom) and a modal dialog that asks to confirm; and a panel of options of every widget that edits a value, bound to the engine's settings; and, below it, a panel built from a [layout file](gui.md#layout-files), `demo/scenes/gui/resources/panel.json`, built again whenever it is saved |
| `gui_tool` | GUI | [The GUI](gui.md) in the shape of an editor: a menu bar (cascades, check and radio items, accelerators' text, mnemonics) over a paned window of an outliner, a tree view with a column of types, and a notebook of an asset list in a scroll frame with a context menu, a page of details with tooltips, and a viewport drawn by a canvas callback beside an image; message dialogs confirm quitting and deleting |
| `gui_fonts` | GUI | [The GUI](gui.md) as a small tool built from code alone, in the dark tool theme: a font browser over the [font catalog](fonts.md), with a tree view of its families and their styles and weights, an entry of sample text, a preview of the chosen font at the size of each of the catalog's roles drawn by a canvas widget in the font itself, and the font's facts (family, style, weight, italic, category, license, pixel size, file) in a grid, beside the tree in a paned window |
| `display` | Misc | [The display policy](display.md): the shapes, lit under a sky, in the viewport; the design's border, its corners and middle, the edge of what the viewport shows, a grid, pixel art still and turning, and a line of text, in the design's units; a GUI panel of a button for each hotkey; and what the window, the frame, the viewport, its design rectangle, its target, the mouse, the camera and the policy are. F1 to F7 change the aspect, the scale mode, the render mode, the design size, the window's mode, whether resizing keeps the design's aspect, and the camera's axis constraint; Alt+Enter switches windowed and borderless |
| `clear` | Misc | The swap chain cleared to a plain color |

Every developer demo takes the [display policy](display.md) from the
settings, as a game does: badger-demo's design of 1920 by 1080, expanded,
so the 3D demos fill a window of any shape and see at least the design's
view, and `--set display.stretch_aspect=keep` letterboxes them instead.
The `gui`, `gui_tool`, `gui_fonts` and `audio` demos are tools, and lay
themselves out over the whole window with no design size
(`demo_set_whole_window()`), as a tool would in its default file: their
units are logical pixels. The inspector, the `ui` demo and the frame time
are overlays in logical pixels over the whole window, bars included.

## The demo kit

A developer demo is a **kit scene**: a create, a draw and a destroy over a
`demo_kit` (`demo/kit/demo_kit.h`), which holds the renderer and its
device, the fonts of the catalog's roles at their sizes, a shader compiler
for the backend, the demo's files, and the fly camera. The kit turns it
into a scene of the host: its `demo_scene` is the kit's functions, with a
create that names the kit scene, `demo_kit_create(context, &shapes_kit,
state)`. The kit draws the scene at its simulated time, which stands still
while it is paused and is the same at any frame rate; flies the camera;
draws the inspector and the frame time over it, but not while the host
captures a demo's card; and gives the scene each window event before the
inspector and the camera, or after the inspector for a scene that takes
the function keys. The shapes, which several demos draw under what they
show, are the kit's (`demo_kit_shapes.c`).

The kit draws through [the renderer](renderer.md); the `triangle` and
`textured` demos record their own RHI commands into its scene pass with
`tb_renderer_draw_custom()`. It draws text in the engine's own fonts, from
the font catalog: each role's font, at the role's size
([fonts](fonts.md#roles)); a build that carries none of them draws no
text. Labels are drawn in the renderer's default debug font, the UI role's.

The renderer's shaders come from the shader libraries the build writes
beside the executable. The `triangle` and `textured` demos' own shaders
are HLSL in their sources, compiled when the demo starts by the engine's
compiler, through DXC to DXIL for D3D12 and D3DCompiler to DXBC for
D3D11. Where DXC is missing, as on a machine without the Windows SDK or
under Proton, or where `shaders.runtime_compile` is off, the kit says so
when a demo starts, those two demos say why they cannot be drawn, and
every other demo is drawn. When the options move the renderer to another
backend, the kit takes the new device and its compiler, and makes those
two again, since their objects went with the old device.

`--frames` with `--capture` makes any demo a check in CI: the tests play
the developer demos by name on WARP, on D3D12 and D3D11, and save their
last frame.

## The inspector

F1, or the backquote, shows and hides the inspector over any developer demo
(`--inspector` starts with it shown). Its **Settings** window lists every
engine setting, a header for each family, each changed by the widget its
type wants: a checkbox for a switch, a slider within its range for a number
or a whole number of a narrow range, a number dragged for a wide one, a
combo for a choice, and a text field for text. A change is made at the
runtime layer and applied at once: the game loop changes the window (its
mode, size, and display), the host gives the renderer the vertical sync
and anisotropic filtering, and the kit gives the camera its field of view. Graphics
begins with the overall quality, which sets every quality group, as an
options menu does (`tb_engine_settings_set_quality()`), and reads custom
when they differ. Each family can be restored to its defaults. Settings
the device is made with take effect at the next start; the renderer is
switched from the host's options. A setting's description is its tooltip.

The host gives the renderer the quality the graphics settings
describe (`tb_renderer_quality_from_settings()`): the upscaler's mode and
the render scale, anti-aliasing, and the light and reflection quality.

Its **Frame** window shows the frame times of the last 120 frames as a
graph, their average and worst, the frames a second, the scene, the
backend and adapter, the renderer's profile (and why it is low), its render
size and the quality it draws with, where skinned meshes are skinned and why
(the GPU's compute pass, or the CPU), with a switch that forces the CPU to
compare the two, what the canvas drew in the last frame, and the
render graph's description of its passes and barriers
(`tb_render_graph_dump()`), read again every half second. GPU timings wait
for timestamp queries in the RHI.

The inspector takes the mouse over its windows and the keys while it has
the focus, before the scene and the fly camera.

## The ui scene

In the `ui` scene the interface sees the window's events first: it takes
the mouse over its windows, and the keys while a text field or Tab has its
focus, and the fly camera has the rest. Tab moves the interface's focus.
`--ui-scale` draws the interface at
a share of the display's scale, to look at it larger or smaller; it
zooms the inspector too.

## The gui scene

In the `gui` scene the GUI sees the window's events first, as the
interface does in the `ui` scene: it takes the mouse over the form, the
keys while a widget has the focus, Tab, and the arrows, and the fly camera
has the rest. The scene is used from the keyboard alone: an arrow focuses
the Rename button, the arrows move the focus by
[navigation](gui.md#navigation), ringed while the keyboard moves it, Enter
or Space presses, and Escape pauses, as in every demo. Resizing the window lays the form out again: its middle column takes
the extra width, and an empty row the extra height. `--ui-scale` is the
GUI's factor on top of the display's scale.

The options panel on the right edits the engine's own settings through
variables: anti-aliasing in a combo box, the field of view in a slider and
a spin box on one variable, the frame limit in a spin box, the master
volume in a slider and a progress bar, subtitles in radio buttons, and the
crosshair and the mouse's inverted look in check buttons. The host
applies them as they change, and the inspector (F1) shows them move. Below
them, an entry that refuses digits, a password, a text box, and a progress
bar that only says work goes on edit variables of their own.

The form's **Theme** row switches the GUI's [style theme](gui.md#styles) as
it runs: the dark tool theme, which is the default; the light one; the
sample game theme of beveled nine-slice panels and buttons, in the heading
and body roles' fonts; and its retro look, in pixel art drawn by whole
pixels in the pixel role's font. The title asks only for its size, so its
family is its theme's.

The `gui_tool` scene covers the window with the GUI, which takes every key
but Escape, which pauses. Drag the sash between the outliner and the notebook, and a
heading's right edge to widen its column.

The `gui_fonts` scene covers the window as `gui_tool` does. It is made in
C alone, with no layout file, as a tool is written with Tkinter: a paned
window, a tree view filled from the catalog, an entry on a text variable,
a canvas widget whose callback draws the sample at each role's size in the
chosen font (`tb_gui_text_block::face`), and a grid of labels set when the
tree's selection changes. It starts on the UI role's font.

## The display scene

The `display` scene shows the [display policy](display.md) and the
viewport it gives the window, to try a policy on windows of every size and
shape by resizing the window, or by its keys:

```
badger-sandbox --scene display
```

| Key | Changes |
| --- | --- |
| F1 | The aspect: `keep`, `keep_width`, `keep_height`, `expand`, `ignore` |
| F2 | The scale mode: `fractional` or `integer` |
| F3 | The render mode: `canvas`, at the window's own pixels, or `viewport`, into a target of a pixel a unit, upscaled |
| F4 | The design size: 1920 by 1080, 1280 by 720, 640 by 360, 320 by 180 |
| F5 | The window's mode: windowed, borderless, fullscreen |
| F6 | Resizing the window kept at the design's aspect (`display.window_aspect_width` and `_height`, 16 by 9 for 1920 by 1080), or free |
| F7 | The camera's [axis constraint](display.md#the-camera): `design`, `vertical`, `horizontal` |
| Alt+Enter | Windowed or borderless, as in every app on the game loop (Control+Command+F on a Mac) |

Each changes its setting at the runtime layer, as the inspector does, and
the inspector shows it change; in this scene the backquote alone shows the
inspector, since the scene takes F1 to F7 first. The panel's buttons do
what the keys do, and a press on the bars beside the viewport reaches none
of them.

The shapes are drawn in the viewport, lit by a sun under a procedural sky.
Over them, in the design's units: the design's border, its corners and its
middle in gold, at the viewport's [design rectangle](display.md#the-design-rectangle),
centered in what is shown; the edge of what the viewport shows in blue
(the same as the border in `keep`; larger in `expand`); and a grid of nine
cells a design's height, centered; and a badger's face in pixel art, still
and turning, over a line of text, placed in the design rectangle and as
large against any design as at 320 by 180, where a texel of the art is a
unit. The GUI panel is pinned to the bottom right corner of what is shown.
In the top left corner of what is shown, laid out at 1920 by 1080 of its
own (scaled by the smaller axis of the viewport's rectangle) and drawn at
the window's pixels, so that it keeps its place in every window mode: the
window's logical size, the frame's pixels and the display's scale; the
viewport's rectangle, its pixels a unit and the units it shows; the design
rectangle; the camera's axis constraint, with the viewport's aspect and
the design's; the mouse in pixels and in units, and whether it is in the
viewport or on a bar; the policy, with the player's aspect ratio; and the
viewport render mode's target.

On a 16:10 window, the default `expand` shows the scene and the gold
border whole, with more above and below; F7 to `vertical` crops the
scene's sides, so that what the design's view holds at its left and right
edges is off the frame, and `horizontal` shows less above and below on a
wider window.

The render modes are told apart at a small design, such as 320 by 180 in
the `integer` scale mode:

```
badger-sandbox --scene display --set display.design_width=320 --set display.design_height=180 --set display.stretch_scale_mode=integer --set display.stretch_render_mode=viewport
```

In the canvas mode, the turning art's texels turn smoothly, the text and
the debug lines are drawn at the window's pixels, and the panel is crisp.
In the viewport mode, everything in the design's units, the 3D scene
included, is drawn at 320 by 180 and upscaled: the turning art stays on the
target's pixels, the text is a few pixels to the em, and the panel, laid
out at 960 by 540 units' worth, is too small to read, as a game's
interface not made for its design size would be. The facts in the corner
and the frame time stay crisp in both, as overlays.
