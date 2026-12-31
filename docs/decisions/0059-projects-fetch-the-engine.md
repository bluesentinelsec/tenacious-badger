# 0059: A project in C fetches the engine and compiles it with itself

**Date:** 2026-12-30

**Decision:**
- **That the `badger` command is on a machine says nothing of the library.** A project in C or
  C++ fetches the engine's source with CMake's FetchContent, and compiles and links it
  statically. CMake and a compiler are all it needs.
- **`latest` is the default**, and stands for the newest release. It is a branch of the
  engine's repository, which the release job moves once a release is published.
- **One setting says which engine**: `engine` in `project.json`, as `latest`, a release, a commit
  or a directory. `badger new --engine` writes it, and `badger upgrade` changes it.
- **`--engine` overrides it for one build**, on `build`, `run`, `test` and `package` alike, and
  leaves the project and its own builds as they were.
- **A project moves when it is asked to.** What `latest` stood for when it was fetched stays until
  `badger upgrade`. A new clone and a CI run fetch the newest.
- **What fetches it is in the project**, `cmake/badger.cmake`, so that an IDE and plain CMake
  build the same program with the same engine.
- **Every new project in C has a test**, with the scaffold or without.
- **Of a package that another project uses**, a release in `engine` is the lowest it works
  with, as before (0036); `latest`, a commit and a directory ask for nothing.

**Why:** The author expects a project to build where only the command, or not even that, was
installed. An engine compiled with the project is of the project's own configuration, so that a
debug build steps into it, and a release build has none of its symbols. A name that moved by
itself would change a build that worked; one that never moved would not be `latest`.

**Rules out:**
- Linking a project to whatever engine a machine happens to have.
- A second place that says which engine a project has, or a flag that means one thing on one
  command and another on the next.
- Carrying a compiled engine for projects in the download of `badger`.

**Replaces:** in [0056](0056-projects-in-c.md), that an installed `badger` is enough.
