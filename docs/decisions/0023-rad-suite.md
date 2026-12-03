# 0023: The suite makes games, tools, applications and daemons

**Date:** 2026-12-03

Refines the opening scope of [0008](0008-badger-is-the-studio.md). The rest
of 0008 stands: the runtime holds all shared logic, plugins are
self-contained, and demos become mruby projects. Restates, as product
identity, the toolchain [0010](0010-go-shaped-toolchain.md) already settled.

**Decision:**
- **Tenacious Badger is a rapid application development suite.** It makes
  video games, the tools those games are built with, multi-media
  applications, and command-line programs and daemons.
- **The four project kinds of decision 0010 are the whole product.** An
  `app` is a game or a multi-media application. A `tool` is a command-line
  program. A `library` is shared Ruby code. A `plugin` is one tool of the
  studio. A daemon is a `tool` that runs until it is stopped.
- **The command line is a first-class front end, and it works with no
  window.** `badger <command> <arguments>...` does the whole job. Every
  command is a C API first, so the command line and the GUI are two front
  ends of the same operations. With no terminal, or with every flag given,
  a command asks nothing.
- **The GUI is a host, extended by plugins.** `badger` with no command opens
  the studio. The studio is a shell: a window, navigation, menus, and the
  demos it runs today. Plugins register with that host later and reload
  while it runs. A plugin is a project.
- **Distribution is decentralized**, as decision 0010 says. A package is a
  git repository named by its module path, fetched by version tag and
  pinned in `badger.lock`. Fetching runs no code. A library is a
  dependency. A tool or an application is installed under `~/.badger/bin`,
  which `BADGER_HOME` moves.
- **What ships is self-contained and static-link friendly.** The runtime
  links into the program, statically where the platform allows, and the
  program carries its own data (decision 0022). The static library is how
  another C program takes the same runtime without the host.
- **Three models, each for its domain.** Graphics follow Unreal. Ergonomics
  follow Godot. The integrated toolchain (projects, a repeatable build,
  exports, an editor shell) follows Unity, on a command line shaped like
  Go's and then Cargo, as decision 0010 settled.

**Why:** The author's statement of the product, asked for on 2026-12-03.
Decision 0008 opened with video games. Decision 0010's reason already named
command-line tools, shared libraries and GUI applications, and the toolchain
built since then follows it. The principles file still led with a game
engine. Demos, a host shell and a Go-shaped command line are one suite.

**Rules out:**
- Treating the project as a game engine whose command line only opens the
  studio.
- A central package registry as a requirement.
- An operation that only the GUI can perform.
- A monolithic editor in place of a host and its plugins.
- A separate project type for daemons.
- Replacing the Go-shaped command line with another toolchain shape.
