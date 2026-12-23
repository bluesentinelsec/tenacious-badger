# 0042: The studio takes native plugins, linked into the host as static libraries

**Date:** 2026-12-22

Amends [0008](0008-badger-is-the-studio.md), which said that plugins are
written in Ruby, and answers the open question of native plugins that
[0033](0033-shared-code.md) left. Builds on [0041](0041-ruby-repl.md),
whose REPL is the first native plugin.

**Decision:**
- **A plugin of the studio may be written in C**, as a **static library
  linked into the host's program**. Plugins written in Ruby stay what 0008
  says. The author asked for the GUI REPL to be a native plugin of this kind.
- **Plugins stand alone.** A plugin does one job well. It takes its input in
  neutral formats and writes its output in neutral formats: JSON, PNG, WAV,
  Ruby scripts. Plugins do not talk to one another. A level designer, for
  one, writes a map as JSON that other plugins and games read; it does not
  join a game's logic, as Godot's editor does.
- **Plugins follow the practice of RAD tools and game engines.** They have
  lifecycle hooks, and the host gives them its shell: pause, options,
  transitions and the home screen.
- **Native code is replaced by building the host again.** The author judged
  this a fair price. Hot reload is what the embedded Ruby is for. A native
  plugin is not loaded or unloaded while the host runs.

**Why:** A tool that is mostly a widget of the runtime, as the REPL is,
needs no Ruby of its own, and in C it costs nothing and fails nothing at
load. Linking statically keeps the studio one program with nothing to find
at run time, and keeps a plugin's ABI the runtime's by construction.
Neutral files keep plugins independent of one another and of the games
they serve.

**How it is applied** (the implementer's reading, which the author may
change without a new record):
- **A plugin is a descriptor.** A `tb_host_plugin` (`badger/host.h`) holds
  the ABI it was built for (`TB_ABI_VERSION`), its name, title, version and
  description, what it reads and writes, and its host scene, whose
  lifecycle is any scene's: create, load, enter, tick, update, draw, pause,
  resume, leave, destroy. A host program lists the descriptors in
  `tb_host_program::plugins`.
- **The host checks each one before it runs.** A plugin built for another
  ABI, one missing a required field, one whose name is not a lower-case
  word, and two scenes of one name are refused, with a reason that names
  the plugin. The studio does not start with any of them.
- **The build finds plugins as it finds demos and examples**, with no
  central list. Each directory under `plugins/` says
  `badger_plugin_add(NAME ... SOURCES ...)`. The build makes it a static
  library, `badger_plugin_<name>`, links it into `badger` and lists its
  descriptor in the registry it writes. Its card is captured as a demo's
  is.
- **Plugins sit in the home screen's Plugins row**, after the demos'.
  `badger plugins` lists them. `badger studio --plugin NAME` opens one by
  itself, with no home screen, and exits when it ends.
- **A plugin is a tool, not a game.** It goes on when its window loses the
  focus (`tb_host_entry::tool`), where a game pauses.
- **A plugin is a thin shell over a runtime API**, which any program uses
  without the host: the REPL's plugin is `badger/ruby_repl_view.h` in the
  host's window, and `examples/ruby_desktop` is the same view in a program
  of its own. A plugin draws with the GUI, not with the developer demos'
  kit.
- **The REPL plugin evaluates in a Ruby state of its own**, in the directory
  the studio was started in, and keeps `badger repl`'s history.
  `badger repl --gui` opens it. Inspecting a game that runs is not its job.

**What it rules out:** native plugins loaded from shared libraries while the
host runs; plugins that call one another or share state other than files;
a plugin holding logic that the runtime lacks; and a REPL attached to a
running game, which would be another tool.
