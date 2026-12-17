# Applications

One runtime makes programs of several kinds: a desktop tool, a game, a
command-line program, a console GUI, and later a web page's GUI and a
phone's. Each kind is an **application profile**, a named set of defaults,
and one function runs any of them. The interface is `badger/app.h`, and its
code is `src/app/`. Decision
[0031](decisions/0031-application-profiles.md) records why.

```c
#include "badger/app.h"

static bool build(tb_app *app, void *user)
{
    tb_widget root = tb_gui_root(tb_app_gui(app));
    tb_widget hello = tb_label(root, &(tb_label_desc){.text = "Hello"});
    tb_grid(hello, NULL);
    return true;
}

int main(int count, char **values)
{
    return tb_app_run(&(tb_app_desc){.name = "Hello",
                                     .profile = tb_app_profile_desktop(),
                                     .callbacks = {.start = build},
                                     .argument_count = count,
                                     .arguments = values});
}
```

## Two layers

The module has the two layers of every API (`AGENTS.md`, principle 10).

| Layer | What | Functions |
| --- | --- | --- |
| Primitive | Profiles as plain data, a registry of them, and whether a platform runs one. Nothing is opened, and nothing is decided | `tb_app_profile`, `tb_app_profile_desktop()` and its five peers, `tb_app_profiles_*`, `tb_app_profile_status()` |
| Productivity | The runner: what a profile's front needs, opened, run and closed, with the defaults a finished program of that kind has | `tb_app_run()`, `tb_app_desc`, `tb_app_*` of an application |

The runner is built from public functions of the modules beneath it, and
nothing else: [windows](windows.md), [the renderer](renderer.md),
[the display policy](display.md), [the GUI](gui.md),
[the game loop](game-loop.md), [terminals and the screen](terminal.md), and
[settings](settings.md). A program that wants its own loop, its own order
of work, or two windows calls those itself, and reads a profile for its
defaults or ignores profiles. A program on the runner drops down for one
thing without giving up the rest: the runner hands it everything it opened.

## Profiles

A profile (`tb_app_profile`) says where a program meets its user (its
**front**: a window, a terminal's screen, or nothing), where it runs (its
**host**: a desktop, a browser, a mobile device), and the defaults of its
kind.

| Profile | Front | Host | Window | Design resolution | Orientations | Input first | Appearance |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `desktop` | window | desktop | windowed, 1280 by 800, resizable | none: a unit is a logical pixel | any | the pointer | dark |
| `game` | window | desktop | borderless fullscreen | 1920 by 1080, `expand` | any | a gamepad or the keys, moving a focus | dark |
| `web` | window | browser | the page's canvas | 1280 by 720, `expand` | any | the pointer | dark |
| `mobile` | window | mobile | fullscreen | 390 by 844 points, `keep_width` | portrait | touch | dark |
| `console` | none | desktop | | | | the keys | |
| `console_gui` | terminal | desktop | | | | the keys | |

Why each default is what it is. Every profile with a window is dark until
an application or its user says otherwise (decision
[0034](decisions/0034-dark-by-default.md)):

- **`desktop`.** A tool is laid out for the window it is given, not for a
  design: its panels take the room there is, at the display's own scale,
  as an editor's do. It opens in a window the player sizes, and is used
  with the mouse first.
- **`game`.** Shipped games open borderless on the whole display, which
  changes no display mode and lets the player switch away at once. Their
  menus are designed at one resolution, 1920 by 1080, and `expand` fills a
  display of any shape with them, showing more where there is more
  ([display](display.md)). They are walked by a gamepad or the keys alone,
  so every screen has a focus.
- **`web`.** A page is every size. The design is fitted to the page and
  shows more where the page is another shape, as a responsive page does.
- **`mobile`.** Most applications for phones are designed in portrait, and
  held in one hand. The design's width is kept, so that a taller phone
  shows more of a list and a shorter one less, with nothing cut off at
  the sides. It is held to portrait unless the application permits
  landscape too, since a layout made for one is seldom good in the other.

  **Its design is in points, not pixels.** A phone's layouts are made in
  points on iOS and in density-independent pixels on Android, and a phone
  is 360 to 430 of them across; the profile's 390 by 844 is one such
  phone. A control's size in units is then its size under a finger: a
  button 44 units high is the 44 points a thumb needs, and a label of 16
  units is read as 16 points are. The screen's density, two or three
  pixels a point, is the viewport's scale, so text and edges are still
  drawn at the screen's own pixels. A design of the screen's pixels, 1080
  by 1920 say, would draw the same 16-unit label a third the size, and
  every control too small to touch.
