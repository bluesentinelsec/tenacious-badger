# 0008: `badger` is the studio, and the runtime holds all shared logic

**Date:** 2026-11-30

**The opening scope is refined by [0023](0023-rad-suite.md).** The suite
makes games, game tools, multi-media applications, and command-line programs
and daemons. The bullets below still hold, read with that wider scope.

**Decision:**
- **The project is a rapid application development suite for video games:** our own SDL, plus what it takes to ship a game, plus opinionated tools, with a code-first developer experience.
- **The runtime library holds all shared logic.** That is `badger.dll`, `libbadger.so` or `libbadger.dylib`. Executables hold only what is particular to them.
- **The host application is `badger`** (`badger.exe`). It runs the demos today, and will bootstrap, build, run, test and debug plugins. `badger-demo` is retired in its favor.
- **The studio is made of plugins.** Each is self-contained and does one thing very well: an image editor, an actor studio, a level designer, a GUI designer and more. Plugins are written in Ruby and exchange only files in agnostic formats: PNG and BMP images, WAV sound, and the engine's JSON. ([0042](0042-native-plugins.md) adds native plugins, written in C and linked into the host.)
- **Every demo becomes an mruby project**, including those written in C today.
- **Plugins, scenes and actors onboard at run time**, through registries, and **hot reload** keeps iteration fast.

**Why:** The author's statement of where the project has gone. It began focused on Windows-native APIs, then grew into a platform layer of our own with the facilities a game needs to ship. The aim now is a competent code-first experience from which plugins written in Ruby are onboarded.

**Rules out:**
- Logic duplicated in executables.
- Plugins that call into one another.
- Tool-only capabilities with no code path.
- New demos written in C.
