# 0027: A new tool keeps its command line private and ships a console log

**Date:** 2026-12-04

**Decision:**
- **`badger new` writes this layout for a tool:**

  ```
  Weather-Report/
    main.rb                         wires the command line, the log and the greeter
    internal/cli/app.rb             the command line, private
    internal/cli/app_test.rb
    lib/console.rb                  the console log, public
    lib/console_test.rb
    lib/greeting.rb                 the tool's own work, public; left out by --no-scaffold
    lib/greeting_test.rb
  ```

- **`lib/` is shared logic.** Another project may require it. The command
  line is an endpoint, so it lives in `internal/`, not in `lib/`.
- **`lib/console.rb` configures `Badger::Log`.** It attaches one
  standard-error handler, sets that handler's format, and sets the level:
  info, or debug when `main` passes the `--verbose` flag. `Badger::Log` is
  already the C logger, defined in C.
- **`main` holds no rule of its own.** It creates the command line, opens
  the logger, and asks the greeter for the words. The command line does not
  call the greeter.
- **The greeter is the sample of business logic.** It is one method, with
  its test, and `--no-scaffold` leaves it out. The punctuation example is
  gone.

**Why:** The author wants a new project to show the pieces a command-line
tool actually has: an entry point, a private command line, a console log,
and a little shared logic the author can delete. Putting the command line
in `lib/` taught the wrong import.

**Rules out:**
- A command line under `lib/`.
- A command line that calls the project's business logic.
- A private example whose only job is to end a sentence.

**Replaces:** the layout diagram and the `--no-scaffold` sentence of
[0011](0011-tool-project-layout.md). The rest of 0011 stands: one `main.rb`,
tests beside the code, and `internal/` private to the project.
