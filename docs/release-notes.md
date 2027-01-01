Tenacious Badger 0.14.0 makes desktop applications, games, tools and shared libraries from one
command, and draws with a complete graphics stack. It is a development release: any interface may
still change before 1.0.0, and what has changed since 0.13.0 is said below with what to write
instead.

**Projects**

- `badger new` makes a desktop application, a game, a command-line tool or a shared library, in C
  or C++, or a tool in Ruby, with a repository and its first tests. With `--github --ci github` it
  puts it on GitHub, where each push is built, tested and packaged on Windows, macOS and Linux.
- `badger release` tags a version, from which GitHub publishes those packages.
- `badger build`, `run`, `test` and `package` serve each alike, to debug or for release. A
  package is one archive, with its licenses, checked by running or loading what is in it.
- A project in C or C++ needs a compiler and CMake. It fetches this library's source, `latest` unless it
  names a release, and `badger upgrade` moves it on.

**Graphics**

- Ray tracing on Direct3D 12, Vulkan and Metal, path tracing, and NVIDIA DLSS, Reflex and Frame
  Generation where they run.
- Models, sky light, shadows, fog, particles, decals, glass and water, on Direct3D 11 and 12,
  Vulkan, OpenGL and Metal, and by a software renderer where there is no GPU.
- An upscaler of the engine's own, dynamic resolution, presets for each kind of machine, high
  dynamic range, and help for players who are color-blind or whom flashing harms.

**The library** compiles as C17 and as C++20. It has text builders, regular expressions and the
parts of a line editor, and `badger repl` evaluates Ruby in a terminal or a window.

