# Applications

One runtime makes programs of several kinds: a desktop tool, a game, a
command-line program, a console GUI, and later a web page's GUI and a
phone's. Each kind is an **application profile**, a named set of defaults,
and one function runs any of them: `tb_app_run()`, which is three calls
that a program may make itself, with every default a field it may
replace. The interface is `badger/app.h`, and its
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
                                     .arguments = values},
                      NULL);
}
```

## Two layers

The module has the two layers of every API (`AGENTS.md`, principle 10).

| Layer | What | Functions |
| --- | --- | --- |
| Primitive | Profiles as plain data, a registry of them, and whether a platform runs one. Nothing is opened, and nothing is decided | `tb_app_profile`, `tb_app_profile_desktop()` and its five peers, `tb_app_profiles_*`, `tb_app_profile_status()`, `tb_app_front_name()`, `tb_app_front_window()` and its two peers |
| Productivity | The runner: what a profile's front needs, opened, stepped and closed, with the defaults a finished program of that kind has, each of them a field | `tb_app_run()`, `tb_app_open()`, `tb_app_step()`, `tb_app_close()`, `tb_app_desc`, `tb_app_report`, `tb_app_*` of an application |

The runner is built from public functions of the modules beneath it, and
nothing else: [windows](windows.md), [the renderer](renderer.md),
[the display policy](display.md), [the GUI](gui.md),
[the game loop](game-loop.md), [terminals and the screen](terminal.md),
[settings](settings.md), [audio](audio.md), [jobs](jobs.md) and
[requests to stop](platforms.md#being-asked-to-stop). A program that wants two windows, or
nothing of the runner, calls those itself, and reads a profile for its
defaults or ignores profiles. A program on the runner drops down for one
thing without giving up the rest: the runner hands it everything it
opened, and [each of its defaults is replaced by itself](#the-escape-hatches).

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
- `tb_app_open()` refuses a stub with `TB_APP_NOT_IMPLEMENTED`: its
  report names the interface, the function, the profile and what to do
  instead, which standard error is told too; nothing of the application is
  called; and `tb_app_run()` returns `TB_APP_EXIT_NOT_IMPLEMENTED` (3).

  ```
  Hello: error: app: tb_app_open: the "mobile" profile is not implemented: nothing runs a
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

The runner is three calls, and `tb_app_run()` is exactly those three:

```c
tb_app *app = NULL;
tb_app_report report = {0};

if (tb_app_open(&desc, &app, &report) != TB_APP_OK)
{
    return report.status; /* and report.message says what, and why */
}
while (tb_app_step(app))
{
    /* whatever else the program does between steps */
}
return tb_app_close(app, NULL);
```

| Call | Does |
| --- | --- |
| `tb_app_open()` | Opens what the profile's front needs and what a finished program of its kind has, then calls `start` |
| `tb_app_step()` | One frame of a window; one event or tick of a terminal; one tick of a program with no front. False when the application is done |
| `tb_app_close()` | Calls the `stop` of what is attached, then the application's, closes everything, and returns the exit status |

A program that owns its loop calls the three itself, and keeps everything
else the runner does (`app_hatch.the_loop_is_the_callers_and_the_rest_is_kept`).

The status is the one given to `tb_app_quit()`, or `main`'s; 0 for an
application that ran and was closed; 1 when something could not be opened,
`start` returned false or the run failed; 3 for a stub.

### What failed, and why

