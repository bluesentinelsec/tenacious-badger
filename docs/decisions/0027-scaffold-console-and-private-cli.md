# 0027: A new tool keeps its command line private

**Date:** 2026-12-04

**Decision:**
- **`badger new` writes this layout for a tool:**

  ```
  Weather-Report/
    main.rb                         wires the command line, Badger::Log and the greeter
    internal/cli/app.rb             the command line, private
    internal/cli/app_test.rb
    lib/greeting.rb                 the tool's own work, public; left out by --no-scaffold
    lib/greeting_test.rb
  ```

- **`lib/` is shared logic.** Another project may require it. The command
  line is an endpoint, so it lives in `internal/`, not in `lib/`.
- **`main` calls `Badger::Log` directly.** It logs at debug, info, warning
  and error. `--verbose` sets the level to debug; otherwise the level is
  info, so the debug line is filtered. There is no console module in the
  project. The streams are the engine's ([0028](0028-console-log-streams.md)).
- **`main` holds no rule of its own.** It creates the command line and asks
  the greeter for the words. The command line does not call the greeter.
- **The greeter is the sample of business logic.** It is one method, with
  its test, and `--no-scaffold` leaves it out. The punctuation example is
  gone.

**Why:** The author wants a new project to show an entry point, a private
command line, and a little shared logic the author can delete. A console
module of the project's own was clutter. Putting the command line in
`lib/` taught the wrong import.

**Rules out:**
- A command line under `lib/`.
- A command line that calls the project's business logic.
- A console logger module in the scaffold.
- A private example whose only job is to end a sentence.

**Replaces:** the layout diagram and the `--no-scaffold` sentence of
[0011](0011-tool-project-layout.md). The rest of 0011 stands: one `main.rb`,
tests beside the code, and `internal/` private to the project.
