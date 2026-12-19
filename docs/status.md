# Status

What exists today, measured against [AGENTS.md](../AGENTS.md). AGENTS.md says
what the project is for and how it is built; this page says how far it has
come. A pull request that builds, removes or retires something listed here
updates this page in the same change.

Each area is **done** (meets AGENTS.md), **partial** (usable, with named
gaps) or **not started**. Gaps link their issues.

## Platform layer

| Interface | Status | Notes |
| --- | --- | --- |
| Windowing and events | Done | Win32; Cocoa; Wayland and X11. See [windows](windows.md), [display](display.md). |
| Keyboard and mouse | Done | See [input](input.md). |
| Gamepads | Done | XInput and raw HID (DualSense, Switch 2 Pro) on Windows, evdev on Linux, Game Controller on macOS; virtual buttons for sticks and triggers; rumble. Mappings in the format of SDL's database, which the engine carries, with a game's and a player's own added to them: Linux reads every evdev joystick through them; Windows (#596) and macOS (#597) carry their lines and read no pad through them yet. A pad that comes or goes is an event that says which pad; the game loop gives each to a player, gives one that comes back to the player who lost it, pauses when the pad in use goes, and tells the game. See [gamepad](gamepad.md), [game loop](game-loop.md#players-and-pads). |
| Audio device | Done | WASAPI; PipeWire, then ALSA; Core Audio. See [audio](audio.md). |
| Terminals | Partial | The Console API on Windows; termios on Linux and macOS. Raw mode put back on every exit, decoded keys, pastes, mouse, resizes and focus, VT output, and virtual terminals; a line editor, as readline is, with history, search and completion; a screen, as curses is, with windows, styles, colors and diffed redraw. See [terminal](terminal.md). The Ruby surface is #513. |
| Time, threads, memory, files, dynamic libraries, system information and crashes | Done | See [platforms](platforms.md). |
| Running other programs, and the working directory | Done | `tb_process_run()`: a program found on PATH, its arguments passed exactly, its streams inherited, captured or discarded, with a time limit. See [platforms](platforms.md#running-another-program). |
| Stopping, cancelling, the environment and the standard streams | Done | A program is told when it is asked to stop, and by what (`shutdown.h`: Ctrl+C, a termination, a hang-up, a closed console, a session's end); cancels long work with tokens (`cancel.h`); reads and sets its environment as UTF-8 (`environment.h`); opens its standard streams as streams; and shows progress on a terminal (`progress.h`). A read that blocks is not interrupted (#689); the Windows control handler is not tested through a real console (#690). See [platforms](platforms.md), [streams](streams.md), [command-line](command-line.md). |
| Async I/O and directory watching | Not started | Directory watching is what hot reload needs. |

## The library benchmarks

What the library is held to as a library, benchmark by benchmark, is the
scorecard: [library benchmarks](library-benchmarks.md). The work is #666.

## Rendering

| Area | Status | Notes |
| --- | --- | --- |
| RHI backends | Partial | D3D12, D3D11, Vulkan and OpenGL on Windows; Vulkan and OpenGL on Linux; Metal and OpenGL on macOS. The software backend is not started. See [rhi](rhi.md). |
| Switching backends while running | Done | Handles stay valid across a switch. `tb_renderer_check_device()` proves a switch, a recreate, a stage or a recovery keeps the frame. |
| Recovering a lost device | Partial | Metal and Vulkan restore their resources from retained CPU data. |
| Recreating a healthy device | Partial | Metal, null, and Vulkan. Vulkan preserves buffers, single-sample textures and swap chains. Multisampled contents remain open in #438. |
| Shaders written once in HLSL | Done | Our compiler writes HLSL, SPIR-V, GLSL and MSL. See [shaders](shaders.md). |
| Render graph | Partial | See its "Not yet" section in [render-graph](render-graph.md). |
| Lighting modes | Partial | Raster only; hybrid and path tracing are not started. |
| Vendor upscalers and latency plugins | Not started | Each SDK needs the author's approval. |

## Runtime

| Area | Status | Notes |
| --- | --- | --- |
| Core, collections, strings, math, codecs, VFS, packages | Done | See the module pages in `docs/`. |
| Logging | Partial | Python's `logging` model ([decision 0020](decisions/0020-python-style-logging.md)): named loggers in a hierarchy with propagation, numeric levels with custom ones, handlers to standard error, standard output, files and functions, each with a level and a format; the root at DEBUG on standard error; thread-safe; in Ruby, `Badger::Log`. See [logging](logging.md). Levels are colored at a terminal through the console color policy; Ruby makes no file handlers (#564); the studio does not yet give its subsystems named loggers (#562). |
| Media: bitmaps, PNG, BMP, TGA, sprites, WAV | Done | See [media](media.md). |
| Mixer | Partial | See [audio](audio.md). 3D spatialization and streaming are not started. |
| Input actions, contexts and rebinding | Done | Unreal's Enhanced Input. See [input](input.md). |
| GUI and the shared menus | Partial | Retained GUI on `ui`, in a primitive and a productivity layer; looks with a light and a dark appearance (the engine's own, Solarized, and the classic tool themes), switched while a program runs; the kinds of an application's windows, a surface for a 3D scene, and drag and drop; layout kept between updates, with budgets for an update's time that `tb_bench gui` measures; animation of widgets and of styles, by the seconds an update is given; undo in text, menu accelerators and Alt, and tooltips on the focus; an inspector built from a table of fields, with expanders, vector fields and a color picker; a table and an icon grid over data sources of the application's, and trees whose items are renamed and dragged; a dock of panels arranged by dragging, floating panels, and workspaces saved and restored; a text box an editor is made of (rows kept, a highlighter, a gutter's and a scroll bar's measures, Find), a file browser read a part an update, and file dialogs to open, save and choose a folder; a role, a name and a state for every widget; timers called from the update, overlays painted and laid out over a surface, and a menu's plain accelerators in a tool's panels; a game's interface proven by the `rpg_ui` demo, with radial indicators, toasts, tooltips that are cards, and items carried by a gamepad; a data browser of 100,000 records, a node graph editor of 1,000 nodes, a file browser of 10,000 entries and a settings window as demos built from it; the pause and options menus the host shows. The options menu's Controls tab has no rebinding: #551. See [gui](gui.md). |
| Application profiles and the runner | Partial | A profile for each kind of program, in a registry (`badger/app.h`): `desktop`, `game`, `console` and `console_gui` run on Windows, macOS and Linux; `web` and `mobile` are stubs, whose defaults and policy are real and whose running is a "not implemented" failure, or a simulation in a desktop window (#612, #613). `tb_app_run()` opens what a profile's front needs (a window, a renderer, a GUI in the look and appearance of the settings, and a loop; a terminal's screen; or nothing), runs it, and hands the application everything it opened. A design turns with the frame where the application permits the orientation. No widgets for console GUIs yet (#610); no profile in a project's manifest (#611); no sound, command line or shared menus in the runner (#614); no Ruby surface (#615). See [applications](applications.md). |
| Native modules | Partial | C code that extends the runtime through its registries, by one descriptor and one contract (`badger/module.h`): linked in statically, or loaded while the program runs from the application's directory or an absolute path, sharing the host's runtime; another ABI or another copy of the runtime is refused. `badger_add_module()` builds one either way, and `badger_fetch_module()` fetches one's source at configure time (`cmake/BadgerModule.cmake`, installed with the SDK). Not yet checked against an installed SDK (#616); a GUI's kinds and looks cannot be unregistered for a reload (#617); Ruby libraries by `badger get` are #499. See [modules](modules.md). |
| Data model | Done | Type registry, full-file JSON, migration, schemas. See [data-model](data-model.md). |
| Projects | Partial | A project loads, mounts its content and names its first scene; its manifest is version 2 (decision 0010), with its type, binary, version, license, identifier, module path, features and dependencies, and version 1 files migrate. Nothing boots from `project.json` yet. |
| Scenes | Partial | Actor trees, prefabs, a scene stack and a flow, with behaviors run in Godot's order. The flow is not yet wired to the stack, and input does not reach scenes: #473. |
| Scripting | Partial | mruby owned in `src/mruby`; scripts loaded through the VFS with `require`, confined to the project's script roots, with limits; actor classes with properties and signals, defined in C; `script` components run in scenes with the actor hooks of [decision 0004](decisions/0004-script-lifecycle.md). The project's Ruby is checked against the plain style, and the [cheat sheet](ruby-cheatsheet.md) against the API. See [scripting](scripting.md). Scene and game hooks are not implemented yet: #473. A debugger core in development builds, as a C API: breakpoints by line and method with conditions, stepping, frames, variables, expressions, watches and stopping on raise; its `badger debug` front end is to come: #485. Features (decision 0009) compiled in by CMake and granted by a project's `features`, the rest raising `Badger::FeatureMissing`; the first, `console`: ARGV, the standard streams and exit. A tool project runs with `tb_tool_run()`: its `main(args)` called, its exit code returned ([tools](tools.md)); and from its package, as `badger build` ships it, with `tb_tool_run_package()`: its Ruby as bytecode (`tb_script_compile()`, read by a state configured to), its `data/` read with `Badger::Data` the same way in both ([decision 0022](decisions/0022-badger-build.md)). Nothing yet stops a script that never returns: #490. Open defects: #457. |
| Documentation of a project's Ruby | Partial | An index of what a project declares, each with its doc comment (decision 0012), read by the engine's own parser; looked up in go doc's forms, and rendered for a terminal or as JSON: a runtime C API, `badger/doc.h`. See [doc](doc.md). `badger doc` shows it ([badger-doc](badger-doc.md)); the engine's own `Badger::*` API has no documentation the runtime reads (#531); forms it passes over: #532. |
| Ruby formatter | Partial | One fixed layout and one spelling of each thing for Ruby (decision 0013): it rewrites `unless`, modifiers, ternaries, word operators, quotes, missing parentheses and the rest of the style's forms, keeping every program and comment, and reports what it cannot rewrite; a runtime C API read by the engine's own parser, over one source or a project's tree, with unified diffs and atomic write-back. mruby's suites pass as it writes them. See [ruby-format](ruby-format.md). `badger format` and `badger fmt` format a project ([badger-format](badger-format.md)). The project's own Ruby, and the Ruby of its docs and headers, is held to the style by the formatter in every build's tests (`ruby_style`), in place of the Python check. `%i` lists (#536) are not built yet. |
| ECS | Not started | See AGENTS.md, Open Questions. |
| Physics | Not started | |
| Console and cvars | Partial | Settings, config files and the command line exist; the drop-down console and its commands do not. See [settings](settings.md). |
| Hot reload | Partial | A GUI's layout files and theme files are loaded again when they change, by polling. A native module is unloaded and loaded by hand. Shaders, assets and scripts are not reloaded, and no platform watches a directory. |

## Studio and demos

| Area | Status | Notes |
| --- | --- | --- |
| Host application | Partial | `badger` ([decision 0008](decisions/0008-badger-is-the-studio.md)), on the runtime's `host` module (`badger/host.h`, `badger/host_kit.h`): a home screen and a category list, fades, the pause and options menus, and card art captured at build time. Its internals are not public yet (#479), consumers cannot get its screens (#480), and some names stay the demo host's (#481). See [demo](demo.md). |
| The `badger` command line | Partial | `badger <command> <arguments>...` on a registry of commands (`badger/command.h`): `studio` (the default), `demos`, `selftest`, `new` and `init`, `run`, `help` and `version`, with the program's own `-C`, `--quiet`, `--verbose`, `--color` and `--log-file`. `badger new` makes a tool project in decision 0011's layout (a root `main.rb`, `lib/`, `internal/`, tests beside the code; `--no-scaffold` leaves out the examples) as `docs/badger-new.md` specifies, on `badger/project_new.h`, `badger/naming.h`, `badger/semver.h`, `badger/license.h` and `badger/vcs.h`. It runs `git init` in the project when git is found and the directory is outside any repository, warns when git is missing or `git init` fails and still makes the project, and writes a short, commented `.gitignore`. `badger run` runs a tool project (`badger/tool.h`) with its program's arguments, given after `--args`, and its exit code; a project of another type is refused. `badger test` runs its tests, every `*_test.rb`, with `Badger::Test`, the test library defined in C, `--run` and `--json`. `badger doc` shows a project's documentation as `go doc` does (`docs/badger-doc.md`). Every command shows its help on `--help` or `-h` in any case, wherever it is given (decision 0017). Console messages are colored by default, by one policy (`badger/color.h`, decision 0019) that `--color` and `NO_COLOR` turn off: diagnostics, usage errors and help, `badger test`'s report, `badger format --diff` and `badger new`. `badger build`, also `package` and `dist`, ships a tool as one native program for the host ([badger-build](badger-build.md), [decision 0022](decisions/0022-badger-build.md)): its Ruby as bytecode and its `data/` compiled in or in a `.bpk` beside it, optionally obfuscated with a key compiled in hidden, linked against the runtime with only its features, built once into a per-user cache; with the folder, its archive, a checksum and a dist manifest; Windows version resources, icon and signature, macOS ad hoc signing, and a Linux ELF static but for the C library. Undeclared feature use before building is #572, and building from an exported badger, which carries no runtime source yet, is #573. `get` is not there yet (#499). See [the badger command line](badger.md). |
| Demos | Partial | Twenty-six demos, all in C except Scripted Fireflies. Card gaps: #471. No demo plays a first-person game since Burrow was retired ([decision 0016](decisions/0016-retire-burrow.md)): #552. |
| Studio plugins | Not started | |

## Releases

| Area | Status | Notes |
| --- | --- | --- |
| SDKs, FetchContent, ctypes and static consumers | Done | See [releasing](releasing.md), [consuming](consuming.md). |
| Examples | Partial | Programs under `examples/` that consume the library as an outside project does, each built in the tree and alone against an installed SDK, with the static library and with the shared one, on every platform in CI. `hello`, `minimal_console`, and `file_transform`, the console reference application; the other reference applications of [the library benchmarks](library-benchmarks.md) are #666. See [examples](examples.md). |
| Developer install | Done | `make install` and `build install` install a Release `badger` onto the user PATH (`~/.local`, or `%LOCALAPPDATA%\badger` on Windows), with the shared library, the static library, the headers, and `badger-runtime-source.txt`. `TB_INSTALL_DEBUG=ON` installs Debug. See [development](development.md#install). |
| Desktop exports (Windows ZIP, macOS `.app`, Linux archive) | Done | Of `badger`, the studio and toolchain: `Badger.app` assembled around the build's executable on macOS, a desktop entry and AppStream metadata on Linux, version resources on Windows. Checked in CI by `badger selftest` and by play tests that switch the device while a demo is paused. See [releasing](releasing.md). |
| Windows code signing | Done | The contract test is slow under sanitizers: #465. |
| Browser, Android and iOS exports | Not started | |
