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
badger-demo --software --validation           # WARP, under the API's validation
badger-demo --inspector --ui-scale 150        # the developer demos' inspector, larger
badger-demo --demo lighting --card --frames 121 --capture lighting.png   # a card, as the build captures it
```

The engine's developer demos, once the sandbox's scenes, are among them,
drawn with a kit of their own ([the developer demos](sandbox.md)).
`badger-sandbox` plays one of them by itself, for tests.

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
| `SOURCES` | Its C sources, relative to its directory; one defines `const demo_scene demo_scene_<NAME>` |
| `LIBRARIES` | Optional: libraries its sources need, such as a game's own |
| `CARD_TIME` | Optional: when its card is captured, in seconds after it begins, with at most three decimals; 2 by default |
| `BACKENDS` | Optional: the backends it draws with, by `graphics.renderer`'s names; none for every backend |
| `RESOURCES` | Optional: a directory of its files; `resources/` beside its `CMakeLists.txt` when there is one. A developer build reads them from the source tree over their copy, so that a file an author saves is read again |

The top-level categories are the registry's, in the order the home screen
shows their rows: **3D Rendering, 2D Rendering, Input Devices, Audio, GUI,
Games, Misc** (`TB_DEMO_CATEGORIES` in `demo/CMakeLists.txt`). A `CATEGORY`
that begins with none of them stops the build, naming them. A category
without a demo has no row.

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
| `demo_launch_of()` | What the command line asked of the demos: `--ui-scale`, `--inspector`, `--cpu-skinning`, and whether a card is being captured, when a demo draws none of a developer's overlays |
| `demo_set_camera()`, `demo_set_clear()` | The camera the frame is drawn from, and the color behind everything |
| `demo_set_whole_window()` | Lay the scene out as a tool is, in logical pixels over the whole window, with no design size |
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

The rows are a kind of widget of the host's own, `demo_rows`, registered
with the GUI before `home.json` is loaded; the layout file places it, and
the hero's labels, as it places any widget. `demo/host/demo_rows.c` holds
their grouping, focus and scrolling, apart from drawing, for its tests;
`demo/host/demo_list.c` fills the engine's tree view, `list` in the same
layout file, with the categories.

## Cards

The build captures each demo's card (`badger_demo_cards`, on with
`TB_DEMO_CARDS`, after `badger-demo` and its content): it plays the demo by
itself with `badger-demo --demo NAME --card`, for its `CARD_TIME`, and
saves the last frame as `Demo/Cards/<NAME>.png` beside the executable,
which the home screen reads. `--card` gives the demo no home screen before
it, no fades, and none of a developer's overlays, in a window of 640 by 360
that draws as fast as it can and never pauses, without the player's
settings file, compiling shaders at run time for the demos that compile
their own, and on a clock of one tick a frame, so that a frame shows
the demo at the same simulated time on every run, whatever the machine's
speed: the same build captures the same card each time. The renderer is
`TB_DEMO_CARD_ARGUMENTS`'s: WARP on Windows, the software adapter
(lavapipe or llvmpipe) on Linux, and Metal on macOS.

`demo/cards.cmake` keeps each card in `TB_DEMO_CARD_CACHE`, by the hash of
the demo's sources, its files, its card time and the capture's options;
a build whose demo has the same hash copies the card from there, so that
a build where nothing changed takes about a second. The rest are captured
`TB_DEMO_CARD_JOBS` at a time, half the machine's cores and at most six.
A demo whose card cannot be captured, as on a machine with no display, is
warned about, with the errors of its log, which is kept beside the cache,
and the home screen makes
its card; the build goes on. A change to the engine alone captures no
card again: delete the cache for that.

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

The host reads the game loop's input ([input](input.md)), in one file,
`demo/host/demo_input.c`:

- The shell's GUI navigates by the first player's `ui` actions
  (`tb_gui_use_input()`): a gamepad's d-pad, left stick, A, B, shoulders and
  triggers, a held direction repeating; keys and the mouse reach the GUI as
  window events, by the player's bindings of the `ui` context.
- `ui_menu` from a gamepad, Start, pauses the scene that plays and resumes
  it; Escape, which drives `ui_menu` too, comes as a window event, and is
  taken once.
- The hint bar names the controls as `tb_game_loop_action_prompt()` names
  them for the device the player last used.

The loop opens the gamepads; a scene reads them through `demo_gamepads()`,
and its own input from its `event` function.

## Testing

`--navigate=ACTIONS` gives the host actions, one a frame once nothing fades:
`up`, `down`, `left`, `right`, `accept`, `back`, `next`, `previous`,
`tab_next`, `tab_previous`, `menu`, and `wait`. It writes each scene's
lifecycle, each screen and each phase (`--trace` writes them without a
script).

| Test | Checks |
| --- | --- |
| `tb_demo_tests` | The rows' grouping by the registry's categories, focus, scrolling, easing, growth, hit test and colors; the director's lifecycle order, the fades' frames and darkness, a paused scene's time, returning home, loads in steps and loads that fail, exiting; the shell's home, list view, pause menu, options and exit question; the input's words |
| `menus_options.*` in `tb_tests` | The options menu's Apply, Revert, Defaults and Back |
| `demo.the_host_plays_every_demo_and_returns` | Three demos played, paused and left by navigation alone from the rows, and one from the list, in a window on the null renderer; skipped without a display |
| `demo.burrow_plays_through_the_host` | Burrow, from its library, played, paused, its options opened, resumed, returned home and played again; the mouse let go at each pause; skipped without a display |
| `demo.lists_its_demos` | The registry |
| `demo.captures_a_card_the_same_each_time` | A card captured twice as the build captures it, the same bytes both times, and a later frame different; `--card` without `--demo` refused; skipped without a display |
| `sandbox.*` | Each developer demo played by itself with `badger-sandbox`, on the null backend wherever there is a window, and on Windows on D3D12 and D3D11 on WARP, under validation, its last frame saved ([the developer demos](sandbox.md)) |

## Known gaps

- Cards are captured in a window: the renderer draws to a window, so a
  build machine with no display, as a headless CI runner, warns and makes
  every card.
- The options' Controls tab has no rebinding yet; the host takes it once the
  game loop's input is integrated.
- Desktop exports carry Burrow alone; `badger-demo` is not packaged yet.
- Burrow in the host has no rebinding of its controls (#446), and reads
  neither Burrow's settings nor its bindings file
  ([Burrow in badger-demo](burrow.md#burrow-in-badger-demo)).
