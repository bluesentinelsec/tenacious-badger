# 0036: Packages: the best of Go and Cargo, for Ruby and for C

**Date:** 2026-12-19

Builds on [0010](0010-go-shaped-toolchain.md), which made packages
decentralized git repositories fetched by version tag, and on
[0033](0033-shared-code.md), which made native modules one contract taken
statically or dynamically. Where this record is more precise, it governs.

**Decision** (the author's, 2026-12-19):
- **Code sharing is decentralized and competent**, drawing on the best of
  Go and Cargo. Ruby is the common case; C is for power users and for what
  must be fast.
- **One repository may hold several packages**, and an importer takes some
  or all of them.
- **Versioning, upgrading, locking and resolution are sane**, as Go's and
  Cargo's are.
- **C native modules are build-time plugins**, fetched through CMake's
  FetchContent and built into the program: **statically by default**,
  dynamically when asked.
- **Pure Ruby needs no new build of the runtime.** When a project is
  packaged, its Ruby dependencies are embedded in it as its own code is.
- **A Ruby package that needs a native module says so**, so that a build
  can be resolved.
- **Everything is built from source**, Ruby and C alike, as Go builds.
- **`badger` runs the developer's own `git`** as a child process, for
  fetching and for authentication, and needs nothing else. `git` is a hard
  requirement of fetching; `gh` is not needed.
- **Before 1.0.0 a version promises nothing**, as Go's v0 does. The
  practice of breaking changes applies from 1.0.0.

**Why:** In the author's words, the goal is a decentralized, effective,
competent shared code experience, drawing from the best of Go and Rust.
Building from source keeps every build reproducible from its lock file and
reviewable. git already authenticates every way a developer has set up
(SSH keys, credential managers, `gh auth setup-git`), and implementing that
again would be worse.

**How it is applied** (the implementer's choices, which the author may
change without a new record):

*What is shared*
- A **package** is a directory with a `project.json` whose kind is
  `library`, versioned as a whole, and named by its module path. A
  **library** is one importable part of a package: a Ruby entry file, or a
  native module and its CMake target. An importer takes the libraries it
  names, and nothing else is loaded or built.
- A package's manifest lists its libraries, each with its kind (`ruby` or
  `native`) and what it needs, so that `badger` lists what a dependency
  offers, and refuses an import of a library that is not there, without
  building it.
- **A repository holds one package at its root, or several in
  directories** (Cargo's workspace, by another name, since a workspace here
  is a dock's). The root `project.json` lists them. Inside the repository
  they depend on one another by path, with no tagging between them, and
  share one lock file while they are developed.
- A package in a directory is named by the repository's module path and
  its directory: `github.com/someone/kit/audio`. An importer names it so,
  and `badger` finds it wherever the repository's root manifest says it is
  (Cargo's lookup by name), so an author may move it.

*Versions*
- **Versions come from git tags**, since there is no registry (Go's
  answer). Packages that release together share the repository's version,
  and one tag `v1.2.0` covers them all. A package that releases alone has
  tags prefixed with its directory, `audio/v1.2.0`.
- **Before 1.0.0 a version promises nothing**; from 1.0.0, a minor or a
  patch is compatible and a major is not.
- **One major version of a package per program.** Ruby constants and C
  symbols of two majors would collide, so two dependents that need two
  majors are refused, naming both. An import path carries no `/v2`
  (decision 0010).
- **A bad release is retracted, not deleted**: a later version's manifest
  lists the versions not to use (Go's `retract`). Resolution skips them,
  and `badger get` says why.

*Resolution, locking and upgrading*
- **Minimal version selection**, as Go's: each package gets the highest
  version that anything in the build asks for. There is no solver, and the
  result does not change until a requirement does.
- **`badger.lock` pins every package** in the build, Ruby and native, to a
  commit and a checksum of its source. A checksum that does not match is
  an error, never accepted silently: a moved tag or a rewritten repository
  is caught.
- **Commands:** `badger get <path>[@version]` adds or moves a dependency;
  `badger update` moves dependencies to their newest release of the same
  major; `badger tidy` drops what nothing imports; `badger outdated` lists
  newer releases; `badger vendor` copies every dependency into the project,
  for builds that never touch the network. `--locked` refuses any change
  to the lock, for CI.
- **Dependencies for tests only** are never shipped; **dependencies for
  one platform** are fetched only there (Cargo's).
- A package states the **lowest version of the engine** it works with; an
  older engine refuses it with that version.
- Fetched source is kept read-only in a cache under `BADGER_HOME`
  (`~/.badger`), one clone a commit, shared by every package taken from it.

*Native modules*
- **`badger` resolves, CMake builds.** `badger` resolves the whole graph,
  Ruby and native, then writes the FetchContent declarations itself, each
  pinned to its locked commit, before CMake reads a dependency. FetchContent
  keeps the first declaration of a name, so the resolved versions are the
  ones built, whatever a dependency's own `CMakeLists.txt` declares.
- A native module is linked **statically unless its importer asks for a
  shared library**, under 0033's contract (one runtime, the ABI checked).
- **A Ruby package lists the native modules it needs**, by module path and
  version, as any dependency. A project with one needs a C compiler; a
  project of pure Ruby needs none.
- A native module gives Ruby its classes by defining them in C when it is
  loaded (issue #615), so a Ruby author never writes a C signature.

*Packaging*
- An export embeds its Ruby dependencies as its own code, compiled to
  bytecode, and links its native modules in.
- Every package declares its license, and an export carries the notices
  of everything it holds.

**Rules out:**
- Prebuilt binaries of a dependency.
- A central registry, or a checksum service, as a requirement.
- Two major versions of one package in one program.
- A git or GitHub client of our own, and credentials of `badger`'s own.
- Calling C from Ruby through raw dynamic loading: Ruby reaches C through
  a native module's classes, defined in C.
- A dependency's build deciding which version of another dependency is
  built.
