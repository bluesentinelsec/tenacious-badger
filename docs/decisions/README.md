# Decisions

Each file here records one decision the author made: when, what, why, and
what it rules out. Agents read these before starting work, and do not decide
again what a record has settled. Changing a decision takes the author, and a
new record that names the one it replaces.

A record is named `NNNN-short-title.md`. It has these sections:

- **Date:** when the author decided.
- **Decision:** what was decided, in a few sentences.
- **Why:** the reason the author gave.
- **Rules out:** what the decision excludes, so that nobody proposes it again
  by accident.
- **Replaces:** the earlier record it changes, if there is one.

| Record | Decision |
| --- | --- |
| [0001](0001-own-mruby.md) | mruby is vendored and owned as engine code |
| [0002](0002-json-full-files.md) | Engine data is JSON, written in full |
| [0003](0003-nested-actors.md) | Actors nest inside actors |
| [0004](0004-script-lifecycle.md) | The script lifecycle's hooks, and how a hook decides |
| [0005](0005-managed-rendering.md) | Scripts render through components |
| [0006](0006-game-context.md) | Engine state and game state reach scripts explicitly |
| [0007](0007-plain-ruby.md) | The Ruby API is defined in C, and Ruby is written plainly |
| [0008](0008-badger-is-the-studio.md) | `badger` is the studio, and the runtime holds all shared logic |
| [0009](0009-features-and-shipped-shape.md) | The host has every feature; what a project ships, it declares |
| [0010](0010-go-shaped-toolchain.md) | `badger` is a project manager shaped like the Go toolchain (its layout superseded by 0011) |
| [0011](0011-tool-project-layout.md) | A tool project has one entry point, `lib/`, `internal/`, and tests beside the code |
| [0012](0012-doc-comments.md) | Ruby is documented with plain doc comments, as Go is |
| [0013](0013-one-form-formatter.md) | The Ruby formatter writes one form: it rewrites what it can and reports what it cannot |
| [0014](0014-named-flags.md) | Every argument is a named flag, and any flag may have a one-letter abbreviation (0010's short-form rule superseded) |
| [0015](0015-windows-coverage-on-demand.md) | Windows coverage runs when asked, not on every change |
| [0016](0016-retire-burrow.md) | Burrow is retired: `badger` and the runtime are the project's outputs |
| [0017](0017-help-everywhere.md) | Every command shows its help on `--help` or `-h`, in any case, wherever it is given |
| [0019](0019-console-color.md) | Console messages are colored by default, with an opt-out |
| [0020](0020-python-style-logging.md) | Logging follows Python's `logging`: named loggers, numeric levels, handlers and formats |
| [0021](0021-macos-extended-on-demand.md) | Most macOS jobs run when asked; macOS Release stays on every change |
| [0022](0022-badger-build.md) | `badger build` ships a tool as one native program, its data in `data/` and a `.bpk`, obfuscation off by default |
| [0023](0023-rad-suite.md) | The suite makes games, tools, applications and daemons; the command line and the host GUI are the two front ends (refines the opening scope of 0008) |
| [0024](0024-install-release-on-path.md) | `make install` installs a Release build onto the user PATH; Debug is `TB_INSTALL_DEBUG` |
| [0025](0025-ruby-binds-a-c-api.md) | A Ruby binding is a thin module over one C API; `Badger::Cli` is the first |
| [0026](0026-cli-name-is-not-a-binary.md) | A program's command-line name is the string it is given; a binary stays normalized by the naming module |
| [0027](0027-scaffold-console-and-private-cli.md) | A new tool keeps its command line in `internal/` and calls `Badger::Log` from `main` |
| [0028](0028-console-log-streams.md) | Console logs send error and above to standard error, and the levels below to standard output |
| [0029](0029-sdl-gamecontrollerdb.md) | Gamepads are read through SDL's database of mappings, carried as data and read by the engine's own code |
| [0030](0030-primitives-and-opinions.md) | A subsystem offers low-level primitives, and opinionated high-level APIs over them that follow best practice; gamepads first |
| [0031](0031-application-profiles.md) | One runtime for every kind of program, each kind an application profile; every API in a primitive and a productivity layer; web and mobile as stubs |
| [0032](0032-the-gui.md) | The GUI is our own, shaped like Tkinter with a grid, declared as data, light and dark out of the box, and looks after Apple's |
| [0033](0033-shared-code.md) | Shared code: Ruby libraries by `badger get`, and native modules, static and dynamic, by one contract |
| [0034](0034-dark-by-default.md) | An interface is dark when no preference is given |
| [0035](0035-library-benchmarks.md) | The library is judged by benchmarks of its own, and breaking changes are free until 1.0.0 |
| [0036](0036-packages.md) | Packages after Go and Cargo: several to a repository, versions from tags, minimal version selection, one lock for Ruby and C, native modules built from source through FetchContent |
| [0037](0037-open-api-questions-follow-engines.md) | The API's open questions follow what shipped engines do: primitives report and the layer above retries, one result per refusal, full-precision Floats, CRuby's grammar |
| [0038](0038-string-library-benchmarks.md) | Strings are held to the benchmarks of a competent string library: views and a builder, strict UTF-8 with SIMD kernels, measured against the C library |
| [0039](0039-regex-library.md) | Regular expressions match in linear time over a safe subset: a Pike VM, leftmost-first, bounded lookahead and no lookbehind, ASCII classes unless asked, Unicode's simple case folding from tables of its own |
| [0040](0040-repl-primitives.md) | A REPL is made of editing primitives that know no terminal: an edit buffer, a line history, keymaps and completion, joined by the standard actions of a line editor; the line editor is their terminal front end |
| [0041](0041-ruby-repl.md) | The Ruby REPL is a runtime API: script sessions evaluate entries with their locals kept and read them without running them, and `badger/ruby_repl.h` joins a session to the editing primitives, driven by a terminal, a pipe or keys alone; `badger repl` is its front end |
| [0042](0042-native-plugins.md) | The studio takes native plugins: static libraries linked into the host, found by the build under `plugins/`, each a descriptor with its ABI and a host scene, standing alone and exchanging only neutral files; native code is replaced by building again, and Ruby is what reloads |
| [0043](0043-the-studios-look.md) | The studio and every plugin are drawn by the player's look: the GUI's own looks (Badger after Apple's, Solarized, Classic) in light and dark, in the embedded fonts, chosen in the options; a plugin's GUI is made by the host so that it looks like the studio |
| [0044](0044-assets-from-disk.md) | Badger reads source assets from disk while a program is developed, and ships them embedded in the executable or in a pack beside it; loaders read through the VFS and make plain CPU data |
| [0045](0045-ray-tracing-and-dlss.md) | Ray tracing and DLSS on Windows first, stubs elsewhere; toggled in four levels while a program runs; Streamline loaded at run time, never committed; C++ only behind an opt-out vendor bridge if C cannot reach it |
| [0046](0046-low-latency-and-frame-generation.md) | Low latency and frame generation behind interfaces no vendor owns: Reflex and DLSS Frame Generation through Streamline, the engine's own short queue elsewhere; a frame begins before its input is read; frames drawn, frames shown and latency are said apart |
| [0047](0047-high-dynamic-range-output.md) | High dynamic range is shown as HDR10, off until the player turns it on and only on a display in its HDR mode, which the engine never changes; the same picture as standard range up to half of white |
| [0048](0048-an-upscaler-of-our-own.md) | The engine's own upscaler, in portable shaders, serves every platform; NVIDIA's stay an optional extra; FSR, XeSS and Anti-Lag 2 wait for hardware to test them on; three profiles for the Steam Deck and macOS |
| [0049](0049-the-steam-deck-first.md) | The Steam Deck is the lowest hardware supported and what the graphics are made fast on first; rays belong to its quality preset, at 30 frames a second; macOS follows, with MetalFX as an option and rays off by default |
| [0050](0050-rays-on-the-steam-deck.md) | The quality preset traces shadows, reflections and bounced light on the Steam Deck at 30 frames a second, and gives up a ray for every pixel of the soft light and the full size of the picture for it |
| [0051](0051-a-preset-to-begin-with.md) | An integrated GPU begins with the balanced preset, beneath every choice of the player's; the studio does so by itself, and an application asks for it |
| [0052](0052-a-mac-begins-with-quality.md) | A Mac begins with the quality preset, through Metal; without rays where its GPU has no hardware for them |
| [0053](0053-a-software-renderer-in-c.md) | A software renderer on every platform, whose shaders are the engine's, written as portable C and built in; four lanes at once, on every core; portability before speed |
| [0054](0054-demo-assets-in-the-repository.md) | The assets a demo uses are committed, with their licenses and sources, at the size the demo needs; nothing is fetched to run one |
| [0055](0055-one-executable.md) | A program ships as one statically linked executable that carries its files; platform libraries are loaded while it runs, and a game's NVIDIA libraries lie beside it on Windows |
| [0056](0056-projects-in-c.md) | `badger` creates, builds, runs, tests and packages projects, in C by default, over CMake; `build` and `package` are two commands; sources are found under `src/` |
| [0057](0057-projects-in-cpp.md) | A project in C++ is a project in C with `.cpp` files, compiled as C++20 over the same C API; the two languages mix, and its runtime is linked in |
| [0058](0058-the-project-compiles-as-cpp.md) | MSVC, g++ and clang++ each compile the whole project as C++ and pass its tests; it stays C17, and is built and shipped as C |
| [0059](0059-projects-fetch-the-engine.md) | A project in C fetches the engine and compiles it with itself: `latest` unless `project.json` names another; `--engine` overrides it for a build, and `badger upgrade` moves it |
| [0060](0060-debug-and-release-packages.md) | `badger package` makes a stripped release package, checked to have no symbols; `--debug` makes a debug one, with them, named `-debug` |
| [0061](0061-shared-library-projects.md) | `badger new --type library` makes a shared library in C or C++ with badger hidden inside it, a C interface and a CMake package; the commands treat it as they do an app and a tool |
| [0062](0062-any-name-makes-a-project.md) | Any name makes a project: one rule makes a safe program name of it, which files, repositories and packages have |
| [0063](0063-where-a-programs-files-are.md) | A program's files are read live while it is developed, and ship in one package inside it or beside it, obfuscated by a password where it asks |
| [0064](0064-a-tag-releases-a-project.md) | A project is released by its version's tag, which `badger release` pushes; CI builds, tests and publishes it by calling `badger` |
| [0065](0065-applications-and-games.md) | `badger new --type app` makes a desktop application and `--type game` a game; the manifest of both is of the type `app`, and one loop runs them |
| [0066](0066-code-in-c-is-not-hot-reloaded.md) | A program's code in C is built and started again when it changes; replacing code while a program runs is Ruby's |
| [0067](0067-musicxml.md) | MusicXML 4.0 is read in two layers, with exact time, strictly, by tables made from the W3C's schema; it neither draws nor plays |
| [0068](0068-the-sound-engine.md) | The runtime makes sound: instruments as registered generators and data, effects as a graph, musical events as the common language, one engine live and offline |
