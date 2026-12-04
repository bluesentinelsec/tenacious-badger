# 0025: A Ruby binding is a thin module over one C API

**Date:** 2026-12-03

**Decision:**
- **A public C API reaches Ruby through one module, written in C.** The
  module is named for the header: `badger/cli.h` is `Badger::Cli`. Each
  method converts its arguments, calls the C function it wraps, and converts
  the result. It holds no rule of its own.
- **A bad argument raises `Badger::<Module>::Error`,** a `Badger::Error`.
  The cheat sheet gains one line for the method in the same change, and a
  test runs the Ruby.
- **A command line is `Badger::Cli`.** A program declares its arguments and
  options, then `parse` reads them with `tb_cli_parse`. Adding one is one
  declaration. Help, the version and a wrong command line are written and
  end the program, as `tb_cli_finish` does.
- **`badger new` writes a command line that uses it,** so the first project
  shows the declaration a later argument copies.

**Why:** The author wants Ruby programs to call the runtime's C, starting
with the command line, and a way to add the rest of the public API that
stays the same each time. A scaffold that parses arguments itself would be
the pattern people copy.

**Rules out:**
- A Ruby parser beside `tb_cli_parse`.
- A binding that reimplements a rule the C function already has.
- Onboarding a C API without its cheat-sheet line and a Ruby test.
