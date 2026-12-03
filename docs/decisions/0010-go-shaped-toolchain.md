# 0010: `badger` is a project manager shaped like the Go toolchain

**Date:** 2026-11-30

**Superseded in part by [0011](0011-tool-project-layout.md):** the layout of
a project below (`src/`, `test/`, and a tool's `src/main.rb`) is 0011's: one
`main.rb` at the root, `lib/`, `internal/`, and tests beside the code.

**Superseded in part by [0014](0014-named-flags.md):** any flag may have a
one-letter abbreviation, and a positional argument is allowed where it is
unmistakable.

**Recorded as product identity by [0023](0023-rad-suite.md).** The four
kinds, the two front ends and the decentralized packages below are what the
suite is, as well as how its toolchain is shaped.

**Decision:**
- **`badger` is a toolchain in the shape of Go's**, drawing next on Rust's Cargo, then on the best of other languages' toolchains. Every command has the form `badger <command> <arguments>...`. Each command is a C API in the runtime first, so the command line and the studio's GUI are two front ends that cannot disagree.
- **It is opinionated, as Go is.** For each kind of project, the layout, the entrypoint, where tests live, the formatting and the build are fixed. A project that breaks a convention gets an error with the fix, not an option.
- **There are four kinds of project:**

  | Kind | What it is | Entrypoint |
  | --- | --- | --- |
  | `app` | A GUI application or game | `startup.scene`, plus `src/app.rb` |
  | `tool` | A command-line program | `src/main.rb`, which defines `def main(args)` |
  | `library` | Shared Ruby code for other projects | `src/<name>.rb`, loaded with `require "<name>"` |
  | `plugin` | A tool of the studio | Like `app`, with the formats it reads and writes |

- **The layout is fixed:**
  - `project.json`, the manifest;
  - `badger.lock`, written by `badger` and committed;
  - `src/` for Ruby, one class per file;
  - `content/` for apps and plugins;
  - `test/` for `*_test.rb` files;
  - `.badger/` for caches and fetched code;
  - `out/` for builds and packages.

  The last two are ignored by git.
- **The manifest is the single source of truth** for the project's name, version, kind, features, dependencies and the metadata that exports and signatures need.
- **Versions are semantic versions, rigidly checked.** A new project starts at `0.1.0`.
- **Names are normalized, keeping their case.** The display name is free text, such as "Weather Report". From it, `badger` derives:
  - the binary and directory name, in ASCII letters, digits and single hyphens, starting with a letter: `Weather-Report`, and `Weather-Report.exe` on Windows;
  - a lowercase reverse-DNS identifier for platform metadata, `io.github.<handle>.weather-report`;
  - a lowercase module path, `github.com/<handle>/weather-report`.
- **Every argument is a named flag** (`badger new --name "Weather Report" --type tool --version 0.1.0`). There are no positional arguments, and no short forms except the global `-C` (decision 0014 now allows a one-letter abbreviation for any flag). Arguments for a program that `badger` runs follow `--args`, as in gdb: everything after it goes to the program word for word (`badger run --args input.txt "two words"`). `--` is not accepted, so there is one spelling.
- **`badger new` asks for every mandatory field**, each with a sane default chosen for software that ships, so Enter accepts it:
  - name, type, version, description, publisher and license;
  - the copyright, identifier, module path, directory and version control are derived, then shown for editing before anything is written.

  With every flag given, with `--yes`, or with no terminal, it never asks. `badger init` is an alias of `badger new`. The full experience is in `docs/badger-new.md`.
- **Version control goes through a backend interface.** The first backend runs the user's `git` as a subprocess, and others can be added later.
- **Diagnostics have one shape everywhere:** file, line, column, severity, rule and message. They are printed as `file:line:column: severity: message [rule]`, available as JSON, and shown in the GUI's Problems panel.
- **Packages are decentralized, as Go's modules are.**
  - A package is a git repository, named by its module path (`github.com/user/name`).
  - It is fetched from its host by version tag, with no central registry.
  - Every dependency is pinned in `badger.lock` with its commit and a content hash.
  - Fetching runs no code.

  Go's rough edges are smoothed where Cargo does better. In particular, a new major version needs no `/v2` suffix in import paths.
- **`badger get` and `badger install` are one command under two names.** What it does depends on the type of the package it fetches:
  - a `library` is added to the current project's dependencies;
  - a `tool` or `app` is built and installed for the user.
- **Installed programs go in one per-user directory**, as Go's and Cargo's do: `~/.badger/bin`, which `BADGER_HOME` moves.
- **Tests follow Go's shape**: test files beside the code they test, in `test/`, run by `badger test`, with a small in-house test library.

**Why:** In the author's words, badger is a rapid application development suite for command-line tools, shared libraries and GUI applications. Go and Rust have the best-loved toolchains: one command, conventions instead of configuration, reproducible builds, and packages fetched straight from where they live.

**Rules out:**
- Configurable project layouts.
- Commands that only the GUI or only the CLI can do.
- Versions that are not semantic versions.
- A central package registry as a requirement.
- Code that runs when a package is fetched or installed.
