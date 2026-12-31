# The studio, `badger`, and the host

`badger` is the host. With no command it opens the studio, and today that
studio shows every demo of the runtime on a home screen. The player chooses
one, plays it, pauses it, changes the options, and
returns home or exits to the desktop. Each demo is a **scene** that the
build registers: a directory and one line of CMake. Nothing else changes
when a demo is added. The studio's tools, its **native plugins**, sit in the
home screen's last row, Plugins, and are registered the same way
([plugins](plugins.md)).

Everything `badger` does is the runtime's **host** module
(`badger/host.h`, in `badger.dll` and `badger_static`): its commands,
the settings, the home screen and the list of categories, the fades, the
shell of pause, options, return home and exit, and the capture of a card. The
executable holds only its `main` and the list of demos the build
registered. The engine's developer demos draw with the host's **kit**
(`badger/host_kit.h`). `badger` is built with the engine
(`TB_BUILD_STUDIO`, on when the engine is the top-level project).

`badger` is a program of commands, and the studio is the one it runs when
none is named; [the `badger` command line](badger.md) describes them all.
The studio's options follow `badger studio`, or come first with no command:

```
badger                                    # the home screen
badger demos                              # every demo, with its category
badger --demo spinning_shapes             # play a demo at once
badger --plugin repl                      # open a plugin by itself, with no home screen
badger --renderer d3d11                   # draw with another backend
badger --no-audio                         # open no audio device
badger --frames 120 --capture shot.png    # stop after 120 frames, saving the last
badger --set demo.fade_seconds=1          # slower fades
badger --software --validation            # WARP, under the API's validation
badger --inspector --ui-scale 150         # the developer demos' inspector, larger
badger --demo lighting --card --frames 121 --capture lighting.png   # a card, as the build captures it
badger --demo triangle --card --frames 3  # one demo by itself, as the tests play it
badger --log-file badger.log              # the output in a file, as under Proton
badger studio --help                      # every option of the studio
```

