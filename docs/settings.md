# Settings

A setting is a named, typed value that a player or a developer chooses: the
window mode, the master volume, the mouse sensitivity. `settings.h` holds them
in a registry that any subsystem or game extends, and `engine_settings.h`
defines the engine's own, in the families players know from the options menus
of AAA games.

Players change settings at almost any time: they pause, open the options
menu, change something, and carry on. So every setting can be read and
changed from any thread at any moment, and nothing waits for a restart.

## Where a value comes from

Each setting holds a value for each of five layers. Its value is that of the
highest layer that has one:

| Layer | Set by | Saved |
| --- | --- | --- |
| Runtime, highest | the game while it runs: the options menu, a console | yes |
| Command line | the command line the game started with, `--set name=value` | no |
| Player file | the player's settings file | yes |
| Default file | the game's own defaults, over the engine's | no |
| Built-in, lowest | the setting's definition | no |

So the game's defaults override the engine's, the player's choices override
the game's, a command line overrides both for one session, and a change made
while the game runs overrides everything.

The layers stay apart. Saving writes the player's choices, from the runtime
and player file layers, and never a value the command line gave for one
session: a developer who starts the game with `--set display.vsync=off` does
not find vsync off in the player's file afterwards.

## Using a setting

A subsystem reads its settings where it uses them, and applies changes at a
moment that suits it, such as the start of a frame. Each setting has a
version that grows whenever its value changes, and the registry has one that
grows whenever any value does:

```c
uint64_t applied = 0;

void audio_frame(tb_mixer *mixer, const tb_engine_settings *engine)
{
    if (tb_setting_version(engine->audio.master_volume) != applied)
    {
        applied = tb_setting_version(engine->audio.master_volume);
        tb_mixer_set_volume(mixer, TB_MIXER_MASTER,
                            (float)tb_setting_number(engine->audio.master_volume));
    }
}
```

Nothing calls a subsystem back in the middle of its work, so a change from the
options menu, on the game thread, is safe for the audio thread to pick up on
its own time.