What was new in 0.13.0 is in
[its own notes](https://github.com/bluesentinelsec/tenacious-badger/releases/tag/v0.13.0).

## In detail

A running program can ask the library which version and ABI it loaded, and
whether it was built for it: `tb_runtime_check()` and the
`tb_runtime_version_*` queries in the new `badger/runtime.h`, with
`TB_VERSION_MAJOR`, `TB_VERSION_MINOR` and `TB_VERSION_PATCH` in
`badger/version.h`. The SDK now installs the engine's shader libraries in
`bin/Shaders`, and `badger_target_shaders(<target>)` copies them beside a
program that draws, from an installed SDK or from FetchContent with
`TB_BUILD_SHADERS` on; a renderer with neither a library nor a compiler
names the file it looked for. Programs built into one directory may be given
them at the same time, as a parallel build does. `docs/api-symbols.txt`
lists every exported function, so that a change to the interface is a line of
a diff. See [consuming](consuming.md).

Files: the new `tb_fs_read_changed_file()`, the productivity layer over
`tb_fs_read_file()`, tries a changed file again while it is not found or
refused (100 ms by default, set by `tb_fs_retry_options`), and the followed
settings file reads through it (`tb_settings_watch_options.retry`). A
followed settings file that is still being written is never loaded: a retry
could meet it empty and give every setting its default. The new
`tb_watcher_is_pending()` says whether a path has changed and not settled.
`tb_file_flush()` on a handle opened only to read succeeds and does nothing
on every platform; Windows used to fail. `tb_file_size()` reports a
negative system size as `TB_FS_TOO_LARGE` on Windows too.
`tb_process_get_arguments()` and `tb_host_main()` assert on Windows, as on
POSIX, that they are given `main`'s own arguments.

Strings are held to the benchmarks of a competent string library (decision
0038, benchmark R of the scorecard). The new `badger/text_builder.h` is a
string that grows: appends, formatting and replacement in place, with
geometric growth from any allocator or an arena, terminated at every moment,
and handed over as a `tb_text` or a C string. `text.h` gains
`tb_text_split()` and `tb_text_split_next()`, which give the parts between
separators as views; `tb_text_cut()`; `tb_text_replace()`, once, `n` times
or of all (`TB_TEXT_ALL`); `tb_text_lower()` and `tb_text_upper()`; and
`tb_text_compare_ascii_case()` and `tb_text_equal_ascii_case()`. UTF-8
validation and counting take ASCII 64 bytes at a time and check other text
with SSE2 on x64 and NEON on 64-bit ARM: on an M1 Max, ASCII is validated
faster than `memchr` finds a byte, and other text about five times faster
than before. Nothing changes in what they answer. `tb_bench strings`
measures it all against the C library at 16 bytes to 1 MiB, and
`examples/text_search` is a console program built on it. Nothing breaks.

Regular expressions are held to the benchmarks of a competent regex library
(decision 0039, benchmark S of the scorecard). The new `badger/regex.h`
compiles a pattern once into an immutable `tb_regex` that threads share,
and matches with a `tb_regex_matcher` that each thread keeps and that
allocates nothing once warm. Matches are byte spans that become `tb_text`
views. The syntax is the common core of Perl, RE2 and Rust: classes,
`\d \w \s`, `\p{...}` with Unicode's categories and sixteen scripts,
greedy and lazy counted repetition, anchors, numbered and named groups,
lookahead of bounded length, and the `i`, `m`, `s` and `u` flags, with case
ignored by Unicode's simple folding. Backreferences, lookbehind, recursion,
conditionals and possessive forms are refused when a pattern is compiled,
with the offset and the reason. Matching is a Pike VM, leftmost-first,
in time linear in the text for every pattern: `(a*)*b` on a megabyte of
`a` takes as long per byte as on sixteen. `tb_regex_iterate()`,
`tb_regex_replace()` and `tb_regex_search()` are the productivity layer.
`tb_bench regex` measures it beside `memchr`, `strstr` and the system's
`regexec`, and `examples/regex_search` is a console program built on it.
The engine now carries tables from the Unicode Character Database, under
the Unicode License (NOTICE). Nothing breaks.

The primitives of a REPL are in place (decision 0040, benchmark T of the
scorecard), apart from any terminal, so that a terminal, a GUI and a test
drive them alike. `badger/edit_buffer.h` is text edited at a cursor, by
grapheme, code point, word, line and the whole, with a kill ring, undo and
redo that put back the cursor, the change since it was drawn, and a
highlighter. `badger/line_history.h` is the lines entered, with eviction,
incremental search both ways, and a file of a line an entry.
`badger/keymap.h` binds sequences of keystrokes such as `C-x C-s` to named
actions, refuses a binding that would shadow a longer one, rebinds while it
runs, and writes its own help. `badger/completion.h` finds the word at the
cursor, asks a program's sources for candidates, matches them by prefix,
ignoring case or as a subsequence, ranks them and lays them out.
`badger/edit_actions.h` joins them in an edit context and defines the
standard actions of a line editor with Emacs's keys; `badger/vt.h` writes
the VT sequences a part of the screen is drawn with. `tb_bench edit`
measures them, and `examples/mini_repl` is a REPL wired from them.

`badger repl` evaluates Ruby as it is typed, as irb does (decision 0041;
[repl](repl.md) is its guide). Each entry's value is printed with
`inspect` and its locals are kept for the next; `_` is the last value; an
open `def`, block or string goes on to a new line, as the parser says; an
error is printed with its backtrace. Tab completes locals, methods,
constants, keywords, a receiver's methods, a module's constants and the
scripts a `require` names, without running any code. The entry is colored
by Ruby's own tokenizer, the history is kept in `~/.badger/repl_history`,
and `.help`, `.keys`, `.ls`, `.history` and `.exit` are its commands. It
reads a terminal, a pipe, or keys given with `--keys`. It is a runtime API
first: `badger/ruby_repl.h` is the REPL, which a program embeds as its
console (`examples/ruby_console`), and `tb_script_session_*` in
`badger/script.h` is the primitive under it, evaluating entries with their
locals kept and reading them without running them. `tb_bench repl`
measures it. Nothing breaks.

Ctrl+C now stops an entry that runs, as irb's does: the entry raises
`Interrupt` where it is, its backtrace is printed, and the REPL goes on
with its locals. `tb_script_interrupt()` is the primitive: it asks the Ruby
running in a state to stop, from any thread or a signal's handler, at its
next loop's turn or block or method entry, at no measurable cost.
`Interrupt` is an `Exception` and no `StandardError`, so
`rescue => error` lets it through. A window's keys and text are now made
the keystrokes a keymap takes (`badger/window_keys.h`), once a press, with
Alt as Meta or as typing and AltGr typing its character, so that a GUI is
driven by the same keymaps and edit actions as a terminal. Nothing breaks.

The Ruby REPL now runs in a window too: `badger/ruby_repl_view.h` is a
widget a program places in its own GUI, a transcript over an input. The
input is the REPL's, with its keys, completion listed under it, Ctrl+R and a
paste taken whole; the transcript is a read-only text box, colored by
Ruby's tokens and what the REPL wrote, kept to its end as output comes.
Entries run on a thread of the view's own, so the window goes on while one
runs, Ctrl+C interrupts it, keys typed meanwhile wait for it, and `gets`
reads a line typed into the input. `examples/ruby_desktop` is a desktop
application of one. Beneath it, the REPL gives what it writes of its own to
an output function a styled run at a time (`tb_ruby_repl_options.output`),
`tb_widget_put_text()` puts the program's text in a text box, read-only or
not, laying out only the lines it touches, and a kind of widget takes Tab
with `TB_WIDGET_CLASS_TAKES_TAB`. One behavior changes:
`tb_ruby_repl_submit()` no longer clears an interrupt asked for before it
began, which now stops the entry as it begins, so that a Ctrl+C sent while
an entry is handed to another thread is not lost; a program that interrupts
a REPL from another thread calls `tb_script_interrupt_clear()` before it
hands over the next entry, as `badger repl` and the view do.

The studio now takes native plugins, and its first is the Ruby REPL in a
window: `badger repl --gui` opens it, and the home screen shows it in a new
Plugins row. A native plugin is written in C as a static library under
`plugins/`, which the build finds and links into `badger` with no list to
edit. It is described by a `tb_host_plugin` (`badger/host.h`): the ABI it
was built for, its name, version and title, what it reads and writes, and a
host scene with the usual lifecycle. The host refuses to start with a
plugin of another ABI, one missing a field, or a name another scene has,
and says which. `badger plugins` lists them, and `badger studio --plugin
NAME` opens one by itself. A plugin is a tool, so it is not paused when its
window loses the focus (`tb_host_entry.tool`). A native plugin is replaced
by building the host again; Ruby is what reloads while it runs (decision
0042, [plugins](plugins.md)). Nothing breaks.

The studio is now drawn by the look the player chooses, in the engine's
embedded fonts: Badger, the engine's own after Apple's interfaces;
Solarized; or Classic; each light or dark, from a new Interface tab of the
options. The home screen, the pause menu, the options, the load's progress
and every plugin follow the choice as it is made, so the studio looks the
same wherever it is, and its old bronze-and-gold theme is gone (decision
0043). Behind the home screen the look's window color is shown exactly,
and a menu over a plugin dims it. A plugin gets the studio's GUI in three
calls, `tb_host_context_create_gui()`, `tb_host_context_draw_gui()` and
`tb_host_context_destroy_gui()` ([plugins](plugins.md#its-gui)), and any
program follows the look settings with `tb_gui_follow_look_settings()`,
which the application runner now calls; it no longer makes the look again
every frame when the settings name one its GUI lacks. Nothing breaks.

The ground behind a GUI is now its look's color exactly, in the studio and
in every program `tb_app_run()` opens: Solarized Dark's #002b36 had shown as
about #006474, since a frame's clear color is a color of the scene and is
tone mapped as the sky is. `tb_renderer_display_clear()` gives the clear
that shows as a color named, and the runner and the studio clear with it;
the studio no longer paints its ground. The developer kit's inspector now
follows the player's look too, its colors from `tb_gui_engine_look()`, which
gives the engine's own looks with no GUI. Nothing breaks: a clear passed to
`tb_app_set_clear()` or `tb_renderer_begin_frame()` means what it did.

The line editor is now built on these, and edits entries of several lines,
draws a highlighter's colors, searches forward with Ctrl+S, undoes with
Ctrl+_, and takes a keymap, a history and a completion of the caller's. This
breaks its history and completion functions, which are replaced by the
primitives:

| Was | Write instead |
| --- | --- |
| `tb_line_editor_add_history(editor, line)` | Nothing: an entry taken is added; or `tb_line_history_add(tb_line_editor_history(editor), text, time)` with `manual_history` |
| `tb_line_editor_history_count()`, `tb_line_editor_history_line()` | `tb_line_history_count()`, `tb_line_history_at()` on `tb_line_editor_history(editor)` |
| `tb_line_editor_clear_history()` | `tb_line_history_clear()` |
| `tb_line_editor_load_history()`, `tb_line_editor_save_history()` | `tb_line_history_load_file()`, `tb_line_history_save_file()`; the file now escapes `\`, line feeds and carriage returns |
| The options' `complete` and `complete_context`, `tb_line_completions_add()` | A `tb_completion_source` added to `tb_line_editor_completion(editor)`, which calls `tb_completion_add()` |
| `tb_line_completions_replace_from()` | `tb_completion_set_start()` |

The options menu no longer offers a choice of upscaler: DLSS, FSR, XeSS and
MetalFX were listed, and every one of them drew with the engine's own. The
row returns with the first vendor's upscaler, listing what the machine has.
The upscaler's quality stays. A settings file that names one still loads.

A file in a package or a ZIP archive now knows its size when it is opened,
compressed or not. Sprite sheets, GUI layouts, input files and scenes ask for
it before they read, so none of them loaded from a compressed pack; they do
now, as they do from a directory.

The engine reads 3D models. `tb_model_load()` (`badger/model.h`) reads a glTF
2.0 file, text or binary, from a directory, a pack or memory, into its
meshes, materials, images, nodes, skins and animations, as plain data; its
animations are clips that play on a skeleton of its nodes
([models](media.md#models)). A clip's channel may now follow a cubic spline,
`TB_ANIM_CUBIC`, as glTF's do.

A model file is loaded and drawn in two calls: `tb_render_model_load()` and
`tb_renderer_draw_model()` (`badger/render_model.h`), posed by its own clips
([drawing models](renderer.md#models)). Materials gain an occlusion texture,
an emissive color and texture, an alpha cutoff, a second side, and an offset
of their texture coordinates; start a description from `TB_MATERIAL_DESC_INIT`,
whose defaults draw as before. A mesh scaled more one way than another is now
lit by the right normals, and one a transform mirrors shows its front.

On OpenGL and Metal, a shader's index of a matrix, `Model[1]`, now names its
row, as HLSL's does, and a matrix made of vectors is made of rows; both took
columns. Writing part of a matrix is refused on those backends. A pixel shader
may ask there which face it is of, by `SV_IsFrontFace`.

Radiance HDR files, photographs of light, are read by `badger/hdr.h`, and
`tb_sky_load()` makes a sky of one in a call: a cube map that keeps light past
white, and the sun, taken out of the picture, as a directional light
([images of light](media.md#images-of-light)). Textures of light are made
with the content `TB_TEXTURE_LIGHT`.

JPEG files are read wherever images are, baseline and progressive
([JPEG files](media.md#jpeg-files)): by the bitmaps, the canvas, the GUI and
models.

What moves stays sharp under temporal anti-aliasing: `tb_renderer_set_object()`
names the object that the draws after it are of, and each of its pixels is then
followed from where it was in the last frame, skinned meshes' too
([resolution and anti-aliasing](renderer.md#resolution-and-anti-aliasing)).

The sun casts shadows, by cascaded shadow maps ([lighting](renderer.md#lighting)):
the brightest directional light whose new `casts_shadow` is set, as
`TB_LIGHT_INIT` sets it. `tb_renderer_quality` gains `shadow_size` and
`shadow_distance`, which `graphics.shadow_quality` now sets, and the new
`graphics.shadows` turns off; a quality or a light written without its `_INIT`
macro has none. On OpenGL and Metal, a pixel shader may give no color and only
discard, and on Apple's OpenGL a pipeline may have no pixel shader.

The shader compiler knows HLSL's ray tracing constants (`RAY_FLAG_NONE`,
`COMMITTED_TRIANGLE_HIT` and the rest), with DXC's values. A shader that
defines one of them as a macro still compiles; one that declares it as a
global of its own no longer does, as in DXC.

The GPU's work is timed: `tb_render_graph_timings()` says how long each pass of
the last finished frame took, and `tb_rhi_cmd_timestamp()` writes the GPU's
clock from a command list ([how long passes take](render-graph.md#how-long-passes-take)).
D3D12 alone has them today. The inspector over the demos (F1) shows them.

The studio's new demo, `badger --demo courtyard`, compares the levels of
shadows and upscaling at 4K, with what each pass costs the GPU
([the courtyard demo](demo.md#the-courtyard-demo)). `tb_sky_load()` can turn a
photographed sky about up, so that its sun shines where a scene wants it.

A renderer takes upscalers beside its own: `badger/upscaler.h` describes one,
`tb_renderer_add_upscaler()` gives it, and `tb_renderer_quality` names it by its
new `upscaler` and `upscaler_mode`
([other upscalers](renderer.md#other-upscalers)). `badger/rhi_native.h` gives
D3D12's own objects behind the RHI's
([the graphics API's own objects](rhi.md#the-graphics-apis-own-objects)).

DLSS Super Resolution draws the output's frame from a smaller one on a GeForce
RTX: `tb_upscaler_dlss()`, or `graphics.upscaler=dlss`
([NVIDIA DLSS](renderer.md#nvidia-dlss)). NVIDIA's libraries are not part of the
engine: `tools/fetch_streamline.py` fetches them, they are loaded while the
program runs, and without them the engine's own upscaler draws and says why. The
courtyard demo turns it on and off with D.

Rays are traced on D3D12: `badger/rhi_rays.h` makes and builds acceleration
structures, which shaders find by index and trace through with `RayQuery`
([acceleration structures](rhi.md#acceleration-structures)). A device says it
has them by `TB_RHI_FEATURE_RAY_QUERY`. `TB_RHI_STATE_GEOMETRY` is the state of
vertices and indices that draws, shaders and builds all read. A scene is built
of one instance or more, since not every device survives the build of none:
where there is nothing to trace, place one with a `mask` of 0.

The hybrid lighting mode traces rays on D3D12: the lights' shadows, reflections
of the scene, and the light that bounces between surfaces, each denoised and
each turned on by itself, by `ray_shadows`, `ray_reflections` and `ray_bounce`
of `tb_renderer_quality`, or by `graphics.lighting=hybrid` and the new
`graphics.ray_traced_*` settings ([ray tracing](renderer.md#ray-tracing)).
`tb_renderer_capabilities` says whether a device can, and why not. `tb_light`
gains `source_radius` and `source_angle`, the size of a light, which soften its
traced shadows; a light written without `TB_LIGHT_INIT` has the sharpest.
`tb_rhi_ray_instance` gains `cut_out`. A line of a shader manifest may name the
one backend its shader is for, as `@d3d12`. The courtyard demo turns rays on
and off with R.

Path tracing draws in real time on D3D12: `path_tracing` of
`tb_renderer_quality`, or `graphics.lighting=path_tracing`, which until now drew
as `hybrid`. Reflections and bounced light are followed from surface to surface
([ray tracing](renderer.md#ray-tracing)). It is the courtyard demo's "ultra"
level of ray tracing.

DLSS Ray Reconstruction denoises what rays trace, where DLSS runs
([NVIDIA DLSS](renderer.md#nvidia-dlss)); `ray_reconstruction` of
`tb_renderer_quality`, or `graphics.ray_reconstruction`, turns it off. An
upscaler of a program's own can do the same: a `tb_upscaler` whose new
`denoises` says so is given frames that are `noisy`, with what each surface is.
Run `tools/fetch_streamline.py` again for its two libraries. The courtyard demo
turns it on and off with N.

The courtyard demo compares two sets of levels with C, and measures ray tracing
and DLSS at every level with M: a picture of each and a table of what the GPU
took, in `courtyard-results`
([The courtyard demo](demo.md#the-courtyard-demo)).

Frames show newer input: with low latency on, a frame begins when the GPU is
about to be free for it, on any GPU ([low latency](renderer.md#low-latency)).
`graphics.low_latency` is now `on` by default, and was read by nothing before. A
program with its own renderer calls `tb_renderer_set_latency()`, and
`tb_renderer_wait_for_input()` before it reads its input; the game loop has a new
`begin` callback for it, first of `tb_game_loop_callbacks`: initialize that
structure by its fields' names. `tb_renderer_latency_status_of()` says how long a
frame takes from its input, which the courtyard demo shows. A vendor's library
takes the pacing's place as a `tb_latency_reducer` (`badger/latency.h`).

NVIDIA Reflex paces frames on a GeForce through D3D12, in the engine's place,
where its libraries are: `tb_latency_reflex()`, or `graphics.low_latency`
([NVIDIA Reflex](renderer.md#nvidia-reflex)). Run `tools/fetch_streamline.py`
again for them. `tb_upscaler_frame` has a new `frame`, the frame's number, which
a program that calls DLSS without the engine's renderer must fill in with one
more for each frame.

Renderers can show generated frames between those they render, by a generator
they are given: `badger/frame_generator.h` and `tb_renderer_set_frame_generation()`
([frame generation](renderer.md#frame-generation)). The setting
`graphics.frame_generation` was a boolean that nothing read, and is now `off`,
`2x`, `3x`, `4x`, `5x`, `6x` or `auto`: write `2x` for `true`.

NVIDIA DLSS Frame Generation shows a frame between each two rendered on a GeForce
RTX 40, and more on newer ones, through D3D12: `tb_frame_generator_dlss()`, or
`graphics.frame_generation`
([NVIDIA DLSS Frame Generation](renderer.md#nvidia-dlss-frame-generation)). Run
`tools/fetch_streamline.py` again for its two libraries. A frame generator's
`most` is now given the window's size, and answers 0 for one too small: a
generator of your own takes two more parameters. A `tb_rhi_swap_chain_hook` has a
new `make`, called with what makes a swap chain before one is made; leave it
`NULL` where you have no use for it.

The courtyard demo turns frame generation on and off with G and goes through the
low latency modes with L. Its panel says how many frames a second are rendered
and how many are shown.

Frames can be shown in high dynamic range on D3D12, on a display in its HDR mode:
`display.hdr`, which nothing read before, or `tb_renderer_set_hdr_output()`
([high dynamic range](renderer.md#high-dynamic-range)), with `display.hdr_white`
and `display.hdr_peak` for its levels. It is on the options menu's Graphics tab
where the display shows it, and on O in the courtyard demo. Under it, a
`tb_rhi_swap_chain_desc` has a `color_space`, and `tb_rhi_display_of()` tells of a
window's display.

The options menu has ray tracing, the upscaler, frame generation and low latency
on its Graphics tab, and offers only what can run on the player's machine
([what the machine can do](menus.md#what-the-machine-can-do)). A layout file of
your own that has an `upscaler` list binds it to `upscaler_position`, a second
variable, in place of `upscaler`. `tb_renderer_latency_reducer_available()` and
`tb_renderer_frame_generation_most()` answer the same for a menu of your own.

Materials can be seen through: `blended` of `tb_material_desc`, by the base
color's alpha ([what is seen through](renderer.md#what-is-seen-through)). They
are lit as solid ones are, and drawn over them from the farthest to the nearest.
A model's materials that glTF marks `BLEND` are drawn so, where they were cut
out at one half: a model that relied on that sets `blended` to false and
`alpha_cutoff` to 0.5 in the options' `material` function.

Glass and water: `transmission`, `index_of_refraction`, `thickness` and
`attenuation_color` of `tb_material_desc` bend, blur and tint what is seen
through a material, and glTF's `KHR_materials_transmission`,
`KHR_materials_ior` and `KHR_materials_volume` are read into them. A material
has a second layer of normals, `detail_normal`, and `tb_material_set_offsets()`
moves its textures, for water that flows. The courtyard demo has a pool and
three pieces of glass.

With ray traced shadows, every light that casts shadows has them, where only
the first four had ([many shadowed lights](renderer.md#many-shadowed-lights)):
a light past them that should cast none sets `casts_shadow` to false. The
courtyard demo has eight lamps, where it had three.

In the hybrid mode, glass, water and blended surfaces reflect the scene, where
they reflected the sky alone, and every light's shadow falls on them, where only
the sun's did ([what is seen through](renderer.md#what-is-seen-through)).

The engine's own upscaler, which every backend has, is much sharper, above all in
motion. It fills in what was just uncovered at once, keeps detail thinner than a
pixel, and leaves less of a trail. It takes a program nothing to have it; frames
upscaled look different, so golden images of them are taken again. It keeps a
second texture of the output's size, and costs more of the GPU's time than before.

The Vulkan backend times the GPU, as D3D12's does: it has
`TB_RHI_FEATURE_TIMESTAMPS`, and the render graph gives each pass's time.

`graphics.sharpening` sharpens the scene, by `tb_renderer_quality::sharpening`,
where temporal anti-aliasing or an upscaler softened it. It is half by default for
a program that draws by the engine's settings, and 0 in
`TB_RENDERER_QUALITY_INIT`.

`graphics.dynamic_resolution` holds a frame rate by drawing the scene smaller
while the GPU is too slow for it, by `tb_renderer_quality::target_frame_rate` and
`lowest_render_scale` ([dynamic resolution](renderer.md#resolution-and-anti-aliasing)).
It works on D3D12 and Vulkan, which time the GPU, and
`tb_renderer_capabilities::dynamic_resolution` says whether it can.

`TB_ABI_VERSION` is 4, so rebuild modules and programs that link the shared
library: structures of the renderer, the engine's settings, materials and
animations have new fields. A module built for 3 is refused, with the reason.

`graphics.upscaler` is `auto` by default: a vendor's upscaler where one runs, and
the engine's own elsewhere. The options menu names the one it takes.
`TB_UPSCALER_AUTOMATIC` asks a renderer for the same, and
`tb_renderer_upscaler_automatic()` says which it would be. **Breaking:** the choices
of the setting are numbered from `auto`, so code that sets it by index, and a layout
of the options menu that lists the upscalers, take `Automatic` as the first.

Graphics presets (`badger/graphics_presets.h`) are one choice between frame rate
and picture: performance holds 60 frames a second, balanced 40, and quality 30,
each at the nearest rate the display shows evenly. The options menu offers them as
the profile, and calls settings that are none of them custom. A game replaces them
with its own. `graphics.lowest_render_scale` is the least dynamic resolution goes
down to, and `tb_gui_find_setting_var()` finds the variable bound to a setting. A
layout of the options menu gains the row by a list and a variable named `preset`
([menus](menus.md#graphics-presets)).

The courtyard demo has a fair, on F: 112 lanterns, 48 visitors, hills beyond the
wall and more glass, a load to measure the renderer with. V draws it by the
settings of the options menu, its Profile among them.

A pixel is lit by the lights that may reach it, and no longer by every light of the
frame, so many lights of short range cost little: on a Steam Deck a scene of 121
takes less than half as long, and is the same picture
([lights](renderer.md#lighting)). The performance preset shades up to 64 lights,
where it shaded 16, and the balanced one 256, where it shaded 64. Shaders for Metal and OpenGL may use `log2` and `firstbitlow`.

On macOS, Metal is told of a frame's resources once a pass, where it was told of
them all at every draw, and the CPU prepares a frame while the GPU draws the one
before, as on the other backends. A frame of many draws is several times faster: on
an M1 Max the courtyard's fair takes 8 ms at the lowest quality, where it took 50.

Corners, and the ground under what stands on it, are darker, as less of the sky's
light reaches them: ambient occlusion, on every backend and without ray tracing
([ambient occlusion](renderer.md#ambient-occlusion)).
`graphics.directional_occlusion_quality` sets it, and `low` turns it off, as do 0
`occlusion_slices` in a `tb_renderer_quality`. The courtyard demo turns it on and off
on A.

Smooth surfaces reflect what is on the screen, and not the sky alone, on every backend
and without ray tracing ([reflections of the screen](renderer.md#reflections-of-the-screen)).
`graphics.reflection_quality` sets how finely, and `low` has none, as do 0
`reflection_steps` in a `tb_renderer_quality`. The courtyard demo turns them on and off
on E.

A sky's cube map now lights a scene by what each surface faces: the renderer filters
it once, for the light that arrives and for reflections at each roughness, where both
were read from its averaged mip levels ([lighting](renderer.md#lighting)). A cube map of
`tb_texture_from_rhi()` that its caller draws again is set again with
`tb_renderer_set_sky()`. On OpenGL, cube maps no longer show the edges of their
faces.

`tb_renderer_set_exposure()` shows a scene brighter or darker by a number of stops, and,
where `automatic` is set, finds the exposure from the scene and follows it as a camera
does ([exposure](renderer.md#exposure)). Both are off until asked for. The courtyard
demo has it on, and X turns it on and off.

`tb_renderer_check_device()` takes a frame for the same when it is off by no more than a
GPU's rounding, one step of a channel for each hundred thousand pixels, where it asked
for it to be equal.

Vulkan traces rays, on Windows and Linux, the Steam Deck's GPU included: the hybrid and
path tracing lighting modes run there as they do on D3D12
([ray tracing](renderer.md#ray-tracing)), and `badger/rhi_rays.h` has its acceleration
structures. The shader compiler writes `RayQuery` for Vulkan.

A shader manifest keeps a shader to several backends, as `@d3d12,vulkan`. So
`tb_shader_manifest_entry` has `backends` and `backend_count` in place of `backend`;
instead of comparing that, ask `tb_shader_manifest_entry_is_for()`.

The quality preset draws with the hybrid lighting where rays can be traced, and holds 30
frames a second with it on the Steam Deck ([presets](settings.md#graphics)). The other
two set the raster lighting. So a preset now sets `graphics.lighting`, and
`TB_GRAPHICS_PRESET_VALUES` is two more. A game's own table of presets says so by the new
members `ray_tracing` and `ray_spacing` of `tb_graphics_preset`; left out, a preset draws
without rays, where before it left the lighting as the player had it.

`ray_spacing` of `tb_renderer_quality`, or `graphics.ray_spacing`, at 2 traces bounced
light and the lesser lights' shadows for one pixel of four
([rays that pixels share](renderer.md#shared-rays)).

Rays cost less without a visible change: a skinned mesh's acceleration structure is
fitted to its new vertices and not built each frame, and what is seen through traces a
shadow only for a light that would be seen on it.

The studio begins with the balanced preset on an integrated GPU, a Steam Deck's among
them, until its user chooses. A game does with `tb_app_desc::device_preset`, or by
`tb_graphics_preset_for_device()` and `tb_graphics_preset_begin()`
([presets](settings.md#graphics)). `tb_rhi_device_info` says whether a GPU is
`integrated`.

Vulkan shows high dynamic range, on Windows and Linux, the Steam Deck included, where
the display is in such a mode ([high dynamic range](renderer.md#high-dynamic-range)).

The Metal backend times the GPU, on Apple's own: it has `TB_RHI_FEATURE_TIMESTAMPS`, so
`graphics.dynamic_resolution` and the graphics presets hold their frame rates on a Mac,
and the render graph gives each pass's time.

On Metal, a program may record more than 64 command lists before it submits any. The 65th
waited forever.

Frames are paced evenly on macOS: `tb_platform_wait_until()`, and with it a game's frame
limit, woke up to some 3 ms late there, because the system gathers timers.

The performance and balanced presets look better, in time they left unused: performance has
every quality group at medium and balanced at high, and both draw the scene at the output's
size where the GPU has time for it. A game that wants them as they were gives its options
menu a table of its own.

Apple's MetalFX upscales on a Mac where `graphics.upscaler=metalfx` asks for it
([MetalFX](renderer.md#apple-metalfx)); a renderer of a program's own is given
`tb_upscaler_metalfx()`. `auto` leaves a Mac to the engine's own upscaler, as it does for
any whose new member `by_name_only` is set. `badger/rhi_native.h` gives Metal's own
objects.

The studio begins with the quality preset on a Mac, and so does a game that asks for its
device's (`tb_app_desc::device_preset`).

Metal traces rays: `badger/rhi_rays.h`, a shader's `RayQuery`, and the hybrid and path
tracing modes run on an Apple GPU with macOS 14 ([ray tracing](renderer.md#ray-tracing)).
`tb_rhi_device_info::rays_in_shaders` says of a GPU that it has no hardware for them, as a
Mac's has none before the M3. The graphics presets draw without rays there, so
`tb_graphics_preset_values()`, `_apply()`, `_begin()` and `_current()` take the device's
information after the settings: give `&info` of `tb_rhi_device_info_of()`, or NULL for a
device that does all a preset asks.

`TB_RHI_RAY_INSTANCE_BYTES` is 72, the most an instance takes, and how many it does take is
the backend's own. Instances are read one after another only where one call of
`tb_rhi_ray_instances_write()` wrote them.

`tb_rhi_ray_instance::counter_clockwise` was taken the wrong way round on every backend: a
ray that culls by the winding, or asks for a triangle's front, saw the engine's meshes
inside out. It means what it says now. A program that set it to the contrary to be right
sets it as its triangles are wound.

A shader for Metal or OpenGL may call `Load2`, `Load3` and `Load4` of a byte buffer, `frac`,
`step`, `ceil`, `trunc`, `distance`, `log`, `transpose` and the functions of angles, and may
have arrays and matrices that are not square in its functions; and for Metal `Store2`,
`Store3`, `Store4`, `asfloat`, `asint` and `asuint`.

Direct3D 11 and OpenGL time the GPU: they have `TB_RHI_FEATURE_TIMESTAMPS`, so
`graphics.dynamic_resolution` and the graphics presets hold their frame rates there, and
the render graph gives each pass's time. Apple's OpenGL has no clock to read; Metal does.

OpenGL draws a heavy scene several times faster: it no longer waits for the GPU at the end
of each submission, nor sets again what is set. A command the driver refuses is named in
the log only with validation on; without it, the log names the submission.

Direct3D 11 shows high dynamic range, as Direct3D 12 does, on a display in its HDR mode.

The shader compiler writes C: `TB_SHADER_TARGET_C` gives a vertex or a pixel shader as a
portable C function that runs it for four pixels or vertices at once, for the software
renderer to be built with, and `badger-shaderc --backend software --sources` writes a
manifest's shaders as C files
([compiling for the software renderer](shaders.md#compiling-for-the-software-renderer)).

The engine draws with no GPU: `graphics.renderer` takes `software`, on every platform, and
`auto` comes to it where nothing else can draw. It draws with the engine's own shaders,
lit scenes, text and interfaces alike
([the software renderer](rhi.md#the-software-renderer)). An export carries
`Shaders/software.tbsl` for it. It begins with the performance preset, and every preset
asks a third of its rate of it: 20, 13 or 10 frames a second.

A scene of many meshes costs the processor less, with nothing to change in a game: draws of
one mesh in one material go out as one call, and the camera and each light draw only what
they see ([how it draws](renderer.md#how-it-draws)). 10,000 meshes, most of them alike, take
between a third and a fifth of the time they did.

Meshes can have [levels of detail](renderer.md#levels-of-detail), and a model's do unless
`tb_render_model_options::full_meshes` is set: far away, fewer triangles are drawn, no more
than a pixel off. `graphics.geometry_quality`, which did nothing, says how many pixels.
`badger/mesh_levels.h` makes the levels of any mesh, and `tb_mesh_create_levels()` a mesh of
them. A model takes a little longer to load. The shapes that go round, of
`tb_mesh_generate()`, now end exactly where they begin.

Textures can be [compressed](renderer.md#materials), to a quarter of their memory, and a
model's are unless `tb_render_model_options::plain_textures` is set. Compressing takes time
while a model loads: give `tb_render_model_options::jobs` a job system to do it on every
thread. A normal map's blue is no longer read, since red and green say all of a normal's
direction. A map made to rely on its blue, with normals not of unit length, looks different: make them
of unit length. `badger/block_compression.h` compresses images by itself.

Depth of field: `tb_picture::aperture` and `tb_picture::focus` open a lens so wide, in
millimeters, and focus it so far away, in meters; what is nearer and farther is out of focus,
on every backend ([depth of field](renderer.md#depth-of-field)). `graphics.depth_of_field`,
which did nothing, turns it off, and `graphics.shading_quality` says how finely it is drawn.

Motion blur: `tb_picture::shutter` says for how many seconds a camera's shutter is open, and
what moves is drawn along its way for that long, at any frame rate and on every backend
([motion blur](renderer.md#motion-blur)). `TB_PICTURE_FILM_INIT` has a little of it.
`graphics.motion_blur`, which did nothing, says how finely, or `off`, and is `medium` unless
a player says otherwise. `tb_renderer_set_frame_seconds()` is for a program that draws
frames at a pace of its own.

Marks on surfaces: `badger/decals.h` projects a material on what a scene is made of, for
bullet holes, blood, footprints, puddles and signs, lit as the surface is, on every backend
([decals](renderer.md#decals)). `tb_renderer_draw_decal()` draws one, `tb_decal_on()` lays
it on a surface, and a `tb_decals` keeps marks that fade and make room for new ones. What
should wear none sets `tb_material_desc::no_decals`, which a model with a skin or clips has
from the start. `graphics.decal_quality`, which did nothing, says how small one is still
drawn, by `tb_renderer_quality::decal_pixels`. The `courtyard` demo has them on the key Z.

A shader's `SampleGrad` compiles for OpenGL, Metal and the software renderer too.

Smoke, fire, sparks and dust: `badger/particles.h` draws particles on every backend, lit by
the scene's lights and shadows, soft where they meet a surface and behind its fog
([particles](renderer.md#particles)). A `tb_particles` is an effect that gives birth to them
and moves them, with four ready to use, and `tb_renderer_draw_particles()` draws those a
program moves itself. The `courtyard` demo has a brazier, on the key I.

A demo's files are copied beside `badger` again when one of them changes.

A scene has fog: `tb_renderer_set_fog()` in the new `badger/fog.h` thickens the air with
distance and thins it with height, on every backend, and lights show in it as beams that
stop at what is in their way ([fog](renderer.md#fog)). `TB_FOG_MIST_INIT` is a mist ready to
use, and `tb_fog_mix()` goes from one fog to another. The setting
`graphics.volumetric_quality`, which did nothing, says how finely lights show in it;
`tb_renderer_quality` has `fog_slices` for it, which a quality written out without
`TB_RENDERER_QUALITY_INIT` leaves at none.

Water, glass and smooth blended materials reflect what is on the screen without ray
tracing, as solid surfaces do ([reflections of the screen](renderer.md#reflections-of-the-screen)),
where `tb_renderer_quality::reflection_steps` asks for it.

Point and spot lights cast shadows without ray tracing, on every backend that casts the
sun's ([lighting](renderer.md#lighting)): the largest in the view, as many as
`graphics.shadow_quality` allows, each map drawn again only when something in it moves.
`tb_renderer_quality` gains `light_shadows` and `light_shadow_size`; a quality written out
without `TB_RENDERER_QUALITY_INIT` has none. What is within a light's `source_radius`
casts no shadow from it, so a light inside a lamp's glass needs the glass's radius. A light
that should cast none sets `casts_shadow` to false.

A game grades its picture: `tb_picture` (`badger/picture.h`) has a temperature, a tint,
contrast, saturation, tints of the shadows and the highlights, a vignette, film grain and
chromatic aberration, on every backend and in high dynamic range, and `tb_picture_mix()`
goes from one picture to another ([the picture](renderer.md#the-picture)).
`TB_PICTURE_FILM_INIT` is one ready to use. The settings `graphics.film_grain` and
`graphics.chromatic_aberration`, which did nothing, now do what they say;
`tb_renderer_quality` has a member for each, which a quality written out without
`TB_RENDERER_QUALITY_INIT` leaves off.

What is bright glows: `tb_renderer_set_picture()` in `badger/picture.h` gives a scene bloom,
as much and as wide as it asks for, on every backend, and `graphics.bloom` lets a player
turn it off ([bloom](renderer.md#bloom)). `tb_renderer_quality` has a member `bloom` for it:
a quality written out without `TB_RENDERER_QUALITY_INIT` has none.

A window shows an image that the processor drew, with no graphics API:
`tb_window_present_pixels()` in `badger/window.h`, on Windows, X11, Wayland and
macOS.

Frames are shown in high dynamic range on Metal too, on a Mac whose display goes past
white, as a MacBook Pro's does ([high dynamic range](renderer.md#high-dynamic-range)).

A program can be one file: `badger_target_files()` in CMake packs its data and the engine's
shader libraries and links them into it, and `tb_app_desc::archive` reads them as files
beside the executable ([a program that is one file](consuming.md#a-program-that-is-one-file)).
The SDK carries the tool that packs them, `badger-pack`.

The studio has a map to walk through: `badger studio --demo=foundry`, corridors and halls
over lava, lit by lamps, with fog, shadows, water, glass, embers and marks, on every backend
([the foundry demo](demo.md#the-foundry-demo)).

The foundry is also a program of its own, one executable that needs nothing beside it:
`foundry`, a project in C that `badger package` releases
([a program of one file](releasing.md#a-program-of-one-file)). A game of one scene has the
same `main`: `tb_host_play()` in `badger/host.h`, with the host's pause and options, and the
scene's files inside the program or beside it. `tb_host_options` has `archive` and `title`
for a program that runs the host itself. `tb_process_is_discarded()` says whether what a
program writes is lost, as when it is started from a desktop.

`--navigate` given with `--demo` no longer loses its first action while the scene loads.

Every graphics setting of a game's options does what it says. `display.brightness` is of all
that is shown, on every backend and in high dynamic range ([brightness](renderer.md#brightness));
`graphics.texture_quality` is the most texels a side of the textures made from then on;
`graphics.particle_quality` is the part of an effect's particles that are drawn; and
`graphics.water_quality` is how finely water and glass reflect the screen. They are the members
`brightness`, `texture_side`, `particle_share` and `seen_through_steps` of `tb_renderer_quality`.
A quality written out without `TB_RENDERER_QUALITY_INIT` has no reflections in what is seen
through until it sets `seen_through_steps`, which was `reflection_steps` before.

A demo drawn on a fixed clock (`--card`) blurs motion and adapts its exposure by that clock, so
that a capture is the same on a fast machine and on a slow one. An automatic exposure goes by
`tb_renderer_set_frame_seconds()`, as motion blur does.

`graphics.anti_aliasing` no longer has `fxaa`, which did nothing: it is `off` or `taa`.

The SDK carries the unit test framework this project tests itself with, for a project's own
tests: `badger/test.h`, the library `TenaciousBadger::badger_test`, and
`badger_add_test_executable()`, which finds a project's cases and gives them to CTest
([testing your program](consuming.md#testing-your-program)).

`badger new` makes projects in C, and does so unless it is told otherwise: a game, or with
`--type tool` a command-line tool, that builds, runs and passes its first tests with CMake, a
C compiler and an installed badger ([a project in C](projects.md)). **What changed:** a tool in
Ruby, which `badger new` made before, is `badger new --language ruby`. A project's `project.json`
is of version 4 and names its `language`; an older file is read as a project in Ruby. Every new
project has a `.gitattributes`. A version-control backend names that file in
`tb_vcs_backend.attributes_file`.

`badger_project()`, in the SDK's CMake package, builds such a project from its `project.json`:
it finds its sources, its tests and its data. `badger_target_files()` takes `EMPTY`, for an
archive that may have nothing in it yet, and `badger-pack` writes one when it is given no files.

`badger build`, `badger run` and `badger test` serve a project in C
([building, running and testing it](projects.md#building-running-and-testing-it)). `build` writes
the path of the program it built, `run` builds before it runs, and `test` builds and runs every
`*_test.c`; `--release` asks each for an optimized build. They run CMake on the project's own
`CMakeLists.txt`, with the compiler they find. In C they are `tb_project_build()`,
`tb_project_run()` and `tb_project_test()`, in `badger/project_build.h`.

A project in C fetches the engine and compiles it with itself, so it needs a C compiler and
CMake, and no badger installed ([the badger it is built with](projects.md#the-badger-it-is-built-with)).
`engine` in `project.json` says which: `latest`, the newest release when it is fetched, which
`badger new` writes; a release, as `badger new --engine 0.14.0` writes; a commit; or a directory.
It stays as it was fetched until `badger upgrade`, in C `tb_project_upgrade()`, moves the project
to the newest. `--engine` builds, runs, tests or packages it with another for once, and
`tb_project_build_options.engine` and `tb_project_package_options.engine` do so in C. The desktop
export no longer carries a compiled engine in `Engine/`. A project that `badger new` made before
this has `find_package(TenaciousBadger REQUIRED CONFIG)` in its `CMakeLists.txt`: put
`include(cmake/badger.cmake)` in its place, with that file from a new project.

`latest` is a branch of the repository, which the release job moves to each release it publishes.

`tb_engine_version_read()`, in `badger/engine_version.h`, reads what names an engine. In a
package's manifest, `engine` may say `latest`, a commit or a directory, which ask for no version.

A project made with `--no-scaffold` has a test too, of what is left.

`tb_command_check_args()` takes the command as well as the call, so that an option before
`--args` may have its value after a space: write `tb_command_check_args(call, &command)`.

A project in C carries its icon, name, version, publisher and copyright in its program on
Windows, from its manifest, with every build. On macOS its program runs on the oldest system
that the engine does, or the manifest's `minimum_os` where that is later, and a Release build
is stripped. `tb_icon_write()`, in `badger/icon.h`, writes a picture as an `.ico`, an
`.icns` or Linux's PNG, and the SDK has the tool `badger-icon`, which does so from a build.

`badger package` makes what people download of a project in C, in one archive: the program,
signed on Windows and macOS, its icon and metadata as its system's desktop reads them, its
licenses and a README. It then unpacks the archive, runs the program, and warns of any library
that other machines may lack ([packaging it](projects.md#packaging-it)). In C it is
`tb_project_package()`, in `badger/project_build.h`.

A `badger build` that was stopped no longer holds up the next one: builds take turns by
`tb_file_try_lock()`, a lock on an open file that the system releases with the process.

`badger new --type library` makes a shared library in C or C++, with badger inside it, that
programs link with no badger of their own ([a shared library](projects.md#a-shared-library)).
`badger build`, `test`, `package` and `upgrade` serve it as they do the others, and
`badger_project()` builds it. `badger run` and `badger test` take `--debug` too, which is what they
do unless told otherwise. The static library's functions are hidden from the users of a
shared library that carries it, and its objects can be linked into one on every platform.

`badger package --debug` packages the debug build with its symbols, in an archive whose name
ends in `-debug`: a `.pdb` on Windows, a `.dSYM` on macOS, and in the program on Linux. A release
build with debug symbols is not packaged. In C it is `tb_project_package_options.debug`. The
JSON file beside an archive says its `configuration`. `badger build --debug` names what it makes
of a tool in Ruby the same way.

An application's description has a `version`: `tb_app_run()` answers a command line of
`--version` alone with it, and opens nothing. A project that `badger new` made before this
adds `description.version = PROJECT_VERSION;` to its `main.c` to be packaged.

`badger_project(SCREENS)`, and `SCREENS` of `badger_target_files()`, put the engine's screens in
a program, for a game that `tb_host_play()` runs; the SDK carries them. An app made by `badger
new` asks a Windows laptop with two GPUs for the faster one.

`badger new --github` puts the project it makes on GitHub, privately, or with `--github public`
for everyone, and `--ci github` writes a workflow that builds, tests and packages it on Windows,
macOS and Linux ([on GitHub](projects.md#on-github)). Neither is done unasked. In C they are
`TB_PROJECT_FIELD_GITHUB`, `TB_PROJECT_FIELD_CI` and `tb_project_plan_publish()`, over
`badger/forge.h`, a table that another service may fill. A version-control backend that commits
has `tb_vcs_backend.commit_all`.

An option of a command line may be given without its value, where `tb_cli_option.alone` says
what it is then.

The public headers are C++ as well as C17 ([from C++](consuming.md#from-c)): a program in C++
includes them as they are, and so does a test. `badger/language.h` spells what the two languages
write differently.

The whole project compiles as C++20 with MSVC, GCC and Clang, and passes its tests: the libraries,
the tools, the studio, the demos and the tests. `-DTB_BUILD_AS_CPP=ON`, or the `cpp` preset,
builds it so ([the project as C++](development.md#the-project-as-c)), and CI does on each desktop
platform. The project stays C17 and is built as C. `badger/language.h` has five more spellings for
code that is both: `TB_TEMPORARY_ZERO`, `TB_TEMPORARY_ARRAY`, `TB_ENTRY`, `TB_EXTERN` and what
`TB_EXTERN_C` says of an object. `TB_LOG_FIELDS()` works in C++ with MSVC, which refused it.

A demo's scene and a native plugin's description are defined as `TB_EXTERN_C const tb_host_scene`
and `TB_EXTERN_C const tb_host_plugin`. One written as before still builds as C.

The graphics options of the GUI demo read one entry past their list of anti-aliasing modes.

`badger new --language cpp` makes a game or a tool in C++20, which `badger build`, `run`, `test`
and `package` serve as they do one in C ([in C++](projects.md#in-c)). C and C++ files mix in one
project. `badger_project()` finds `.cpp` files too, and refuses one in a project that has not
enabled C++, which CMake would have left out without a word.

`badger/gui.h` could not be included beside `badger/table.h` or `badger/progress.h`, which
defined the same names. The GUI's have changed. What breaks, and what to write instead:

| Was | Is |
| --- | --- |
| `tb_table()`, `tb_table_desc` and every other `tb_table_*` of the GUI's table but its models | `tb_table_view()`, `tb_table_view_desc`, `tb_table_view_*`. `tb_table_model` and its functions are as they were, and so is the container of `badger/table.h` |
| `tb_progress_mode` of a progress bar | `tb_progress_bar_mode` |
| `tb_script_feature.requires`, `.require_count` | `.needs`, `.need_count` |

`badger new` writes the project's `LICENSE` for the licenses it has the text of: MIT, ISC, 0BSD,
the two BSD ones, Zlib, Apache-2.0 and `proprietary`. For another it warns that the file is yours to
add. `badger package` ships it.

`badger-shaderc --warnings-as-errors` fails on a shader that compiles with a warning, and the
engine's own build asks for it. A shader with a warning is no longer kept in the shader cache, which
holds code alone and hid the warning from every compile after the first.

`accessibility.color_blind_mode` and `accessibility.color_blind_strength` correct the colors of all
that is shown for a player who does not tell red from green, or blue from green
(`tb_renderer_quality::color_vision`), on every graphics backend. Both options menus show them.

`accessibility.reduce_flashing` holds back what flashes, for a player whom that harms
(`tb_renderer_quality::reduce_flashing`): any part of the picture may flash once, and once more a
second, by the measure of WCAG 2.2, where the guideline allows three. Both options menus show it.

A game or an application that is started from a desktop and cannot start says why in the system's
own message box: `tb_app_run()` and `tb_host_play()` show it once their window is closed, where
nothing reads standard output or error, and `no_message_box` turns it off. The box is
`badger/message_box.h`: `tb_message_box_show()`, and `tb_message_box_tell_failure()` over it.

`tb_app_desc::renderer` is refused, with `TB_APP_INVALID`, when it names no backend, as `--renderer`
is. It was ignored, and the application opened with whatever the settings said.

`tb_fs_replace_file()` and `tb_fs_replace_file_cached()` try again for a tenth of a second when
Windows refuses to put the new file in place, as it does while another program reads the old one. A
settings file or a saved game could fail to be written because something was reading it.

A project may be named anything. `badger new --name 2048` makes `App-2048`, and one written in
another script is told by a hash of its name, where both were refused before. `tb_name_binary_for()`
is the rule, and takes the place of `tb_name_suggest()`, which is gone.

The engine installs nothing of its own where it is built inside another project (`TB_INSTALL_SDK`,
off there), so a package that `badger package` makes holds the project alone. A project that
installs the engine's headers and libraries too sets it to `ON` before it adds the engine.

A project in C or C++ says how its files ship, in `project.json`: `"directories"` under
`"build"` names those besides `data`, `"data": "archive"` puts them in one `.bpk` file beside the
program in place of inside it, and `"obfuscate": true` hides them by a password from
`BADGER_PACKAGE_PASSWORD`, or by a key that is made once. `badger build` and `badger package`
take `--data`, `--obfuscate`, `--password-file` and the rest for one build. A debug build has
none of them: it reads the directories themselves, so that a file that changes needs no build
([its files](https://github.com/bluesentinelsec/tenacious-badger/blob/main/docs/projects.md#its-files)).
`badger pack` packs any directories into one such file. A program without the application runner
mounts its files with `tb_vfs_mount_carried()`, and `badger/pack.h` packs from C.

Of the C API, `tb_build_options` has its data and key fields in one structure, `files`, which
`tb_project_build_options` and `tb_project_package_options` have too: write `options.files.password`
for `options.password`. A key that is given asks for obfuscation by itself.

`badger release` releases a project: it tags the version in `project.json` and pushes the tag. The
workflows that `badger new --ci github` writes now test and package both the release build and the
debug build on Windows, macOS and Linux, and publish the packages with their checksums when such a
tag comes
([releasing it](https://github.com/bluesentinelsec/tenacious-badger/blob/main/docs/projects.md#releasing-it)).
A new project's README says how to build, change, test, package and release it. From C it is
`badger/project_release.h`, and `tb_vcs_backend` and `tb_forge` have the operations under it.

**Breaking:** `badger new --type app`, the default, makes a desktop application: a window with
menus, a button, keys of its own and light and dark. The game that it made before is
`badger new --type game`
([the kinds](https://github.com/bluesentinelsec/tenacious-badger/blob/main/docs/projects.md#the-kinds)).
The manifest of either says `app`, and a project that is made already does not change.

`badger test` chooses among the tests of a project in C or C++: `--list`, `--exact`, `--skip`,
`--failed`, `--fail-fast`, `--repeat`, `--jobs`, and `--junit` for a report that CI systems read
([choosing tests](https://github.com/bluesentinelsec/tenacious-badger/blob/main/docs/projects.md#choosing-tests)).
**Breaking:** `tb_project_test()` takes a `tb_project_test_options` for the text it took: write
`&(tb_project_test_options){.run = text}` for `text`.

## Since 0.14.0

- **Programs start on older Linux distributions.** `badger`, its library and what
  `badger package` makes needed the glibc of the machine they were built on, 2.43 on GitHub's.
  They need 2.34, which Ubuntu 22.04, Debian 12 and Red Hat 9 have, and a package's `README.txt`
  says which its program does (#982). Nothing breaks.