- **`console`.** Arguments, streams and an exit code: no window is opened,
  and none of the window's libraries is loaded.
- **`console_gui`.** The terminal's screen of cells, its keys, and its
  mouse where it has one.

**Every default is a field.** An application copies a profile and changes
what differs, and gives the runner its copy:

```c
tb_app_profile mine = *tb_app_profile_game();
mine.window_mode = TB_WINDOW_MODE_WINDOWED;
mine.policy.design_width = 320;
mine.policy.design_height = 180;
mine.policy.scale_mode = TB_VIEWPORT_SCALE_INTEGER;
mine.appearance = TB_GUI_APPEARANCE_LIGHT;
```

The description has the three changes most often made, so that they need
no copy: `design_width` and `design_height`, `orientations`, and `look`.

### The registry

`tb_app_profiles_create()` makes a registry that holds the engine's six.
`tb_app_profiles_add()` adds a project's own, or a
[native module's](modules.md), by a name that is registered once;
`tb_app_profiles_remove()` takes one out; `tb_app_profiles_find()`,
`tb_app_profiles_count()` and `tb_app_profiles_at()` read it. A registry is
an object of the program's, not a global: a tool that lists profiles makes
one, and the runner needs none, since it is given a profile and not a
name.

### Stubs

No platform runs the `web` or the `mobile` profile yet (issues #612 and
#613). They are **stubs**, not absences: their defaults and their policy
are real, documented and tested, so that a layout for a phone is designed
before a phone runs it.

- `tb_app_profile_status()` says whether this platform runs a profile's
  programs, and for a stub why not, in a sentence.
- `tb_app_run()` refuses a stub: it writes the interface, the function,
  the profile and what to do instead to standard error, calls nothing of
  the application, and returns `TB_APP_EXIT_NOT_IMPLEMENTED` (3).

  ```
  Hello: error: app: tb_app_run: the "mobile" profile is not implemented: nothing runs a
  program on a mobile device yet; run it with simulate, or with the desktop profile
  ```
- `tb_app_desc::simulate` runs a stub in a desktop window of its design's
  shape, its longer side 800 logical units, with its policy and its
  orientations: a **simulated profile**. A phone's layout is then seen in
  a window 369 by 800, and turned by resizing the window wider than tall.
  Nothing else is simulated: there is no touch and no browser.

## The design resolution and orientation

An application states the resolution it is designed for, and the
[display policy](display.md) fits it to whatever frame it is given. The
policy is the primitive: it takes any design size, or none, and any way of
fitting, with no opinion. The profile is the opinion: what a program of
its kind should do unless it says otherwise.

**Orientation** is whether a frame, or a design, is wider than tall
(landscape) or taller than wide (portrait). An application permits a set
of them (`tb_app_profile::orientations`, or `tb_app_desc::orientations`),
and each frame the runner turns the design to the frame's orientation
where that is permitted, with
[`tb_viewport_policy_oriented()`](display.md#orientation):

| The application | A portrait design on a landscape frame |
| --- | --- |
| permits both | The design turns: 390 by 844 becomes 844 by 390, and the layout is made again |
| permits portrait alone | The design keeps its shape, and is fitted to the frame as any design is: between bars at the sides |

A platform that can hold its display to an orientation will be asked to by
the mobile backend, so that a phone that denies landscape never turns its
screen (#613). The policy is the part that exists today, and it is the
same on every platform.

## The runner

`tb_app_run()` opens what the profile's front needs, calls the
application, closes everything, and returns a status: the one given to
`tb_app_quit()`, or `main`'s; 0 for an application that ran and was
closed; 1 when something could not be opened, which standard error says,
or `start` returned false; 3 for a stub.

### A window

In order, the runner makes:

1. **The settings**: the caller's (`tb_app_desc::settings`, with the
   engine's in `engine`), or its own, with the player's file
   (`<name>/settings.cfg` in the user's configuration directory), which it
   reads at the start and saves at the end when the run changed anything.
   The profile's defaults are set at the default file's layer, where that
   layer says nothing: an application's own file of defaults, the
   player's file and the command line all come before the profile.
2. **The window system and a window**, as the `display` settings now
   describe it.
3. **A renderer**, on the backend `graphics.renderer` names, with the
   shader libraries beside the executable.
4. **The font catalog and a GUI**, in the look and the appearance of
   `interface.look` and `interface.appearance`, which the profile gave
   their defaults. A build of the engine that carries no fonts has no GUI:
   `tb_app_gui()` is NULL, and the application draws its own.
5. **A game loop**, with its input and its gamepads. The GUI is walked by
   a gamepad through the first player's `ui` actions
   ([navigation](gui.md#navigation-by-actions)).

Then `start` is called, where an application builds its GUI. Each frame:

| Step | What |
| --- | --- |
| Settings | The display policy, read from the settings and turned to the frame's orientation where permitted; vertical sync; the quality; the GUI's scale (`interface.scale`), look and appearance |
| `frame` | The application's own work of the frame |
| The GUI | Its viewport is the renderer's, and it is updated: its callbacks run here |
| Begin | The frame begins, from the application's camera, over its clear color or the look's window color |
| `draw` | Meshes and the canvas |
| The GUI | Drawn over them; the window's cursor is the GUI's |
| End | The frame ends |

`tick` is called at the simulation's fixed rate. A window event is fed to
the GUI, then given to `event`, which returns true to take it from the
loop. Escape is the application's, a menu's or a dialog's: the runner
never quits by it. Closing the window asks `closing`, and closes it when
there is none. `stop` is called before anything is closed.

### A terminal

The runner opens the process's terminal, or takes the caller's
(`tb_app_desc::terminal`, a virtual one in tests), makes it raw, and opens
a screen of its size. It calls `start`, then loops: `terminal_draw` and a
flush, which writes only the cells that changed; a wait for an event; the
screen resized when the terminal's size changed; `terminal_event`. The
loop ends at `tb_app_quit()`, or when the terminal's input ends. On every
way out the screen is closed and the terminal put back as it was given: a
terminal the caller made raw stays raw, and one of the caller's stays
open.

A widget toolkit for console GUIs is to come (#610): today an application
draws its cells itself, with [the screen](terminal.md#the-screen).

### No front

`main` is called with the arguments, and its return is the run's. Nothing
is opened.

### What the application is handed

| Function | Gives | Fronts |
| --- | --- | --- |
| `tb_app_profile_of()`, `tb_app_name()` | The profile as it is run, and the name | all |
| `tb_app_window()`, `tb_app_window_system()` | The window and its system | window |
| `tb_app_renderer()` | The renderer | window |
| `tb_app_gui()` | The GUI, or NULL without fonts | window |
| `tb_app_loop()` | The game loop: its input, its gamepads, its pause | window |
| `tb_app_settings()`, `tb_app_engine_settings()` | The settings, and the engine's by field | window |
| `tb_app_fonts()` | The font catalog | window |
| `tb_app_terminal()`, `tb_app_screen()` | The terminal and its screen | terminal |
| `tb_app_set_camera()`, `tb_app_set_clear()` | The camera of the 3D scene, and the color behind everything | window |
| `tb_app_set_look()`, `tb_app_toggle_appearance()` | The look and the appearance, kept in the settings as a player's choice | window |
| `tb_app_quit()` | Stop after the frame or the event, with a status | all |

## Testing an application

`tb_app_desc::frames` stops a run after that many frames, or draws of a
terminal's screen; `renderer = "null"` draws nothing; a caller's settings
and a virtual terminal keep a test off the user's files and the process's
terminal. `tests/app/app_test.c` runs each front so: the registry and each
profile's defaults; a stub refused; a console program's `main`; a console
GUI on a virtual terminal, fed keys and a resize; and a window for a few
frames on the null renderer wherever there is windowing, with its GUI
built, a phone's profile simulated upright and on its side, and the look
set and toggled.

## Threading

A profile is immutable, and reading one is thread-safe. A registry is
externally synchronized. The runner is stage-owned: `tb_app_run()` runs on
the thread that calls it, which for a window is the window system's, the
process's main thread, and every function that takes a `tb_app` is called
on that thread, from the runner's callbacks.

## Not done yet

- The `web` and `mobile` platforms: #612, #613.
- A widget toolkit for console GUIs: #610.
- A profile named in a project's manifest, and `badger new --profile`:
  #611.
- Sound, the command line's settings, and the shared pause and options
  menus in the runner; touch as an input the GUI is tuned for: #614.
- The Ruby surface: #615.
