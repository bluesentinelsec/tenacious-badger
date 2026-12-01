# 0009: The host has every feature; what a project ships, it declares

**Date:** 2026-11-30

**Decision:**
- **Features are the optional parts of the runtime.** A feature has a name, a version, the features it requires, and the code that defines it, its Ruby surface included. Features cover the whole runtime, not only Ruby library modules:
  - Ruby library modules: `files`, `process`, `env`, `console`, `clock`, `json`, `eval`, and later `network`;
  - RHI backends, audio, GUI;
  - mruby itself.
- **The `badger` host is built with every feature.** An executable that `badger` builds for a developer compiles in only the features its project declares.
- **What is compiled in and what is granted are separate questions.**
  - The build sets the ceiling: what is compiled in.
  - A project's manifest declares what it is granted, never more than the ceiling. A grant can be scoped, such as `files` limited to chosen paths.
  - A library declares the features it needs, and never widens the grants of the project that uses it.
- **Running a project in the host behaves like its shipped build.** The host grants a project only what its manifest declares, so a feature the project did not declare fails in development exactly as it would in the shipped executable.
- **A missing feature fails loudly.**
  - `badger build` reports any use of an undeclared feature, with its file and line.
  - At run time, a small stub raises `Badger::FeatureMissing`, naming the feature.
  - Errors are reported on the console and, where the program has a GUI or no console, in a simple message box with one button, as SDL3's `SDL_ShowSimpleMessageBox` does.
- **Ruby names:**
  - Core classes every Rubyist knows keep their standard names when their feature is present: `File`, `Dir`, `IO`, `ENV`, `ARGV`, `Time`.
  - The engine's own modules live under clear `Badger::` namespaces, with methods shaped like Ruby's standard library: `Badger::JSON.parse`, for example.
  - All of them are implemented in C over the platform layer (decision 0007).
- **Developers supply a C compiler, CMake and git.** `badger` uses them to build what ships.

**Why:**
- The host is a development tool and should be simple: everything is in it.
- A shipped program should carry only what it uses: smaller, with less to attack. A game in particular should stay sandboxed from its host.
- Testing in the host has to tell the truth about the shipped build.
- Requiring a toolchain lets `badger` compile exactly the program each project needs, as Go and Cargo do.

**Rules out:**
- One fixed runtime shipped to every project.
- A host that grants a project more than the project declared.
- Missing features that fail silently, or only as a bare `NameError`.
- Upstream mruby gems that call the operating system directly.
