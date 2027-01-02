# Tenacious Badger: Project Vision

This file holds the project's lasting principles and rules. What is built
so far is in [`docs/status.md`](docs/status.md), and each decision the
author has made is recorded in [`docs/decisions/`](docs/decisions/). When
these sources disagree, this file wins, then `docs/`, then the code.

## Names

| What | Name |
| --- | --- |
| Project | **Tenacious Badger** |
| Runtime shared library | `badger` (`badger.dll`, `libbadger.so`, `libbadger.dylib`), which holds all shared logic |
| Runtime static library | `badger_static`, with the same public C headers |
| Host application | `badger` (`badger.exe`): a command line and a GUI. The command line is the toolchain. The GUI is the studio, a shell that runs demos today and tool plugins later |
| Public symbol prefix | `tb_` for functions and types, `TB_` for macros and constants |
| Ruby namespace | `Badger` |

## Purpose

Tenacious Badger is a rapid application development suite, written in **C17**.
It makes video games, the tools those games are built with, multi-media
applications, and command-line programs and daemons. A program it ships is
self-contained: the runtime is linked in, statically where the platform
allows, and the program carries its own data. Decision
[0023](docs/decisions/0023-rad-suite.md) records this scope.

It has three layers, each built on the one below:

1. **A platform layer of our own: our SDL.** Windows, macOS and Linux
   (including the Steam Deck) behind narrow C interfaces: windows, input,
   audio, files, threads, time, dynamic libraries and GPU backends. We use
   only native platform APIs and roll our own code for everything else.
2. **A runtime that ships what a project is.** Projects, scenes and actors,
   the data model, rendering, audio, GUI, scripting in mruby, packaging and
   exports: everything a game, a multi-media application, a tool or a daemon
   needs beyond the platform layer.
3. **An opinionated host.** The `badger` application is a command line and a
   GUI. The command line creates, runs, tests, builds and installs projects.
   The GUI is the studio, whose tool plugins (an image editor, an actor
   studio, a level designer, a GUI designer and more) are built on the same
   runtime as the games and applications they make.

The developer experience is **code-first**. Everything the studio does, code
can do through the C API or the Ruby API, and every file a tool writes can be
written by hand. The tools add speed, not capability.

**The command line comes first.** `badger <command> <arguments>...` creates,
runs, tests, formats, documents and ships a project with no window. Every
command is a C API in the runtime first, so the command line and the GUI are
two front ends of the same operations (decision 0010). With no terminal, or
with every flag given, a command asks nothing.

**The GUI is a host.** With no command, `badger` opens the studio. Today that
is a home of demos. An image editor, an actor studio, a level designer and a
GUI designer register later as plugins and reload while the host runs. The
host is the shell. A plugin is a project.

**Distribution is decentralized.** A library, a tool, an application or a
plugin is a git repository named by its module path (`github.com/user/name`).
`badger` fetches it by version tag, pins the commit in `badger.lock`, and
runs no code while fetching. Fetching goes to the git host the module path
names. A library becomes a dependency of the project that uses it. A tool or
an application is installed for the user, under `~/.badger/bin`, which
`BADGER_HOME` moves. This is decision 0010.

A project is one of four kinds (decision 0010):

| Kind | What it is |
| --- | --- |
| `app` | A program with a window: a desktop application, a game, or a multi-media application |
| `tool` | A command-line program or a daemon: `main(args)` |
| `library` | A shared library in C or C++, with the runtime inside it (decision 0061), or Ruby code other projects require |
| `plugin` | One tool of the studio, exchanging files with the others |

