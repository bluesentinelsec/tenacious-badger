# The demo host

`badger-demo` shows every demo of the engine on a home screen. The player
chooses one, plays it, pauses it, changes the options, and returns home or
exits to the desktop. Each demo is a **scene** that the build registers: a
directory and one line of CMake. The host's code does not change when a demo
is added.

The host is a consumer of the engine's public API, as Burrow and the sandbox
are. It is built with the engine (`TB_BUILD_DEMO`, on when the engine is the
top-level project).

```
badger-demo                          # the home screen
badger-demo list                     # every demo, with its category
badger-demo --demo spinning_shapes   # play a demo at once
badger-demo --renderer d3d11         # draw with another backend
badger-demo --no-audio               # open no audio device
badger-demo --frames 120 --capture shot.png   # stop after 120 frames, saving the last
badger-demo --set demo.fade_seconds=1         # slower fades
```

## Adding a demo

A demo lives in a directory of `demo/scenes/`, with its sources and a
`CMakeLists.txt` of one line:

```cmake
badger_demo_add(NAME spinning_shapes TITLE "Spinning Shapes" CATEGORY "Rendering/Lighting"
    DESCRIPTION "A cube, a sphere and a torus turning on a floor, lit by a sun and two lamps."
    SOURCES spinning_shapes.c)
```

| Argument | Meaning |
| --- | --- |
| `NAME` | A lower-case word, unique among the demos: the scene's symbol is `demo_scene_<NAME>`, and `--demo NAME` plays it |
| `TITLE` | What the home screen calls it |
| `CATEGORY` | Where it belongs, nested by `/`: `Rendering/Lighting`, `2D/Canvas` |
| `DESCRIPTION` | A sentence or two, for the home screen |
| `SOURCES` | Its C sources, relative to its directory; one defines `const demo_scene demo_scene_<NAME>` |
| `BACKENDS` | Optional: the backends it draws with, by `graphics.renderer`'s names; none for every backend |
| `RESOURCES` | Optional: a directory of its files; `resources/` beside its `CMakeLists.txt` when there is one |

`demo/CMakeLists.txt` finds every directory of `demo/scenes/` that has a
`CMakeLists.txt`, in the order of their names, compiles each demo's sources
into `badger-demo`, and writes the registry, `demo_registry.c`, a table of
every demo's arguments. A demo's files are copied beside the executable, to
`Demo/Demos/<NAME>/`, and the scene reads them through `demo_files()`.

## Scenes

`demo/host/demo.h` is the scene interface. A scene is a table of functions,
`demo_scene`, which the host calls in this order, as Unreal calls a world's
actors and Godot a scene tree's nodes:

```
create -> load* -> enter -> (tick* update draw)* -> leave -> destroy
```

| Function | When | Unreal and Godot |
| --- | --- | --- |
| `create` | Under the black, once the home screen has faded out: make the scene's state, quickly | the constructor, `_init` |
| `load` | Once a frame under the black until it returns `DEMO_LOAD_DONE`, with its progress from 0 to 1; `DEMO_LOAD_FAILED` returns home and says so | async loading |
| `enter` | Once loaded, under the black: the scene is about to be seen | `BeginPlay`, `_ready` |
| `tick` | At the simulation's fixed rate, `engine.tick_rate` a second, while the scene is not paused | `_physics_process` |
| `update` | Once a frame, before drawing, paused or not | `Tick`, `_process` |
| `draw` | Between the renderer's begin and end: the scene's meshes and its canvas | |
| `event` | A window event while the scene plays; true takes it | `_input` |
| `pause`, `resume` | The host's pause menu opened or closed | |
| `resize` | The frame's size in pixels changed | |
| `settings_changed` | A setting changed (`DEMO_CHANGE_SETTINGS`), or the renderer moved to another backend (`DEMO_CHANGE_RENDERER`) | |
| `leave` | After the fade back to black | `EndPlay`, `_exit_tree` |
| `destroy` | Release the state, which may be half made by a failed `create` or `load` | the destructor |

Only `draw` is required. A scene's time, `demo_time`, counts its frames and
ticks, the tick's length, the real time since the last frame, the simulated
time since it entered, and how far a frame is between two ticks, for drawing
motion smoothly. While the scene is paused, it runs no ticks and its
simulated time stands still; frames go on, with `paused` set.

### The context

The host gives each scene a `demo_context`, from `create` to `destroy`:

