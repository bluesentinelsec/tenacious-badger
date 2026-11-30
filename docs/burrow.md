# Burrow

`burrow` is the engine's showcase game: a graybox first-person shooter,
under construction. For now it is a room to fly through. It opens a window
as [the display settings](settings.md#burrow) say, makes [a renderer](renderer.md)
on it, shows its main menu over the room, and runs [the game loop](game-loop.md),
which moves the player at fixed ticks and draws the room between them.

```
burrow                                  # play, on the platform's best renderer
burrow --renderer=d3d12                 # on a renderer named outright
burrow --renderer=null                  # in a window, drawing nothing: for tests
burrow --frames=120                     # stop after 120 frames
burrow --navigate=down,accept           # walk the menus, one action a frame: for tests
burrow --headless --frames=30           # no window: the loop and the player alone
burrow --log-file=burrow.log            # the output in a file, as under a launcher or Proton
burrow settings                         # every setting, and where its value comes from
burrow check                            # say that it starts against its engine
```

## Playing

| Action | Keyboard and mouse | Gamepad | Does |
| --- | --- | --- | --- |
| look | the mouse, while it is captured | the right stick | Looks around |
| move | W A S D | the left stick | Fly forward, back, left and right, level whatever the view's pitch; a stick part of the way flies part of the speed |
| jump | Space | south: A, Cross | Rise |
| crouch | Left Ctrl or C | east: B, Circle | Sink |
| sprint | Left Shift | the left stick pressed | Two and a half times as fast |
| interact | E | west: X, Square | Nothing yet: the room has nothing to use |
| pause | Escape | Start: Menu, Options | Pauses: the [pause menu](#the-menus) |
| | Left click | | Captures the mouse again, should the system have let it go |

Burrow's controls are [actions](input.md) of the context `gameplay`, in
`resources/burrow/Content/Input/burrow.input.json`, which the game loop's
input ticks with the game (`burrow_controls.c`). While playing, `gameplay`
is above the engine's `ui` context on the player's stack; while a menu
shows, `ui` is above it, and both are put on the stack again at the change,
so that the Escape or Start that paused does not also go back, nor the one
that resumed pause again. The mouse turns the view as it moves, at once,
from the window's events; a stick turns it at the ticks, half a turn a
second at full tilt, by `controls.gamepad.horizontal_sensitivity` and
`vertical_sensitivity` and `invert_y`, past `controls.gamepad.right_dead_zone`.
Any pad plugged in plays: the game loop gives every pad to Burrow's one
player.
Play captures the mouse, in relative mouse mode
(`tb_window_set_relative_mouse()`): the cursor is hidden and held in the
window, and the view turns by the mouse's own motion. The view looks up and
down at most 89 degrees, short of straight up, where its yaw would lose its
meaning. `controls.mouse.sensitivity` scales how far it turns, and
`controls.mouse.invert_y` turns it the other way up and down.

The player flies through everything, as a noclip camera does: there is no
collision yet (#313). Forward and sideways moves are level, relative to
where the player faces, so looking down does not fly into the floor; rising
and sinking are straight up and down. Moving diagonally is no faster than
moving straight.

## The menus

Burrow's menus are built with the engine's [retained GUI](gui.md) from
[layout files](gui.md#layout-files) in Burrow's content, and drawn in the
[game theme](gui.md#the-built-in-themes): bronze buttons and slate panels
of nine-slice images, headings in Source Sans 3 and text in Source Serif 4.
They are laid out at 1920 by 1080 units in the viewport of Burrow's
[display policy](display.md), which its default file sets at 1920 by
1080, expanded: a window of another shape shows more units around the
design, as it shows more of the room behind the menus, and no bars. The
pause and options menus are centered in it by their grids' weights; the
main menu keeps its margin from the window's left edge. Whatever the
policy's design size,
at the default interface scale the menus show 1920 by 1080 units. The
Accessibility tab applies `interface.scale` to the whole menu and
`accessibility.text_size` to the text used for layout and drawing. Menus
scroll when their controls exceed the viewport, including on keyboard or
gamepad focus changes.

| Screen | Shows | Back |
| --- | --- | --- |
| Main menu | Burrow's title over the room, which a camera circles; Play, Options, and Quit | asks whether to quit |
| Pause menu | Escape while playing, or the window losing the focus as `gameplay.pause_when_unfocused` says, over the room frozen and shaded; Resume, Options, Quit to menu, and Quit | resumes |
| Options | A notebook with Display, Graphics, Controls, Audio, and Accessibility tabs; Defaults, Revert, Apply, and Back | goes back to the menu it was opened from |

The game starts at the main menu, with the world paused and the mouse the
menus'. Play captures the mouse and starts the world; a menu over it
releases the mouse and pauses the world (`tb_game_loop_set_paused()`);
Quit to menu ends the game under way, and the next Play starts afresh.
Quit asks first, in a message dialog, unless
`developer.quit_without_asking` says not to, as it does in developer
builds; Back from the main menu always asks.

**Navigation.** Every screen is used with the keyboard alone, or a gamepad
alone, by the engine's `ui` actions ([navigation by
actions](gui.md#navigation-by-actions)): each screen gives its first widget
the focus as it shows, the arrows, the d-pad or the left stick move it,
Enter, Space or south presses, Escape or east goes back, and Control+Tab or
the shoulders turn the options' tabs. Start resumes from the pause menu.
`controls.gamepad.confirm_button` set to `east` swaps the face buttons, as
Nintendo players expect. The mouse works as well. `burrow_menus_navigate()`
takes navigation actions directly, as `--navigate` gives them.

**The options.** Each option edits an engine setting
([settings](settings.md#the-engines-settings)) through a variable bound to
it deferred (`tb_var_bind_setting_deferred()`): the widget shows the
setting's value, and a change waits until it is applied, as players
expect of an options menu.

| Button | Does |
| --- | --- |
| Apply | The settings take every change, at their runtime layer, and the player's settings file is saved |
| Revert | Every change is let go of: the widgets show the settings' values again |
| Defaults | Every option shows its default, Burrow's own (`burrow_defaults.cfg`) or else the engine's, without the player's choices or the command line's; applied as any change is |
| Back | With changes waiting, asks whether to keep them: Yes applies them, No lets go of them, Cancel stays |

The status line says while changes wait. A display change takes effect
when it is applied: the game loop applies the window's settings, and
Burrow its renderer's and its camera's, at the next frame. The
confirmation that reverts a display mode after fifteen seconds is still to
come (#252).

| Tab | Options |
| --- | --- |
| Display | Window mode, display (named as the system names them), vertical sync, frame limit, brightness; the crosshair, the HUD's opacity, the performance overlay, and pausing in the background |
| Graphics | Field of view, upscaler and its quality, render scale, sharpening, anti-aliasing, texture filtering, motion blur |
| Controls | The mouse's sensitivity, inverted look, and raw input; the gamepad's sensitivities, inverted look, vibration, and confirm button; and the bindings |

**Bindings.** The Controls tab lists each control with its keyboard key and
its gamepad button, as the player has them bound. Choosing one listens for
the next key or button of its device (`tb_input_listen()`); Escape or Start
cancels, and while it listens the menus take no input, so the key pressed
is the binding's alone. A key another control had is given that control's
old key, so that no key does two things. Every change is saved at once to
`bindings.json`, beside the player's settings file, as the differences from
Burrow's defaults ([bindings files](input.md#bindings-files)), and loaded at
the next start. Reset Controls binds every control to its default.
Movement on the stick is not rebound.
| Audio | The master, music, effects, voice, and interface volumes, muting in the background; subtitles, their size and their background |

### Editing the menus

The menus are four files in `resources/burrow/Content/UI/`, read through a
[VFS](vfs.md) by their paths in Burrow's content:

| File | Holds |
| --- | --- |
| `main_menu.json` | The main menu: its title, its buttons, and the engine's version |
| `pause_menu.json` | The pause menu |
| `options_menu.json` | The options: the variables bound to settings, and the notebook's pages |
| `burrow.theme.json` | A [theme file](gui.md#theme-files) over the game theme: its fonts' sizes and paddings for 1920 by 1080 units, and the menus' own style classes (`Banner.Label`, `Tagline.Label`, `Field.Label`, `Hint.Label`, `Panel.Frame`) |

Edit them as text, by the [format](gui.md#the-format). A developer build
reads them from the source tree, and loads each again as it is saved,
while the game runs ([hot reload](gui.md#hot-reload)): a file that fails
to load is reported on standard error, and the menu stays as it was.

What the files reach of the game, they reach by name:

- **Commands.** A button's `command` is one Burrow registers: `play`,
  `resume`, `options`, `quit_to_menu`, `quit`, `back`, `apply_options`,
  `revert_options`, and `default_options`.
- **Variables.** `options_menu.json` declares a variable for each option,
  with the `setting` it edits and `"deferred": true`; a choice is an
  integer variable, its index, which a combo box shows by its `values`
  in the choices' order.
- **Paths.** Code finds three widgets by their paths, and the files keep
  them: `main/version`, the version's label; `options/panel/tabs/display/monitor`,
  whose `values` it fills with the displays' names; and
  `options/panel/bar/status`, the status line. Each screen's root is
  named `main`, `pause`, or `options`, and gives its first widget
  `default_focus`.

A new option is a variable bound to its setting, a row of a page's grid,
and nothing in C.

## The room

The room is 24 meters square inside walls 6 meters high, open to a
procedural sky. In it are boxes of one and two meters, steps of half a
meter, a platform three meters up with a ramp that climbs to it, a low ramp,
a low wall for cover, and pillars from two meters to the top of the walls:
something at every height, to judge scale and distance by.

Every surface is drawn with a world grid, as Unreal's `WorldGridMaterial`
draws a graybox level: squares of a meter in two shades of gray, a dark line
at every meter and fainter lines at every quarter. The grid is the same size
on every piece, whatever its size, because the pieces' texture coordinates
are meters across each face (a world-aligned texture); on a ramp they are
meters up the slope. Each kind of piece tints the grid: the floor darker,
the walls lighter, the blocks blue, and the pillars and cover orange.

## The HUD

Over the room while playing, in the UI role's font of [the font catalog](fonts.md)
and in logical units, so that it keeps its size on every display, the HUD
shows:

- the frame rate, as `interface.performance_overlay` asks: `frame_rate`
  (Burrow's default), `detailed` (with the frame's time), or `off`;
- the controls, which change when the mouse is freed;
- a crosshair, while `interface.crosshair` is on.

`interface.hud_opacity` fades all of it; 0 hides it. A build of the engine
that carries no fonts draws the crosshair alone, and has no menus: the
game plays at once, Escape frees the mouse, and Escape again quits.

## How it is made

The game is in `src/`, beside the engine, in files of one responsibility
each. All but two are the game's library, `burrow_game`, a static library
that the `burrow` executable, [the studio's Burrow](#burrow-in-the-studio)
and the game's tests link; `burrow_app.c` and `main.c` are the executable's
alone. The library is not part of the engine's SDK.

| File | Holds |
| --- | --- |
| `burrow_room.c` | The room as data: its pieces (boxes, ramps and pillars, each a size, a place, a quarter turn and a surface), the player's start, and the triangles of each piece, in the world's space with texture coordinates in meters |
| `burrow_grid.c` | The world grid's texture: the canvas's checkerboard (`tb_image_fill_checkerboard()`), then the lines over it |
| `burrow_player.c` | The player: the view's yaw and pitch and their basis, the field of view, the mouse, flying and turning at each tick as its intent asks, and where to draw between ticks |
| `burrow_controls.c` | The controls: the actions loaded into the game loop's input, the player's stack of contexts, each tick's actions read as the player's intent, and the bindings file |
| `burrow_rebind.c` | The Controls tab's bindings: listening for a key, binding it, and saving |
| `burrow_scene.c` | What the renderer draws: a mesh for each piece, the grid's texture, a material for each surface, and the sky |
| `burrow_hud.c` | The frame rate's average, and the HUD drawn through the canvas |
| `burrow_menu.c` | The menus as a state machine: the screen shown, what each choice leads to, and where Back goes; and the main menu's orbiting camera |
| `burrow_menus.c` | The menus as screens: built from their files, commands by name, the question asked before quitting, and the options screen given to the engine's options menu (`badger/options_menu.h`), which applies, reverts, sets the defaults, asks before leaving with changes, and switches the renderer |
| `burrow_settings.c` | The settings: the engine's, Burrow's defaults, the player's file, and the command line's, in layers |
| `burrow_app.c` | The executable's: the window, the renderer, the menus, the game loop's callbacks, and the diagnostics of a paused device |
| `main.c` | The executable's command line |
| `resources/burrow/Content/` | Burrow's content: the menus' files, and the controls' (`Input/burrow.input.json`) |

Burrow draws through the renderer's public interface alone: meshes,
materials, the sky and the canvas, with no shaders of its own. Whatever
lighting the renderer draws meshes and materials with, the room is drawn
with.

**Ticks and frames.** The player moves at the game loop's fixed ticks,
`engine.tick_rate` a second (60, Burrow's default), so it moves the same at
any frame rate. Each frame draws the player's eye between where it was
before the last tick and after it, as far as the loop's `alpha` says, so
that motion is smooth at any frame rate. The view turns as each mouse event
comes, not at the ticks, so that looking never waits for one. The menus
run each frame, whether the world ticks or not.

**Field of view.** `graphics.field_of_view` is horizontal degrees on a 16:9
display (90 by default, about 59 degrees vertically). Burrow turns it into
the vertical field of view the camera takes at the design's 16:9, and the
camera keeps at least that view whatever the window's shape
([the camera's axis constraint](display.md#the-camera)): a wider window
sees more at the sides, and a narrower one, 16:10 or 4:3, sees as much
across and more above and below.

**Shaders and content.** Burrow finds its files beside its executable, or
in `Contents/Resources` in a macOS bundle: the shader libraries the build
writes, `Shaders/<backend>.tbsl`, and its content, `Content/`, which the
build copies there from `resources/burrow/Content`. A developer build reads
its content from the source tree before the copy, and compiles what the
shader libraries lack, keeping it in the user's shader cache; a Release
build, with `shaders.runtime_compile` off, draws with the libraries alone
and reads the copy, so its exports carry both ([releasing](releasing.md)).
`burrow check` builds the menus from the content, without a window, so an
export that lacks a file, or carries a broken one, fails its check.

**Windows and displays.** The renderer follows the window's size in pixels,
and the HUD the display's scale, by themselves; the game loop applies
changed display settings to the window, and Burrow applies `display.vsync`,
`graphics.anisotropic_filtering` and the field of view at the next frame.

## Burrow in the studio

[The studio, `badger`,](demo.md) plays the same game, from the same library, as a
demo in its **Games** row (`demo/scenes/burrow/`). The demo is a scene of
the host's ([scenes](demo.md#scenes)): the host has the window, the
renderer and the game loop, and its shell replaces Burrow's menus.

| | `burrow` | Burrow in the studio |
| --- | --- | --- |
| Starts | At the main menu, the room behind it | Playing, as the demo enters |
| Pauses | Escape or Start opens Burrow's pause menu | Escape or Start (`ui_menu`) opens the host's pause menu: Resume, Options, Return to home, Exit to desktop |
| Options | Burrow's options screen | The engine's options menu (`badger/options_menu.h`), from the same file: the field of view, the mouse's sensitivity, the renderer, and the rest |
| Settings | `burrow/settings.cfg`, over Burrow's defaults | `badger/settings.cfg`, over the host's |
| Controls | Burrow's gameplay context in the game loop's input, under the `ui` context; rebound in the Controls tab, kept in `bindings.json` | The same context and bindings in an input of the scene's own, which it feeds with the window's events and the gamepads and ticks at the simulation's rate; the host's input keeps the `ui` actions; no rebinding yet |
| Content | `Content/` beside the executable | The demo's files, `Demo/Demos/burrow/Content/`, copied from `resources/burrow/Content` |

The mouse is held for looking while the game plays, let go when the host
pauses it, and held again when it resumes. Switching the renderer in the
host's options rebuilds the room's meshes and materials on the new backend
from their descriptions; the scene's handles stay valid. The room, the
player, the HUD and the controls are the library's, so the two play alike.

## Testing

`--frames=N` is the escape hatch that runs the game for a number of frames
and quits: the same as `--set developer.frame_count=N`. `--navigate=ACTIONS`
gives the menus navigation actions, one a frame from the first (`up`,
`down`, `left`, `right`, `accept`, `back`, `next`, `previous`, `tab_next`,
`tab_previous`, or `wait`), and writes each screen they show, as
`burrow: menu: options`.

- `tb_burrow_tests` builds the game's room, grid, player, HUD, and menus
  with their cases (`tests/burrow/`): the view's basis for a yaw and a
  pitch, the pitch's limits, moving relative to the yaw, the field of view,
  the intent of each tick and the mouse's capture, interpolating between
  ticks, the controls from the file Burrow ships (moving, flying, looking,
  pausing, the stack of contexts, and the bindings file), the
  pieces' triangles and texture coordinates, the room's layout, the grid's
  lines, the frame rate's average; the menus' state machine and their
  camera; and the menus built from the files Burrow ships, without a
  window: walked by navigation alone, the options applied, reverted, and
  set to their defaults, Back's question answered every way, quitting, the
  files' failures said, the files loaded again as they change, the menus
  walked by the keyboard's keys and a fake gamepad's buttons through the
  `ui` actions, and a control rebound in the Controls tab.
- `burrow.plays_a_number_of_frames` runs Burrow without a window, then in
  one with the null renderer, which takes every call that draws the room,
  the HUD and the menus on every platform. Where there is no display it is
  skipped.
- `burrow.menus_are_driven_by_navigation` drives the menus in a window with
  the null renderer by `--navigate`: playing, pausing, quitting to the menu
  and quitting; the options from the pause menu; a change applied on the
  way back, and saved in the player's file; and a change let go of.
- `studio.burrow_plays_through_the_host` plays Burrow in the studio with the
  null renderer by `--navigate`: entered, played, paused into the host's
  pause menu, the options opened and left, resumed, returned home, found on
  the home screen, played again, and exited; the mouse let go at each pause
  and held at each resume. Where there is no display it is skipped.

On macOS, `burrow --renderer=metal` draws the menus and the graybox room on a
Metal GPU. Automatic selection tries Metal first. An exported game reads
`metal.tbsl` from the shader directory in the app bundle.

To verify device recreation on macOS, launch:

```sh
burrow --renderer=metal --recreate-renderer-on-pause --navigate=accept,back,wait,accept --frames=6
```

At the first pause Burrow captures the room and menu, recreates the graphics
device, and draws the same scene through its existing handles. It temporarily
disables temporal anti-aliasing so both captures use the same projection,
prints their pixel hashes, and exits with an error if the captures differ.
The final navigation action resumes play.

Use `--stage-scene-on-pause` with the same navigation sequence to exercise
destination staging. Burrow first requests a sampler heap too small for the
scene, then retries with the active device's heap sizes. It releases the
successful snapshot, compares the paused frame on the original renderer, and
resumes play. Release builds use the packaged shader library to regenerate
the destination's material mipmaps.

Use `--lose-device-on-pause` in place of `--recreate-renderer-on-pause` to
test recovery after the GPU contents become unavailable. Burrow reports a
device loss, rebuilds the scene on the same Metal adapter from CPU data, and
compares the paused pixels before resuming. A device loss during ordinary play
uses the same recovery function. If recovery fails, Burrow prints the reason
and exits.

## Not yet

- Collision against the room, and walking with gravity (#313).
- A native renderer on Linux. Use `--renderer=null` or `--headless` there.
- Prompts on the HUD for the device in hand.
- The fifteen seconds that revert a display change unless the player keeps
  it (#252).
