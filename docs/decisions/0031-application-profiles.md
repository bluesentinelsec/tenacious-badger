# 0031: One runtime for every kind of program, each kind a profile

**Date:** 2026-12-16

Extends [0030](0030-primitives-and-opinions.md) from subsystems to every
API, and [0023](0023-rad-suite.md) from what the suite makes to how each
kind of program is supported.

**Decision:**
- **Every API has two layers.** A primitive layer, which is fast and gives
  a caller the most use: the caller structures its application however it
  wishes. Over it a productivity layer, which is also fast, and
  opinionated: it favors the best practice of video game engines and video
  games.
- **The primitive layer supports these kinds of program:**
  - GUI applications for the desktop, windowed by default;
  - GUIs for video games heavy on the system, borderless fullscreen by
    default;
  - GUIs for the web;
  - GUIs for mobile devices;
  - shared libraries;
  - command-line and console tools, with no GUI;
  - console GUIs, as curses makes.
- **Windows, macOS and Linux are the targets now.** Web and mobile are
  deferred: stubs stand in their place, so that the primitives and the
  processes exist for every kind before the platform does.
- **The application specifies its design resolution.** The primitive layer
  supports that without opinions. Higher-level profiles are opinionated,
  by the best practice of each platform: a mobile application is designed
  in portrait by default, and handles the screen's rotation by permitting
  it or denying it.
- **Visual GUI designers are deferred.** There will be one or more, by
  kind of platform, for dragging and dropping a GUI together.

**Why:** The author's direction for the suite's rapid application
development, given on 2026-12-16: the same runtime should make a desktop
tool, a game's menus, a command-line program and a console GUI, and later
a web page's and a phone's, without each being a separate product. A
developer should get a good program from the defaults, and lose no freedom
for having them.

**How it is applied** (the implementer's choices, which the author may
change without a new record):
- A kind of program is an **application profile**: a named set of defaults
  in a registry (`badger/app.h`). The engine's are `desktop`, `game`,
  `web`, `mobile`, `console` and `console_gui`. Shared libraries are not a
  profile, since a library is not run: decision
  [0033](0033-shared-code.md) covers them.
- `tb_app_run()` is the productivity layer's one entry: it opens what the
  profile needs and runs it. Everything it opens is the primitive layer's,
  and is handed to the application.
- A profile that no platform runs yet is a stub: its defaults and its
  policy are real and tested, and running it is a "not implemented"
  failure. A stub may be simulated in a desktop window.
- Orientation is a set of permitted orientations beside the design
  resolution. A permitted orientation turns the design with the frame; a
  denied one keeps the design's shape.
- The defaults chosen for each profile, and why, are in
  [applications](../applications.md).

**Rules out:**
- An API with only a high level, or only a low one.
- A productivity layer that is slow because it is convenient.
- A profile whose defaults an application cannot change.
- Leaving web and mobile undesigned until their platforms are written.
- A separate runtime, or a separate GUI toolkit, for each kind of program.