The options menu changes a setting with `tb_setting_set_boolean()` and the
others of its kind, which set the runtime layer and refuse a value that does
not fit, then calls `tb_settings_save_file()` when the player confirms.
A menu built with [the GUI](gui.md#changes-held-until-applied) binds its
widgets' variables to the settings deferred, so that they change only when
the player applies them; [the studio's](demo.md) does. A menu
that shows a display change for a few seconds before keeping it saves only
once the player keeps it, so a mode the display cannot show is never saved.

## Adding settings

A game adds its own settings beside the engine's, to the engine's families or
to families of its own:

```c
tb_settings_add_family(settings, &(tb_settings_family){
    .name = "squad", .title = "Squad", .for_players = true});
tb_setting *const difficulty = tb_settings_add(settings, &(tb_setting_definition){
    .name = "gameplay.difficulty",
    .description = "How hard the enemies fight.",
    .type = TB_SETTING_CHOICE,
    .choice = {.names = (const char *const[]){"easy", "normal", "hard"}, .count = 3,
               .default_value = 1}});
```

A name is lowercase words of letters, digits and underscores joined by dots;
its first word is its family. A family is for players, shown in options menus
and saved in the player's file, or it is not: engine tuning and developer
switches.

| Type | Holds | Written |
| --- | --- | --- |
| Boolean | on or off | `true`, `false` (also `on`/`off`, `yes`/`no`, `1`/`0`) |
| Integer | a whole number within a range | `144` |
| Number | a finite number within a range | `0.75` |
| Choice | one of a list of named choices | `borderless` |
| Text | UTF-8 text up to a limit | `"fr-FR"` |

Settings may be added at any time. A value that a file gave for a name before
its setting was added applies when the setting is added, so a module that
starts late still gets the player's choice.

## Files

A settings file holds one setting a line, as `name = value`. Lines that start
with `#` are comments; blank lines are ignored.

```
# Display
display.window_mode = borderless
display.frame_limit = 144

# Language
language.text = "fr-FR"
```

Text is quoted, with `\"`, `\\`, `\n`, `\r` and `\t` as escapes, or bare to the
end of the line; any value may be quoted. A file may begin with a UTF-8 byte
order mark and end its lines with CR LF, as Notepad writes them.

Problems are reported with their line and skipped, and the rest of the file
loads: a player who mistypes one value loses that value, not their settings. A
line that names a setting this version of the game does not have is reported
and kept, and saving writes it back, so a file shared by two versions of a
game loses nothing.

Saving replaces the file in one step: a crash while saving leaves the old
file or the new one, never part of either.

The player's file is `settings.cfg` in a directory named after the game, in
the user's configuration directory:

| Platform | Path |
| --- | --- |
| Windows | `%APPDATA%\badger\settings.cfg` |
| Linux and Steam Deck | `$XDG_CONFIG_HOME/badger/settings.cfg`, or `~/.config/badger/settings.cfg` |
| macOS | `~/Library/Preferences/badger/settings.cfg` |

The paths are `badger`'s, the studio's; a game's directory is named after it.

## A file that is followed

A program that runs for a long time, a service above all, takes a change to
its settings file without being started again. There are two layers of it.

**The primitive layer is loading the file yourself**, when you choose: on a
signal, on a command, on a timer.

| Function | What a file with a line at fault does |
| --- | --- |
| `tb_settings_load_file()` | Every line that is right is applied; the others are reported and skipped. |
| `tb_settings_reload_file()` | Nothing is applied. The report says each problem with its line. |

`tb_settings_reload_file()` is for a program that is running: a file saved
half-edited leaves it on the settings it had, not on a mixture. Its report, a
`tb_settings_reload`, is given to a function of the caller's once, before the
call returns:

| Field | |
| --- | --- |
| `result` | `TB_SETTINGS_RELOAD_OK`, the layer holds what the file says; `TB_SETTINGS_RELOAD_AT_FAULT`, a line is wrong and nothing changed; `TB_SETTINGS_RELOAD_UNREAD`, the file could not be read and nothing changed. |
| `file` | Why the file was not read: `TB_FS_NOT_FOUND` when it has been removed. |
| `problems`, `problem_count` | Every problem, in the order of their lines, each with its line and a message. |
| `fault_count` | How many of them are faults. A name that no setting has is a problem and not a fault, and is kept as loading keeps it, unless the caller says `unknown_is_fault`. |
| `changed`, `changed_count` | The settings whose value changed. One that a higher layer hides is not among them. |

**The productivity layer follows the file.** `tb_settings_watch_file()`
watches the file's directory with a [watcher](platforms.md#directory-watching)
and loads the file again, as `tb_settings_reload_file()` does, when it has
changed and been left alone for a moment:

```c
static void on_reload(void *context, const tb_settings_reload *reload)
{
    if (reload->result == TB_SETTINGS_RELOAD_AT_FAULT)
    {
        report_problem(reload->problems[0].message); /* The settings are as they were. */
        return;
    }
    for (size_t index = 0; index < reload->changed_count; index++)
    {
        apply(reload->changed[index]);
    }
}

tb_settings_watch *watch = NULL;
const tb_settings_watch_options options = {.on_reload = on_reload};

(void)tb_settings_watch_file(settings, TB_SETTING_LAYER_DEFAULT_FILE, path, &options, &watch);
(void)tb_settings_load_file(settings, TB_SETTING_LAYER_DEFAULT_FILE, path, NULL, NULL);
while (running)
{
    (void)tb_settings_watch_poll(watch); /* Loads again here, on this thread. */
    work();
}
tb_settings_watch_close(watch);
```

- **Nothing happens behind the program's back.** The file is read, and
  `on_reload` called, by the thread that calls `tb_settings_watch_poll()`,
  which waits only while a file that changed is out of reach. No thread is
  started.
- **Open the watch, then load the file**, so that no change falls between
  the two. Following a file loads nothing by itself.
- **The file need not exist yet.** It is loaded when it appears, and its
  removal is reported as a file that could not be read.
- **An editor's way of saving does not matter**: written in place several
  times, or written beside and renamed over. Any settled change in the
  directory is a reason to look at the file, and it is loaded again when its
  name was reported or its size or time of writing has changed.
- **A file being replaced is tried again.** On Windows a rename over the
  file is not atomic to a reader that opens it at that instant, which finds
  no file or is refused. The file is read with `tb_fs_read_changed_file()`
  ([files](files.md)), which tries again for a moment before the file is
  reported unread, as hot reload does in Unreal and Godot; so a file that is
  really removed is reported a tenth of a second later.
- **A file still being written is never loaded.** What was read is dropped
  when the file changed while it was read, by the watcher's word
  (`tb_watcher_is_pending()`) or by its size and time of writing. It is read
  again once it has been quiet, so a file that is empty between being made
  and being written never gives every setting its default.

| Opinion of `tb_settings_watch_file()` | Default | Replaced by |
| --- | --- | --- |
| The file is loaded whole or not at all | | Call `tb_settings_load_file()` from `on_reload`, or yourself |
| A name that no setting has is not a fault | | `unknown_is_fault` |
| The file must be quiet for a time first | 100 ms | `quiet_nanoseconds` |
| Time is the engine's clock | | `clock` |
| A file out of reach is tried again before it is reported | for 100 ms, every 10 ms | `retry` |

## Restoring defaults

`tb_setting_restore_default()`, `tb_settings_restore_family()` and
`tb_settings_restore_all()` remove the player's choices, as an options menu's
"restore defaults" does; the default file and the built-in values give the
settings their values again.

When the settings leave a game unusable, a display mode the monitor cannot
show for instance, the player starts it with `--reset-settings`:
`tb_settings_set_aside_file()` renames the player's file to
`settings.cfg.bak`, and the game starts from the defaults. The old file is
there to look at, or to restore by renaming it back.

## The engine's settings

`tb_engine_settings_add()` adds these families and settings, in this order,
which is the order of an options menu. A developer build starts in a window
and quits on Escape; a release build starts in a borderless window that fills
the display, and asks before it quits.

Every setting is declared now, so that a game's options and files are complete
from the start; a subsystem that does not exist yet honors none of its
settings. The **Honored by** column says which subsystem applies each one.

### Gameplay

| Setting | Type | Default | Honored by |
| --- | --- | --- | --- |
| `gameplay.pause_when_unfocused` | boolean | `true` | [the game loop](game-loop.md) |
| `gameplay.pause_when_gamepad_disconnects` | boolean | `true` | [the game loop](game-loop.md#when-a-pad-goes), which pauses for a player whose pad went, and [the host](demo.md), which shows its pause menu |

Games add their own, such as difficulty.

### Display

| Setting | Type | Default | Honored by |
| --- | --- | --- | --- |
| `display.window_mode` | `windowed`, `borderless`, `fullscreen` | developer `windowed`, release `borderless` | [the window](windows.md) |
| `display.monitor` | integer, 0 to 63 | `0`, the primary display | [the window](windows.md) |
| `display.window_width` | integer, 0 to 16384 | `0`, to fit the display | [the window](windows.md) |
| `display.window_height` | integer, 0 to 16384 | `0`, to fit the display | [the window](windows.md) |
| `display.window_min_width` | integer, 0 to 16384 | `640` | [the window](windows.md#limits-on-resizing) |
| `display.window_min_height` | integer, 0 to 16384 | `360` | [the window](windows.md#limits-on-resizing) |
| `display.window_aspect_width` | integer, 0 to 16384 | `0`, any aspect | [the window](windows.md#limits-on-resizing) |
| `display.window_aspect_height` | integer, 0 to 16384 | `0`, any aspect | [the window](windows.md#limits-on-resizing) |
| `display.fullscreen_width` | integer, 0 to 16384 | `0`, the display's own | [the window](windows.md) |
| `display.fullscreen_height` | integer, 0 to 16384 | `0`, the display's own | [the window](windows.md) |
| `display.aspect_ratio` | `auto`, `16_9`, `16_10`, `21_9`, `32_9`, `4_3` | `auto`, the display's own | [the display policy](display.md#the-players-aspect-ratio), through `tb_viewport_aspect_ratio_from_settings()` |
| `display.refresh_rate` | integer, 0 to 1000 | `0`, the display's own | [the window](windows.md) |
| `display.vsync` | `off`, `on`, `adaptive` | `on` | the renderer: whether a frame waits for the display (`tb_renderer_set_vsync()`); `adaptive` waits as `on` does |
| `display.frame_limit` | integer, 0 to 1000 | `0`, no limit | [the game loop](game-loop.md) |
| `display.background_frame_limit` | integer, 0 to 1000 | `30` | [the game loop](game-loop.md) |
| `display.brightness` | number, 0.5 to 2 | `1.0`, as the game was made | [the renderer](renderer.md#brightness): of the scene and the interface alike |
| `display.hdr` | boolean | `false` | [the renderer](renderer.md#high-dynamic-range), where the display is in its HDR mode |
| `display.hdr_white` | number, 0 to 1000 | `0`, the system's | [the renderer](renderer.md#high-dynamic-range): the nits of the interface's white |
| `display.hdr_peak` | number, 0 to 10000 | `0`, the display's | [the renderer](renderer.md#high-dynamic-range): the nits of the brightest highlight |
| `display.design_width` | integer, 0 to 16384 | `1920` | [the display policy](display.md), through `tb_viewport_policy_from_settings()` |
| `display.design_height` | integer, 0 to 16384 | `1080` | [the display policy](display.md) |
| `display.stretch_aspect` | `keep`, `keep_width`, `keep_height`, `expand`, `ignore` | `expand` | [the display policy](display.md#aspects) |
| `display.stretch_scale_mode` | `fractional`, `integer` | `fractional` | [the display policy](display.md#scale-modes) |
| `display.stretch_render_mode` | `canvas`, `viewport` | `canvas` | [the display policy](display.md#render-modes), and [the renderer](renderer.md#the-viewport-render-mode) |
| `display.stretch_scale` | number, 0.25 to 8 | `1.0` | [the display policy](display.md) |
| `display.bar_color` | text, `#rrggbb` | `"#000000"` | [the renderer's bars](display.md); any other text is black |

Exclusive fullscreen exists only where the platform has it; elsewhere the
window falls back to borderless and says so.

The `design_*` and `stretch_*` settings and the bar color are the app's
[display policy](display.md), after Godot's `display/window/stretch/*`: an
app gives them in its default file, as the studio does, rather than a player in
an options menu. `display.aspect_ratio` is the player's own, which narrows
the frame before the policy places the design in it.

The least size and the aspect are the game's to choose, in its default file:
a game designed for 16:9 sets `display.window_aspect_width = 16` and
`display.window_aspect_height = 9`. Alt+Enter, Control+Command+F on a Mac,
switches `display.window_mode` between windowed and borderless at the runtime
layer, so the options menu shows the change; the loop does not save it
([the game loop](game-loop.md#switching-to-fullscreen)).

### Graphics

| Setting | Type | Default | Honored by |
| --- | --- | --- | --- |
| `graphics.renderer` | `auto`, `d3d12`, `d3d11`, `vulkan`, `opengl`, `metal`, `software`, `null` | `auto` | [the RHI](rhi.md#choosing-a-backend), through `tb_engine_settings_device_options()` |
| `graphics.render_scale` | number, 0.25 to 2 | `1.0` | the renderer, when the upscaler's mode is `custom` (`tb_renderer_quality_from_settings()`) |
| `graphics.dynamic_resolution` | integer, 0 to 1000 frames a second | `0`, a fixed resolution | the renderer |
| `graphics.lowest_render_scale` | number, 0.25 to 1 | `0.5` | the renderer: the least that `graphics.dynamic_resolution` goes down to |
| `graphics.upscaler` | `auto`, `native`, `dlss`, `fsr`, `xess`, `metalfx` | `auto` | the renderer: `auto` is a vendor's where one runs, and `native` elsewhere; [`dlss`](renderer.md#nvidia-dlss) and [`metalfx`](renderer.md#apple-metalfx) where they can run; `native`, its temporal anti-aliasing, stands in where they cannot, and for the others until they are written |
| `graphics.upscaler_mode` | `native`, `quality`, `balanced`, `performance`, `ultra_performance`, `custom` | `quality` | [the renderer's render scale](renderer.md#quality-and-profiles) |
| `graphics.ray_reconstruction` | boolean | `true` | [the renderer](renderer.md#nvidia-dlss): whether the upscaler denoises traced rays, where it does that; else the engine does |
| `graphics.sharpening` | number, 0 to 1 | `0.5` | the renderer |
| `graphics.frame_generation` | `off`, `2x`, `3x`, `4x`, `5x`, `6x`, `auto` | `off` | [the renderer](renderer.md#frame-generation): how many frames are shown for each rendered one |
| `graphics.low_latency` | `off`, `on`, `boost` | `on` | [the renderer](renderer.md#low-latency): how soon a frame shows its input |
| `graphics.lighting` | `raster`, `hybrid`, `path_tracing` | `raster` | [the renderer](renderer.md#ray-tracing): `hybrid` traces the effects below; `path_tracing` traces all of them, following light from surface to surface |
| `graphics.ray_traced_shadows` | boolean | `true` | the renderer: in `hybrid`, whether rays trace the lights' shadows, where `graphics.shadows` is on |
| `graphics.ray_traced_reflections` | boolean | `true` | the renderer: in `hybrid`, whether rays trace reflections |
| `graphics.ray_traced_bounce` | boolean | `true` | the renderer: in `hybrid`, whether rays trace the light that bounces between surfaces |
| `graphics.ray_spacing` | 1 or 2 | `1` | [the renderer](renderer.md#shared-rays): the pixels a side that share a ray of bounced light and of the lesser lights' shadows |
| `graphics.anti_aliasing` | `off`, `taa` | `taa` | [the renderer](renderer.md#quality-and-profiles): how edges are smoothed when nothing upscales |
| `graphics.texture_quality` | `low`, `medium`, `high`, `ultra` | `high` | [the renderer](renderer.md#quality-and-profiles): how large a texture made from then on may be, so a scene shows a change once it is loaded again |
| `graphics.geometry_quality` | `low`, `medium`, `high`, `ultra` | `high` | [Levels of detail](renderer.md#levels-of-detail): how far away models keep their detail |
| `graphics.shading_quality` | `low`, `medium`, `high`, `ultra` | `high` | How finely [depth of field](renderer.md#depth-of-field) is drawn |
| `graphics.shadow_quality` | `low`, `medium`, `high`, `ultra` | `high` | [the renderer](renderer.md#quality-and-profiles): how fine shadows are, how far the sun's reach, and how many other lights cast them |
| `graphics.reflection_quality` | `low`, `medium`, `high`, `ultra` | `high` | [the renderer](renderer.md#quality-and-profiles): reflections of the sky unless `low`, and [of what is on the screen](renderer.md#reflections-of-the-screen), finer at each level |
| `graphics.light_quality` | `low`, `medium`, `high`, `ultra` | `high` | [the renderer](renderer.md#quality-and-profiles): 16, 64, 256 or 1024 lights a frame |
| `graphics.directional_occlusion_quality` | `low`, `medium`, `high`, `ultra` | `high` | [the renderer](renderer.md#ambient-occlusion): ambient occlusion unless `low`, with less noise at each level |
| `graphics.particle_quality` | `low`, `medium`, `high`, `ultra` | `high` | [Particles](renderer.md#particles): how many of an effect's are drawn |
| `graphics.decal_quality` | `low`, `medium`, `high`, `ultra` | `high` | [Decals](renderer.md#decals): how small one is still drawn |
| `graphics.water_quality` | `low`, `medium`, `high`, `ultra` | `high` | [the renderer](renderer.md#reflections-of-the-screen): how finely water, glass and what else is seen through reflect what is on the screen |
| `graphics.volumetric_quality` | `low`, `medium`, `high`, `ultra` | `high` | [Fog](renderer.md#fog): whether lights show in it as beams, and how finely |
| `graphics.shadows` | boolean | `true` | [the renderer](renderer.md#quality-and-profiles): whether lights cast shadows |
| `graphics.anisotropic_filtering` | `off`, `2x`, `4x`, `8x`, `16x` | `8x` | the renderer's materials (`tb_engine_settings_anisotropy()`) |
| `graphics.field_of_view` | number, 60 to 120 degrees | `90.0` | a first-person camera, through `tb_first_person_vertical_fov()`: the degrees across a 16 by 9 view |
| `graphics.motion_blur` | `off`, `low`, `medium`, `high` | `medium` | [Motion blur](renderer.md#motion-blur): how finely what moves blurs, where a game has it blur |
| `graphics.depth_of_field` | boolean | `true` | [Depth of field](renderer.md#depth-of-field), where a game has a lens out of focus |
| `graphics.bloom` | boolean | `true` | [the renderer](renderer.md#bloom): whether a scene may have the bloom its game gives it |
| `graphics.chromatic_aberration` | boolean | `true` | [the renderer](renderer.md#the-picture): whether a scene may have the fringes of color its game gives it |
| `graphics.film_grain` | number, 0 to 1 | `1.0`, as the game was made | [the renderer](renderer.md#the-picture) |

**Renderer.** `graphics.renderer` names the graphics API, its choices in the
order of `tb_rhi_backend`, and `tb_engine_settings_device_options()` turns it
into the backend of a device's options. `auto` takes the platform's best
that the machine has. Every choice is a value on every platform, because
settings files travel between machines; a choice this platform does not
build is reported by the RHI when the device is made, as "not implemented"
with the next step. `null` draws nothing, for servers and tests that name it
on the command line; an options menu leaves it out, as Unreal's leave out its
null RHI.

The upscaler's mode sets the render scale as the vendors' modes do (`native`
renders at the output's resolution, `ultra_performance` at a third of it),
and `custom` uses `graphics.render_scale`. `graphics.dynamic_resolution`
lowers the render resolution from there while frames are slower than it
asks, where the GPU can be timed. `graphics.sharpening` takes back what the
upscaler or temporal anti-aliasing softens, and does nothing without either.

**Quality.** The eleven `graphics.*_quality` settings are quality groups, as
Unreal's scalability groups are, and the overall quality of an options menu
is what they are, not a setting of its own. `tb_engine_settings_set_quality()`
sets every group to one level, and anisotropic filtering from `2x` at low to
`16x` at ultra; `tb_engine_settings_quality()` gives that level back, or
custom once a player has changed a group or the filtering. A player's file
keeps each group as they chose it.

**Graphics presets.** A preset (`badger/graphics_presets.h`) is one choice that
trades the picture for the frame rate. An options menu calls it the profile. The
engine has three:

| Preset | Holds | Drawn at, before upscaling | Goes down to | Quality groups | Rays |
| --- | --- | --- | --- | --- | --- |
| `performance` | 60 frames a second | all of the output | 0.5 | `medium` | none |
| `balanced` | 40 | all of it | 0.55 | `high` | none |
| `quality` | 30 | all of it | 0.65 | `high` | hybrid, where the device traces them, with `ray_spacing` 2 |

Each asks for the whole of the output's size, and dynamic resolution draws as much of it
as the frame's time allows ([dynamic resolution](renderer.md#resolution-and-anti-aliasing)).
The heaviest scene of the demos, the courtyard's fair, is drawn at 1216 to 1280 of a
Steam Deck's 1280 pixels across by the first two, and at about 2570 and 3075 of a 4K
display's 3840 on an M1 Max.

`tb_graphics_preset_apply()` sets the quality groups and the texture filtering,
`graphics.upscaler_mode`, `graphics.dynamic_resolution`,
`graphics.lowest_render_scale`, `display.frame_limit`, `graphics.lighting` and
`graphics.ray_spacing`; and as with the overall
quality, a preset is what those settings are, not a setting of its own.
`tb_graphics_preset_current()` says which one they are, or none, which a menu
calls custom. Which upscaler draws, and which
effects the hybrid lighting traces, are left as they are.

`quality` traces rays where the GPU has hardware for them. Each of these functions takes
the device's `tb_rhi_device_info`, and on one that follows rays in its shaders, as a Mac's
does before the M3, the preset is the same without them.

On the software renderer each preset holds a third of its rate, 20, 13 and 10 frames a
second, and goes down to half its least size, though never below 0.25.

The rate is the nearest that the display shows evenly
(`tb_graphics_preset_frame_rate()`): 40 stutters on a display of 60 Hz, so
`balanced` holds 30 there, and 40 at 120 Hz. A game gives a table of its own in
the engine's place, to these functions and to its options menu.

**The preset a device begins with.** `tb_graphics_preset_for_device()` names
`quality` for a Mac's GPU through Metal, `balanced` for an integrated one, a Steam Deck's
among them, `performance` for the software renderer, and none for the others, whose settings begin as the table above has them. `tb_graphics_preset_begin()` sets it
beneath the player's choices: only what no file, command line or player has set, and the
player's file does not keep it. The studio does both. An application asks for it with
`tb_app_desc::device_preset`, since a rate below the display's is no use to a tool or to
a game that is light to draw. Loading the game's file of defaults again, as following it
does, may take the preset's values away with the layer they share.

### Audio

| Setting | Type | Default | Honored by |
| --- | --- | --- | --- |
| `audio.master_volume` | number, 0 to 1 | `1.0` | [audio mixer](audio.md#mixing-sound-effects-and-music) |
| `audio.music_volume` | number, 0 to 1 | `1.0` | [audio mixer](audio.md#mixing-sound-effects-and-music) |
| `audio.effects_volume` | number, 0 to 1 | `1.0` | [audio mixer](audio.md#mixing-sound-effects-and-music) |
| `audio.ambient_volume` | number, 0 to 1 | `1.0` | [audio mixer](audio.md#mixing-sound-effects-and-music) |
| `audio.voice_volume` | number, 0 to 1 | `1.0` | [audio mixer](audio.md#mixing-sound-effects-and-music) |
| `audio.interface_volume` | number, 0 to 1 | `1.0` | [audio mixer](audio.md#mixing-sound-effects-and-music) |
| `audio.mute_when_unfocused` | boolean | `false` | the mixer when its caller reports window focus |
| `audio.output_device` | text | `""`, the system's | the studio's mixer when opening its device |
| `audio.speaker_mode` | `automatic`, `stereo`, `headphones`, `surround_5_1`, `surround_7_1` | `automatic` | the mixer, to come |
| `audio.dynamic_range` | `wide`, `standard`, `night` | `standard` | the mixer, to come |

### Controls

| Setting | Type | Default | Honored by |
| --- | --- | --- | --- |
| `controls.mouse.sensitivity` | number, 0.01 to 10 | `1.0` | [input](input.md#settings), through its settings modifier |
| `controls.mouse.invert_y` | boolean | `false` | [input](input.md#settings), through its settings modifier |
| `controls.mouse.raw_input` | boolean | `true` | input, to come |
| `controls.mouse.smoothing` | boolean | `false` | [input](input.md#settings), through its settings modifier |
| `controls.gamepad.horizontal_sensitivity` | number, 0.1 to 10 | `1.0` | [input](input.md#settings), through its settings modifier |
| `controls.gamepad.vertical_sensitivity` | number, 0.1 to 10 | `1.0` | [input](input.md#settings), through its settings modifier |
| `controls.gamepad.invert_y` | boolean | `false` | [input](input.md#settings), through its settings modifier |
| `controls.gamepad.vibration` | number, 0 to 1 | `1.0` | [gamepads](gamepad.md#rumble), which scale rumble by it once a game gives it to `tb_gamepad_system_set_vibration()` |
| `controls.gamepad.left_dead_zone` | number, 0 to 0.9 | `0.1` | [input](input.md#settings), through its settings modifier |
| `controls.gamepad.right_dead_zone` | number, 0 to 0.9 | `0.1` | [input](input.md#settings), through its settings modifier |
| `controls.gamepad.confirm_button` | `south`, `east` | `south` | the [game loop](game-loop.md#input), which swaps south and east in the `ui` context for `east` ([the ui context](input.md#the-ui-context)) |
| `controls.touch.sensitivity` | number, 0.1 to 10 | `1.0` | [input](input.md#settings), through its settings modifier |

Key and button bindings are not settings: they belong to the input module,
which keeps them in a file of their own.

### Interface

| Setting | Type | Default | Honored by |
| --- | --- | --- | --- |
| `interface.scale` | number, 0.5 to 2 | `1.0` | the studio's screens |
| `interface.font` | text | `""`, the game's own | the UI, to come |
| `interface.hud_opacity` | number, 0 to 1 | `1.0` | the UI, to come |
| `interface.crosshair` | boolean | `true` | the UI, to come |
| `interface.performance_overlay` | `off`, `frame_rate`, `detailed` | `off` | the UI, to come |
| `interface.look` | text | `badger` | the application runner's GUI ([applications](applications.md)), the `level_designer` demo |
| `interface.appearance` | `light`, `dark` | `dark` | the same |

`interface.scale` multiplies the scale the engine picks from the display's
size and density, so the interface stays readable on a small screen such as
the Steam Deck's, and a player can still make it larger or smaller.

### Accessibility

| Setting | Type | Default | Honored by |
| --- | --- | --- | --- |
| `accessibility.subtitles` | `off`, `dialogue`, `captions` | `dialogue` | the UI, to come |
| `accessibility.subtitle_size` | `small`, `medium`, `large`, `largest` | `medium` | the UI, to come |
| `accessibility.subtitle_background` | number, 0 to 1 | `0.5` | the UI, to come |
| `accessibility.text_size` | `standard`, `large`, `largest` | `standard` | the studio's screens' text at 1?, 1.25?, or 1.5? |
| `accessibility.color_blind_mode` | `off`, `protanopia`, `deuteranopia`, `tritanopia` | `off` | [the renderer](renderer.md#color-vision): of the scene and the interface alike |
| `accessibility.color_blind_strength` | number, 0 to 1 | `1.0` | the renderer: how much of the correction is made |
| `accessibility.camera_shake` | number, 0 to 1 | `1.0` | the game, to come |
| `accessibility.reduce_flashing` | boolean | `false` | [the renderer](renderer.md#flashing): what flashes too often is held back |

### Language

| Setting | Type | Default | Honored by |
| --- | --- | --- | --- |
| `language.text` | text, a language tag | `""`, the system's language | localization, to come |
| `language.voice` | text, a language tag | `""`, the text's language | localization, to come |

### Engine

Not shown to players, and not saved in their file: what a game ships with in
its default file.

| Setting | Type | Default | Honored by |
| --- | --- | --- | --- |
| `engine.tick_rate` | integer, 1 to 1000 | `60` | [the game loop](game-loop.md) |
| `engine.max_frame_time` | number, 0.01 to 1 seconds | `0.25` | [the game loop](game-loop.md) |

### Shaders

Not shown to players, and not saved in their file: what a game ships with in
its default file.

| Setting | Type | Default | Honored by |
| --- | --- | --- | --- |
| `shaders.runtime_compile` | boolean | developer `true`, release `false` | [the renderer](renderer.md), through its `shader_library_only` ([shader libraries](shader-cache.md#shader-libraries)) |

### Developer

Not shown to players, and not saved in their file.

| Setting | Type | Default | Honored by |
| --- | --- | --- | --- |
| `developer.quit_without_asking` | boolean | developer `true`, release `false` | [the game loop](game-loop.md) |
| `developer.frame_count` | integer, 0 and up | `0`, run until asked to quit | [the game loop](game-loop.md) |
| `developer.time_scale` | number, 0 to 16 | `1.0` | [the game loop](game-loop.md) |

## The studio

The studio (`tb_host_main()`) loads its settings in layers at start: the
engine's and its own `demo` family, then its defaults, which its code
carries, then the player's file, then the command line.

| Command line | Does |
| --- | --- |
| `badger` | Opens the studio |
| `--set NAME=VALUE` | Gives a setting a value for this session; may be repeated |
| `--renderer=NAME` | The same as `--set graphics.renderer=NAME`, given after every `--set` |
| `--frames=COUNT` | The same as `--set developer.frame_count=COUNT`, given after every `--set`: stops after that many frames |
| `--navigate=ACTIONS` | Gives the host actions, one a frame, as tests do, and writes each screen and scene ([the studio](demo.md#testing)) |
| `--settings-file FILE` | Uses another settings file in place of the player's |

## Threading

Every function but `tb_settings_create()` and `tb_settings_destroy()` is
thread-safe. One mutex in the registry guards the values, so readers on any
thread always see a whole value, never part of one being written; a setting's
name, type and range never change after it is added.