| Option | Does |
| --- | --- |
| `badger demos` | Lists every demo: its name, its category and its title |
| `--demo NAME` | Plays the demo at once, from the home screen |
| `--set NAME=VALUE` | Gives a setting a value for the session; may be given more than once |
| `--renderer NAME` | The same as `--set graphics.renderer=NAME` |
| `--frames COUNT` | Stops after this many frames: the same as `--set developer.frame_count=COUNT` |
| `--capture FILE` | With `--frames`, saves the last frame: a 32-bit BMP file when the name ends in `.bmp`, a PNG file otherwise |
| `--card` | With `--demo`, plays the demo by itself, as the build captures its [card](#cards) |
| `--navigate ACTIONS` | Gives the host actions, one a frame, as tests do ([testing](#testing)) |
| `--trace` | Writes each screen, scene and phase to standard output |
| `--no-audio` | Opens no audio device |
| `--settings-file FILE` | Uses this file in place of the player's |
| `--software` | Asks for a software adapter, also when the options switch the renderer |
| `--validation` | Turns on the graphics API's validation, such as the D3D12 debug layer |
| `--inspector` | Starts the developer demos with their [inspector](#the-inspector) shown |
| `--cpu-skinning` | Skins meshes on the CPU, as a device that cannot skin on the GPU does |
| `--ui-scale PERCENT` | Draws the developer demos' own interfaces at this share of the display's scale, 50 to 400 |
| `--log-file FILE` | Writes the log and all other output to this file, in place of standard output and standard error |
| `--switch-renderer-on-pause NAME` | At the first pause, draws the paused scene with this backend, switches back, and fails unless the frame is the same ([checking a change of the device](rhi.md)) |
| `--recreate-renderer-on-pause` | At the first pause, makes the graphics device again, and fails unless the frame is the same |
| `--stage-scene-on-pause` | At the first pause, stages the scene on a second device, and fails unless the frame is the same |
| `--lose-device-on-pause` | At the first pause, reports the device lost and recovers it, and fails unless the frame is the same |

## A host application

A host application is a table of entries and a `main`. `badger`'s is
`demo/badger_main.c`, and its table is the registry the build writes:

```c
#include "badger/host.h"

int main(int count, char **values)
{
    const tb_host_program program = {
        .name = "badger",
        .entries = demo_registry,
        .entry_count = demo_registry_count,
        .categories = demo_categories,
        .category_count = demo_category_count,
        .content_directory = "Demo",
        .developer = DEMO_DEVELOPER,
    };
    return tb_host_main(&program, count, values);
}
```

`tb_host_main()` reads the command line above and the settings in their
layers: the engine's and the host's, the host's defaults (screens designed
at 1920 by 1080, expanded to fill any window), the player's file
(`<name>/settings.cfg` in the user's configuration directory), then the
command line. It then runs the host (`tb_host_run()`), which an application
with a command line of its own calls with a `tb_host_options`. The program's
name is its window's title and begins every line the host writes:
`badger: drawing with d3d12 on ...`.

The host's own settings are the `demo` family (`tb_host_settings_add()`):

| Setting | Default | Meaning |
| --- | --- | --- |
| `demo.fade_seconds` | 0.35 | Each fade's length, 0 to 5 seconds; 0 cuts |
| `demo.fade_easing` | `smooth` | How a fade moves: `linear`, `smooth` (smoothstep) or `cubic` |

The host's content is its screens' layout files and their theme
(`resources/host/Content/UI/`, which `TB_HOST_CONTENT` names), read through a
VFS from the content directory beside the executable: `Demo/Content/` for
`badger`. A developer build reads the source tree's over it
(`tb_host_program::source_content`), so that a screen's file an author saves
is read again. The options menu's file, `options_menu.json`, is among them.

## A game of one scene

`tb_host_play()` is the `main` of a game that is one scene: the shell of pause, options and
exit, with no home screen, no list of demos and no commands. Its files may be
[inside it](consuming.md#a-program-that-is-one-file).

```c
#include "badger/host.h"

TB_EXTERN const tb_host_scene my_scene;
extern const tb_vfs_archive my_game_files; /* badger_target_files(my_game NAME my_game_files ...) */

int main(int count, char **values)
{
    const tb_host_game game = {
        .name = "my_game", .title = "My Game", .scene = &my_scene, .files = &my_game_files};
    return tb_host_play(&game, count, values);
}
```

The archive holds the host's screens and the shader libraries, which `SCREENS` and `SHADERS`
of `badger_target_files()` put in it, and the scene's files. In a project in C,
`badger_project(SCREENS)` does it all, and the archive is `project_files`. The game's options are those of `badger studio` that concern one scene
(`--set`, `--renderer`, `--frames`, `--capture`, `--navigate`, `--settings-file`,
`--no-audio`, `--software`, `--log-file`), and `--selftest`, which checks that the game is
whole. Started from a desktop, where nothing reads its output, it keeps `log.txt` beside the
player's settings file, and shows the failure that ended it in a
[message box](platforms.md#a-message-box).

## Adding a demo

A demo lives in a directory of `demo/scenes/`, with its sources and a
`CMakeLists.txt` of one line:

```cmake
badger_demo_add(NAME spinning_shapes TITLE "Spinning Shapes" CATEGORY "3D Rendering/Lighting"
    DESCRIPTION "A cube, a sphere and a torus turning on a floor, lit by a sun and two lamps."
    SOURCES spinning_shapes.c)
```

| Argument | Meaning |
| --- | --- |
| `NAME` | A lower-case word, unique among the demos: the scene's symbol is `demo_scene_<NAME>`, and `--demo NAME` plays it |
| `TITLE` | What the home screen calls it |
| `CATEGORY` | Where it belongs, nested by `/`, beginning with a top-level category: `3D Rendering/Lighting`, `2D Rendering/Canvas` |
| `DESCRIPTION` | A sentence or two, for the home screen |
| `SOURCES` | Its C sources, relative to its directory; one defines `const tb_host_scene demo_scene_<NAME>` |
| `LIBRARIES` | Optional: libraries its sources need, such as a game's own |
| `CARD_TIME` | Optional: when its card is captured, in seconds after it begins, with at most three decimals; 2 by default |
| `BACKENDS` | Optional: the backends it draws with, by `graphics.renderer`'s names; none for every backend |
| `RESOURCES` | Optional: a directory of its files; `resources/` beside its `CMakeLists.txt` when there is one. A developer build reads them from the source tree over their copy, so that a file an author saves is read again |

### A demo as a project

A demo can also be [a project in C](projects.md) that `badger` builds, tests and packages by
itself. The foundry is one. Its directory holds a project's files, and a `demo.cmake` with its
`badger_demo_add()`, since its `CMakeLists.txt` is the project's. The title and the description
are those of its `project.json`. Its files are in `data/`, and both the studio and the
project's own program find them by that name: `data/smoke.png`. Its `src/main.c` is the
program's alone, and gives the demo's scene to [`tb_host_play()`](#a-game-of-one-scene).

### Categories and the registry

The top-level categories are the registry's, in the order the home screen
shows their rows: **3D Rendering, 2D Rendering, Input Devices, Audio, GUI,
Games, Misc** (`TB_DEMO_CATEGORIES` in `demo/CMakeLists.txt`). A `CATEGORY`
that begins with none of them stops the build, naming them. A category
without a demo has no row.

`demo/CMakeLists.txt` finds every directory of `demo/scenes/` that has a
`CMakeLists.txt`, in the order of their names, compiles each demo's sources
into `badger`, and writes the registry, `demo_registry.c`, a table of
every demo's arguments (`tb_host_entry`). A demo's files are copied beside
the executable, to `Demo/Demos/<NAME>/`, and the scene reads them through
`tb_host_context_files()`.

The CMake target is `badger_studio`, since the engine's library is the
target `badger`; the executable is named `badger`.

## Scenes

`badger/host.h` is the scene interface. A host scene is a table of
functions, `tb_host_scene`, which the host calls in this order, as Unreal
calls a world's actors and Godot a scene tree's nodes:

```
create -> load* -> enter -> (tick* update draw)* -> leave -> destroy
```

| Function | When | Unreal and Godot |
| --- | --- | --- |
| `create` | Under the black, once the home screen has faded out: make the scene's state, quickly | the constructor, `_init` |
| `load` | Once a frame under the black until it returns `TB_HOST_LOAD_DONE`, with its progress from 0 to 1; `TB_HOST_LOAD_FAILED` returns home and says so | async loading |
| `enter` | Once loaded, under the black: the scene is about to be seen | `BeginPlay`, `_ready` |
| `tick` | At the simulation's fixed rate, `engine.tick_rate` a second, while the scene is not paused | `_physics_process` |
| `update` | Once a frame, before drawing, paused or not | `Tick`, `_process` |
| `draw` | Between the renderer's begin and end: the scene's meshes and its canvas | |
| `event` | A window event while the scene plays; true takes it | `_input` |
| `pause`, `resume` | The host's pause menu opened or closed | |
| `resize` | The frame's size in pixels changed | |
| `settings_changed` | A setting changed (`TB_HOST_CHANGE_SETTINGS`), or the renderer moved to another backend (`TB_HOST_CHANGE_RENDERER`) | |
| `leave` | After the fade back to black | `EndPlay`, `_exit_tree` |
| `destroy` | Release the state, which may be half made by a failed `create` or `load` | the destructor |

Only `draw` is required, unless the scene is a developer demo of the
[kit](#the-kit), which names its kit scene in `kit` and no function. A
scene's time, `tb_host_time`, counts its frames and ticks, the tick's
length, the real time since the last frame, the simulated time since it
entered, and how far a frame is between two ticks, for drawing motion
smoothly. While the scene is paused, it runs no ticks and its simulated time
stands still; frames go on, with `paused` set.

A host scene is not a scene of actors ([`badger/scene.h`](scripting.md)): it
is what the host runs, which may load one, as *Scripted Fireflies* does.

### The context

The host gives each scene a `tb_host_context`, from `create` to `destroy`:

| Function | Gives |
| --- | --- |
| `tb_host_context_renderer()` | The renderer: meshes, lights, the canvas, the viewport |
| `tb_host_context_window()`, `tb_host_context_window_system()` | The window and its system |
| `tb_host_context_settings()`, `tb_host_context_engine_settings()` | The settings, and the engine's by field |
| `tb_host_context_mixer()` | The mixer the host plays to the audio device, opened at the first call |
| `tb_host_context_release_clip()` | Gives the host a clip to destroy once no voice plays it |
| `tb_host_context_gamepads()` | The gamepads, which the host polls once a frame |
| `tb_host_context_fonts()` | The engine's font catalog |
| `tb_host_context_files()` | The demo's files, mounted at the root of a VFS |
| `tb_host_context_entry()` | The demo as it was registered |
| `tb_host_context_launch()` | What the command line asked of the demos: `--ui-scale`, `--inspector`, `--cpu-skinning`, and whether a card is being captured, when a demo draws none of a developer's overlays |
| `tb_host_context_name()` | The host's name, which its messages begin with |
| `tb_host_context_set_camera()`, `tb_host_context_set_clear()` | The camera the frame is drawn from, and the color behind everything |
| `tb_host_context_set_whole_window()` | Lay the scene out as a tool is, in logical pixels over the whole window, with no design size |
| `tb_host_context_log()` | A line in the log, after `badger: <name>:` |
| `tb_host_context_return_home()` | Go home after this frame, fading out |

### What a scene must not do

- Create a window, or run a game loop: the host has them.
- Leave anything in the renderer: a scene removes the lights it adds, and
  restores the sky and ambient light it changes, by `destroy`.
- Leave a voice playing: it stops its voices by `leave`, and gives its clips
  to `tb_host_context_release_clip()` by `destroy`, since a voice it stopped
  may still be fading on the audio device's thread.

### Threading

Stage-owned. The host calls every function of a scene, and a scene calls
every function of its context, on the thread that runs the game loop, which
renders. A scene may run work on jobs of its own, and waits for them by
`leave`.

## Moving between scenes

The host never shows a frame of a scene half made. Choosing a demo fades the
home screen to black; the scene is made, loaded and entered under the black,
with a thin bar showing the load's progress; its first frame is drawn while
the frame is still black, and the black then lifts. Returning home reverses
it: the scene fades to black, is left and destroyed, and the home screen
fades in. Exiting fades to black, leaves the scene, and quits.

Each fade takes `demo.fade_seconds` and moves by `demo.fade_easing`. The
fade covers the whole frame, the bars of the display policy included, and is
drawn each frame at the frame's size, so a window resized while it fades
stays covered. The mixer's master volume follows the fade, so a scene's
sound fades with its picture.

While anything fades or loads, the host takes no choice: input waits until
the home screen or the scene is settled.

The director (`src/host/host_director.c`) does all of this without drawing
or reading input, so that its tests drive it frame by frame.

## The home screen

The home screen is a television's: the focused demo's **hero** at the top
(its category, title, description, and the backends it draws with), over
**rows of cards**, several seen at once, a row for each top-level category
with a demo, in the registry's order, and the cards of a row by title. A
demo is in the row of its category's first part: `3D Rendering/Lighting` in
`3D Rendering`.

- The arrows, a gamepad's d-pad or left stick move the selection along a
  row and between rows; each row keeps the card it last had, and Up from
  the first row goes to the bar above (Options, Exit). Enter or A plays the
  selected demo. The mouse selects the card it is over, a click plays it,
  and the wheel moves between rows.
- A row scrolls so that its selected card is wholly seen. The rows scroll
  so that the selected row sits near the top, a third of the row above it
  peeking in, and the rows below it seen. The selected card grows and is
  ringed, its band rising to show its description; the card that had the
  selection shrinks back. Each eases toward where it goes at a rate that
  does not depend on the frame rate.
- A card is the picture of its demo that the build captured ([cards](#cards)), read from
  `Cards/<name>.png` among the host's files (`Demo/Cards/` beside the
  executable), or, without one, a gradient made in its category's color,
  each top-level category's a hue of its own. Its title is written along
  its foot.
- The bar at the foot hints at the controls, as the device the player last
  used names them: the keyboard's keys, or the buttons of the gamepad's
  family (A and B on an Xbox pad, Cross and Circle on a PlayStation pad).

**The list of categories** is the home screen's second view: every demo in
a tree of its categories, nested by `/` (`3D Rendering`, then `Lighting`,
then *Spinning Shapes*), the top-level categories in the registry's order
and the rest by name. Every category starts open. The arrows move, Right
opens a category and Left closes it, and Enter or A opens or closes the
category the focus is on, or plays the demo; a double click plays one. The
hero shows the demo the focus is on.

The bar's View button switches between the rows and the list, as do
Control+Tab and Control+Shift+Tab, and a gamepad's shoulders; the view
shown keeps its place when the other is shown, and when a demo returns
home.

Everything is laid out at 1920 by 1080 units and scaled to the viewport, so
the home screen is the same at every window size and display scale; a
taller window shows more rows.

The rows are a kind of widget of the host's own, `host_rows`, registered
with the GUI before `home.json` is loaded; the layout file places it, and
the hero's labels, as it places any widget. `src/host/host_rows.c` holds
their grouping, focus and scrolling, apart from drawing, for its tests;
`src/host/host_list.c` fills the engine's tree view, `list` in the same
layout file, with the categories.

## Cards

The build captures each demo's card (`badger_demo_cards`, on with
`TB_DEMO_CARDS`, after `badger` and its content): it plays the demo by
itself with `badger --demo NAME --card`, for its `CARD_TIME`, and saves the
last frame as `Demo/Cards/<NAME>.png` beside the executable, which the home
screen reads. `--card` gives the demo no home screen before it, no fades,
and none of a developer's overlays, in a window of 640 by 360 that draws as
fast as it can and never pauses, without the player's settings file,
compiling shaders at run time for the demos that compile their own, and on
a clock of one tick a frame, so that a frame shows the demo at the same
simulated time on every run, whatever the machine's speed: the same build
captures the same card each time. The renderer is
`TB_DEMO_CARD_ARGUMENTS`'s: WARP on Windows, the software adapter (lavapipe
or llvmpipe) on Linux, and Metal on macOS.

`demo/cards.cmake` keeps each card in `TB_DEMO_CARD_CACHE`, by the hash of
the demo's sources, its files, its card time and the capture's options; a
build whose demo has the same hash copies the card from there, so that a
build where nothing changed takes about a second. The rest are captured
`TB_DEMO_CARD_JOBS` at a time, half the machine's cores and at most six. A
demo whose card cannot be captured, as on a machine with no display, is
warned about, with the errors of its log, which is kept beside the cache,
and the home screen makes its card; the build goes on. Captures that a time
limit stopped beside others are made again one at a time, with a longer
limit, and one stopped then is said to be. A change to the
engine alone captures no card again: delete the cache for that.

## The shell

Every scene has the same shell around it, built with [the GUI](gui.md) from
the host's layout files, laid out at 1920 by 1080 units and scaled to the
viewport, then by `interface.scale` and `accessibility.text_size`.

The studio is drawn by the [look](gui.md#looks-and-appearances) the player
chose: `interface.look` (Badger, the engine's own after Apple's
interfaces; Solarized; or Classic) in `interface.appearance` (light or dark;
dark until they choose), in the engine's embedded fonts, and follows a
change of either as it is made. The home screen, its cards' focus, the
pause menu, the options, the load's progress and every plugin take their
colors from that one look, so the studio looks the same wherever it is
(decision [0043](decisions/0043-the-studios-look.md)). The host's theme
file, `Content/UI/host.theme.json`, gives the screens their sizes and
fonts and no color. Behind the home screen the host paints the look's
window color, and a menu over a scene dims it with the look's shadow, as a
sheet dims the window it is over.


- **Pause**: Escape, a gamepad's Start, the window losing the focus when
  `gameplay.pause_when_unfocused` is on, or the gamepad the player was using
  being unplugged or running out of power when
  `gameplay.pause_when_gamepad_disconnects` is on
  ([when a pad goes](game-loop.md#when-a-pad-goes)). The pause menu has
  Resume, Options, Return to home, and Exit to desktop. Back resumes.
- **Options**: the engine's options menu (`badger/options_menu.h`) over the
  engine's settings, from the host's options file: Display, Graphics (with the
  renderer switched to the next backend this build has, while the scene
  runs), Controls, Audio, Interface (the appearance and the look), and
  Accessibility; Apply saves the player's file,
  Revert and Defaults, and Back asks whether to keep changes not applied.
- **Exit to desktop** asks first. So does Back on the home screen, and the
  window's close button, unless `developer.quit_without_asking` is on.

The player's settings file is `badger/settings.cfg` in the user's
configuration directory.

## Input

The host reads the game loop's input ([input](input.md)), in one file,
`src/host/host_input.c`:

- The shell's GUI navigates by the first player's `ui` actions
  (`tb_gui_use_input()`): a gamepad's d-pad, left stick, A, B, shoulders and
  triggers, a held direction repeating; keys and the mouse reach the GUI as
  window events, by the player's bindings of the `ui` context.
- `ui_menu` from a gamepad, Start, pauses the scene that plays and resumes
  it; Escape, which drives `ui_menu` too, comes as a window event, and is
  taken once.
- The hint bar names the controls as `tb_game_loop_action_prompt()` names
  them for the device the player last used.

The loop opens the gamepads; a scene reads them through
`tb_host_context_gamepads()`, and its own input from its `event` function.

## The developer demos

The engine's developer demos show by eye what the tests check by numbers:
whether a triangle turns smoothly, how a window resizes, what validation
says. Each is a demo of `demo/scenes/` drawn with the [kit](#the-kit), on
the home screen with the rest; `--demo NAME --card` plays one by itself, as
the tests do.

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
| `level_designer` | GUI | [The GUI](gui.md) as a game engine's editor in miniature, around a 3D scene: [the level designer](#the-level-designer) |
| `rpg_ui` | GUI | [The GUI](gui.md) as a game's whole interface, by mouse, keyboard or gamepad: [the RPG interface](#the-rpg-interface) |
| `data_browser` | GUI | [The GUI](gui.md) as a data management application: [the data browser](#the-data-browser), a [table](gui.md#tables) over 100,000 records it holds none of |
| `graph_editor` | GUI | [The GUI](gui.md) as a node graph editor an application builds itself: [the graph editor](#the-graph-editor), a canvas widget painted through a [view](gui.md#images-and-canvases) |
| `file_browser` | GUI | [The GUI](gui.md) as a file browser: [the file browser](#the-file-browser), 10,000 entries as a [table](gui.md#tables) or an icon grid over one list |
| `settings_app` | GUI | [The GUI](gui.md) as a settings application: [the settings window](#the-settings-window), pages the [inspector](gui.md#the-inspector) makes from one table of fields |
| `text_editor` | GUI | [The GUI](gui.md) as a desktop application, a text editor in the shape of Notepad++: [the text editor](#the-text-editor) |
| `display` | Misc | [The display policy](display.md): the shapes, lit under a sky, in the viewport; the design's border, its corners and middle, the edge of what the viewport shows, a grid, pixel art still and turning, and a line of text, in the design's units; a GUI panel of a button for each hotkey; and what the window, the frame, the viewport, its design rectangle, its target, the mouse, the camera and the policy are. F1 to F7 change the aspect, the scale mode, the render mode, the design size, the window's mode, whether resizing keeps the design's aspect, and the camera's axis constraint; Alt+Enter switches windowed and borderless |
| `clear` | Misc | The swap chain cleared to a plain color |

Every developer demo takes the [display policy](display.md) from the
settings, as a game does: the host's design of 1920 by 1080, expanded, so
the 3D demos fill a window of any shape and see at least the design's view,
and `--set display.stretch_aspect=keep` letterboxes them instead. The
`gui`, `gui_tool`, `gui_fonts` and `audio` demos are tools, and lay
themselves out over the whole window with no design size
(`tb_host_context_set_whole_window()`), as a tool would in its default
file: their units are logical pixels. The inspector, the `ui` demo and the
frame time are overlays in logical pixels over the whole window, bars
included.

## The kit

A developer demo is a **kit scene**: a create, a draw and a destroy over a
`tb_host_kit` (`badger/host_kit.h`), which holds the scene's context, the
renderer and its device, the fonts of the catalog's roles at their sizes, a
shader compiler for the backend, the demo's files, and the fly camera. Its
host scene names the kit scene, and the host runs it with the kit:

```c
static const tb_host_kit_scene grid_kit = {
    .create = grid_create, .draw = grid_draw, .destroy = grid_destroy,
    .clear = {0.1f, 0.1f, 0.12f, 1.0f}};

TB_EXTERN_C const tb_host_scene demo_scene_grid = {.kit = &grid_kit};
```

The kit draws the scene at its simulated time, which stands still while it
is paused and is the same at any frame rate; flies the camera; draws the
inspector and the frame time over it, but not while the host captures a
demo's card; and gives the scene each window event before the inspector and
the camera, or after the inspector for a scene that takes the function keys
(`function_keys`). A scene that moves the camera itself says so
(`own_camera`), and the kit then flies none; one that covers the window
with its own interface has no frame time drawn over it (`no_status`). The
shapes, which several demos draw under what they
show, are the kit's (`tb_host_kit_shapes_create()` and its peers).

The kit draws through [the renderer](renderer.md); the `triangle` and
`textured` demos record their own RHI commands into its scene pass with
`tb_renderer_draw_custom()`, from pipelines the kit makes
(`tb_host_kit_pipeline()`). It draws text in the engine's own fonts, from
the font catalog: each role's font, at the role's size
([fonts](fonts.md#roles)); a build that carries none of them draws no text.
Labels are drawn in the renderer's default debug font, the UI role's.

The renderer's shaders come from the shader libraries the build writes
beside the executable. The `triangle` and `textured` demos' own shaders
are HLSL in their sources, compiled when the demo starts by the engine's
compiler, through DXC to DXIL for D3D12 and D3DCompiler to DXBC for
D3D11. Where DXC is missing, as on a machine without the Windows SDK or
under Proton, or where `shaders.runtime_compile` is off, the kit says so
when a demo starts, those two demos say why they cannot be drawn, and
every other demo is drawn. When the options move the renderer to another
backend, the kit takes the new device and its compiler, and makes those
two again (`forget`), since their objects went with the old device.

## The inspector

F1, or the backquote, shows and hides the inspector over any developer demo
(`--inspector` starts with it shown). Its **Settings** window lists every
engine setting, a header for each family, each changed by the widget its
type wants: a checkbox for a switch, a slider within its range for a number
or a whole number of a narrow range, a number dragged for a wide one, a
combo for a choice, and a text field for text. A change is made at the
runtime layer and applied at once: the game loop changes the window (its
mode, size, and display), the host gives the renderer the vertical sync
and anisotropic filtering, and the kit gives the camera its field of view.
Graphics begins with the overall quality, which sets every quality group,
as an options menu does (`tb_engine_settings_set_quality()`), and reads
custom when they differ. Each family can be restored to its defaults.
Settings the device is made with take effect at the next start; the
renderer is switched from the host's options. A setting's description is
its tooltip.

The host gives the renderer the quality the graphics settings
describe (`tb_renderer_quality_from_settings()`): the upscaler's mode and
the render scale, anti-aliasing, and the light and reflection quality.

Its **Frame** window shows the frame times of the last 120 frames as a
graph, their average and worst, the frames a second, the scene, the
backend and adapter, the renderer's profile (and why it is low), its render
size and the quality it draws with, where skinned meshes are skinned and why
(the GPU's compute pass, or the CPU), with a switch that forces the CPU to
compare the two, how long the GPU took over the frame and each of its
passes (`tb_render_graph_timings()`, on D3D12 and Vulkan), what the canvas drew in the
last frame, and the render graph's description of its passes and barriers
(`tb_render_graph_dump()`), read again every half second.

The inspector takes the mouse over its windows and the keys while it has
the focus, before the scene and the fly camera.

## The courtyard demo

`badger --demo courtyard` is where the renderer's settings are compared: what
they look like, and what each costs. Characters walk among a level kit's
blocks and plants, shapes turn round a pedestal, and lamps move through a
colonnade, under a day's, a sunset's or a night's sky. The scene is drawn at
3840 by 2160 whatever the window's size, and scaled to it; but on a Mac, or an
integrated GPU, a handheld's or a laptop's, it begins at the window's size and by the options menu's
settings, as V has it.
A pool, a ball of glass, a frosted pane and an amber one show
[what is seen through](renderer.md#what-is-seen-through).

| Key | Does |
| --- | --- |
| P | The next preset: native, low, medium, high, ultra |
| R | [Ray tracing](renderer.md#ray-tracing) on or off |
| Shift+R | The next level of ray tracing: low traces shadows, medium reflections too, high the light that bounces between surfaces too, and ultra follows paths of light |
| S | The next level of shadow maps, which draw shadows where rays do not |
| D | [DLSS](renderer.md#nvidia-dlss) on or off |
| Shift+D | The next level of DLSS: low is its performance mode, medium balanced, high quality, and ultra DLAA, which draws every pixel |
| A | [Ambient occlusion](renderer.md#ambient-occlusion) on or off, which is seen where rays trace no bounced light: ray tracing off, low or medium |
| E | [Reflections of what is on the screen](renderer.md#reflections-of-the-screen) on or off, which are seen where rays trace none: ray tracing off or low |
| X | [Automatic exposure](renderer.md#exposure) on or off: whether the brightness is found from the scene |
| N | [Ray Reconstruction](renderer.md#nvidia-dlss) on or off: whether DLSS or the engine denoises the rays |
| G | [Frame generation](renderer.md#frame-generation) on, at a frame between two, or off; the panel offers more |
| L | [Low latency](renderer.md#low-latency) off, on, or boost |
| B | [The picture](renderer.md#the-picture) of a film camera on or off: bloom, motion blur, grading, a vignette, grain and fringes |
| J | [Mist](renderer.md#fog), and the lights' beams in it, on or off |
| I | [Particles](renderer.md#particles) on or off: a brazier's flames, sparks and smoke, with the light they give, and dust in the air |
| Q | [Depth of field](renderer.md#depth-of-field) on or off: a long lens, wide open, focused on what stands in the middle |
| Z | [Decals](renderer.md#decals) on or off: scorched stone about the brazier, puddles, chipped plaster, and wet footprints that dry behind those who walk |
| O | [High dynamic range](renderer.md#high-dynamic-range) on or off, on a display in its HDR mode |
| U | The next level of the engine's own upscaling, which draws where DLSS is off or cannot run: low draws the fewest pixels |
| C | Compares: draws with the levels kept aside, at first the native preset's, and keeps these; C again goes back |
| M | Measures every setting, as below; M again stops it |
| K | The next sky |
| F | The fair on or off: 112 lanterns that light what is under them, 48 visitors, hills and more glass, which is many times the yard's work |
| V | Draws by the settings of the options menu, its Profile among them, and not by the levels above |
| Space | Stops and starts what moves |
| T | Stops and starts the camera's tour; a drag turns the camera, and the wheel brings it nearer |
| H | Hides and shows the panel |

The panel has the same choices, and reads out the frames rendered and the frames
shown a second, which are more where some are generated, the time from a
frame's input to its drawing, the size drawn
and the size shown, what rays trace or why they do not, the upscaler that ran or why DLSS did not, and the GPU's time for the frame and for each pass, where
the backend has a clock ([how long passes
take](render-graph.md#how-long-passes-take)).

**Measuring.** M, or the panel's button, draws the same moments of the yard
with ray tracing and DLSS each off, at each level and together, thirteen
settings in all, and gives the options back. It writes `courtyard-results` in the
working directory: a picture of the last frame of each, and `report.md`, a table
of the size each drew at, the upscaler that ran or why it did not, and the
GPU's mean and slowest time over 240 frames. No frame is generated meanwhile.

Its models and photographed skies are in the repository, all CC0, with their
sources in a README beside them. DLSS needs a GeForce
RTX, and NVIDIA's libraries, which `python tools/fetch_streamline.py` fetches (61
MB) before a build; without them the panel says what is missing.

## The foundry demo

`foundry` is a map: an entrance, a casting hall over channels of lava, corridors, a dark
store, a walk across a shaft, and a cistern. It is indoors and dark, and its lamps, which
are steady, failing, pulsing or burning, light all of it, with shadows, fog, embers, steam,
water, glass and marks. It is drawn as the player's graphics settings say, on every backend.

The camera goes round it by itself, from the hall. A click, or W, A, S and D, begins to walk: the mouse
looks, Shift runs, Escape gives the mouse back, and T returns to the camera's own way. Lava
takes one back to where one last stood.

The map is a grid of sectors, each a letter with a floor and a ceiling at heights of its
own, in `demo/scenes/foundry/src/foundry_map.c`. That file knows no renderer, and its tests
check that the map is closed, that all of it is reached on foot, and that the camera's way
is clear. Its surfaces are Poly Haven's, CC0, with their sources in a README beside them.
Tests draw it by each renderer a platform has and compare the picture
([pictures of a demo](testing.md#pictures-of-a-demo)).

The [presets](settings.md) hold their rates all the way round it. Each line is one round at
twice its speed, fullscreen, with how wide the scene was drawn and the share of frames that took
over a tenth longer than their rate allows:

| | Preset | GPU | Width drawn | Late |
| --- | --- | --- | --- | --- |
| RTX 4090, D3D12, 2560 wide | Performance, 60 a second | 5.7 ms | 2560 | 6.7% |
| | Balanced, 40 | 8.0 ms | 2560 | 1.4% |
| | Quality, 30, with rays | 15.9 ms | 2560 | 0.8% |
| Steam Deck, Vulkan, 1920 wide | Performance, 60 | 14.0 ms | 1248 to 1536 | none |
| | Balanced, 30 on its display of 60 Hz | 24.9 ms | 1728 to 1920 | none |
| | Quality, 30, with rays | 31.3 ms | 1248 | 1.9% |
| M1 Max, Metal, 3456 wide | Performance, 60 | 13.4 ms | 2074 to 2592 | 0.3% |
| | Balanced, 40 | 19.7 ms | 2592 to 3283 | 0.5% |
| | Quality, 30 | 24.3 ms | 3283 to 3456 | 0.5% |

The RTX 4090's late frames are not for want of its GPU, which was idle for most of each; what
makes them late is not known. The Steam Deck drew for a
display of 1080p, and draws less for its own of 800p.

## The ui demo

In the `ui` demo the interface sees the window's events first: it takes
the mouse over its windows, and the keys while a text field or Tab has its
focus, and the fly camera has the rest. Tab moves the interface's focus.
`--ui-scale` draws the interface at a share of the display's scale, to look
at it larger or smaller; it zooms the inspector too.

## The gui demo

In the `gui` demo the GUI sees the window's events first, as the interface
does in the `ui` demo: it takes the mouse over the form, the keys while a
widget has the focus, Tab, and the arrows, and the fly camera has the rest.
The demo is used from the keyboard alone: an arrow focuses the Rename
button, the arrows move the focus by [navigation](gui.md#navigation),
ringed while the keyboard moves it, Enter or Space presses, and Escape
pauses, as in every demo. Resizing the window lays the form out again: its
middle column takes the extra width, and an empty row the extra height.
`--ui-scale` is the GUI's factor on top of the display's scale.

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

The `gui_tool` demo covers the window with the GUI, which takes every key
but Escape, which pauses. Drag the sash between the outliner and the
notebook, and a heading's right edge to widen its column.

The `gui_fonts` demo covers the window as `gui_tool` does. It is made in
C alone, with no layout file, as a tool is written with Tkinter: a paned
window, a tree view filled from the catalog, an entry on a text variable,
a canvas widget whose callback draws the sample at each role's size in the
chosen font (`tb_gui_text_block::face`), and a grid of labels set when the
tree's selection changes. It starts on the UI role's font.

## The text editor

The `text_editor` demo is a text editor in the shape of Notepad++, made
from code with the retained GUI: the first capstone of the GUI's benchmark,
a desktop productivity application. It covers the window.

- **Documents** open in tabs, which are a
  [dock](gui.md#docks-and-workspaces)'s panels: dragged beside one another,
  floated, and closed by their marks. Each is a
  [text box](gui.md#a-text-box-in-an-editor) with a gutter of line numbers
  and a scroll bar beside it. A tab is marked while its document holds
  changes, and closing one asks whether to save them.
- **File** has New, Open, Save, Save As and Close. Open and Save As show
  the engine's own [file dialog](gui.md#file-browsers-and-file-dialogs)
  over the real file system. A file is read as UTF-8, and written back with
  the line endings it came with.
- **Edit** has Undo and Redo, Cut, Copy, Paste and Select All, and Find and
  Replace: a bar that finds as it is typed in, goes to the next match and
  the one before (Enter, Shift+Enter, F3), by the case and by the word, and
  replaces one match or all of them as a single edit to take back. The menu
  bar answers every accelerator.
- **C and JSON are in colors**, by the file's extension: comments, strings,
  numbers, keywords and types, directives, a JSON object's keys.
- **Preferences** (File > Preferences, Control+Shift+P) are a modal dialog
  of three pages: the font size and the tab width (numbers), wrapping, line
  numbers and indent (checks), the extension new files are given (text,
  checked when it is applied), the look (a list), light or dark, the text's
  scale (a slider), and four colors (color pickers). Apply, OK, Cancel and
  Restore Defaults do as they say; what is applied is drawn at once and kept
  in the user's configuration (`badger-text-editor/settings.cfg`), except in
  a run that counts its frames or captures a card.
- **The status bar** says the caret's line and column, the document's
  language and line endings, and whether it holds changes.

Its sources are apart by what they are: `text_document.c` (a file's text,
its language, every match replaced) and `text_highlight.c` (the tokens of C
and JSON) know nothing of widgets, and `text_editor_app.c` is the interface
alone, built in a GUI it is given. `tests/demo/text_document_test.c` tests
the first two, and `tests/demo/text_editor_app_test.c` builds the whole
editor with no window and drives it by the keys and the mouse it is fed: a
file opened through the dialog, typed in, taken back, searched and replaced
in, saved, closed with and without its changes, and a preference changed,
seen applied, and found again by the next run. What it leaves out is in
#660.

## The RPG interface

The `rpg_ui` demo is the interface of a small RPG, Lowmarsh, made from code
with the retained GUI over a scene of turning shapes that stands in for
the game. It shows that a game's whole interface is made with the GUI: no
widget of it is drawn by the demo but its icons, its map and its skill
tree, which use the paint's primitives, and it ships no art.

- **Laid out as a game is.** Its design is 1920 by 1080, fitted to
  whatever frame the window has by the studio's display policy, with the
  GUI at one and a half times the design's units, so its text is read
  from a sofa. The display keeps to the frame's corners as the frame
  widens.
- **Menus.** A main menu; settings on Audio, Video and Controls pages,
  each control bound to the game's settings both ways, with Defaults; and
  saved games, to save in or to load, with a question before anything is
  lost. Screens give way to one another by sliding, fading and zooming,
  and none is made or destroyed for it.
- **The heads-up display** is over the game, and what only shows lets the
  mouse through to it: health and stamina that ease to a blow, the
  effects on the hero in rings of the time they have left, a map, the
  quests followed, and what the game says in passing, as
  [toasts](gui.md#radial-indicators-and-toasts). Its bar takes the mouse:
  abilities under rings of their cooldowns, two supplies, and the
  screens.
- **The inventory** is the game's bag and what the hero wears. An item is
  dragged with the mouse, or picked up with Accept, carried by the
  directions and put down with Accept. Stacks join; gear goes only where
  it fits, and a slot that refuses flashes, is nudged, and says why. An
  item's card is the tooltip of its slot, a filter dims what it leaves
  out, the bag is sorted four ways, and a slot's menu uses, wears and
  throws away.
- **A skill tree** of nodes and curves in a view that is dragged and
  zoomed and walked by the directions; **a journal** of a list beside a
  page; and **a conversation** written out a few characters at a time,
  with choices.

| Input | Does |
| --- | --- |
| Arrows, a d-pad or the left stick | move the focus |
| Enter, or A | chooses; picks an item up and puts it down |
| Backspace, or B | goes back; lets go of an item |
| The shoulder buttons | turn the pages of the settings |
| X | opens the menu of the slot with the focus |
| I, K, J, T, M (Y and Start on a gamepad for I and M) | the bag, skills, journal, a conversation, the menu |
| 1 to 6 | abilities and supplies |

The game (`rpg_state`) knows nothing of the GUI, and the screens
(`rpg_screens`) are built by functions that take a GUI, so
`tests/demo/rpg_screens_test.c` builds every screen without a window and
drives it by fed events and navigation: every control reached by the
directions alone, an item dragged, stacked, carried, refused, sorted,
filtered and thrown away, each screen opened and closed at 30 and 144
frames a second, and every screen checked at 1280 by 720, 1920 by 1080,
2560 by 1440, 3840 by 2160, 1920 by 1200 and 3440 by 1440: no two
controls overlap, each is inside the frame and reached by the mouse, and
no text is smaller than 10 pixels. `tb_bench gui` times its display and
its inventory. A gamepad is read from the host's gamepads and turned into
the GUI's actions by the scene; the demo plays no sound and never rumbles.
## The data browser

The `data_browser` demo is a data management application: an inventory of
100,000 generated parts in a [table](gui.md#tables). It covers the window,
as a tool does.

- **The table holds no record.** The demo's store is the table's data
  source: the table asks it for the cells of the rows in view, so a frame
  costs what the window shows. A part that has run out has its quantity in
  red, by the source's cell color.
- **Sorting.** A click on a heading sorts every record by it, numbers as
  numbers and text as text, and another click the other way.
- **Searching.** The search field shows only the rows that hold what is
  typed, in any column.
- **Editing.** A double click on a cell, or F2, edits it in place. The
  store checks what was typed by its field's rule (a name of 1 to 23
  characters, one of the categories, a whole quantity, a price), and a
  text it refuses keeps the editor open while the status bar says why. An
  id is not edited.
- **Rows.** Add appends a part and scrolls to it; Delete removes the rows
  chosen, with Shift and Control choosing several.
- **Files.** Export writes the records as comma-separated values to
  `badger-data-browser.csv` in the user's data directory, and Import reads
  them back, all or nothing: a line that breaks a rule is named, and
  nothing is replaced.

Its three files show the split a tool keeps: `data_store.c` is the records
and their rules, with no GUI; `data_browser_ui.c` builds the window on any
GUI, which is how its tests drive it without a window; and
`data_browser.c` is the studio's scene.

## The graph editor

The `graph_editor` demo is a node graph editor. The GUI has no kind for
one: the demo makes it from a canvas widget, a paint
[view](gui.md#images-and-canvases), bindings, a menu and an
[inspector](gui.md#the-inspector), which is what an application with a
drawing of its own does. It opens on 1,000 nodes of arithmetic in chains.

- **Nodes** hold a number, add, multiply or negate their inputs, or show a
  result. Each shows what it comes to, worked out again as the graph is
  edited; a node with an input that is not joined shows `?`.
- **Links.** Drag from an output to an input, or onto a node for its first
  free input. Drag a link off an input to let it go, or to join it
  elsewhere. A link that would make a loop is refused, and the status bar
  says so.
- **The view.** The wheel zooms about the mouse, the middle button (or Alt
  and the left) pans, and F frames the whole graph. Only what the view
  shows is painted, and below a third of its size a node is its shape
  alone.
- **The selection.** A click selects a node, Control toggles one and Shift
  adds one; a drag over nothing selects by a band. The selected nodes are
  dragged together.
- **Editing.** Control+C, Control+V and Control+D copy, paste and
  duplicate nodes with the links among them; Delete removes them with
  their links; Control+G puts them in a group, which frames them wherever
  they go and is dragged by its heading, and Control+Shift+G takes them
  out. A right click opens a menu of all of it, and adds a node where it
  was clicked.
- **The inspector** shows the one node selected: its title and, for a
  number, its value, which change the graph as they are typed.

As the data browser's, its files are a model with no GUI
(`graph_model.c`), a window built on any GUI (`graph_editor_ui.c`), and
the studio's scene.

## The file browser

The `file_browser` demo is a file browser. It opens on 10,000 generated
entries that are on no disk, so that it opens the same everywhere, and
shows any folder of the disk the same way.

- **Two views of one list.** The segmented control shows the entries as a
  list in columns (a [table](gui.md#tables)) or as a grid of icons (an
  icon view). Both ask the demo's list for what they draw, so neither
  holds an entry, and a frame costs what the window shows.
- **Folders.** A double click or Enter opens a folder; Up, or Backspace,
  shows the folder above. The address holds the path, and Enter in it goes
  where it says. Disk shows the folder the program is in. A path that is
  no folder changes nothing, and the status bar says so.
- **Searching.** The search field shows the entries whose names hold what
  is typed, in both views.
- **Renaming.** F2, or a double click on a name in the list, edits it in
  place. A name that is empty, has a slash or a colon, or is another
  entry's is refused: the editor stays, and the status bar says why. In a
  folder of the disk the file is renamed on the disk.
- **Moving.** In the grid, an entry dragged onto a folder moves into it,
  on the disk when the folder is of the disk; dropped on a file it stays.
- **The pictures** of the grid are two images the demo draws into pixels
  itself, a folder and a sheet.

Its files are a list with no GUI (`file_list.c`), a window built on any
GUI (`file_browser_ui.c`), and the studio's scene.

## The settings window

The `settings_app` demo is a preferences window: General, Appearance,
Editor and Audio pages of eighteen preferences of every kind (text, a
choice, a check, whole numbers and fractions within ranges, and a color
through the color picker).

- **No row is written by hand, and no file.** The preferences are a C
  structure and one table that says what each member is (`prefs.c`): the
  data model's [table of members](data-model.md#c-structures). The
  [inspector](gui.md#the-inspector) makes each page from the table, and
  the library sets the defaults, compares two structures and saves and
  loads the file by the same table, so a preference added to it is in the
  window and in the file.
- **An edit is checked.** A value outside its field's range is kept within
  it; a name that is empty or too long is refused, put back, and the
  reason said beside the buttons.
- **Apply, Cancel, Defaults.** The window edits a copy. Apply puts it in
  force, Cancel shows what is in force again, and Defaults shows the
  defaults, which Apply then puts in force. Apply and Cancel answer only
  while something differs, and Defaults only while the window does not
  show them.
- **What is applied changes the window**: its look, and whether it is
  light or dark. The accent color is kept, and not yet used.
- **The file.** Apply saves the preferences as JSON to
  `badger-settings-demo.json` in the user's configuration directory
  (`tb_data_struct_save_file()`), and the window loads them when it opens
  (`tb_data_struct_load_file()`). A file at fault is refused whole, its
  line, its member and the reason said, and the defaults stand.

## The level designer

The `level_designer` demo is a game engine's editor in miniature, made from
code with the retained GUI: the strongest test of the GUI as a tool's. It
covers the window, as a tool does, and opens with an actor chosen.

- **The panels** are a [dock](gui.md#docks-and-workspaces)'s, arranged as
  an editor's: the Scene in the middle, the Hierarchy (and Place) at its
  left, the Inspector (and Terrain, and Widgets) at its right, and the
  Assets, the Console, the Timeline and the Profiler as tabs under it. A
  tab is dragged onto the marks that appear to move its panel beside
  another, among another's tabs, or along the window's edge, and dropped
  anywhere else it floats. The Window menu shows a panel that was closed,
  and "Reset Layout" puts every panel back. The arrangement is kept
  between runs in the user's configuration
  (`badger/workspaces/level_editor.json`), except in a run that counts its
  frames (`--frames`) or captures a card, which is arranged the same every
  time.
- **The scene** is drawn in a [surface](gui.md#surfaces), a panel that is
  seen through: a terrain of heights, and actors standing for a game's.
  The right mouse button turns the camera about what it looks at, the
  middle one moves it, and the wheel moves it nearer. [Over the
  scene](gui.md#over-a-surface) are painted the outline of each chosen
  actor, three handles on the primary one (X, Y and Z: a handle dragged
  moves the actor along its axis, and Y lifts it off the ground), and a
  line of figures; and a gizmo in the corner shows which way the camera
  looks, and looks along the axis clicked. A click chooses an actor,
  Control adds to what is chosen, and an actor dragged by its middle
  follows the mouse over the ground.
- **The hierarchy** is a [tree](gui.md#trees) of the level's actors, which
  may be in one another: a Group is a folder of actors, and hiding it
  hides what is in it. Rows are chosen as a list's are, many at once; an
  item is dragged onto another to put its actor in it, or between two to
  move it among its siblings; F2 renames in place; a right click opens a
  menu (Rename, Duplicate, Delete, Group, Hide or Show, Frame); and the
  field over it searches, showing each actor found where it is. The tree
  shows the level and never the other way about: a drag changes the level,
  and the tree is then brought into step with it an item at a time, so ten
  thousand actors (`generate 10000` in the console) cost what changed.
- **The inspector** is the GUI's [inspector](gui.md#the-inspector) over
  the chosen actor's fields, a table of fields for each kind: every actor
  has a name, a position of three numbers, a rotation, a scale and a
  color; a player has a speed; an enemy a speed, a sight and a mood; a
  pickup a value; a finish a reach; a crate a stack. Its groups fold.
- **Undo and redo** (Edit, Control+Z and Control+Y) take back and make
  again every edit of the level, through a [history](collections.md#history): an actor
  added, deleted, duplicated, moved, lifted, renamed, moved in the
  hierarchy, grouped, hidden or painted; a field of the inspector; a
  stroke of the brush, however long, as one step; and a key set, moved or
  deleted. The Edit menu names the step ("Undo Move Crate 3"), and the
  tool bar marks the level Modified until it is as it was saved. While the
  focus is in a field, Control+Z is the field's own.
- **File** saves the level as JSON (Control+S), opens the one saved
  (Control+O), and begins a new one (Control+N), in the user's data
  (`badger/levels/level.json`); a run that counts its frames keeps none.
- **The assets** are what is dragged into the level: an actor of each
  kind, sixteen named materials, and a thousand generated ones. A tree of
  folders chooses which are shown in an [icon grid](gui.md#icon-grids),
  with a search field and a filter by type; a thumbnail is drawn the first
  time its item is seen, two an update, so a folder of a thousand opens at
  once and fills in. An actor dragged into the scene is added where it
  lands, and a material dropped on an actor is its color. The asset chosen
  is previewed, a double click or Use uses it, and a right click opens a
  menu.
- **The console** shows the log in a [table](gui.md#tables), a line a row
  and no widget for any: `log 100000` writes a hundred thousand. A check
  for each severity and a search field filter it, rows chosen are copied
  with Control+C, and the command line under it runs commands (`help`
  lists them), completes a name with Tab, and recalls what was typed with
  Up and Down.
- **The timeline** is drawn on a [canvas](gui.md#images-and-canvases): a
  ruler, a track for each actor with keys that folds open into its X and Z,
  a mark for each key, and a playhead. Key sets a key for the chosen actor
  where it is at the time shown; a click or a drag in the ruler moves the
  time, and the actors to where their keys put them; a key is chosen by a
  click and dragged to another time; the wheel zooms about the mouse, and
  the middle button pans; Play plays the animation. An actor with keys
  moved by hand is given a key, so that the move is kept.
- **The profiler** graphs the last frames' times, and the GUI's own
  update and paint (`tb_gui_stats_of()`), against its budget of 2 ms.
- **The terrain** is sculpted with a brush: Sculpt in the tool bar, then
  the left button over the ground. The Terrain panel chooses the brush
  (raise, lower, smooth, flatten), its radius and its strength.
- **Play** (the tool bar's button, or F5) runs the level: W A S D or the
  arrows move the player as the camera sees it, enemies that see them give
  chase and send the player back to the start, pickups are collected by
  touching them, and the finish ends the level. Nothing is edited
  meanwhile.
- **The look** is chosen in the tool bar: a combo box of the registered
  looks and a switch for the dark appearance, both bound to the engine's
  settings `interface.look` and `interface.appearance`, so that
  `--set interface.appearance=light` starts it light. It is dark by default.
- **The Widgets panel** is a gallery of every kind the tool itself has no
  use for, so that all of them are seen in each look.

It is in three parts, each ignorant of the next:

| Part | Files | What it is |
| --- | --- | --- |
| The level | `level_world`, `level_edit`, `level_file`, `level_console`, `level_assets`, `level_timeline` | The data and every operation on it, with its history; no GUI, no renderer. Tested alone (`level_world_test.c`, `level_edit_test.c`, `level_tools_test.c`) |
| The interface | `level_editor`, `editor_viewport`, `editor_hierarchy`, `editor_inspector`, `editor_assets`, `editor_console`, `editor_timeline`, `level_gallery` | Built by functions that take a `tb_gui`; no window, no renderer. It updates itself by a [timer](gui.md#timers). Tested in a GUI driven by events (`level_editor_test.c`) |
| The scene | `level_designer.c` | Gives the interface a GUI and a renderer, and draws the level in 3D behind it |

Its kit scene moves the camera itself (`own_camera`), and draws no frame
time over its interface (`no_status`). `tb_bench gui` times the editor's
window at rest and in use ([performance](gui.md#performance)).

## The display demo

The `display` demo shows the [display policy](display.md) and the
viewport it gives the window, to try a policy on windows of every size and
shape by resizing the window, or by its keys:

```
badger --demo display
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
the inspector shows it change; in this demo the backquote alone shows the
inspector, since the demo takes F1 to F7 first. The panel's buttons do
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
badger --demo display --set display.design_width=320 --set display.design_height=180 --set display.stretch_scale_mode=integer --set display.stretch_render_mode=viewport
```

In the canvas mode, the turning art's texels turn smoothly, the text and
the debug lines are drawn at the window's pixels, and the panel is crisp.
In the viewport mode, everything in the design's units, the 3D scene
included, is drawn at 320 by 180 and upscaled: the turning art stays on the
target's pixels, the text is a few pixels to the em, and the panel, laid
out at 960 by 540 units' worth, is too small to read, as a game's
interface not made for its design size would be. The facts in the corner
and the frame time stay crisp in both, as overlays.

## Testing

`--navigate=ACTIONS` gives the host actions, one a frame once nothing fades and,
of a scene run by itself, once it has begun:
`up`, `down`, `left`, `right`, `accept`, `back`, `next`, `previous`,
`tab_next`, `tab_previous`, `menu`, `wait`, `unplug`, which plugs a
fake gamepad in, presses a button of it and unplugs it, as the pad in the
player's hands going does, and `unfocus`, which is the window losing the
focus: a demo pauses, and a plugin, a tool, goes on. The script alone drives navigation during the
run. The host writes each scene's lifecycle, each
screen and each phase (`--trace` writes them without a script).

`--frames` with `--capture` makes any demo a check in CI: the tests play the
developer demos by name, as cards, on the null backend wherever there is a
window, and on WARP on Windows, on D3D12 and D3D11, and save their last
frame.

| Test | Checks |
| --- | --- |
| `host_settings.*`, `host_run.*` in `tb_tests` | The `demo` family; the runs refused before anything opens; a scene run by itself on the null renderer through its lifecycle, every part of its context given, a return home that ends the run, a scene that cannot be made failing it, and a scene played from home by a script; skipped without a display |
| `host_*` in `tb_internal_tests` | The rows' grouping by the registry's categories, focus, scrolling, easing, growth, hit test and colors; the director's lifecycle order, the fades' frames and darkness, a paused scene's time, returning home, loads in steps and loads that fail, exiting; the shell's home, list view, pause menu, options and exit question; the input's words; the kit's scene made, drawn under the inspector, made again on another device and released, its events, and a pipeline from HLSL |
| `menus_options.*` in `tb_tests` | The options menu's Apply, Revert, Defaults and Back |
| `studio.lists_its_demos`, `studio.help_is_written`, `studio.a_demo_not_registered_is_refused`, `studio.a_card_needs_a_demo`, `studio.writes_its_output_to_a_log_file` | The command line |
| `host_play.*` in `tb_internal_tests` | A game of one scene: its command line, a run from the files it carries, a pause menu with no home, and a damaged program refused |
| `studio.the_foundry_is_a_project` | The foundry tested and packaged by an installed `badger`, and its program copied alone into an empty directory: holding no Ruby, played, paused and exited, and its log kept where nothing reads its output; skipped without a display |
| `studio.the_host_plays_every_demo_and_returns` | Three demos played, paused and left by navigation alone from the rows, and one from the list, in a window on the null renderer; skipped without a display |
| `studio.captures_a_card_the_same_each_time` | A card captured twice as the build captures it, the same bytes both times, and a later frame different; skipped without a display |
| `studio.draws_*`, `studio.shows_*`, `studio.opens_audio_on_the_null_backend` | Each developer demo played by itself on the null backend wherever there is a window, and on Windows on D3D12 and D3D11 on WARP, under validation, its last frame saved; the inspector and audio from the home screen with fades that cut |
| `studio.opengl_*`, `studio.samples_a_checkerboard_on_metal` | The `textured` demo's checkerboard read back on OpenGL, Vulkan and Metal; and the `sky` demo paused while the device switches to another backend and back, or is lost and recovered |
| `studio.cooked_shaders_*` | On macOS, the `sky` demo paused while the device is recreated, lost, staged on a second device, or switched to OpenGL and back, drawn by the cooked shaders alone |
| `studio.selftest_finds_the_runtime_and_the_content` | `badger selftest` |

## Known gaps

- Cards are captured in a window: the renderer draws to a window, so a
  build machine with no display, as a headless CI runner, warns and makes
  every card.
- The options' Controls tab has no rebinding yet; the host takes it once the
  game loop's input is integrated.
- `badger`'s subcommands (`badger new`, `badger run`, `badger test`) wait
  for the author's design of the project manager.
