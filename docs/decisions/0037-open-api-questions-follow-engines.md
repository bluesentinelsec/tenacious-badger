# 0037: The API's open questions follow what shipped engines do

**Date:** 2026-12-20

Builds on [0030](0030-primitives-and-opinions.md), which gave every API a
primitive layer and an opinionated one, and on
[0035](0035-library-benchmarks.md), which holds the API to benchmarks of
quality and honest failure.

**Decision:** The author has no preference on the questions that reading the
headers left open (#721, #722, #740, #751, #756), and asked that each follow
the best practice of game engines: Unreal, Godot, Unity, SDL and the
scripting runtimes games embed. Each question is settled as follows.

- **Files (#751, #722).**
  - `tb_fs_read_file()` stays a primitive. It does not retry a read that
    meets a replacement in progress on Windows: it reports what happened,
    as SDL's file calls do.
  - The productivity layer retries, as Unreal's and Godot's hot reload do:
    whatever reads a file because a watcher said it changed (a followed
    file, hot reload) retries briefly on a sharing violation, then reports.
  - `tb_file_flush()` on a handle opened to read succeeds and does nothing,
    on every platform, as `SDL_FlushIO` does.
  - `tb_file_size()` reports a size the system cannot represent the same
    way on every platform.
- **Process arguments (#722).** On Windows, `tb_host_main()` reads the
  arguments from the wide command line, as `SDL_main` does, because `argv`
  there is in the ANSI code page and not UTF-8. Its comment says so.
- **Shaders (#722).** Bytes a backend refuses are one result on every
  backend: the caller's input was refused, not a capability missing.
- **Geometry (#722).** A ray whose direction is zero hits nothing, in every
  test, as a trace of no length does in Unreal and Godot.
- **GUI (#722).**
  - A widget's state reports its own flags. A widget that is not shown is
    not called disabled: being shown and being enabled are separate, as
    Godot's `visible` and `disabled` are.
  - `tb_gui_map_key()` refuses modifier bits it does not know, since they
    come from the caller's configuration; `tb_gui_key_action()` ignores
    them, since they come from a device. The comments say why they differ.
  - The behaviors the comments name (`tb_module_registry_add` and
    `tb_theme_load` on NULL, `tb_mat4_look_at`'s test for a degenerate
    basis, and the rest of #722's last section) are made consistent where
    they are defects, and their comments are completed where they are not.
- **Settings (#721).** `tb_setting_parse()` says why it refused a value, as
  a console says why a cvar was not set.
- **Saves (#740).** The most autosaves a store keeps is a public constant.
- **Running out of memory (#721).** Allocation fails fast in the engine and
  in mruby, so a debugger's list of variables cut short by mruby running
  out of memory cannot happen, and needs no way to say so.
- **Ruby (#756).**
  - mruby follows CRuby where the language is in question: `|a,|` takes an
    array apart with an arity of 1, and `"#@ivar"`, `"#$gvar"` and
    `"#@@cvar"` interpolate. The Ruby style still writes `#{name}`.
  - A Float keeps every bit of its double, and costs no heap object, as
    numbers do in Lua and in GDScript. NaN boxing is the way to it, if it
    keeps mruby's 64-bit integers and passes the suite. If it cannot, word
    boxing stays, its lost bits are documented, and a new issue says why.
  - Reading a Float from text is exact.

**Why:** Each question had a common answer among shipped engines, and
following it is what a developer who knows those engines will guess. The
split between primitive and productivity layer (0030) answers the files'
question: a primitive reports, and the layer above it does what a finished
program needs.

**How it is applied** (the implementer's reading, which the author may
change without a new record):
- Each item is reproduced by a failing test before it is changed, as every
  bug fix is.
- Where a choice above turns out to be wrong on measurement (NaN boxing
  slower, say), the measurement wins and the record says so in a new one.

**Rules out:**
- A retry inside a primitive.
- A backend-specific result for the same refusal.
- A Float that loses bits to save memory, where another boxing keeps them
  without allocating.