Windows is the reference platform, where the D3D12 path and the vendor
features (hardware ray tracing, path tracing, DLSS, FSR, XeSS, low-latency
modes) are developed first. The deeper practice is software that scales
cleanly to other platforms. Windows, macOS and Linux each implement every
platform interface (see [Platform implementations](#platform-implementations)).
Any other platform fails by default: its build stops, and its code reports
"not implemented" (see [Unsupported platforms](#unsupported-platforms)).
Adding a platform means implementing those interfaces, not rewriting the core.

The runtime is general-purpose: it must support first-person and third-person
3D, isometric RTS and 2D games, and tools, applications and daemons. The
studio and its **demos**, each of which proves a subsystem, keep the runtime
honest: every feature must serve something playable or usable.

**It is a RAD framework with a game developer's expertise, not a game engine
that also makes other things.** The library alone, with no `badger` host, no
studio and no Ruby, must build a command-line utility, a daemon, a desktop
application, a 2D game, a 3D game, an editor, and a framework of a
developer's own made from its primitives. What it knows of games is offered
wherever a program wants it, and is never a prerequisite of a program that
does not. It is held to the control of SDL, the simplicity of Raylib, the
productivity of Godot and the systems of Unreal, without requiring any one
application architecture. [The library benchmarks](#the-library-benchmarks)
say how that is proven, and decision
[0035](docs/decisions/0035-library-benchmarks.md) records it.

## Guiding Principles

1. **C and native APIs only.** No third-party packages. Anything the platform does not provide (containers, JSON, compression, image/audio decoding, UI) we write ourselves. The one exception is mruby, which we vendored and own as engine code: it is no longer a dependency or a fork, and it follows every rule here with no exemptions (see [Scripting](#scripting-mruby)). The project's C idioms (see [Engineering Standards](#engineering-standards)) are binding. They cover warnings as errors, zero-initialization, explicit ownership, arenas, `goto` cleanup, checked arithmetic and Doxygen on public APIs.
2. **Platform code lives behind interfaces. This is non-negotiable.** Every platform- or API-specific symbol sits behind an engine interface. Every interface is implemented for Windows, macOS and Linux, and has a default implementation for every other platform that fails with a **"not implemented"** error. The build system selects implementations; shared code contains no `#ifdef _WIN32` checks.
3. **Performance by design.** Data-oriented layouts, multi-core execution and an explicit, modern GPU model. Measure before and after optimizing; profiling is built in, not added later.
4. **Thread safety as a requirement.** Most engine subsystems must be safe to use from worker threads. Each public API documents its threading contract.
5. **Borrow proven idioms.** Each domain has one model to borrow from (see [Where we borrow from](#where-we-borrow-from)). Adapt its patterns to C instead of emulating C++ object systems.
6. **Tested foundations.** Test-driven development, deterministic simulation and automated regression checks are evidence of correctness, not optional extras.
7. **C first, then Ruby, then tools.** Every feature lands in that order, and dependencies point only downward:

   ```
   platform  →  runtime (C API)  →  Ruby API (defined in C)  →  command-line programs, studio plugins, demos and games
   ```

   - A feature is first a documented, tested C API, usable without Ruby.
   - Its Ruby API is a thin layer defined in C over that C API (see [Scripting](#scripting-mruby)).
   - A tool never holds logic the runtime lacks. Whatever a studio plugin does, code can do too.
   - The runtime never depends on the studio, and a plugin never depends on another plugin's internals.
8. **Extensible at run time.** Many plugins, scenes, actors and types must onboard cleanly, while the program runs as well as at build time.
   - **Everything pluggable goes through a registry**: types, components, behaviors, script classes, scenes, demos, studio plugins, importers, exporters and RHI backends. A registry accepts entries at build time and at run time, and lists what it holds.
   - **Adding something never means editing a central list.** A new plugin, demo, component or backend is new files plus one registration.
   - **Every registered thing declares a version.** When a file outlives the code that wrote it, the registry migrates the file.
9. **Everything loaded can be reloaded.** Hot reload keeps iteration fast. Scripts, assets, shaders, scenes, settings and plugins in Ruby are replaced while the program runs. A program's own C code is not: it is built and started again (decision [0066](docs/decisions/0066-code-in-c-is-not-hot-reloaded.md)).
   - Live objects keep stable handles across a replace, as GPU resources already do across a backend switch.
   - They carry their state across it through the data model: the old state is written out and read back into the new code.
   - A design that cannot be reloaded needs the author's approval.
10. **Primitives below, opinions above.** Every API offers two levels, the primitive layer and the productivity layer, and a caller chooses between them call by call (decision [0030](docs/decisions/0030-primitives-and-opinions.md); [What It Makes](#what-it-makes) applies it to applications, the GUI, shared code and console programs).
    - **The low level is primitives.** Each is small, complete and without opinion: it does what it is told and reports what happened, so that a caller with needs of its own builds whatever it needs. It decides nothing a caller might want to decide: a gamepad that comes is an event, and whose gamepad it is, is the caller's to say.
    - **The high level is opinionated.** It is built from the primitives and nothing else, and does unasked what a finished game or application is expected to do: the best practice of game development and of rapid application development, as shipped games, console requirements and players' habits show it. The work a developer would otherwise write in every project is done once, here.
    - **Every opinion can be turned off or replaced.** A default is a setting, an option or a callback, never a fixed behavior, and the high level tells its caller what it did.
    - **The high level never hides the low one.** A caller drops down for one thing without giving up the rest, and nothing the high level does is out of the low level's reach.
    - **Both levels are fast.** The high level costs a caller its opinions, never its frame rate.
    - **Both levels are documented as such**, each naming the other, so that a reader knows which one they hold and where the other is.
11. **The library stands alone.** `badger` and `badger_static` are the product. The host, the studio, the command line and Ruby are consumers of it, as any outside program is.
    - **An unrelated C17 program consumes it through its public headers alone**: no private header, no engine source copied, no change to this tree, and no host executable. It works with the shared library and with the static one.
    - **Core operations never require Ruby**, and nothing needs the studio to be built, run, tested or shipped.
    - **A foreign-function interface reaches it.** A public operation is a plain C function with a plain C signature, so that Python's `ctypes` calls it. A macro may shorten a call and is never the only way to make one.
    - **A high-level API works without the command line or the studio**, and a primitive works without the high-level API over it.
12. **A subsystem starts only what it documents.** Nothing is initialized behind a caller's back.
    - **Every primitive works with only its documented prerequisites.** A window opens without a Ruby VM. A file is read without the application runner. A thread starts without a renderer. An image is decoded without a GPU device. A GPU buffer is made without a scene. The data model is used without a project. A simulation runs with no window.
    - **Starting one subsystem never starts an unrelated one.** What a function needs it is given, as an argument or a field; it reaches for no global that another subsystem must have set up.
    - **A program carries what it calls.** A console program linked statically holds no windowing, no GPU backend and no Ruby.
    - **Major functionality is tested with no window and no GPU**, on fixtures and the null backend, so that a test of a rule never waits on a device.
13. **Opinions are replaced one at a time.** This is the test of principle 10: a program that follows the productivity layer takes back one decision and keeps the rest.
    - **Each default is replaced independently**: the frame's timing, the input mapping, a render pass, a subsystem's allocator, where resources are loaded from. Replacing one never means giving up the runner, the menus or any other convenience.
    - **The layers mix freely.** Rendering, audio and input are used without scenes or actors. The runtime is used without the application runner. A caller's own tasks run on the engine's job system, and a caller's own widgets sit in the GUI's grid.
    - **The same program is built three ways and compared**: from primitives alone, on the productivity layer, and on the productivity layer with its internals replaced. The three behave alike, the second is much the smallest, and the third keeps most of what the second saved.
14. **Game development expertise, offered and never imposed.** Productivity is of two kinds, and the second never becomes a prerequisite of the first.
    - **General productivity** serves any program: an application's lifecycle, configuration and its persistence, background work, GUI layout, resources, and errors with a structure. A daemon and a desktop tool use it as a game does.
    - **Domain productivity** is what shipping games teaches: actions, contexts and rebinding; whose gamepad is whose; resolution policies and safe areas; fixed ticks, interpolation and frame pacing; music, effects and volume categories; cameras, materials and render paths; cooking, streaming and reload; scenes and their transitions; saved games; pause and options menus worked by a controller; graphics presets; recorded input, replay and golden images.
    - **A game's developer writes the game's rules, not infrastructure.** A main menu, settings, pause and resume, a pad that goes and comes back, saving and loading, audio and display settings, transitions and a clean shutdown are the library's work, done once.
    - **Each of them stands on a primitive anyone may use**, and none is needed to make a program that is not a game.
15. **Easy to hold, and honest about failure.** An API is judged by what a developer must know to use it, not by how much it can do.
    - **Essential complexity is what is counted**: the calls and the concepts a task needs. A window is one to three calls, a sound played is one to three, a mapped action is one to three, a button is one declaration, a running application is one description. [The library benchmarks](#the-library-benchmarks) hold the targets. Explicit, understandable code is still preferred to a clever one-liner: a target is never met by hiding a decision.
    - **Conventions are the same everywhere**: how a thing is named, described, made, released and reported failed ([conventions](docs/conventions.md)). A developer who has used one module guesses the next one right.
    - **Failure is discoverable and actionable, and never swallowed.** A caller learns that an operation failed, why, and what to do next. Nothing fails silently, and no error is only a log line.
    - **Ownership is never a guess.** Every allocation, handle and borrowed pointer says who releases it and how long it lasts.
    - **It is found without being taught.** A developer who knows C writes a first program of each profile from the reference and the examples, without reading the engine's sources.
16. **Better now, stable at 1.0.0.** Until the author declares 1.0.0, a public API that can be made better is changed.
    - **A breaking change needs no permission and no apology**: a function is renamed, reshaped or removed when that serves these principles. The pull request moves every caller in the tree, and the release notes say what changed and what to write instead.
    - **Nothing is kept for old callers.** No deprecated alias, no compatibility shim, no second way left beside the better one: before 1.0.0 they are clutter that every reader pays for.
    - **Every public API has a maturity**: experimental, stable or deprecated. All of them are experimental until 1.0.0, and say so in one place. After it, a stable API keeps its signature and its meaning within a major version.
    - **A mismatch is refused, never run.** A module or a consumer built for another ABI is told so with a reason, at load, even while everything is experimental.

## Where we borrow from

Where a convention is open, follow the model named for its domain, so that work by different hands stays consistent:

| Domain | Model |
| --- | --- |
| Graphics: the RHI, the render graph, materials, lighting, shaders, cooking | Unreal |
| Ergonomics: scenes, actors, their lifecycle, signals, groups, and the feel of making something quickly | Godot |
| The integrated toolchain: projects, a repeatable build, exports, and an editor shell | Unity, on a command line shaped like Go's, then Cargo |
| Platform layer: windows, input devices, audio devices, files, threads | SDL |
| Architecture: modules, subsystems, a game instance that outlives levels | Unreal |
| Input: actions, contexts, triggers, rebinding | Unreal's Enhanced Input |
| Application-level callbacks and a small, flat scripting API | Love2D and Raylib |
| Console, cvars and config files | Quake |
| The GUI toolkit's API: widgets made with options, variables, commands, bindings, and a grid | Tkinter |
| The GUI's look: spacing, type, color, and how a control answers | Apple's Human Interface Guidelines |
| Docking: panels dragged onto marks, tabbed, split, floated, and kept as a workspace | Dear ImGui's docking, and Unity's editor |
| Console GUIs: a screen of cells, windows, styles and keys | curses |

## What It Makes

Tenacious Badger makes programs of several kinds, and one runtime serves
them all. Each kind is an **application profile**, and every API the
profiles stand on has the two layers of principle 10. Decisions
[0031](docs/decisions/0031-application-profiles.md),
[0032](docs/decisions/0032-the-gui.md) and
[0033](docs/decisions/0033-shared-code.md) record this section.

### Two layers, everywhere

- **The primitive layer** is fast and assumes nothing. A caller structures
  its program however it wishes: its own loop, its own windows, its own
  order of work. Every primitive is usable alone.
- **The productivity layer** is fast too, and opinionated. It is built from
  the primitives and does what the best game engines and shipped games do,
  so that a program that follows the defaults is a good one.
- **A new API is designed as both.** A pull request that adds a subsystem
  says which functions are which, and documents each layer by naming the
  other.

### Application profiles

A profile is a named set of defaults for one kind of program. Profiles are
entries of a registry, so a project adds its own.

| Profile | What it is | Its defaults | Status |
| --- | --- | --- | --- |
| `desktop` | A GUI application for a desktop: a tool, an editor | A resizable window; units are logical pixels, with no design resolution; the pointer first, then the keyboard | Windows, macOS, Linux |
| `game` | A video game, or a multi-media application heavy on the system | Borderless fullscreen; a design resolution of 1920 by 1080, expanded to fill any display; a gamepad or the keyboard first | Windows, macOS, Linux |
| `web` | A GUI in a browser | The page's canvas; a design resolution that follows the page | Stub: not implemented |
| `mobile` | A GUI on a phone or a tablet | Fullscreen; a design resolution in portrait; touch first; rotation permitted or denied by the application | Stub: not implemented |
| `console` | A command-line program or a daemon | No window and no GUI; arguments, streams and an exit code | Windows, macOS, Linux |
| `console_gui` | A curses-like GUI in a terminal | The terminal's screen of cells; keys first, the mouse where the terminal has one | Windows, macOS, Linux |

- **A profile that is not implemented is a stub, not an absence.** Its
  defaults and its policy exist, are documented and are tested. Running it
  on a platform that cannot run it is a "not implemented" failure that
  names the profile and the platform. A stub may be **simulated** in a
  desktop window, so that a mobile layout is designed before a phone runs
  it.
- **The application states its design resolution.** The primitive layer
  takes any design resolution, or none, and any policy for fitting it to a
  frame, with no opinion ([display](docs/display.md)). A profile supplies
  the opinion: what a program of its kind should do by default on its
  platform.
- **Orientation is part of the design.** An application says which
  orientations it permits. Where it permits the frame's orientation, the
  design turns with the frame. Where it denies it, the design keeps its
  shape and is fitted to the frame as any design is.
- **Every default is a field the application may set**, as principle 10
  requires. The profile is where a value comes from when the application
  gave none.

### The GUI

- **We own the whole GUI.** The toolkit draws every control itself, through
  the renderer. It calls no native GUI API of the operating system for
  controls, menus or dialogs, so an application looks the same on every
  platform. It does not look native, and that is accepted: it must look
  good, and inspire confidence.
- **The API resembles Tkinter**: widgets made with options, variables that
  widgets share, commands, and bindings. It is easy and flexible first.
- **Grid is the layout.** Every container lays its children out in a grid,
  and containers nest, so widgets can be arranged in nearly any way. There
  is no `pack` and no `place`.
- **Containers for applications heavy on windows and menus**: frames,
  labeled frames, notebooks of tabs, paned windows, scrolling frames, menu
  bars, tool bars and status bars, and docks of panels their user
  arranges.
- **A surface for 3D.** A widget gives the renderer a rectangle to draw a 3D
  scene in, as multi-media applications and 3D tools need.
- **Declared as data.** A GUI is specified in a declarative text format,
  JSON: layout files and theme files. Whatever the format holds can be
  loaded again while the program runs, and is what a visual designer reads
  and writes.
- **Designers come later, and are plugins.** One or more drag-and-drop GUI
  designers, by kind of platform, are studio plugins built on the same
  toolkit. Until then, everything a designer will do is done in code or in
  a layout file.
- **Light and dark, on a toggle.** Every application has a light and a dark
  appearance out of the box, switched while it runs, in the engine's
  embedded fonts. Solarized Light and Solarized Dark ship beside them.
- **The look follows Apple's.** Where a matter of looks is open (spacing,
  type, color, the shape of a control, how it answers), follow Apple's
  Human Interface Guidelines, without copying Apple's artwork or fonts.
- **What it must be able to make:** a menu of much content, as Netflix's
  is; a game collection's menus, as the Mega Man X collections have; and a
  game development tool, as Tiled is, or the front end of Unity.

### Shared code

A library is code another program uses. There are three ways to share it,
and the contract of each is written down ([modules](docs/modules.md)).

- **A Ruby library** is a `library` project, fetched with `badger get` by
  its module path and pinned in `badger.lock` (decision 0010).
- **A native module** is C code that extends the runtime: kinds of widgets,
  commands, profiles, Ruby APIs defined in C. It describes itself with one
  descriptor, and is taken in either of two ways with the same source:
  - **statically**, linked into the program at build time and fetched with
    CMake;
  - **dynamically**, a shared library the program loads while it runs,
    through the dynamic-library interface.
- **The contract is the same both ways.** A module names its ABI version,
  its name and its version, registers what it adds through registries, and
  removes it when it is unloaded. A host refuses a module of another ABI,
  and a dynamic module built against another copy of the runtime, and says
  why.
- **The runtime itself** is consumed as `badger` or `badger_static`, as
  [Releases and Distribution](#releases-and-distribution) says.

### Console programs

- **A console program needs no window, and links none.** The `console`
  profile is arguments, streams, logging and an exit code.
- **A console GUI is a GUI.** The `console_gui` profile gives a program the
  terminal's screen as cells, its keys and its mouse, and puts the terminal
  back on every exit. Its primitives are the terminal and the screen
  ([terminal](docs/terminal.md)); a widget toolkit over them follows the
  graphical one's shape.

### Programs made with badger

A developer makes, tests and ships a program of their own with the `badger`
command, in a repository of their own. This is the experience every change to
the command line, the templates or the build is held to. The guide is
[projects](docs/projects.md).

- **One command begins a program.** `badger new` makes a repository that
  builds, passes its tests and packages as it is. With `--github` and `--ci`
  it is on GitHub too, built, tested and packaged on every push.
- **Any name makes a project.** The file, repository, package and identifier
  names are derived from the one a person typed, by one documented contract
  that every command and every workflow follows.
- **The project never assumes an engine on the machine.** It fetches the
  library it names, `latest` unless it says otherwise, and moves only when
  asked.
- **Sources and tests are found, never listed.** `badger test` runs every test
  of the project, and its flags choose among them.
- **A program reads its files by one name everywhere.** They are real
  directories while it is developed, and compressed inside the program or in
  one file beside it as it ships. They may be obfuscated, which is not
  security and is never called so.
- **Debug and release are both products.** A debug build is unoptimized and
  has the symbols of the program and of the library. A release build is
  optimized and stripped. Either is packaged as its platform expects.
- **A version is in one place, and a tag releases it.** `badger release` is
  the one act that publishes, and its author is who does it.
- **Workflows only call badger.** Whatever CI does, a developer does at their
  desk with the same command. No rule lives in a workflow.
- **Code in C is built again and started again.** Replacing code while a
  program runs is what Ruby is for.
- **The README says all of it in one page**: how to run, test, change, package
  and release the program.

## The Library Benchmarks

The library is judged by benchmarks of its own, harder than a game engine's
or a general C library's. They are of three classes: **API quality** (is it
well designed), **productivity** (how much work does it take away) and
**capability** (what can be built with it). Each benchmark, what proves it
and how it stands today are in
[`docs/library-benchmarks.md`](docs/library-benchmarks.md), the
**scorecard**. Principles 11 to 16 are what the benchmarks assume; this
section says how they are kept.

- **A benchmark is passed by a test, never by an impression.** Its proof is
  a program that builds and a test that runs with the suite. A benchmark
  with no such proof is not met, whatever the code can do.
- **Reference applications prove capability.** Each profile has one: a file
  transformation utility for `console`, an asset-processing service for a
  daemon, a text editor or file browser for `desktop`, a system monitor for
  `console_gui`, a platformer for a 2D game, a third-person prototype for a
  3D one. They are **examples**: programs under `examples/` that consume
  the library as an outside project does, through its public headers, and
  that build both in this tree and alone against an installed SDK. They are
  not studio plugins and not demos, and they never use the host.
- **The same application three ways is the first benchmark.** A small game
  with a GUI, saved games and sound is built from primitives alone, on the
  productivity layer, and on the productivity layer with its rendering,
  input mapping, resource loading and timing replaced. The three are
  compared by tests on every change: equal behavior, the second with about
  half the application's code of the first, and a steady-state cost within
  5% of it.
- **Cost is measured and compared, not guessed.** A primitive is compared
  with the native call it wraps, the productivity layer with its primitive,
  and whole workloads at stated scales (`tb_bench`). What is kept is a
  baseline to compare a change against, on the hardware we own, not a frame
  rate to reach. An overhead found is written down, never hidden.
- **The scorecard is kept by the pull request that moves it.** A change
  that adds or reshapes a public API says which benchmark it serves, and
  updates the scorecard's row when it changes how one stands.

The API quality standards, each a row of the scorecard:

| Standard | What passes | Priority |
| --- | --- | --- |
| Independent consumption | An unrelated C17 program consumes the library without the host | Critical |
| Primitive independence | Low-level APIs work without initializing high-level systems | Critical |
| Productivity independence | High-level APIs work without the command line or the studio | Critical |
| Composability | Primitive and productivity calls combine freely | Critical |
| No hidden dependencies | Starting one subsystem starts no unrelated one | Critical |
| Explicit ownership | Every allocation and resource has a documented owner and lifetime | Critical |
| Controllable defaults | Every high-level opinion is overridden or turned off | Critical |
| Error transparency | Failures are discoverable and actionable, and never swallowed | Critical |
| Consistent conventions | Naming, configuration, errors and lifecycles are predictable | High |
| Thread safety | Every API documents its threading contract, and it is checked | High |
| Runtime extensibility | New implementations register without editing central code | High |
| Hot reload | What is reloaded keeps its handles across the replacement | High |
| ABI honesty | A consumer of another ABI is refused with a reason; after 1.0.0, a compatible library never breaks one | High |
| Documentation | Every public operation has a reference, and common tasks have examples | High |
| Testability | Major functionality is tested with no window and no GPU | High |

**What fails the library outright**, whatever else it scores:

- The library requires the host executable.
- The productivity layer cannot be used on its own.
- A primitive is out of reach beneath the productivity layer.
- A default cannot be replaced without giving up the others.
- A core operation requires Ruby.
- A native consumer must include a private header.
- An ownership or error contract is ambiguous.
- An important capability cannot be tested without launching the studio.

The benchmarks are met in four milestones, each proven before the next is
leaned on: the library architecture (independent consumers, both library
variants, isolated primitives, ownership and errors, registration from
outside); the productivity architecture (a desktop application and a
headless service with no repeated infrastructure); game development
expertise (a complete small 2D game whose developer wrote only its rules);
and the escape hatches (parts of those programs rebuilt from primitives
while the rest of the productivity layer stays).

## Target Hardware

We design around the hardware we actually own. Capabilities are detected at runtime and selected by tier; they are never assumed.

| Device | GPU class | Path to support | Rendering goal |
| --- | --- | --- | --- |
| Windows desktop | NVIDIA RTX 4090 | D3D12 (primary) | Path tracing + DLSS SR/RR/Frame Gen + Reflex at 4K |
| Linux laptop | AMD, roughly RTX 3060 class | Proton first, then native Vulkan | Hybrid RT + FSR or XeSS at 1080p–1440p |
| Steam Deck | AMD RDNA2 APU | Proton (vkd3d-proton) first, then native Vulkan | Raster + FSR, RT off or minimal, at 800p and 40–60 Hz |
| MacBook Pro | Apple M1 Max | Native Metal backend (later) | Raster + MetalFX upscaling; no hardware RT on M1 |

Running the Windows D3D12 build under Proton on the Steam Deck and the Linux laptop gives us early validation on AMD hardware, long before native Vulkan exists.

**D3D12 baseline.** Shader Model 6.6 with bindless resources (Resource Binding Tier 3) and enhanced barriers where available. **Optional tiers**, detected at runtime:

- DXR 1.1 ray tracing
- mesh shaders
- shader execution reordering and opacity micromaps (the 4090)
- vendor upscalers and frame generation

## Platform Model

### Three outcomes, never confused

| Situation | Behavior |
| --- | --- |
| **Implemented**: the platform or backend supports the operation | It works. |
| **Not implemented**: a backend that is not written yet, or a platform we do not support | It logs the interface, function and platform, explains the next step ("Vulkan backend not implemented; run with `--renderer=d3d12`"), then terminates. |
| **Unavailable capability**: an optional feature is missing (no DXR, no `nvngx_dlss.dll`, an unsupported GPU) | A capability query reports it, the engine falls back, and the console and UI say why. This is never fatal. |

"Not implemented" marks missing *work*. Capability queries describe missing *hardware or redistributables*.

### Platform interfaces

`platform/` defines narrow interfaces; `platform/win32/`, `platform/macos/` and `platform/linux/` implement them. All three **build and run their tests in CI from the change that adds an interface**, which keeps the gating real.

- **Windowing and events:** windows, DPI, fullscreen/borderless modes, the message pump.
- **Input:** Raw Input for keyboard and mouse, XInput for gamepads (inbox, and what Steam Input exposes under Proton), and raw HID later for other controllers.
- **Time:** high-resolution clocks (`QueryPerformanceCounter`), sleep and frame pacing.
- **Threads and synchronization:** threads, mutexes (SRW locks), condition variables, semaphores, atomics, thread-local storage, affinity, and fibers if we need them.
- **Memory:** reserve/commit/decommit virtual memory, page sizes and large pages.
- **Files and async I/O:** native file handles, overlapped I/O / IOCP, directory watching for hot reload.
- **Dynamic libraries:** `LoadLibraryExW`/`GetProcAddress`, mapping to `dlopen`/`dlsym` (`include/badger/library.h`). Every platform library the engine calls, and every vendor DLL, is loaded through this interface (see [Loading platform libraries](#loading-platform-libraries)).
- **Audio device:** WASAPI output feeding the engine's own mixer, mapping to PipeWire/ALSA and Core Audio later.
- **System information:** CPU topology, memory, OS version, crash dumps and stack traces.

Strings are UTF-8 inside the engine. The Win32 adapter converts to UTF-16 at the boundary and calls only `W` APIs.

### Platform implementations

Every platform interface is implemented on Windows, macOS and Linux in the change that adds it. No interface ships with one of the three missing or stubbed. The table names the native API behind each interface; for an interface that does not exist yet the API is provisional, and we confirm it when the interface is written.

| Interface | Windows | Linux and Steam Deck | macOS |
| --- | --- | --- | --- |
| Windowing and events | Win32 | Wayland and X11, both supported | Cocoa (AppKit) |
| Input | Raw Input, XInput | evdev | Game Controller framework, IOKit HID |
| Time | `QueryPerformanceCounter` | `clock_gettime` | `mach_absolute_time` |
| Threads and synchronization | Win32 threads, SRW locks, condition variables | pthreads | pthreads |
| Memory | `VirtualAlloc`/`VirtualFree` | `mmap`/`munmap` | `mmap`/`munmap` |
| Files and async I/O | Overlapped I/O, IOCP, `ReadDirectoryChangesW` | io_uring or epoll, inotify | kqueue, FSEvents |
| Dynamic libraries | `LoadLibraryExW`/`GetProcAddress` | `dlopen`/`dlsym` | `dlopen`/`dlsym` |
| Audio device | WASAPI | PipeWire or ALSA | Core Audio |
| System information and crashes | DbgHelp minidumps, stack walking | `/proc`, signal handlers | `sysctl`, signal handlers |

Rendering backends and vendor plugins are not platform interfaces, and arrive one at a time. Until one is written, selecting it is a "not implemented" failure on a platform we otherwise support. Which ones exist today is in [`docs/status.md`](docs/status.md).

| Backend or plugin | Windows | Linux and Steam Deck | macOS |
| --- | --- | --- | --- |
| RHI backends | D3D12, D3D11, Vulkan, OpenGL, software | Vulkan, OpenGL, software | Metal, OpenGL, software |
| Upscaler and latency plugins | DLSS, FSR, XeSS, Reflex, Anti-Lag 2 | Vendor plugins that support Vulkan on Linux | MetalFX |

A missing vendor plugin on a platform where it will never exist (DLSS on macOS, for example) is an *unavailable capability*, not missing work.

### Loading platform libraries

The engine calls the platform's own libraries (Direct3D, DXGI, Vulkan, OpenGL, Metal, X11, Wayland, PipeWire, ALSA and the like) by loading them at run time through the dynamic-library interface (`tb_library_open`, `tb_library_bind`), not by linking them. Later, vendor libraries (NVIDIA, AMD, Intel) load the same way. This is our dependency strategy:

- **Most libraries we call are already part of the OS.** The engine ships none of them, links none of them, and needs no import libraries or development packages to build.
- **A missing library is an unavailable capability, never a failed start.** Every failure to load a library or find a symbol returns an error that the caller handles: it reports why, and falls back (Wayland to X11, one RHI backend to another).
- **No DLL hell.** Every load names where it looks: the system's libraries, the application's directory, or one absolute path. None uses the default search order or the working directory. On Linux, libraries are named by their major version (`libX11.so.6`, never `libX11.so`).
- **Linking stays for the base system only.** The C runtime and the core system libraries the toolchain links by default (`kernel32` and its peers on Windows, `libc` on Linux, `libSystem` on macOS) stay linked. A new direct link to any other platform library needs the author's approval.

### Unsupported platforms

Any platform other than Windows, macOS and Linux is unsupported, and fails in two places:

- **The build fails.** Configuring for an unsupported platform stops with an error that names the platform and says where its adapter belongs.
- **The default implementation reports "not implemented".** Every platform interface has a default implementation for a platform that has none of its own. Each of its functions logs the interface, the function and "not implemented", then terminates. A port that gets past the build therefore fails at the first call it has not implemented, never silently.

The default implementation is written in standard C, so it compiles anywhere, and CI builds and tests it on all three supported platforms.

## Rendering

### Layers

```
game / ECS systems
   │  render requests (meshes, lights, cameras, sprites)
renderer          — scene representation, render graph, passes, lighting model
   │  RHI calls only
RHI interface     — devices, queues, command lists, resources, pipelines, bindless heaps,
   │                acceleration structures, barriers, timestamps
backends          — d3d12 | d3d11 | vulkan | opengl | metal | software (see docs/status.md)
```

- **RHI.** The RHI is a function table for each backend. It is shaped after explicit APIs (D3D12, Vulkan, Metal) so modern backends map onto it cleanly. Older backends (D3D11, OpenGL) and the software renderer emulate what they lack, or report the capability as unavailable.
- **D3D12 from C.** We use the COM C bindings (`COBJMACROS`/`lpVtbl`) directly, with no C++ shims. A few D3D12 methods that return structs have a different ABI in C; we isolate these in the backend and test them.
- **Choosing a backend.** Each platform builds only the backends that run on it (D3D12 and D3D11 on Windows, Metal on macOS; Vulkan, OpenGL and software wherever they run). The `graphics.renderer` setting picks one, or `auto`, which tries each in a platform's order of preference and falls back past any that is unavailable, saying why. Players choose from the backends their platform builds, from the options menu or the command line (`--renderer=vulkan`).
- **Switching at any time.** Players switch to any available backend mid-game, without restarting. The renderer keeps a backend-independent description of every GPU resource, pipeline and shader, and the CPU data to fill it, so switching, or recovering a lost device, rebuilds the backend's objects from those descriptions. Handles the game holds stay valid across a switch.
- **Render graph.** Each frame declares its passes, their resources and their read/write access. The graph orders work, inserts barriers, aliases transient memory and records command lists in parallel.

### Lighting modes

The renderer offers three modes that share one scene representation:

1. **Raster.** Bindless deferred PBR with temporal anti-aliasing. This mode is required everywhere and is the fallback for every tier.
2. **Hybrid.** The raster G-buffer plus ray-traced shadows, reflections, ambient occlusion and diffuse GI, each toggled independently.
3. **Path tracing.** A reference mode with progressive accumulation (the ground truth for comparisons), then a real-time mode that uses DLSS Ray Reconstruction or our own denoiser.

### Shaders

Shaders are written once, in HLSL (the language Unreal and Unity write shaders in), so every shader runs on every backend and switching backends never strands one. Where a shader convention is open, we follow Unreal's. See `docs/shaders.md`.

- **Files.** `.hlsl` for a shader with entry points, `.hlsli` for a file it includes (Unreal's `.usf` and `.ush`). Every file is named by a virtual path (`/Engine/Public/...`, `/Engine/Private/...`, `/Engine/Generated/...`, `/Game/...`, `/Plugin/<name>/...`) resolved through the VFS, so a mod overrides shaders as it overrides any other file.
- **One compiler, ahead of time and at run time.** The engine's `shader` module is the compiler. `badger-shaderc`, our counterpart of Unreal's ShaderCompileWorker, drives it ahead of time, from CMake and when cooking. The engine calls it at run time for hot reload in development, for shaders a game makes while it runs, and for whatever a game's shader libraries lack, where the game allows it. Both produce the same bytes and share one cache.
- **Shipping.** A packaged game carries a shader library for every backend its platform builds, as Unreal's packaged games do, so switching backends loads shaders instead of compiling them. A pipeline cache builds a game's pipelines during loading screens.
- **Global and material shaders.** Global shaders are the engine's own passes, registered from C. Material shaders combine a material with a vertex factory (static mesh, skinned, instanced, sprite) in a template. Shaders declare permutations, pruned by a filter and turned into defines, as Unreal's are. A parameter layout is written once, in a `.hlsli` that compiles as both C and HLSL, and is checked against the shader's reflection when it loads.
- **Default shaders.** The engine ships a body of them: the basics (blits, mipmaps, clears), 2D and UI, debug drawing, the raster lighting mode, post-processing, screen-space effects, compute (skinning, particles, culling), ray tracing, and the default materials, including a world-grid graybox material.
- **Feature levels.** Each shader records what it needs: the portable core (raster, compute, wave operations, bindless), inline ray queries, ray-tracing pipelines, mesh shaders, or features only D3D12 has. A backend that lacks one reports the shader unavailable, and the renderer falls back to a mode it can run.

The compiler reads HLSL into a form of its own and writes what each backend takes:

| Backend | What the compiler writes | What turns it into GPU code |
| --- | --- | --- |
| D3D12 | HLSL | DXC to DXIL: the Windows SDK's `dxc` when building, `dxcompiler.dll` and `dxil.dll` at run time |
| D3D11 | HLSL, Shader Model 5 | `D3DCompiler_47.dll`, part of Windows |
| Vulkan | SPIR-V | the driver |
| OpenGL | GLSL | the driver |
| Metal | Metal Shading Language | the OS |
| Software | C, built into the engine (decision 0053) | the compiler the engine is built with |

DXC is the only compiler that writes DXIL, so D3D12 goes through it and gets each new shader model as Microsoft ships it. DXC is not part of Windows, and the engine does not ship it. It loads DXC from the game's directory, then from the Windows SDK's redistributable directory, so development builds hot-reload shaders on D3D12; shipped shaders are compiled at build time, so D3D12 needs no DXC on players' machines. A shader made at run time where DXC is missing is unavailable on D3D12, and the engine falls back to another backend. SPIR-V, GLSL and Metal are written by our compiler, so compiling at run time needs no SDK on Linux, the Steam Deck or macOS.

A shader may also be written in one backend's own language. It then runs only on that backend, and a game that uses one can switch only to the backends it supports.

### Vendor features

Upscalers, frame generation and latency reducers are **plugins** behind engine interfaces. A plugin loads its vendor DLL at runtime through the platform library interface; when the DLL or hardware is missing, the plugin reports itself unavailable.

- **Upscaler interface.** The renderer supplies jittered color, depth, motion vectors, exposure and reactive masks. Plugins: **DLSS** (Super Resolution, Ray Reconstruction, Frame Generation), **FSR**, **XeSS**, and **MetalFX** later on macOS. A native TAA/upscaler is always available as the baseline.
- **Latency interface:** **NVIDIA Reflex** and **AMD Anti-Lag 2**. Frame generation requires one of them.
- Each vendor SDK's headers, redistributable DLLs and license terms get explicit approval before we adopt them (see Open Questions).

## Engine Architecture

### Modules

The engine is a set of focused modules with explicit startup and shutdown order and declared dependencies, similar to Unreal's modules. Each module exposes a small C API and owns its resources. The modules build into the `badger` dynamic library and `badger_static` static library, exposing the same public C headers. The `badger` host application, its plugins, the demos and the command-line tools are separate consumers of that API. All shared logic belongs behind public module APIs in the runtime, following the library-consumption model of SDL: an executable holds only what is particular to it.

| Module | Responsibility |
| --- | --- |
| `core` | Allocators (arenas, pools, frame allocators), containers, strings and UTF-8, hashing, math (SIMD via compiler intrinsics), logging, asserts and fatal errors |
| `platform` | The interfaces above, their implementation for each supported OS, and the default that reports "not implemented" |
| `jobs` | Task scheduler and worker threads |
| `ecs` | Entities, components, archetypes, queries and the system scheduler |
| `rhi`, `render` | GPU abstraction and the renderer |
| `shader` | The shader compiler: HLSL written once and compiled for every backend, ahead of time and at run time |
| `audio` | Mixer, voices, 3D spatialization, streaming |
| `input` | Device abstraction and action/axis mapping, with rebinding |
| `vfs` | Virtual file system that mounts directories and package files |
| `assets` | Cooked runtime formats, async loading, reference counting and hot reload |
| `console` | Quake-style console, cvars, commands, config files and `stat` overlays |
| `ui` | Platform-agnostic immediate-mode GUI rendered through the RHI (later the editor's foundation) |
| `serialize` | JSON, binary readers/writers, versioned formats |
| `codec` | Compression, encoding (base64, UTF), checksums and hashes, package obfuscation |
| `media` | Image, audio, font and model decoders, mostly used by tools |
| `music` | MusicXML scores: the schema they are held to |
| `data` | The type registry: every field a file can hold, with loading, checking, writing, migration and schema export |
| `project`, `scene` | Project files, and scenes as trees of actors on a stack, moved by a project's flow |
| `script` | mruby, owned as engine code, and the engine's Ruby API defined over the C API |
| `game` | The game loop: fixed ticks, frames, input contexts and the running scenes |
| `gui`, `menus` | The retained GUI built on `ui`, and the shared menus (pause, options) |
| `app` | The application runner: profiles in a registry, each a kind of program's defaults, and one entry that opens what a profile needs (a window, a renderer, a GUI and a loop; a terminal's screen; or nothing) and runs it |
| `module` | Native modules: C code that extends the runtime through its registries, linked in or loaded while the program runs, by one contract |
| `host` | The host the command line and the studio are built on: scenes registered with an application, a home screen of them, fades, the shell of pause, options, return home and exit, its command line, and the kit the developer demos draw with |

`core` and the other platform-independent modules never include OS or graphics-API headers.

### Gameplay: pure ECS

- Entities are generational IDs. Components are plain C structs stored in **archetype chunks**: contiguous, cache-friendly and easy to iterate in parallel.
- **Systems** are C functions that declare the components they read and write. The scheduler uses those declarations to run independent systems in parallel and order conflicting ones. This is the idea behind Unreal's Mass framework.
- The same ECS serves FPS, action, RTS and 2D games. Genre differences are systems and components (an orthographic camera, sprite rendering, unit selection), not engine forks.
- Engine services (rendering, audio, physics queries) are modules that systems call. They are not entities.

### Threading and the frame pipeline

**Fortnite runs on Unreal Engine 5**, so "Fortnite's threading model" means Unreal's. That model has four parts:

- a **game thread** that runs simulation;
- a **render thread** that builds GPU work for the previous frame's state;
- an **RHI thread** that translates and submits it;
- a pool of **task-graph worker threads** that executes fine-grained, dependency-ordered tasks from all of them, alongside dedicated async loading and audio work.

We emulate that model in C:

1. **Task system first.** A work-stealing task scheduler with explicit dependencies, a bit over one worker per core, and priorities (foreground frame work versus background loading and streaming). Everything parallel runs through it.
2. **Pipelined frames.** Simulation of frame N+1 overlaps render-graph building for frame N and GPU execution of frame N-1. Stages hand off immutable snapshots (render proxies) rather than sharing mutable state.
3. **Parallel inside each stage.** ECS systems, render-graph command recording, culling, animation and asset decoding all split into tasks.
4. **The main thread owns the OS.** It runs the window and message pump, as Windows requires, and forwards input to the simulation.

**Thread-safety contract.** Every public API documents one of:

- *thread-safe*: internally synchronized, or immutable;
- *stage-owned*: called only from a documented stage or thread, and asserted in debug builds;
- *externally synchronized*: the caller serializes access.

Shared mutable state uses atomics or synchronization primitives, never `volatile`.

**Simulation timing (proposed).** A fixed-tick simulation, with rendering interpolated between ticks. A fixed tick gives reproducible behavior, input-recorded replays, regression tests that replay gameplay, and a path to RTS-style lockstep. Determinism is guaranteed for the same build on the same platform; cross-platform floating-point determinism is not a goal at first.

### Tooling and debugging

- **Console first.** A Quake-style drop-down console with cvars, commands, autocompletion, history and `exec`-able config files. Cvars can also be set on the command line.
- **Built-in profiling.** CPU task timelines, GPU timestamp queries per render-graph pass, memory counters per module, and `stat fps`/`stat gpu`-style overlays. A trace capture format can be viewed in-engine later.
- **Debug layers.** The D3D12 debug layer and GPU-based validation in debug builds. PIX markers (PIX loaded at runtime, optional) and named GPU resources.
- **The host is the shell.** The platform-agnostic `ui` library and the retained `gui` are what the studio draws with. Editors (a viewport, an outliner, a details panel, an asset browser) arrive as plugins on that shell, on the same console and cvars.

### Assets

- **Source formats, read from disk.** While a program is developed, the runtime reads source formats (PNG, JPEG, glTF, Radiance HDR, WAV and others) as their tools wrote them. All decoders are our own, and each makes plain CPU data that knows nothing of the GPU. Cooked formats, after Unreal's, may come later as a faster form of the same data, never as a prerequisite (decision [0044](docs/decisions/0044-assets-from-disk.md)).
- **Packaging.** Assets ship embedded in the executable, or in package files beside it, mounted through the VFS: a loader cannot tell them from a directory. Packages are compressed with our codecs and optionally **obfuscated**. Obfuscation deters casual extraction; it is not security.
- **Loading.** Async streaming through the task system and native async I/O, with hot reload of assets and configuration in development builds.

## Scripting (mruby)

Games, applications, tools, daemons, demos and studio plugins are written in Ruby, run by **mruby**. The engine owns its copy of mruby (based on 3.4.0) as engine code, held to every rule in this file with no exemptions. See `docs/scripting.md`.

### The Ruby API is defined in C

- **Every method of the Ruby API is implemented in C** (`mrb_define_method` and its peers) over the public C API, so the engine keeps control of memory, performance and threading.
- **Ruby source in the engine (`mrblib`) is the exception**: it is allowed only for small conveniences with no cost in memory or speed, each with a comment saying why it is not in C.
- **The Ruby layer holds no logic of its own.** It converts arguments, calls the C API and converts results. A rule that both C and Ruby need lives in C.
- **Memory goes through the engine's allocator.** Code called every frame must not allocate a Ruby object per call where a reused one will do.
- **One name means one thing.** A Ruby method takes its name from the C function it wraps (`tb_scene_spawn` is `scene.spawn`). There are no aliases: each operation has exactly one name.
- **Failure raises.** A Ruby method reports failure by raising a documented `Badger::Error` subclass, never by returning `nil` or `false` for an error. `nil` means only "absent", as `NULL` does in C.

### The lifecycle

Actors, scenes and the game receive callbacks at fixed points, as in Godot, Unity and Love2D. The contract is in `docs/scripting.md`, and these rules hold for all of it:

- An actor's hooks are `initialize`, `enter`, `ready`, `fixed_update(dt)`, `update(dt)`, `late_update(dt)`, `on_input(event)`, `on_enabled`, `on_disabled`, `on_paused`, `on_resumed` and `leave`.
- **A hook's return value is never used.** Ruby returns the last expression whether asked to or not, so a hook that decides something does it with an explicit call on its argument: `event.consume!`, `request.cancel!`.
- **A hook that raises is logged** with its actor and backtrace, and the game goes on. Only a raise in `initialize` stops the instance from being made.
- **Engine state comes through an explicit context**: `scene.game` gives settings, the renderer, display, audio, input, time and the scene stack. There are no global singletons.
- **State the game defines** is declared with the same `property` declarations as actors, so the data model checks, writes and migrates it. It reaches scenes through the flow's parameters and reaches spawned actors through theirs.
- **Rendering is managed.** Scripts describe what to draw through components (sprites, meshes, cameras, lights, text). The engine draws them. Ergonomic helpers are welcome, but scripts do no raw immediate-mode drawing.

### Ruby style: plain and obvious

Ruby in this project is written for a human to read at a glance. **Use no syntactic sugar by default.** Prefer the explicit, even painfully obvious form. These rules bind every Ruby file: engine, demos, plugins, tests and documentation examples. The tests of mruby's own language support (`tests/data/mruby`) are exempt, because they exist to prove the very forms these rules rule out; the runtime's Ruby formatter checks the rest, as `badger format --check` does (`ruby_style` tests).

- **Parentheses** around the arguments of every call that has them, and the parameters of every `def` that has them: `property(:speed, :float, default: 12.0)`, `scene.spawn("enemy", under: self)`, `def update(dt)`. A method without parameters is written `def ready`.
- **Conditionals:**
  - Use only `if`, `elsif`, `else` and `end`.
  - Don't use `unless`, statement modifiers (`x if y`), the ternary operator, or `and`, `or` and `not`; use `&&`, `||` and `!`.
  - Compare explicitly: `if count == 0`, `if target == nil`.
- **Loops:**
  - Use `while`, or `each do |name| ... end` with a named block parameter.
  - Don't use `{ }` blocks on one line, numbered or `it` parameters, `&:symbol` or `&method(...)`.
- **One step per statement.**
  - Name intermediate values instead of chaining `map`, `select` and `reduce`.
  - An explicit loop is better than a clever expression.
- **Assignment:**
  - Don't use `||=`, `&&=`, multiple assignment or the safe-navigation operator `&.`.
  - Refer to an object's own properties and methods through `self.`: `self.speed = 0.0`.
  - Keep private state in instance variables (`@cooldown`), set in `initialize` or `ready`.
- **Return:** a method whose value is used ends with an explicit `return`.
- **Literals:**
  - Write strings in double quotes.
  - Interpolate only plain names: `"#{name} has #{count}"`.
  - Don't use `%w`, `%i` or other percent literals.
- **Names:**
  - Use `snake_case` with whole words and no abbreviations.
  - A predicate ends in `?`.
  - `!` marks only the engine's explicit decisions, such as `consume!`.
- **Errors:** use `begin`, `rescue SpecificError => error` and `end`. Never write a bare `rescue`, and never use `rescue` as a modifier.
- **No metaprogramming** in games, demos or plugins:
  - not `send`, `public_send`, `method_missing`, `define_method`, `instance_variable_get` or `eval`;
  - no refinements, and no reopening of core or engine classes.
  - The engine's own declarations, `property` and `signal`, are defined in C.
- **Files:** one class per file, named after it (`ship.rb` holds `Ship`), loaded with `require` by its path from the project's root (`require("lib/ship")`). A tool's files follow decision 0011's layout: its constant follows its path under the project's namespace, and loading a file outside `main.rb` runs no code.
- **Comments** explain why, not what.

```ruby
class Turret < Badger::Actor
  property(:range, :float, default: 8.0, min: 0.0, doc: "How far it sees, in meters.")
  signal(:fired)

  def ready
    @cooldown = 0.0
  end

  def update(dt)
    @cooldown = @cooldown - dt
    if @cooldown > 0.0
      return
    end

    targets = self.scene.query(Damageable)
    targets.each do |target|
      if self.distance_to(target) <= self.range
        target.damage(10)
        self.emit(:fired, target)
        @cooldown = 1.0
        return
      end
    end
  end
end
```

### The cheat sheet

`docs/ruby-cheatsheet.md` lists the whole Ruby API on one page, as Raylib's cheat sheet does for its C API. It has one line for each method, with its arguments and what it returns, grouped by module.
- A change that adds, changes or removes a Ruby method updates the cheat sheet in the same pull request.
- A check compares it with the methods defined in C.

## The host (`badger`): a command line and a studio

`badger` is the host. It is a command line and a GUI, and both are front ends
of the runtime. Its logic is the runtime's `host` module (`badger/host.h`) and
its command registry (`badger/command.h`). The executable holds only its
`main` and its list of demos.

- **The command line comes first.** `badger new`, `badger run`, `badger test`,
  `badger build` and the rest do their whole job with no window, including
  when there is no terminal. See `docs/badger.md`.
- **The GUI is the studio, and it is a shell.** With no command, `badger`
  opens it. It runs demos today. Plugins extend it later.
- **One plugin, one job, done very well.** Planned plugins include an image
  editor, an actor studio, a level designer and a GUI designer. Each is
  self-contained.
- **Plugins talk only through files in agnostic formats**: images in PNG or
  BMP, sound in WAV, data in the engine's JSON formats (projects, scenes,
  actors, GUI layouts, input). The image editor writes bitmaps that any other
  plugin, or any game, reads.
- **A plugin is a project written in Ruby** on the Ruby API, registered with
  the studio through its registry and reloaded while the studio runs. It
  never calls another plugin's code.
- **A native plugin is written in C**, a static library linked into the
  host, found by the build under `plugins/` (decision 0042). It is a thin
  shell over a runtime API, and is replaced by building the host again;
  what reloads while the host runs is Ruby.
- **The studio is built like a game**, on the same runtime. Plugins and demos
  are scenes that the host gives pause, options, transitions and hot reload.
- **Every output has a code-first path**: a C or Ruby API, or a command-line
  tool.
- **Demos prove the runtime.** Each demo exercises one subsystem and carries
  an automated test: a fixed number of ticks with recorded input, then checks
  of its state and, where it draws, a golden image. Every demo is eventually
  an mruby project; the demos written in C are ported over time.

## Build, Tests and CI

- **Toolchain.** MSVC in C17 mode (`/std:c17 /W4 /WX`, plus `/fsanitize=address` for sanitizer builds) with CMake. CMake also builds the Linux (GCC/Clang) and macOS (Clang) implementations, so portability can't silently decay, and stops with an error on any other platform.
- **Windows CI generator.** Explicitly select `Visual Studio 18 2026` with the
  `x64` platform and MSVC. Build the generated Visual Studio projects through
  MSBuild for normal builds, standalone sanitizers, and external consumers.
  Keep this selection explicit in both CI workflows; local convenience presets
  may use other generators.
- **Build types.** Debug (symbols, no optimization, debug layers), sanitizer (standalone test binaries) and Release (optimized, stripped, no sanitizers).
- **Tests.** A small in-house test harness (no frameworks). It runs:
  - unit tests (strive for 80% source coverage or better);
  - integration tests for module startup and shutdown;
  - D3D12 tests on the WARP software adapter where it supports the feature under test, with golden-image comparisons and tolerances;
  - fixed-tick replay tests for gameplay;
  - tests that every "not implemented" default fails with a clear message.
  - leave escape hatches in order to test the game loop a specified number of frames.
- **CI.** Windows, Linux and macOS each build everything and run the full suite, their own platform adapter's tests included. Tests of a backend run where that backend exists: D3D12 on Windows.
- **Examples.** Every program under `examples/` builds twice in CI on each desktop platform: in this tree, and alone against the installed SDK, as an outside project would build it. Each carries its own tests, and a directory added under `examples/` is found without editing a list.
- Every interface, platform requirement and capability tier is documented under `docs/`.


## Releases and Distribution

Release exports are a product feature. Support idiomatic, polished distributions
as users expect from Unreal, Unity, and Godot, with initial export parity with
Unity on **Windows, macOS, and Linux**. An export may be a game, a multi-media
application, or a tool. A tool prefers one native executable, with its data
inside it or in a `.bpk` beside it (decision 0022). The static library is how
another C program takes the same runtime without the host. Browser and mobile
exports follow later; they must fit the same release model rather than becoming
separate projects.

### Desktop exports first

- **Windows:** a runnable program with the engine DLL and its data in an
  ordinary Windows distribution layout, delivered as a ZIP archive initially.
  Include an application icon and native executable version resources with
  product name, file description, company/publisher, copyright, file version,
  and product version. An installer may follow when needed.
- **Windows signing:** CMake creates a self-signed code-signing certificate
  programmatically on the first Windows configure and reuses that user's local
  identity on subsequent builds. Sign all project-owned executable, dynamic,
  and module library targets after linking, including tests and sanitizers.
  Provide controls to disable signing or select an existing certificate with
  its own subject/publisher identity. Keep generated private keys in the user's
  certificate store; export only public certificates and signing metadata.
  Verify signatures and invalid-signature rejection in CI and after packaging.
- **macOS:** a proper `.app` bundle with `Contents/MacOS`, `Contents/Resources`,
  bundled engine libraries under `Contents/Frameworks`, an application icon, and
  a complete `Info.plist`. Set the display name, executable, bundle identifier,
  semantic version, build version, copyright, minimum OS, and supported
  architectures. Distribute the bundle in an archive or native disk image while
  preserving bundle structure and executable permissions.
- **Linux:** a runnable executable with its engine shared library and its data,
  using relative runtime library paths. Include a desktop entry, application
  icons, and AppStream metadata suitable for desktop integration. Deliver a
  portable archive initially, preserving executable permissions and documenting
  supported architectures and the minimum runtime baseline.

Exports must run after extraction on a supported clean machine without the
source tree, developer SDKs, or a package manager. Bundle project-owned runtime
files and cooked assets in their platform-appropriate locations. Keep developer
tools, tests, build caches, and debug symbols out of the end-user distribution;
publish symbols separately when useful. Validate each exported artifact in CI,
including startup, asset lookup, and engine library discovery.

### Professional metadata and release identity

- Maintain three primary outputs: the `badger` executable (the studio, a GUI
  and a command line), the dynamic engine library, and the static engine
  library with public headers. Establish this
  consumption and distribution infrastructure before real engine development.
- CMake FetchContent is the primary source-consumption path for the dynamic
  library. Embedded builds default to libraries only, with no application,
  tests, or dependency downloads. Export clear CMake targets for both variants.
- Publish SDK artifacts containing dynamic and static libraries, public headers,
  and relocatable CMake package metadata for **both Debug and Release** on every
  desktop platform. Publish appropriate debug symbols with Debug SDKs.
- Every desktop platform's CI must invoke the installed dynamic library from
  Python through `ctypes`. Also compile, link, and run an independent trivial C17
  program against the installed static library, and test source consumption
  through CMake FetchContent. These checks gate releases.
- Use the author's GitHub alias, **`bluesentinelsec`**, for person, author,
  organization, company, publisher, and maintainer names in release metadata.
  This is a personal project; do not include Amazon or other work-organization
  branding, attribution, templates, or boilerplate.
- Use the actual project and application names for product metadata:
  **Tenacious Badger**, and engine and studio **badger**. Use stable
  application identifiers rooted in the personal identity, such as
  `io.github.bluesentinelsec.badger`, where the platform accepts that format.
- Populate applicable native metadata completely. Do not ship template values,
  placeholder publishers, missing icons, or generic executable descriptions.
- Derive versions from the root `VERSION` file and matching semantic-version
  release tags. Generate platform-specific version fields from that source;
  do not maintain competing version definitions.
- Publish named, versioned, architecture-specific artifacts through GitHub
  Releases, with release notes, checksums, and the Apache-2.0 license and project
  notices. Document the supported OS/runtime baseline and launch instructions.
- Build packaging with our own code and native platform tools, preserving the
  no-third-party-package rule and the explicit approval requirement for external
  dependencies or redistributables.

### Later export targets

After the desktop exports, add **web browser**, **Android**, and **iOS** exports
with the same metadata and release quality. Browser exports need a deployable web
bundle and proper web application metadata; Android needs platform-native app
packages (APK/AAB) and manifests; iOS needs an Xcode project/archive, a native app
bundle, platform metadata, and its normal distribution/signing workflow. Define
and test each target's runtime,
asset, and platform-interface contracts when that export is introduced.

## Engineering Standards

These C and workflow standards are binding for all project code.

### Compiler Behavior
- Enable the strongest practical warning set for each supported compiler, and treat warnings as errors in project-owned code and CI.
- Keep compiler-specific warning flags in compiler-specific build settings.
- Keep every source to what C++ takes as well as C: the project is C17 and is built as C, and CI builds and tests all of it as C++ as well, with MSVC, GCC and Clang ([what to write](docs/conventions.md#c-that-is-also-c)).
- Do not suppress a warning silently. If a warning is intentional, explain why and use the narrowest possible suppression; ask the user before suppressing a warning.
- Enable sanitizers when supported by the compiler. Sanitizer builds are intended for testing, so they should usually be standalone development binaries; release builds should not have sanitizer behavior.
- Debug builds must have debug symbols enabled and optimization disabled; release builds should be stripped with optimization enabled (-O3 is preferred when available).

### Variables
- Every variable must be initialized at declaration using zero-initialization (`{0}` or `{}`).
- For user-defined types, prefer a named constant or macro (e.g. `LIST_INIT`) that itself uses zero-initialization; fall back to an explicit `*_init()` function when the zero state is not valid.
- Never shadow variables; it causes confusion and possible scope errors.
- Apply and lean on const correctness.
- Use namespace prefixes for all public symbols (i.e. the `foo_` convention), since C doesn't support real namespaces like C++.

### Memory Allocation
- Initialize allocated objects before use. Use `calloc()` or zeroing only when an all-zero byte representation is valid for the object; otherwise, initialize through the type’s initializer function.
- Use arena allocation when the objects share a clear lifetime. Document or make ownership and reset rules explicit; arena allocation does not remove the need to initialize objects or respect their lifetimes.
- Allocation failures are typically beyond the control of the application; use fail-fast allocation wrappers that check centrally and terminate gracefully to minimize allocation failure checks.
- Use `NULL` only to represent an explicitly optional or absent value. Establish non-null invariants for required pointers at API boundaries, then rely on those invariants internally.

### Error Handling
- Favor `goto` for centralized error handling and cleanup.

### Bounds and Sizes
- Pass buffers together with their lengths; do not rely on a pointer alone to communicate how much memory is valid.
- Use `size_t` for object sizes and array indexes. Check indexes against the relevant length before access, and check size arithmetic for overflow before allocating or computing offsets.

### Testing
- Favor test-driven development: write a focused test for the expected behavior before or alongside its implementation, then keep the test as a regression check.
- Tests should document intent: state specifically what is being checked and why. This can be helpful when deciding whether to deprecate or update a failing test.
- Treat automated tests as essential evidence of correctness. Unit-test business rules and edge cases; use integration tests to check that modules work together.
- Keep tests repeatable and independent of execution order.
- Test a rule where no device is needed: on a fixture, the null backend or fed events, with no window and no GPU. A capability that can be tested only by launching the studio is not tested.
- Test a command, a tool or a service in the process that tests it, by calling its entry with arguments and streams, before any test that spawns it.

### Design Principles
- Give each module one clear responsibility. Keep unrelated behavior out of the same module, and make module boundaries visible in the public API.
- Design stable APIs so new behavior can often be added through new implementations or adapters, rather than by repeatedly modifying established code.
- Apply SOLID deliberately. Treat the Single Responsibility Principle and Open/Closed Principle as mandatory design constraints: give each module one cohesive responsibility, and structure variable behavior so new implementations can be added behind stable interfaces without rewriting established core logic.
- In C, use cohesive modules, opaque types, function tables, and callbacks where they help enforce these constraints.

### Architecture
- Keep core business rules independent of presentation, operating-system, and storage details. Make dependencies point from outer layers toward the core, using interfaces or function tables where the core needs an external capability.
- Isolate platform-specific behavior behind narrow, clearly named platform adapters. Keep each platform’s implementation and build configuration in an explicit, easy-to-find location; select the correct adapter through the build system rather than scattering platform checks throughout shared code.
- Make platform support actionable for both developers and users: document each platform’s required files, dependencies, build steps, and runtime requirements. If a platform or required feature is unsupported, report that clearly and explain the next step.
- Organize the program around three distinct concerns:
  - **Data model:** domain types, state, and invariants.
  - **Business logic:** rules and operations that act on the data model.
  - **Presentation/view:** CLI, GUI, or other front ends that collect input and display results; keep domain rules out of this layer.
- Expose reusable business logic through a library API. Build it as a static library, shared library, or both according to the project’s deployment needs; keep CLI and GUI front ends as separate consumers of that API.

### Formatting
- Format C code with the project’s committed `clang-format` configuration. Run the formatter before review and enforce consistent formatting in CI.

### Public API Documentation
- Document every public function, type, macro, and global symbol; use Doxygen-compatible comments.
- For public functions, document parameters, return values, ownership and lifetime, valid inputs, and error behavior where applicable.
- Every public function's comment answers the same questions: its purpose, its parameters, what it returns, how it fails, its threading contract, who owns what it takes and gives, how long that lasts, and what must be true before the call. A function of one layer names its counterpart in the other. The aim is every public function, and a check enforces whatever a check can.
- Every major subsystem has a minimal example, and where it has two layers, one of each. Common tasks are found from a cheat sheet of the C API, as the Ruby API has.
- Document programmer intent for particularly important functions, functions that may be a frequent source of change, and code that is likely to violate the principle of least surprise.

### Package Dependencies
- In my C projects, avoid importing any third-party libraries; rolling and maintaining our own libraries is easier than ever before because of agentic coding. Never import a library without explicit approval from the user.
- Ask the user for approval before fetching and installing any external dependencies.

### Ownership and Lifetimes
- Make ownership explicit for every resource: document who creates it, who releases it, and how long borrowed pointers remain valid.
- Do not retain or return pointers to objects whose lifetime is ending. Do not access an object after it has been freed or its owning arena has been reset.
- Give each resource one clear owner where practical; use borrowing for temporary access.

### Integer and Expression Safety
- Do not rely on signed integer overflow or invalid shifts. Check arithmetic before it can overflow or underflow, divide by zero, or produce an invalid shift count.
- Use `size_t` for sizes and indexes, and fixed-width integer types when a representation must have a specified width. Check conversions when values cross those domains.
- Use `assert()` for internal invariants, not for validating external input or handling runtime failures; assertions may be disabled in release builds.

### Error Contracts
- Give each fallible function a clear, consistent way to report failure. Document which outputs are valid on success and failure, and handle or propagate every failure result.
- A failure tells its caller what failed, why, and what to do next. A function that can fail for more than one reason says which; a log line is never the only report of an error, and no failure is swallowed.
- Keep cleanup centralized, using the established `goto` cleanup pattern where it fits.

### Concurrency
- If code is accessed by multiple threads, protect shared mutable state with C atomics or synchronization primitives. Do not use `volatile` as a substitute for synchronization.

### Git Workflow
- Submit code changes through a feature branch and pull request; do not commit directly to `main`, even in solo projects.
- Most projects leverage gh for interacting with GitHub, such as creating PRs and querying CI logs.
- Follow the repository’s established branching model. In larger projects that use Git Flow, use its defined branches and release process.
- Prefer squash-merging pull requests into `main`, so each merged PR becomes one focused commit. Keep the PR’s commits and review activity visible until it is merged.
- Keep issue tickets in sync with pull requests. Before starting planned work, find its issue, or open one if none exists. Name the issue a pull request completes with a closing keyword in the PR description (`Closes #12`), so merging closes the issue. When a pull request covers only part of an issue, reference it without a closing keyword (`Part of #12`) and record on the issue what remains. Open a new issue for follow-up work that a pull request discovers but does not do. After a merge, confirm that the issue closed and that no open issue describes work that is already done.

### Commit and History Hygiene
- Commit messages should state the problem that motivated the change; the intent of the change needs to be clear and explicit. Focus on the behavioral changes that result. Do not regurgitate implementation details; that is what the source code is for.
- Do not force-push or rewrite commits that have been pushed to a shared branch. Add a follow-up commit instead; ask before any operation that would rewrite published history.
- Before committing, inspect the working tree and staged diff. Stage only files relevant to the change; do not blindly stage all files.
- Before committing, make sure neither code, comments, nor commit messages contain overly tactical information; comments and documentation should generally be stable until invalidated by later changes or conditions.

### Protecting Existing Work
- Preserve pre-existing working-tree changes. Do not discard, overwrite, reset, clean, or stash them without permission.
- Before merging or rebasing, inspect the branch state and resolve conflicts without dropping unrelated work.
- Give each pull request a clear summary, rationale, and validation notes. Keep it small enough to review, and report any known gaps.

### Version Hygiene
- Follow semantic versioning (non-negotiable).
- During initial development, start versions at 0.1.0. Increment only the minor version to reflect new features, and the patch version for bug fixes or trivial changes. The app will stay on 0.x.x until the author indicates the app is ready for 1.0.0.
- App versions should be defined in ONE location to avoid version drift.
- Before 1.0.0, a breaking change to a public API is an ordinary change (principle 16): make it when it makes the API better, move every caller in the same pull request, keep no alias or shim for the old form, and say in the release notes what changed and what to write instead. It increments the minor version, as a feature does.

### Clarity and Explicitness
- Optimize for code that a human can understand quickly, not for the fewest lines. Keep functions focused on one task and short enough to follow without jumping across unrelated logic.
- Use descriptive names that express purpose. Prefer positive, direct conditions over hard-to-parse negations or abbreviations.
- Write one meaningful operation per statement. Avoid hidden side effects, chained assignments, comma expressions, nested ternaries, and other compact constructs that make control flow harder to see.
- Always use braces around `if`, `else`, and loop bodies, even when the body contains one statement. In `switch` statements, make fallthrough explicit and intentional.
- Prefer straightforward control flow. Use guard clauses to reduce nesting where they preserve clear cleanup and error-handling paths.
- Flatten nested branches.
- Name meaningful constants instead of embedding unexplained values in expressions.
- Use comments to explain intent, constraints, or non-obvious decisions; do not use comments to narrate code that is already clear (with possible exceptions for public symbols/functions).
- **Write only comments that last.** A comment states what stays true of the code: why it is so, what it relies on, what would break it. It says nothing of the change being made, the pull request it belongs to, what the code used to be, or what is planned; that belongs in the commit message, the pull request, an issue or `docs/status.md`. A comment that would be wrong or pointless once the task at hand is done is not written.
- Prefer functions over function-like macros for behavior. Use macros when the C language or build configuration calls for them, and keep their effects obvious.

## Agent Working Agreement

Work on this project passes between many agents and sessions. These rules keep each handoff lossless.

### Before starting

- Read this file, then [`docs/status.md`](docs/status.md) for what exists, the relevant `docs/*.md`, and [`docs/decisions/`](docs/decisions/) for what the author has decided. Do not decide again what a record has settled. A change to a decision needs the author, and a new record.
- Find the issue for the work, or open one. Every pull request names its issue.

### Recording what you learn

- **An author's decision becomes a record** in `docs/decisions/NNNN-short-title.md`, in the same pull request that acts on it: the date, the decision, the reason and what it rules out. A decision that lives only in a chat, an issue comment or an agent's memory will be lost.
- **This file holds principles only.** What is built, what is partly built and what is missing goes in `docs/status.md`, updated by the pull request that changes it.
- **Known gaps become issues before the merge.** A gap named only in a pull request's body will be lost.
- **Every new term is a glossary term.** Use the glossary's words, each with one meaning. A new concept gets an entry.

### Pull requests

- One focused change, with a summary, the rationale, the validation and the known gaps. The body ends with `Closes #N` or `Part of #N`.
- **A change to a public API says three things:** which layer each new function is of and what its counterpart is, which [library benchmark](#the-library-benchmarks) it serves, and what it breaks, with what a caller writes instead. It updates the scorecard's row when it changes how a benchmark stands.
- **Stacked pull requests:**
  - Branch each one from its parent, and bring changes in with merges, never rebases.
  - Once a parent is squash-merged, its child conflicts with `main`. Where `main`'s copy of a conflicting file equals the parent's tip, take the child's side.
- **Before a merge**, check whether `main` has moved since the pull request's CI ran, in the same files. If it has, merge `main` in and test again.

### Validation ladder

A pull request's body says which rungs it climbed:

1. **Local:** the MSVC build and the tests that cover the change.
2. **Other platforms, quickly:** when the author has given access to machines on the local network (Linux, macOS, and the Steam Deck for Windows builds under Proton), build and test there before relying on CI. Their addresses are given by the author, never committed.
3. **CI:** the full suite, sanitizers, analyzers and coverage on every platform. A pull request is ready only when CI is green, or every red check is a known, tracked flake.

### Hardware safety

Tests and agents may run on the author's real devices.

- **Rumble:** never without saying so first, and then one pulse of at most 250 ms at low strength.
- **Sound:** no louder than -30 dBFS, and for at most 0.5 s.
- **Shared machines:**
  - Don't install packages, use `sudo` or add containers without the author's approval.
  - Leave every machine's disk with room to spare: the Steam Deck keeps at least 15 GB free.
  - Remove your build folders when the work merges.

### Glossary

| Term | Meaning |
| --- | --- |
| Project | One of four kinds (`app`, `tool`, `library`, `plugin`): its `project.json`, and the code and content that kind holds (decision 0010) |
| Language (of a project) | What a project is written in, which its manifest says: C unless it says otherwise, C++ or Ruby (decisions 0056 and 0057) |
| Engine (of a project) | The runtime's source, or an installed runtime, that a project in C is built with: what `engine` in its manifest names, or `--engine` for one build (decision 0059) |
| `latest` | The branch of this repository that stands for the newest release, moved by the release job: what a project fetches unless it names another |
| Upgrade | To move a project to a newer engine, which happens only when it is asked for: `badger upgrade` |
| Template (of a project) | A file under `src/project/templates`, which `badger new` writes to a new project with its values filled in |
| App | A project with a window: a desktop application, which `badger new` makes unless told otherwise, or a game |
| Tool | A project that is a command-line program: `main(args)` at the root (decision 0011). A daemon is a tool that runs until it is stopped |
| Library | One importable part of a package: a Ruby entry file, or a native module and its CMake target. Also the kind of project a package is (`library`) |
| Daemon | A tool that runs until it is stopped. The same project type as a command-line tool |
| Scene | A tree of actors, loaded from a scene file; scenes stack, and a project's flow moves between them |
| Actor | A node of a scene, with an ID, children and components |
| Component | Data on an actor, of a type in the registry (`transform`, `sprite`, `script`) |
| Behavior | Code that runs for each component of one type in a running scene, as a table of lifecycle functions |
| Prefab | A scene placed inside another scene, with overrides |
| Flow | A project's moves between scenes, on events and timeouts, each with its transition |
| Registry | A table that accepts entries at build time and at run time, and can replace them |
| Plugin | A self-contained tool of the studio, written in Ruby or in C, that exchanges files with other tools |
| Native plugin | A plugin written in C: a static library linked into the host, described by a `tb_host_plugin` with its ABI and its host scene (decision 0042) |
| Demo | A project the studio runs to prove one subsystem, with an automated test |
| Host scene | What the host runs: a table of lifecycle functions registered with it (`tb_host_scene`), a demo today and a plugin later; not a scene of actors, though it may load one |
| Manifest | A project's `project.json`: the single source of truth for its name, type, version, features, dependencies and metadata (decision 0010) |
| Command | An entry of a program's registry of commands, run as `badger <command> <arguments>...` (`badger/command.h`) |
| Module path | A package's name and where it is fetched from, as Go's modules have it: `github.com/user/name` |
| Version-control backend | A version-control system's table of operations, chosen by name (`badger/vcs.h`): git, or none |
| Forge | A service that hosts repositories, as a table of operations (`badger/forge.h`): GitHub, through the user's own `gh` |
| Entry point | A tool's one `main.rb`, at its root, defining `main(args)`; thin, untested, the only file whose loading runs code (decision 0011) |
| `internal/` | A directory of code private to the directory that holds it: only code inside that directory may require it, as in Go (decision 0011) |
| Test file | A `*_test.rb` beside the code it tests, anywhere in a project, whose classes under `Badger::Test` `badger test` runs (decision 0011) |
| Doc comment | The `#` lines directly above a Ruby declaration, with no blank line between, whose first sentence is its summary; plain prose, without tags (decision 0012) |
| Exported | Of a declaration: one another project may use, being public, outside `internal/`, and in `main.rb` or `lib/`; what `badger doc` shows unless asked for more |
| Primitive | A low-level API that does what it is told, reports what happened and decides nothing for its caller; what an opinionated high-level API is built from (decision 0030) |
| Joystick | A gamepad's device as its numbered buttons, axes and hats, before anything says which is which |
| Mapping | A line of text that says which of a joystick's buttons, axes and hats are which of the gamepad layout's, for one device, in the format of SDL's database (decision 0029) |
| Awaited player | A player whose gamepad went while they played with it, for whom the game loop pauses until they press something |
| Primitive layer | The primitives of an API: fast, without opinion, each usable alone (principle 10) |
| Productivity layer | The opinionated level of an API, built from its primitive layer, which does what a finished program is expected to do (principle 10) |
| Application profile | A named set of defaults for one kind of program, in a registry: `desktop`, `game`, `web`, `mobile`, `console`, `console_gui` (decision 0031) |
| Stub | A profile or a backend whose contract, defaults and tests exist, and whose running is a "not implemented" failure on every platform today |
| Simulated profile | A profile run in a desktop window of its shape, with its policy, on a platform that does not implement it |
| Design resolution | The size, in units, an application is laid out for, which the display policy fits to a frame |
| Orientation | Whether a frame, or a design, is wider than tall (landscape) or taller than wide (portrait); an application permits a set of them |
| Appearance | Whether a GUI is drawn light or dark; a look has one theme for each |
| Look | A named family of themes, with a light and a dark appearance: the engine's own, after Apple's, and Solarized |
| Surface | A widget that gives the renderer a rectangle to draw a 3D scene in |
| Native module | C code that extends the runtime, described by one descriptor and taken statically or dynamically by the same contract (decision 0033) |
| Console GUI | A GUI of cells in a terminal, as curses makes |
| Timer | A function a GUI calls from its update, once after a time or again and again, as Tk's `after` does: how a panel does a little work each update |
| Overlay | What is painted, or laid out as widgets, over a surface's scene: an outline, a handle, a gizmo; the mouse is the surface's wherever no widget of it is |
| Inspector | A panel of rows, a label and an editor each, built from a table of an object's fields |
| History | The actions a user did in a tool, to take back and to make again: its undo (`badger/history.h`) |
| Role | What a widget is, whatever it looks like: a button, a text field, a list; what assistive technology and tests know it by |
| Shift | The units a widget is drawn from where its grid places it, which the mouse follows and layout does not |
| Ease | The curve by which an animation's time becomes its progress |
| Transition | The seconds a style's colors take to follow a change of state; also one screen giving way to another |
| Data source | The rows or items an application holds, given to a widget as a few functions it calls for what it draws: the widget copies none of them, and makes no widget for one |
| Dock | A container whose user arranges its panels: in groups of tabs, split across and down, or floating |
| Panel | A widget a dock holds, with an id a workspace names it by, a title, and a tab |
| Workspace | A dock's arrangement as data: which panel is where, in a versioned JSON file, kept between runs |
| Library benchmark | An acceptance criterion of the library itself, of API quality, productivity or capability, passed by a test; not a performance benchmark, which `tb_bench` times |
| Scorecard | `docs/library-benchmarks.md`: each library benchmark, what proves it, and how it stands |
| Example | A program under `examples/` that consumes the library as an outside project does, built in this tree and alone against an installed SDK; never a demo, which the studio runs |
| Reference application | The example that proves a profile's capability benchmark: a console utility, a daemon, a desktop application, a console GUI, a 2D game, a 3D game |
| Independent consumer | A program outside this tree that uses the library through its public headers alone, without the host, the studio or Ruby |
| Prerequisite | What a caller must have made or started before a call, which the call's documentation names; a primitive has no other |
| Escape hatch | The way one default of the productivity layer is replaced by a caller's own code while every other stays |
| General productivity | What the productivity layer does for any program: lifecycle, configuration, background work, layout, resources, errors |
| Domain productivity | What the productivity layer does because it knows games: actions, pads and their players, fixed ticks, saved games, game menus; never a prerequisite of general productivity |
| Maturity | Whether a public API is experimental, stable or deprecated; all are experimental until 1.0.0 |
| Breaking change | A change after which a correct caller of a public API no longer builds or no longer behaves the same; ordinary before 1.0.0 |
| Highlighter | A function of an application's that a text box or an edit buffer asks for the ranges of its text in view drawn in styles of their own |
| File browser | A widget that shows a directory's entries as a list or as icons, read a part an update |
| File dialog | A file browser shown modally to open a file, save one, or choose a folder; drawn by the engine, never the operating system's |
| Radial indicator | A ring filled round as far as a value is to its maximum: a cooldown, a charge |
| Toast | A notice that comes, stays a while and goes by itself, in a place for toasts, never taking input |
| Card | A tooltip that holds widgets, filled for the widget it is shown for: an item's |
| Carry | To drag without a mouse: what is picked up is over the widget with the focus, and Accept puts it down |
| Shutdown request | The system, or the program itself, asking a program to stop: an interrupt, a termination, a hang-up, a session's end |
| Cancellation token | What long work asks to learn that it should stop; cancelled with a reason, and with it every token made from it |
| Standard stream | The process's standard input, output or error, opened as a stream |
| Discarded | Of a standard stream: one whose output nothing can read, as a program started from a desktop has |
| Program (of a demo) | A demo built a second time as one executable that carries its files and needs nothing beside it |
| Progress line | One line on a terminal, redrawn in place, that says how far long work is, how fast, and how long is left |
| ABI version | The one number, `TB_ABI_VERSION`, that grows when something built before could no longer run soundly with the library; a consumer and a native module compare it |
| Shader library | A backend's compiled engine shaders, `Shaders/<backend>.tbsl`, which a program that draws carries beside its executable |
| Symbol list | `docs/api-symbols.txt`: every function the public headers export, kept so that a change to the interface is a line of a diff |
| Clipboard format | The name, a MIME type, that content on the clipboard is offered and asked for by |
| Primary selection | X11's and Wayland's second clipboard, which holds what is selected and is pasted by the middle mouse button |
| Clipboard functions | The two functions, read and write, by which a GUI is handed a clipboard that is not its own |
| Sprite player | A value that keeps one animation's time, moved on by the seconds its caller gives |
| Marked frame | A frame of a sheet whose showing a sprite player reports, such as the frame a foot lands in |
| Dead zone | Of a camera: the rectangle around its position in which its target moves without the camera following |
| Contact | How two shapes overlap, as the normal, depth and point of the shortest move that parts them |
| Sweep | Where a box moving in a straight line first meets something, as the share of its motion made |
| One-way tile | A tile landed on from above and passed every other way |
| Broad phase | What finds which boxes are near which, before a narrow phase tests them exactly |
| Move and slide | The kinematic step that moves a box as far as it goes and slides the rest of its motion along what it met |
| Fingerprint | Of an input: a number that stands for what its keys mean, by which a recording is matched to an input |
| Cover | Of a fade: how far its color covers what is under it, from 0 to 1 |
| Audio facade | The productivity layer of sound (`badger/audio.h`): a device, a mixer, a cache of sounds and the music, opened in one call |
| Stream (of the mixer) | A ring of frames one thread feeds while one voice plays it, at a sample rate of its own |
| Underrun | A voice finding its stream empty before its feeder said it ended: a gap that is heard, and counted |
| Silent | Of an audio facade: with no device, its sounds playing and ending as time passes, and nothing heard |
| Decoder | A table of functions by which the audio facade reads one sound format, whole or a part at a time |
| Save store | A place of named slots, each a file of the caller's bytes behind a header, written in one step with a backup |
| Slot | A named place for one save in a save store, with its backup |
| Autosave rotation | The few slots an autosave goes round, always writing over the oldest |
| Member | A member of a C structure as a row of a table: its name, kind, offset, size, count, range, default and documentation |
| Watch | One directory, or one directory and all beneath it, whose changes the system records as events |
| Overflow | An event that says changes were lost and the directory must be scanned again |
| Watcher | A watch that reports one settled change for a burst of events about one path |
| Quiet period | How long a path must have had no event before its change is reported |
| Followed file | A settings file that is loaded again, whole or not at all, when it changes |
| Outcome | How a job ended (succeeded, failed, cancelled) and a value, written for whoever waits |
| Repeating job | A job with an interval, unfinished until it is cancelled or reports |
| Pending limit | The most unfinished jobs a scheduler holds |
| Field (of a log record) | A key and a text, integer, number or boolean value beside the message |
| Formatter | How a handler turns a record into a line |
| Rotation | Closing a log file, renaming the kept files up a number, and opening a new one |
| Kept file | A rotated log file beside the live one, `name.1` the newest |
| Baseline | What `tb_bench --json` printed on one machine, in a file outside the repository, that a later build on that machine is compared with |
| Reference case | The case of a benchmark group the others are compared with: the native call, or the primitive |
| Native rival | The system's own call doing the work of a benchmark case, measured in turn with the engine's primitive that wraps it |
| Workload at scale | A benchmark of a whole workload at a size the library benchmarks name, run by `tb_bench --scale` and left out of a default run |
| Overhead | How much more an operation cost a case than its reference's, as the middle of their ratios round by round |
| Noise | How far a measurement moved for no reason of the code: between rounds of one build, or between a round's middle and fastest runs |
| Finding | What the reference check reports of one function: a question its comment does not answer |
| Ratchet | A baseline of findings per header that a check lets go down and never up, and fails on when it is out of date |
| Handle | A value that names a thing its module keeps, safe to copy, stale once the thing is gone; its type's comment calls it one |
| C cheat sheet | `docs/c-cheatsheet.md`: every public C function on one page, written from the headers |
| Game menus | The productivity layer of a game's menus (`badger/game_menus.h`): a main menu, a pause menu, the options, the lists of saves and the reconnect prompt, made in one call |
| Screen (of the menus) | One of the menus' widgets shown alone and modally: main, pause, options, load, save |
| Reconnect prompt | What is shown over everything while the loop awaits a player whose gamepad went, naming the player and what to press |
| Custom item | An item of a game's own in the main or the pause menu: a name, a title, an order and a function |
| Strings table | The menus' text by number, which a game replaces entry by entry; a missing entry is the engine's own |
| Save slot (of the menus) | One of `slot-1` to `slot-N`, which the save screen lists in order whether or not it holds a save |
| Subsystem's allocator | The allocator a subsystem is given when it is made, used for everything it allocates for itself and inherited by what it makes |
| Counting allocator | The test allocator that checks the owner, size and alignment of every block it is handed back, and counts what a subsystem took |
| Package | A directory with a `library` manifest, versioned as a whole by git tags and named by its module path; one repository holds one or several (decision 0036) |
| Lock file | `badger.lock`: every package of a build pinned to a commit and a checksum of its source |
| Minimal version selection | Go's resolution: each package gets the highest version anything in the build asks for, with no solver |
| Retraction | A later version's manifest naming versions not to use, since a decentralized release cannot be deleted |
| Vendoring | Copying every dependency into the project, so that its builds never touch the network |
| Native library | A name a script requires and the C function that defines its Ruby classes, held in a `tb_script_libraries` registry |
| Import name | The name a library is required by: its package's module path, or that path and the library's name |
| Text | A length and a pointer to bytes that do not change, `tb_text`: a view that borrows, needs no terminator and is cut without copying |
| Text builder | A string that grows as it is written, `tb_text_builder`: always terminated, and handed over as a text or a C string |
| Splitter | A value that holds what is left of a text being split, giving the next part between separators as a view |
| Scalar reference | The plain loop, a byte or a scalar at a time, that a fast path is tested against and measured beside |
| Kernel | The form of an operation for one kind of processor, SSE2, NEON or portable C, chosen by the build |
| Lane | One of the four pixels or vertices the software renderer runs a shader for at once |
| Pattern (regular expression) | A regular expression compiled once into an immutable `tb_regex`, which any number of threads match with |
| Matcher | The state one thread matches a pattern in, `tb_regex_matcher`: made once, reused for every search, allocating nothing once warm |
| Span | A match or a group as the byte offsets of its start and end in the caller's text; `TB_REGEX_NO_MATCH` for a group that did not take part |
| Pike VM | A matcher that follows every way through a pattern at once, a character at a time, with at most one thread at each instruction: time linear in the text |
| Leftmost-first | The rule for which match is found: the one that begins earliest, and of those, the one a backtracking matcher would find first |
| Prefilter | What lets a search skip text no match can begin in: a literal found by the string library, or the bytes every match begins with |
| Case fold | Unicode's simple mapping of a character to the one its case-insensitive matches share; its orbit is every character that maps to the same |
| Edit buffer | Text a user types, edited at a cursor, with a kill ring, undo and redo, and the change since it was drawn (`badger/edit_buffer.h`); it knows no terminal or window |
| Kill ring | The texts an edit buffer's kills deleted and kept, the newest first, which a yank puts back and a yank-pop goes round |
| Change (of an edit buffer) | The range of the old text and of the new between which bytes may differ since a front end last drew, and whether the cursor moved |
| Line history | The lines a user entered in a shell or a REPL, to recall and to search (`badger/line_history.h`); not a tool's undo, which is a history |
| Incremental search | A search of the line history whose match follows its query as it is typed, a step of which can be taken back: Ctrl+R |
| Keystroke | A key pressed with its modifiers, as a value, whatever sent it; written as text `C-x`, `M-Backspace` |
| Keymap | A table of sequences of keystrokes bound to actions, fed a key at a time (`badger/keymap.h`) |
| Action (of a keymap) | A named function with a description that a sequence of keystrokes is bound to: `kill-line`, `complete` |
| Completion | The candidates for the word at a cursor, from sources, matched, ranked and chosen among, and the object that keeps them (`badger/completion.h`) |
| Completion source | A function a program registers that adds candidates for a word, with their descriptions and tags |
| Edit context | An edit buffer joined to a line history and a completion, which the standard actions of a line editor act on (`badger/edit_actions.h`) |
| Signal (of an edit context) | What an action asks its front end to do, since it draws nothing: take the entry, ring, list the candidates, clear the screen |
| Session (of a script state) | Entries of Ruby evaluated one after another at a state's top level, the locals one assigns kept for the next, and read without running them: whether one is whole, its tokens, the names in reach (`tb_script_session`) |
| Entry | What a user types into a REPL and takes with Enter: a line of Ruby or several, or a command |
| Entry status | Whether an entry is whole, wants more lines, or is wrong whatever follows, as the parser says |
| REPL command | An entry beginning with a dot that the REPL answers itself, never Ruby: `.help`, `.ls`, `.exit` |
| Token kind | What a part of an entry is to Ruby's tokenizer, for colors: a keyword, a constant, a number, a string, a symbol, a regular expression, a variable, a comment |
| Interrupt (of a script state) | A request, from any thread, that the Ruby running in a state stop: it raises `Interrupt`, an `Exception` and no `StandardError`, at its next loop's turn or block or method entry (`tb_script_interrupt()`) |
| Window keys | A window's key events and the text it types, made keystrokes once a press (`badger/window_keys.h`) |
| REPL view | The Ruby REPL as a widget of a GUI, a transcript over an input, its entries run on a thread of its own (`badger/ruby_repl_view.h`) |
| Transcript | What a REPL view shows of a session: each entry after its prompts, what it printed and its value or error, in a read-only text box |
| Type-ahead | Keys typed while an entry runs, kept and typed once it ends, as a terminal keeps them |
| Model | A 3D model in memory: meshes, materials, images, nodes, skins and clips, read from a file and knowing nothing of the GPU (`badger/model.h`) |
| Render model | A model made for drawing: its meshes, textures and materials on the GPU, posed by its clips (`badger/render_model.h`) |
| Alpha cutoff | The alpha below which a material has nothing: how leaves and grates are cut out of a texture |
| Panorama | An image of light of every way about a place, the compass across and up to down (equirectangular) (`badger/hdr.h`) |
| Image of light | Pixels of linear color with no upper limit, as a Radiance HDR file holds: `tb_hdr` |
| Node (of a model) | A place in a model's hierarchy, with a mesh or none; the joint of the same index in the model's skeleton |
| Object (of a frame) | What a caller names draws by, a number kept from frame to frame, so that the renderer matches them with the last frame's |
| Cascade | One of the parts of the sun's shadow map, each covering a farther and deeper slice of the view |
| Particle | One of many small pictures that face the camera and together are smoke, fire or dust; an effect gives birth to them, moves them and lets them die (`badger/particles.h`) |
| Decal | A material projected on the surfaces in a box, before they are lit: a bullet hole, a stain, a sign (`badger/decals.h`) |
| Mark | A decal that a program keeps for a time, which fades and makes room for newer ones |
| Fog cell | One of the cells the view is cut in to light fog: so many right, down and away from the camera, each lit once a frame |
| Shadow tile | A square of the texture that point and spot lights' shadow maps share: one for a spot, six for a point light, drawn again only when what it shows has changed |
| Upscaler | What makes a frame of the output's size from one drawn smaller and those before it: the renderer's own, or a `tb_upscaler` it is given |
| Native object | The graphics API's own object behind an RHI handle, given by `badger/rhi_native.h` |
| Acceleration structure | What the GPU traces rays through: a bottom one of a mesh's triangles, or a top one of bottom ones placed in a scene (`badger/rhi_rays.h`) |
| Ray query | A ray a shader of any stage traces itself, and reads the answer of; the engine's only way to trace |
| Hybrid (lighting mode) | The raster mode's G-buffer lit with effects that rays trace: shadows, reflections and bounced light, each on or off by itself |
| Picture | What a lens does to a scene's light on its way to the screen, as its game wants it to look (`badger/picture.h`) |
| Motion blur | What moves drawn along the way it went while the shutter was open (`tb_picture::shutter`) |
| Batch | Draws of a frame that differ only in where they are, which one instanced call draws |
| Culling | Leaving out of a view, the camera's or a light's, what is outside of it |
| Level of detail | A mesh in fewer triangles, drawn where it is too far away to tell (`badger/mesh_levels.h`) |
| Error (of a level of detail) | How far what a level shows is from what the full mesh does, as a length in the mesh's space |
| Block (of a texture) | 4 by 4 texels compressed into 16 bytes, which a GPU samples as they are (`badger/block_compression.h`) |
| Depth of field | How near and far of what a lens is focused on is sharp; what is not is spread over a disc (`tb_picture::aperture`, `tb_picture::focus`) |
| Aperture | How wide a lens is open, in millimeters: the wider, the less of a scene is sharp |
| Reach (of a blur) | How far a blur spreads a pixel each way |
| Shutter | What a picture's motion blur is given: the seconds that a camera sees a frame for, whatever the frame rate |
| Bloom | The glow about what is bright: the share of every light that a lens spreads over the picture |
| Exposure | How bright a scene is shown, in stops: a number, or, automatic, found from the scene as a camera finds it (`tb_renderer_set_exposure()`) |
| Stop | Twice the light, or half of it: the unit of exposure |
| Ambient occlusion | How much of the sky's light the scene around a surface keeps from it, found in the depth buffer |
| Reflections of the screen | What a smooth surface reflects of what is in view, found by following a ray across the depth buffer, without ray tracing |
| Bounced light | Light that reaches a surface from other surfaces and from the sky, not straight from a lamp |
| Denoiser | What makes a picture of a ray or a few a pixel, by keeping what the last frames found and filtering with the neighbors |
| Latency reducer | A vendor's library that decides when a frame begins, so that it shows newer input, in place of the engine's own pacing (`badger/latency.h`) |
| Generated frame | A frame shown between two rendered ones, made from them on the GPU, with no input of its own |
| Frame generator | What makes generated frames, a vendor's library behind a table of functions the renderer is given (`badger/frame_generator.h`) |
| Graphics preset | One choice that sets a frame rate to hold and what to draw with to hold it: performance, balanced, quality. A menu shows it to players as the profile; not a renderer's profile, nor an application's |
| Dynamic resolution | Drawing the scene smaller while the GPU is too slow to hold a frame rate, and larger again once there is room |
| Resting | Of a frame generator: kept and making nothing, as in a pause or while the window changes |
| Interface opacity | How far the canvas covers each pixel of a frame, from 0 to 1, by which a frame generator keeps text and menus still |
| High dynamic range | Of a frame shown: with highlights brighter than the white of the interface, on a display that can |
| Flash (of a picture) | A rise and a fall of a tenth of white's luminance or more, or a change to a saturated red and back, as WCAG counts them |
| Paper white | The brightness, in nits, that the interface's white is shown at in high dynamic range |
| Starved | Of a GPU: having nothing to do as a frame's work arrives |
| Envelope | How a sound rises, falls, is held and ends, as a signal from 0 to 1 |
| Ramp | A value on its way to another in a straight line, so that a change does not click |
| Low-frequency oscillator | A wave too slow to hear, which moves a parameter of a sound |
| Fold back | Of a tone above half the sample rate: to be heard as another below it, which is aliasing |
| Transmission | How much of the light a surface does not reflect goes through its material, bent, blurred and tinted: glass, water |
| Detail normals | A second layer of a material's normals, with texture coordinates of their own |
| Live directory | A directory of a project that its program reads where it is, in a build for development, in place of a packed copy |
| Carried files | The files that belong to a program, wherever its build put them: inside it, beside it, or in live directories (`tb_vfs_archive`) |
| Release (of a project) | A version of a project published with its packages, made from a tag that `badger release` pushes |
| Motion (of a pixel) | How far what a pixel shows has moved since the last frame, in the scene's texture coordinates, written with the G-buffer |
| Score | A piece of music as MusicXML holds it, its parts first (partwise) or its measures first (timewise) |
| Schema (of MusicXML) | The W3C's definition of which elements, attributes and values a score may have and in what order, kept here as generated tables |
| Mark (of a score) | Something said between the notes of a part: a repeat, a jump, a tempo, a rehearsal letter (`tb_musicxml_mark`) |
| Sign (of a score) | Something written at a note of a score: staccato, a trill, a fingering (`tb_musicxml_sign`) |
| Passage | Music of a score that is played straight on, from one place in it to another (`tb_musicxml_passage`) |
| Fault (of a score) | One thing wrong with a score, as a code whose meaning never changes (`tb_musicxml_fault`), beside the words and the place a person is shown |
| Musical event | One thing a player does, at a frame: a note, a bend, the pedal, a parameter that moves (`badger/music_event.h`); it knows neither MIDI nor MusicXML |
| Type (of an instrument) | A way of making a note's sound, a table of functions and of parameters, in a registry (`tb_instrument_type`) |
| Preset | An instrument as data: layers of types with their parameters set, in JSON or cooked (`tb_instrument_preset`) |
| Layer (of a preset) | A type, its parameters, and the notes and velocities it answers to |
| Articulation | How a note is played: normal, muted, ghosted, joined, slid to, a harmonic |
| Choke group | Layers of which a note of one silences the others', as a hi-hat that closes |
| Tick (of an instrument or an effect) | The 32 frames in which its parameters hold still |
| Effect | What changes a sound: a type, a table of functions and of parameters in a registry (`tb_effect_type`), and one of it at work (`tb_effect`) |
| Key (of an effect) | Another sound that an effect listens to instead of the one it changes: a side chain |
| Latency (of an effect) | How many frames late what leaves it is, which it reports |
| Tail | How long an effect sounds after what enters it ends |
| Sound graph | A mixer as data: inputs, buses, effects and outputs, and the connections between them (`badger/sound_graph.h`) |
| Rack | A sound graph at work: it is given the sound of its inputs and writes that of its outputs |
| Bus | A node of a sound graph where sounds meet |
| Stem | The sound of one part of a mix, from an output of its own |
| Operator (of FM) | A wave with its own loudness, which is heard or pushes the phase of others |
| Catalog (of instruments) | The presets that come with the engine, as part of the library, each found by its name |
| Sequence | A piece of music as data: tracks of notes and changes, and the tempos, swing and order that they are played with (`badger/sequence.h`) |
| Sequencer | What plays a sequence: it gives each track its events at their frames, and makes no sound (`badger/sequencer.h`) |
| Change (of a sequence) | Something of a track that changes while notes sound: a bend, a pedal, a parameter, the instrument |
| Event processor | What changes musical events on their way to an instrument, as an arpeggiator does (`badger/event_processor.h`) |
| Musical clock | Musical time during some frames in which the tempo holds: where they begin, and how fast it goes (`tb_music_clock`) |
| MIDI message | What a MIDI device says, as a value: a key, a controller, the wheel, with its channel and when it came (`badger/midi.h`) |
| MIDI map | What makes musical events of MIDI messages, and says which controller moves which parameter (`badger/midi_map.h`) |
| MIDI port | Where MIDI messages come from or go to: a device's, another program's, or a virtual one (`badger/midi_port.h`) |
| Virtual port | A MIDI port that a program makes for itself, plays and hears, with no device |
| Band | Instruments that play a piece together and are played live, with their mix (`badger/band.h`) |
| Part (of a band) | A place in a band that plays one track of a piece: a name, a volume, a side, and instruments of which one plays at a time |
| Draft (of a score) | A score as arrays that a program owns and may change, in the structures that reading gives, from which MusicXML is written (`badger/musicxml_write.h`) |
| Export (of a piece) | Music rendered to sound files by the band that would play it, with no audio device (`badger/band_export.h`) |
| Dither | Noise of a step or so added before samples are rounded, so that what is very quiet fades into hiss and not into buzz |
| Performance (of a score) | A score as a musician plays it: a sequence with the repeats played out, and the dynamics, articulations and ornaments as notes and changes (`badger/score.h`) |
| Unit (of a mixer) | A program's own function at work in a mixer: a voice whose sound it makes, or a bus whose sound it changes (`tb_mixer_unit`) |
| Place (of a voice) | What a listener's distance, direction and movement make of a sound: a gain for each side, and a pitch (`tb_mixer_place`) |
| Smoothing | The time that a pause, a volume or a pan takes to change, so that it does not click |
| One-shot | Of a layer: sounding to its end though its note is let go, as a drum does |
| Physical model | An instrument made by working out how the thing that sounds moves, and not by adding waves |
| Wash (of a cymbal) | The noise that swells after a strike, as its energy goes to its high tones |
| Arpeggio (of a chip) | One voice going round the notes of a chord many times a second |

## Open Questions

Raise the following open questions when they can no longer be deferred:

- **Vendor SDKs.** DLSS, its Frame Generation and Reflex are reached through Streamline (decisions [0045](docs/decisions/0045-ray-tracing-and-dlss.md) and [0046](docs/decisions/0046-low-latency-and-frame-generation.md)). FSR (FidelityFX API), XeSS and Anti-Lag 2 are deferred until there is hardware to test them on, and the engine's own upscaler serves every platform (decision [0048](docs/decisions/0048-an-upscaler-of-our-own.md)). Still open, for then: which of their headers and redistributable DLLs we adopt. We could hand-declare minimal entry points where the license allows, or vendor the official headers. Each needs explicit approval.
- **D3D12 Agility SDK.** Do we ship Microsoft's redistributable `D3D12Core.dll` to get newer shader models and features (work graphs, SM 6.8+), or stay on the OS runtime?
- **Physics scope.** Collision queries only, or a full rigid-body solver?
- **Actors and the ECS.** Scenes are now trees of actors with components. Is the archetype ECS above still the storage for hot simulation data under that tree (as Unreal's Mass sits under its actors), or does the actor tree replace it?
- **Console GUI widgets.** The `console_gui` profile has the terminal's screen and a loop. Is its widget toolkit the graphical GUI drawn in cells, or a toolkit of its own with the same API?
- **Fibers.** Are task-system fibers worth adopting after we profile the first scheduler?
