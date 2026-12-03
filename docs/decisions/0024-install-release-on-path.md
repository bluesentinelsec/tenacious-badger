# 0024: `make install` installs a Release build onto the user PATH

**Date:** 2026-12-03

**Decision:**
- **`make install` and `build install` install a Release build.** They
  configure and build the release preset, then install it over the previous
  install of the same prefix. They do not run the test suite.
- **The prefix is per user, and its `bin` joins PATH.** macOS and Linux use
  `~/.local`. Windows uses `%LOCALAPPDATA%\badger`. The command adds that
  `bin` directory to the user PATH when it is absent. A new terminal finds
  `badger`.
- **The prefix holds the application and the libraries.** `bin/badger` (and
  `badger.dll` beside it on Windows), `lib/` with the shared library, the
  static library and the CMake package, `include/badger/`, and
  `bin/badger-runtime-source.txt`. That file's one line is the source tree
  `badger build` compiles. It replaces `badger-root.txt`.
- **Debug is a flag.** `-DTB_INSTALL_DEBUG=ON`, which `TB_INSTALL_DEBUG=ON`
  forwards, installs the debug preset instead. `TB_INSTALL_PREFIX` chooses
  another directory and does not change PATH.
- **`cmake --install` into any other prefix only copies files.** It does not
  edit PATH. The shared library keeps the platform's link name: a soname on
  Linux, an `@rpath` install name on macOS, and `badger.dll` on Windows.

**Why:** The author wants to run `badger new` and `badger run` on every
machine they develop on, without a symlink or a variable to remember, and
without an old binary remaining after a new build.

**Rules out:**
- An install that leaves the previous binary in place.
- Debug as the default of `make install` and `build install`.
- A source-tree file whose name does not say it is the runtime source.