| Function | Gives |
| --- | --- |
| `demo_renderer()` | The renderer: meshes, lights, the canvas, the viewport |
| `demo_window()`, `demo_window_system()` | The window and its system |
| `demo_settings()`, `demo_engine_settings()` | The settings, and the engine's by field |
| `demo_mixer()` | The mixer the host plays to the audio device, opened at the first call |
| `demo_release_clip()` | Gives the host a clip to destroy once no voice plays it |
| `demo_gamepads()` | The gamepads, which the host polls once a frame |
| `demo_fonts()` | The engine's font catalog |
| `demo_files()` | The demo's files, mounted at the root of a VFS |
| `demo_entry_of()` | The demo as it was registered |
| `demo_set_camera()`, `demo_set_clear()` | The camera the frame is drawn from, and the color behind everything |
| `demo_log()` | A line in the log, after `badger-demo: <name>:` |
| `demo_return_to_host()` | Go home after this frame, fading out |

### What a scene must not do

- Create a window, or run a game loop: the host has them.
- Leave anything in the renderer: a scene removes the lights it adds, and
  restores the sky and ambient light it changes, by `destroy`.
- Leave a voice playing: it stops its voices by `leave`, and gives its clips
  to `demo_release_clip()` by `destroy`, since a voice it stopped may still
  be fading on the audio device's thread.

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

Each fade takes `demo.fade_seconds` (0.35 by default; 0 cuts) and moves by
`demo.fade_easing`: `linear`, `smooth` (smoothstep, the default) or `cubic`.
The fade covers the whole frame, the bars of the display policy included,
and is drawn each frame at the frame's size, so a window resized while it
fades stays covered. The mixer's master volume follows the fade, so a
scene's sound fades with its picture.

While anything fades or loads, the host takes no choice: input waits until
the home screen or the scene is settled.

The director (`demo/host/demo_director.c`) does all of this without drawing
or reading input, so that its tests drive it frame by frame.

## The shell

Every scene has the same shell around it, built with [the GUI](gui.md) from
layout files in `demo/resources/Content/UI/`, laid out at 1920 by 1080 units
and scaled to the viewport, then by `interface.scale` and
`accessibility.text_size`:

- **Pause**: Escape, a gamepad's Start, or the window losing the focus when
  `gameplay.pause_when_unfocused` is on. The pause menu has Resume, Options,
  Return to home, and Exit to desktop. Back resumes.
- **Options**: the engine's options menu (`badger/options_menu.h`) over the
  engine's settings, from Burrow's options file: Display, Graphics (with the
  renderer switched to the next backend this build has, while the scene
  runs), Controls, Audio, and Accessibility; Apply saves the player's file,
  Revert and Defaults, and Back asks whether to keep changes not applied.
- **Exit to desktop** asks first. So does Back on the home screen, and the
  window's close button, unless `developer.quit_without_asking` is on.

The player's settings file is `badger-demo/settings.cfg` in the user's
configuration directory. The host's defaults design its screens at 1920 by
1080, expanded to fill any window ([display](display.md)).

## Input

`demo/host/demo_input.c` is the one file between the host and the engine's
input: Escape and a gamepad's Start are the menu; a gamepad's d-pad, left
stick, A, B and shoulders navigate the shell, a held direction repeating as a
key does; keys and the mouse go to the GUI as window events. Once the game
loop gathers input and the GUI navigates by the `ui_*` actions (#441), the
host moves onto them by changing this file.

A scene reads its own input from its `event` function and the gamepads.

## Testing

`--navigate=ACTIONS` gives the host actions, one a frame once nothing fades:
`up`, `down`, `left`, `right`, `accept`, `back`, `next`, `previous`,
`tab_next`, `tab_previous`, `menu`, and `wait`. It writes each scene's
lifecycle, each screen and each phase (`--trace` writes them without a
script).

| Test | Checks |
| --- | --- |
| `tb_demo_tests` | The director's lifecycle order, the fades' frames and darkness, a paused scene's time, returning home, loads in steps and loads that fail, exiting; the shell's home, pause menu, options and exit question; the input's words |
| `menus_options.*` in `tb_tests` | The options menu's Apply, Revert, Defaults and Back |
| `demo.the_host_plays_every_demo_and_returns` | Three demos played, paused and left by navigation alone in a window on the null renderer; skipped without a display |
| `demo.lists_its_demos` | The registry |

## Known gaps

- The home screen lists the demos in one column; the rows of cards by
  category and the hierarchical list follow.
- Cards captured at build time, and the hint bar of controller prompts.
- The options' Controls tab has no rebinding yet; the host takes it once the
  game loop's input is integrated.
- Burrow keeps its own copy of the options code until it moves onto
  `badger/options_menu.h`.
- Desktop exports carry Burrow alone; `badger-demo` is not packaged yet.
