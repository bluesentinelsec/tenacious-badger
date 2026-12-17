# 0033: Shared code: Ruby libraries by `badger get`, native modules by one contract

**Date:** 2026-12-16

Answers part of the open question on native plugins, and stands beside
[0010](0010-go-shaped-toolchain.md), which settled Ruby packages.

**Decision:**
- **Shared libraries are a kind of program the suite supports**, beside
  GUI applications and console tools.
- **There is a mechanism for build-time plugins fetched with CMake.**
- **There is a mechanism for Ruby modules, through `badger get`**, as
  decision 0010 describes.
- **C native libraries are handled both ways: static and dynamic.** The
  contract must be clear.

**Why:** The author's direction of 2026-12-16. A suite for rapid
development is extended by code its users share. Some of that code is
Ruby, and some must be C: a kind of widget, a codec, a binding to a device.
A program that ships as one static executable and a studio that loads
tools while it runs both need the same native code, so one contract has to
serve both.

**How it is applied** (the implementer's choices, which the author may
change without a new record):
- C code that extends the runtime is a **native module**
  (`badger/module.h`): one descriptor naming its ABI version, its name and
  its version, with a function that registers what it adds and one that
  removes it.
- **Statically**, a module is a CMake target linked into the program. Its
  source is fetched at configure time (`badger_fetch_module()`, over
  CMake's FetchContent), and the program adds its descriptor to its module
  registry by name.
- **Dynamically**, the same source builds a shared library that exports the
  descriptor by one symbol, `tb_module_entry`. A program loads it while it
  runs through the dynamic-library interface, from the application's
  directory or an absolute path.
- **A dynamic module shares the host's runtime.** It links the shared
  `badger` library, never a copy of its own, so that memory, registries
  and handles are one. A host built on `badger_static` takes modules
  statically only. A module built against another copy of the runtime, or
  another ABI version, is refused with the reason.
- **A module adds only through registries**, and removes what it added
  when it is unloaded, so that it can be loaded again (principle 9).
- A Ruby library stays what decision 0010 made it: a `library` project,
  fetched by `badger get` (issue #499).

**Rules out:**
- A native extension that only works linked in, or only works loaded.
- A dynamic module that carries its own copy of the runtime.
- A module that edits a central list instead of registering.
- Running code while a module's source is fetched.
