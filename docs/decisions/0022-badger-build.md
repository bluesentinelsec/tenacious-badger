# 0022: `badger build` ships a tool as one native program, its data in a `.bpk`

**Date:** 2026-12-02

**Decision:** `badger build`, with the aliases `badger package` and
`badger dist`, ships a `tool` project as a self-contained native program, as
PyInstaller does for Python, on the spec of #498 that the author approved on
2026-12-02. In the author's words, settled in review:

- **Data files end in `.bpk`.** A program's data, when it is not compiled
  in, is `<binary>.bpk` beside it, a [package](../packages.md) of the
  engine's own, found in the executable's own directory and never the
  working directory.
- **The directory is `data/`.** A project's data files live under `data/`,
  and its Ruby reads them through the VFS by their names under it, the same
  way in `badger run` as once shipped.
- **Obfuscation is off by default.** `--obfuscate`, or `"obfuscate": true`
  in the manifest's `"build"`, turns it on. It deters casual extraction and
  is not security.
- **Signing happens where the platform supports it, and ad hoc is fine.**
  Windows signs with the user's local self-signed identity, as AGENTS.md
  describes for the project's own binaries; macOS signs ad hoc; Linux has no
  signature.
- **Cross-platform builds are deferred.** A build is for the host's
  operating system and architecture; `--target` is reserved, and any other
  value is "not implemented". The future direction is a pre-published
  runtime downloaded for the target, or an IDE project written for the
  target's own tools, as Unity writes an Xcode project for iOS.
- **The key or password comes from the command line**, set at build time,
  and is kept from `strings` by compiling it in hidden, as
  `tb_add_package_key` does: `--key-file` (by default `.badger/package.key`,
  made once and ignored by git), `--password` or `--password-file`, or the
  `BADGER_PACKAGE_PASSWORD` environment variable. **A random-key flag is
  fine**: `--random-key` makes a fresh key for one build, whose program and
  `.bpk` ship together.

What follows from the spec:

- **What ships:** the bytecode of `main.rb`, `lib/` and `internal/`, never a
  `*_test.rb`, and the files under `data/`, in one package: compiled into
  the executable (`--data embed`, the default) or written beside it
  (`--data archive`). Compiled in, it is part of the program's image rather
  than appended to it, so signing covers it, and it is read from memory,
  never unpacked to disk.
- **The runtime is a static library with only the declared features**
  (decision 0009), built once and cached by its features, its toolchain and
  badger's version; a generic tool runner links it and calls `main(args)`.
- **The developer supplies a C compiler and CMake**, and a missing one is a
  message that says exactly what to install.

**Why:** a command-line tool written with badger has to reach people who do
not have badger, as a Go or Rust program does: one download, one program,
nothing to install. A runtime compiled for the project, with only what it
declared, keeps that program small and sandboxed (decision 0009).

**Rules out:**
- Data unpacked to a temporary directory when the program starts, and a
  package appended to the executable after it is linked.
- Data read from the working directory.
- Obfuscation on by default, and obfuscation presented as security.
- A key or password compiled in as text, and a password compiled in at all.
- Building for another platform before the runtime can be fetched or an IDE
  project written for it.
