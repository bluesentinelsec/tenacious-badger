# Native plugins

A plugin is one tool of the studio: a REPL, an image editor, a level
designer. It does one job well. It reads its input in neutral formats and
writes its output in neutral formats: JSON, PNG, WAV, Ruby scripts. Plugins
do not call one another. One plugin's output is a file that another plugin,
or a game, reads. A native plugin is written in C. It is a static library
linked into the host, `badger` (decision
[0042](decisions/0042-native-plugins.md)). Plugins written in Ruby follow
decision [0008](decisions/0008-badger-is-the-studio.md).

```
badger plugins                  # every native plugin, with what it reads and writes
badger studio --plugin repl     # one by itself, with no home screen
badger repl --gui               # the Ruby REPL's plugin, by itself
```

In the studio, plugins sit in the home screen's **Plugins** row, after the
demos' rows. Each is opened from there as a demo is, and has the host's
pause, options and return home.

## A plugin is a descriptor and a scene

A plugin defines one `tb_host_plugin` (`badger/host.h`):

```c
#include "badger/host.h"

static const tb_host_scene painter_scene = {.create = painter_create,
                                            .draw = painter_draw,
                                            .event = painter_event,
                                            .destroy = painter_destroy};

TB_EXTERN_C const tb_host_plugin badger_plugin_painter = {
    .abi = TB_ABI_VERSION, /* as it is compiled: the host compares it */
    .name = "painter",
    .title = "Painter",
    .version = "0.1.0",
    .description = "Paints images a pixel at a time.",
    .reads = "PNG and BMP images",
    .writes = "PNG images",
    .scene = &painter_scene,
};
```

- **Its scene is a host scene**, and its lifecycle is any scene's: `create`,
  `load` until done, `enter`, then `tick`, `update` and `draw` each frame;
  `pause` and `resume` around the host's menu; `settings_changed`;
  `leave`; and `destroy` ([the host](demo.md)). A plugin creates no window
  and runs no loop. The developer demos' kit (`badger/host_kit.h`) is not
  for plugins.
- **It looks like the studio it runs in.** A plugin draws with
  [the GUI](gui.md), on a GUI the host makes as it makes its own (see
  [below](#its-gui)), so that every plugin has the studio's look,
  appearance, fonts and scale, and follows the player's choice of them.
- **A plugin is a tool, not a game.** It goes on when its window loses the
  focus, where a demo pauses, so that a user can turn to another program
  and come back. Escape belongs to the host, which pauses, unless the
  plugin has something to put away: a list, a search, a dialog.
- **It is a thin shell over a runtime API.** What it does, a program does
  without the host, through that API: the REPL plugin is
  `badger/ruby_repl_view.h` in the host's window, and
  [`examples/ruby_desktop`](examples.md) is the same view in a program of
  its own.

## Its GUI

Three calls give a plugin the studio's GUI
(decision [0043](decisions/0043-the-studios-look.md)):

```c
static bool painter_create(tb_host_context *context, void **state)
{
    painter *const made = tb_calloc(1, sizeof(*made));
    *state = made;
    made->gui = tb_host_context_create_gui(context); /* NULL without fonts */
    if (made->gui == NULL)
    {
        return false;
    }
    /* widgets in tb_gui_root(made->gui), laid out by its grid */
    return true;
}

static void painter_draw(tb_host_context *context, void *state, const tb_host_time *time)
{
    tb_host_context_draw_gui(context, ((painter *)state)->gui, time);
}

static void painter_destroy(tb_host_context *context, void *state)
{
    painter *const made = state;
    if (made != NULL)
    {
        tb_host_context_destroy_gui(context, made->gui);
        tb_free(made);
    }
}
```

`tb_host_context_create_gui()` makes the GUI in the engine's embedded
fonts, drawn by the look and the appearance the player chose
(`interface.look`, `interface.appearance`), at the interface's scale, with
the system's clipboard and its variables bound to the settings by name.
`tb_host_context_draw_gui()` follows any change of the look, the
appearance, `interface.scale` and `accessibility.text_size`, clears behind
the scene in the look's window color as the screen shows it
(`tb_renderer_display_clear()`), updates and draws the GUI, and sets the
window's cursor. The
plugin's `event` gives the GUI its events with `tb_gui_feed_event()`.

These are the productivity layer. A plugin that wants another way calls
their primitives instead (`tb_gui_create()`, `tb_ui_fonts_open()` with
`tb_host_context_fonts()`, `tb_gui_follow_look_settings()`), or sets a
look or a theme of its own on the GUI it was given; one that draws a 3D
scene behind its widgets sets its own clear after the draw's, or draws the
scene over it.

## The build finds it

A plugin is a directory under `plugins/` whose `CMakeLists.txt` says one
line:

```cmake
badger_plugin_add(NAME painter SOURCES painter.c)
```

The build compiles its sources into a static library,
`badger_plugin_painter`. It links the library into `badger` and lists
`badger_plugin_painter` in the registry it writes. Nothing else is edited,
as with demos and examples. `LIBRARIES` names any further libraries the
plugin needs. Its card on the home screen is captured as a demo's is.

## What the host refuses

Before the studio starts, the host checks every plugin, and refuses to
start if one fails. It says which plugin failed and why:

| Refused | Says |
| --- | --- |
| Built for another ABI | `the plugin painter was built for ABI 2, and this runtime is ABI 3; build it again with this runtime` |
| A required field missing: name, title, version, scene | `the plugin painter has no version` |
| A name that is not a lower-case word | `a plugin's name must be a lower-case word: 'Painter'` |
| A name another demo or plugin has | `two scenes are named painter: a plugin's name must be its own` |

## Replacing one

Native code is replaced by building the host again. It is not loaded or
unloaded while the host runs. What reloads while the host runs is Ruby
([scripting](scripting.md)).

## The plugins

| Plugin | Does | Reads | Writes |
| --- | --- | --- | --- |
| `repl` | Ruby evaluated as it is typed, as irb does ([repl](repl.md#in-a-window)) | Ruby scripts of the current directory, by `require` | Its history, `repl_history` under badger's home |