A failure is a result, a message and the exit status it stands for
(`tb_app_report`), given three ways at once: returned by `tb_app_open()`,
`tb_app_close()` and `tb_app_run()`; given to the application's `report`
callback as it happens; and, without that callback, written to standard
error as `<name>: error: <message>`, or `<name>: warning: <message>` for
one the run goes on from. Where nothing reads that, as of a program started
from a desktop, a window's failure is also shown in
[the system's message box](platforms.md#a-message-box). `tb_app_result_name()` names a
result, and `tb_app_last_report()` gives the last one.

| Result | When | The run |
| --- | --- | --- |
| `TB_APP_INVALID` | The profile names no driver, or one of another front; an argument gives a setting a value it refuses | is not opened |
| `TB_APP_NOT_IMPLEMENTED` | The profile is a stub | is not opened; status 3 |
| `TB_APP_NO_WINDOW`, `TB_APP_NO_RENDERER`, `TB_APP_NO_TERMINAL`, `TB_APP_NO_SOUND`, `TB_APP_NO_SAVES` | What the front needs, or the description asks for, could not be opened | is not opened |
| `TB_APP_START_REFUSED` | `start` returned false | is not opened |
| `TB_APP_DEVICE_LOST`, `TB_APP_TERMINAL_FAILED` | While running | ends |
| `TB_APP_SWITCH_REFUSED` | The renderer could not be switched to the backend `graphics.renderer` names | goes on, on the backend it had |
| `TB_APP_NO_SHUTDOWN` | Requests to stop could not be heard | goes on |

### A window

In order, `tb_app_open()` makes:

1. **The settings**: the caller's (`tb_app_desc::settings`, with the
   engine's in `engine`), or its own, with the player's file
   (`<name>/settings.cfg` in the user's configuration directory), which it
   reads at the start and saves at the end when the run changed anything.
   The profile's defaults are set at the default file's layer, where that
   layer says nothing: an application's own file of defaults, the
   player's file and the command line all come before the profile.
2. **The command line's settings** (`tb_app_desc::arguments`): each
   `--NAME=VALUE` that names a setting sets it at the command line's
   layer, as a player starts a game with `--renderer=vulkan` or
   `--display.window_mode=windowed`. `--renderer` and `--frames` stand for
   `graphics.renderer` and `developer.frame_count`. Every other argument
   is the application's own.
3. **The window system and a window**, as the `display` settings now
   describe it.
4. **The VFS**: the caller's, or the runner's own with the executable's
   directory (a macOS bundle's `Resources`) at its root.
5. **A renderer**, on the backend `graphics.renderer` names, with the
   shader libraries the VFS holds.
6. **The font catalog and a GUI**, in the look and the appearance of
   `interface.look` and `interface.appearance`, which the profile gave
   their defaults, with the system's clipboard. A build of the engine that
   carries no fonts has no GUI: `tb_app_gui()` is NULL, and the
   application draws its own.
7. **A job scheduler** ([jobs](jobs.md)).
8. **The sound** ([audio](audio.md)): the default device, at the
   settings' volumes, its music fed by the scheduler, its files read
   through the VFS.
9. **The saved games** ([saved games](saves.md)), when the description
   asks for them (`tb_app_desc::saves`).
10. **A game loop**, with its input and its gamepads. The GUI is walked by
   a gamepad through the first player's `ui` actions
   ([navigation](gui.md#navigation-by-actions)).

Then `start` is called, where an application builds its GUI. Each frame:

| Step | What |
| --- | --- |
| Posted | The functions other threads posted (`tb_app_post()`) |
| Settings | The renderer's backend, when `graphics.renderer` came to name another; the display policy, read from the settings and turned to the frame's orientation where permitted; vertical sync; the quality; the GUI's scale (`interface.scale`), look and appearance |
| Attachments | The `frame` of each module attached, in the order attached |
| `frame` | The application's own work of the frame |
| The GUI | Its viewport is the renderer's, and it is updated: its callbacks run here |
| The sound | Held while the loop is paused; updated |
| The frame's drawing | `tb_app_draw_frame()`, or the application's `render`, which is made of the four steps below |
| Begin | `tb_app_begin_frame()`: from the application's camera, over its clear color or the look's window color, shown exactly (`tb_renderer_display_clear()`) |
| `draw` | `tb_app_draw_scene()`: meshes and the canvas |
| The GUI | `tb_app_draw_gui()`: drawn over them; the window's cursor is the GUI's; then the `draw_over_gui` of each module attached |
| End | `tb_app_end_frame()` |

`tick` is called at the simulation's fixed rate. A window event is fed to
the GUI, then given to `event`, which returns true to take it from the
loop. Escape is the application's, a menu's or a dialog's: the runner
never quits by it. Closing the window asks `closing`, and closes it when
there is none; so does a request to stop. `stop` is called before
anything is closed.

### A terminal

The runner opens the process's terminal, or takes the caller's
(`tb_app_desc::terminal`, a virtual one in tests), makes it raw, and opens
a screen of its size. It calls `start`, and each step is: `terminal_draw`
and a flush, which writes only the cells that changed; a wait for an
event, for the next tick or for `tb_app_wake()`, whichever is first; the
screen resized when the terminal's size changed; `terminal_event`; and
`tick`, when one is due. The run ends at `tb_app_quit()`, when the
terminal's input ends, or when the program is asked to stop. On every way
out the screen is closed and the terminal put back as it was given: a
terminal the caller made raw stays raw, and one of the caller's stays
open.

With a `tick`, a console GUI is drawn again on a timer, every
`tick_seconds` (one second without it), with no key pressed: a clock, a
system monitor. Without one the runner waits for events alone.

A widget toolkit for console GUIs is to come (#610): today an application
draws its cells itself, with [the screen](terminal.md#the-screen).

### No front

Nothing is opened. With a `main`, the program is its `main`: it is called
with the arguments, and its return is the run's. Without one, the program
is its `tick`, every `tick_seconds`, until it calls `tb_app_quit()` or is
asked to stop: **a daemon in one description**
(`examples/minimal_service`).

```c
static void beat(tb_app *app, const tb_game_time *time, void *user)
{
    /* a piece of the service's work */
}

int main(void)
{
    return tb_app_run(&(tb_app_desc){.name = "service",
                                     .profile = tb_app_profile_console(),
                                     .callbacks = {.tick = beat},
                                     .tick_seconds = 5.0},
                      NULL);
}
```

The wait between ticks ends at once for a request to stop, a posted
function or `tb_app_wake()`. A tick that comes late is not made up for:
the next is a whole period after it. `start` and `stop` are called on this
front as on the others.

## What the runner does unasked

What a finished program of the profile's kind has, without a line of the
application's. Each is turned off, or replaced, by a field of
`tb_app_desc`, and each is handed out.

| What | Fronts | Off or replaced by | Handed out by |
| --- | --- | --- | --- |
| Sound: the audio facade opened with the settings, updated each frame, told the window's focus, held while the loop is paused, closed | window | `no_audio`; `audio`, options of the application's | `tb_app_audio()` |
| The system's clipboard, for the GUI's cut, copy and paste | window | `no_clipboard` | `tb_gui_clipboard()` |
| A request to stop (Ctrl+C, a service manager, a console closed, a session ending) is followed: a window is asked to close, through `closing`; a terminal's and a frontless program's run ends | all | `no_shutdown` | [`tb_shutdown_requested()`](platforms.md#being-asked-to-stop) |
| A job scheduler: made with a window, and at the first `tb_app_jobs()` otherwise; it feeds the sound's music | all | `no_jobs`; `jobs`, a scheduler of the application's | `tb_app_jobs()` |
| A failure that ends the run is shown in a message box, where nothing reads standard output or error | window | `no_message_box`; the `report` callback | `tb_message_box_tell_failure()` |
| Posting: a function called on the application's thread at its next step, from any thread | all | | `tb_app_post()`, `tb_app_wake()` |
| A tick: the simulation's fixed step for a window, a timer for the others | all | no `tick` callback | `tb_game_time` |
| The [graphics preset](settings.md#graphics) for the device's GPU, for a game that asks: off by default, since it holds a rate below the display's | window | `device_preset`, which asks for it; the player's settings | `tb_graphics_preset_current()` |
| The renderer follows `graphics.renderer` while the application runs | window | `no_renderer_switch` | `tb_app_renderer()` |
| The command line's settings | window | `no_arguments` | `tb_app_settings()` |
| Saved games, for a game that asks: off by default, since only the game can register its format | window | `saves`, the options they are opened with | `tb_app_saves()` |

**Sound on the null renderer is offline.** With `renderer = "null"`, as a
test runs an application, the sound is opened offline whatever the
description's options say: no device is opened, and nothing is heard.

**A program that is its `main` is not asked for.** The runner follows a
request to stop between steps, and a program with a `main` is one step: an
interrupt ends it where it stands, as it would without the runner. A
`main` that must stop in its own time holds the interface itself
([platforms](platforms.md#being-asked-to-stop)), or gives its work a
[cancellation token](streams.md#cancellation) that a request cancels.

**Background work.** A job does its work on a worker and posts its result:

```c
static void show(tb_app *app, void *user)        /* on the application's thread */
{
    tb_widget_set_text(status_label, user);
}

static void work(void *argument)                 /* on a worker */
{
    tb_app *const app = argument;
    tb_app_post(app, show, "Loaded");
}

tb_jobs_run(tb_app_jobs(app), work, app);
```

Posted functions run in the order posted, at the next step. One posted
after the last step is run by `tb_app_close()`, after `stop`, while the
window and the GUI are still open, so that what it was given is never
lost. `tb_app_close()` first finishes the jobs of the runner's own
scheduler.

**The renderer's backend** is one setting, at any time: set
`graphics.renderer` from an options menu, a console or the application,
and the next frame draws on that backend, with the application's handles
kept ([renderer](renderer.md)). A backend that cannot be switched to is
reported (`TB_APP_SWITCH_REFUSED`), the run goes on with the one it had,
and the setting says so again.

## The escape hatches

A program on the runner takes back one decision and keeps the rest
(`AGENTS.md`, principle 13). Each default below is replaced by one field of
`tb_app_desc`, borrowed until `tb_app_close()`, and each has a test that
replaces that one thing on a running application and shows the others
still at work: the frames drawn, the GUI updated in each, the loop
ticking, the sound open (`tests/app/app_hatch_test.c`).

| The default | Replaced by | Proof |
| --- | --- | --- |
| The loop | `tb_app_open()`, `tb_app_step()`, `tb_app_close()` | `app_hatch.the_loop_is_the_callers_and_the_rest_is_kept` |
| The frame's timing | `clock`, a `tb_game_clock`; `tick_rate`; `max_frame_seconds`; `no_pacing`; `prompt_events`, which takes window events between frames too, so that a key is heard without waiting for a frame; `tick_seconds` for a front without a window | `app_hatch.a_clock_of_the_callers_times_the_ticks_exactly`, `app_service.a_daemon_ticks_at_its_period_until_it_quits` |
| The input mapping | `input`, a `tb_input` of the application's; `no_input` for none | `app_hatch.an_input_of_the_callers_is_fed_and_ticked_in_place_of_the_runners` |
| The gamepads | `gamepads`, a `tb_gamepad_system`; `no_gamepads` | `app_hatch.gamepads_of_the_callers_are_polled_in_place_of_the_platforms` |
| Where resources are loaded from | `vfs`, a `tb_vfs` of the application's, handed back by `tb_app_vfs()` | `app_hatch.a_vfs_of_the_callers_is_where_the_runner_reads_from` |
| Files beside the executable | `archive`, files [the program carries](consuming.md#a-program-that-is-one-file) | `app_hatch.an_archive_is_read_as_the_files_beside_the_program_are` |
| The frame's drawing | The `render` callback, made of `tb_app_begin_frame()`, `tb_app_draw_scene()`, `tb_app_draw_gui()` and `tb_app_end_frame()`, in the order it wants, any of them left out | `app_hatch.a_render_callback_draws_the_frame_from_the_runners_steps` |
| The allocator | `allocator`, given to what the runner makes that takes one | `app_hatch.an_allocator_of_the_callers_serves_what_the_runner_makes` |

A `render` callback draws the whole frame, and decides what of the
runner's drawing it keeps:

```c
static void render(tb_app *app, const tb_game_time *time, void *user)
{
    if (!tb_app_begin_frame(app))
    {
        return;
    }
    tb_app_draw_scene(app, time);   /* the application's `draw` */
    draw_my_own_pass(tb_app_renderer(app));
    tb_app_draw_gui(app);           /* left out, the GUI is not drawn */
    tb_app_end_frame(app);
}
```

A frame it begins and does not end is ended for it. A pass of the
application's own with targets of its own and a place in the frame's graph
is not here yet: `tb_renderer_draw_custom()` records inside the scene's
pass (#724).

**What an allocator of the application's does not reach yet.** The
allocator is given to what the runner makes that takes one: the
application itself, its VFS, its font catalog, its settings' path and its
posted functions. The window, the renderer, the GUI, the loop, the input,
the sound, the scheduler and the settings take none today, and are still
allocated from the heap.

## A program carries what it calls

A profile names what runs its front (`tb_app_profile::driver`):
`tb_app_front_window()`, `tb_app_front_terminal()` or
`tb_app_front_none()`. Each is in a source of its own, and the runner
calls the one the profile names, so a program linked statically carries
the fronts of the profiles it names and no other. A console program on the
runner holds no window, no renderer, no GUI, no sound and no game loop,
which `examples.minimal_service.holds_only_what_it_calls` and
`examples.isolation_console_app.holds_only_what_it_calls` check
([what a static program holds](consuming.md#what-a-static-program-holds)).

A copy of one of the engine's profiles has its driver already. A profile
made from nothing names one, when its program starts or its module is
loaded, since the address of the library's driver is no constant for an
initializer:

```c
static tb_app_profile kiosk = {.name = "kiosk", .front = TB_APP_FRONT_WINDOW, ...};

kiosk.driver = tb_app_front_window();
```

Without one, `tb_app_open()` refuses it with `TB_APP_INVALID`, and says
what to set. A program that makes a registry of profiles
(`tb_app_profiles_create()`) names all six of the engine's, and so carries
every front.

### What the application is handed

| Function | Gives | Fronts |
| --- | --- | --- |
| `tb_app_profile_of()`, `tb_app_name()` | The profile as it is run, and the name | all |
| `tb_app_window()`, `tb_app_window_system()` | The window and its system | window |
| `tb_app_renderer()` | The renderer | window |
| `tb_app_gui()` | The GUI, or NULL without fonts | window |
| `tb_app_loop()` | The game loop: its pause, its prompts, its replay | window |
| `tb_app_input()`, `tb_app_gamepads()` | The input and the gamepads: the loop's, or the application's | window |
| `tb_app_settings()`, `tb_app_engine_settings()` | The settings, and the engine's by field | window |
| `tb_app_fonts()` | The font catalog | window |
| `tb_app_vfs()` | Where resources are read from: the application's, or the runner's | window; all, with one of the application's |
| `tb_app_audio()` | The sound | window |
| `tb_app_saves()` | The saved games, when the description asked for them | window |
| `tb_app_attach()`, `tb_app_detach()` | A module riding the application, and its handle | all |
| `tb_app_jobs()` | The job scheduler | all |
| `tb_app_allocator()` | The allocator the runner allocates with | all |
| `tb_app_terminal()`, `tb_app_screen()` | The terminal and its screen | terminal |
| `tb_app_last_report()` | The last failure | all |
| `tb_app_post()`, `tb_app_wake()` | A function run on the application's thread; a wait ended. From any thread | all |
| `tb_app_set_camera()`, `tb_app_set_clear()` | The camera of the 3D scene, and the color behind everything | window |
| `tb_app_set_look()`, `tb_app_toggle_appearance()` | The look and the appearance, kept in the settings as a player's choice | window |
| `tb_app_quit()` | Stop after the step, with a status | all |

## A module that rides the application

A module that sits on the runner, as a game's menus, a console or an
overlay does, attaches itself, and is then called beside the application
without the application calling it:

```c
static void menus_frame(tb_app *app, const tb_game_time *time, void *user) { ... }
static bool menus_event(tb_app *app, const tb_window_event *event, void *user) { ... }
static void menus_draw(tb_app *app, void *user) { ... }
static void menus_stop(tb_app *app, void *user) { ... }

tb_app_attached menus = tb_app_attach(app, &(tb_app_attachment){.frame = menus_frame,
                                                                 .event = menus_event,
                                                                 .draw_over_gui = menus_draw,
                                                                 .stop = menus_stop,
                                                                 .user = state});
```

| Function | Called | Order |
| --- | --- | --- |
| `frame` | Once a frame, after the settings that changed were applied, before the GUI's update and the drawing | The order attached, then the application's `frame` |
| `event` | For each window event, before the GUI is fed it. True takes it: no later attachment, nor the GUI, nor the application, nor the loop acts on it. The loop's input has seen it already | The order attached, then the GUI, then the application's `event` |
| `draw_over_gui` | In `tb_app_draw_gui()`, after the GUI is drawn: a fade, an overlay. A `render` callback that leaves the GUI's step out leaves these out too | The order attached: a later one draws over an earlier |
| `stop` | When the application is closed, or its `start` refused, while everything the runner opened is still open. Once | The last attached first, then the application's `stop` |

`frame`, `event` and `draw_over_gui` are a window's; `stop` is called on
every front. `tb_app_detach()` ends an attachment, from any of its own
functions too, and it is then not told of the stop. An attachment made
while the runner is calling its attachments is first called in the next
call (`app_attach.a_module_attached_rides_the_application_in_the_documented_order`,
`app_attach.an_attachment_is_told_of_the_stop_on_every_front_and_when_start_refuses`).

Attaching is the productivity layer; a program that wants to call a module
by hand does it from its own callbacks, which is all an attachment is.

## How a module is told a frame, an event and a pause

What a module learns from the callbacks, the application's or an
attachment's:

| What | Where | With |
| --- | --- | --- |
| A frame | `frame`, before the GUI's update and the drawing | `tb_game_time`: `frame_seconds`, `alpha`, `paused` |
| A tick | `tick` | `tb_game_time`: `tick_seconds`, `tick` |
| An event | `event`, after the GUI was fed it; true takes it from the loop | `tb_window_event` |
| A pause | `time->paused` in `frame` and `tick`; `tb_game_loop_paused(tb_app_loop(app))` at any time | The loop pauses for the game (`tb_game_loop_set_paused()`), for a window without the focus, and for a player whose pad went. `tb_game_loop_pause_requested()` says whether the game asked, and `tb_game_loop_focused()` whether the window has the focus |
| A gamepad that came or went | `gamepad` | `tb_game_gamepad_event` |
| The end | `stop`, before anything is closed | |

## Testing an application

`tb_app_desc::frames` stops a run after that many frames, draws of a
terminal's screen, or ticks of a program with no front; `renderer =
"null"` draws nothing and opens the sound offline; a clock of the test's
(`clock`) makes time pass without waiting; a caller's settings and a
virtual terminal keep a test off the user's files and the process's
terminal. An application that passes its arguments on is tested from
outside the same way: `--renderer=null --frames=3`.

`tests/app/app_test.c` runs each front so: the registry and each profile's
defaults; a stub refused; a console program's `main`; a console GUI on a
virtual terminal, fed keys and a resize; and a window for a few frames on
the null renderer wherever there is windowing, with its GUI built, a
phone's profile simulated upright and on its side, and the look set and
toggled. `tests/app/app_hatch_test.c` replaces each default of the runner
by itself (`app_hatch`), turns on and off what it does unasked
(`app_service`), and reads its failures (`app_report`).
`tests/app/app_attach_test.c` holds the runner to the order in which it
calls what is attached (`app_attach`), and opens a game's saves in memory
(`app_saves`).

A window's tests open a real window, which may lose the focus to another
program while they run: a test that holds a key presses it again each
frame.

## Threading

A profile is immutable, and reading one is thread-safe. A registry is
externally synchronized. The runner is stage-owned: `tb_app_open()`,
`tb_app_step()` and `tb_app_close()` are called on one thread, which for a
window is the window system's, the process's main thread, and every
function that takes a `tb_app` is called on that thread. `tb_app_post()`
and `tb_app_wake()` are thread-safe, for as long as the application is
open: a job of the runner's scheduler may call them, since
`tb_app_close()` finishes those jobs first.

## Not done yet

- The `web` and `mobile` platforms: #612, #613.
- A widget toolkit for console GUIs: #610.
- A profile named in a project's manifest, and `badger new --profile`:
  #611.
- The shared pause and options menus in the runner; touch as an input the
  GUI is tuned for: #614.
- The Ruby surface: #615.
- A render pass of the application's own, with its targets and its place
  in the frame: #724.
- A terminal's wait that another thread ends at once: the runner looks
  for a wake every twentieth of a second: #725.
- An allocator of the application's for the subsystems that take none:
  #728.
- A window's front with no window, so that its tests run where there is no
  display: #726.
- A front of a project's own: #727.
