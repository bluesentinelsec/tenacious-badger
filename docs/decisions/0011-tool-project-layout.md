# 0011: A tool project has one entry point, lib/, internal/, and tests beside the code

**Date:** 2026-11-30

Supersedes the layout part of [0010](0010-go-shaped-toolchain.md): its `src/`
and `test/` directories, and `src/main.rb`.

**Decision:**
- **The layout of a `tool` project:**

  ```
  Weather-Report/
    project.json  badger.lock  README.md  .gitignore
    main.rb                  the one entry point: def main(args)
    lib/                     public: what other projects may require
      cli/app.rb             WeatherReport::Cli::App, the command-line application
      cli/app_test.rb
      greeting.rb            an example public module (left out by --no-scaffold)
      greeting_test.rb
    internal/                private to this project
      punctuation.rb         an example private module (left out by --no-scaffold)
      punctuation_test.rb
    .badger/  out/           ignored by git
  ```

- **One explicit entry point.** A `tool` has exactly one `main.rb`, at its
  root, and a `library` has none. `main` stays thin, handing its arguments to
  the application, and is not tested: the logic lives in `lib/`.
- **Loading a file runs no code.** Outside `main.rb`, a file defines only
  classes, modules and constants.
- **`lib/` is the project's public API.**
- **`internal/` is private**, as Go's is: at the root or anywhere under
  `lib/`, it may be required only by code inside the directory that holds it.
- **One class per file, its constant following its path** under the
  project's namespace, which comes from the project's name:
  `lib/units/celsius.rb` holds `WeatherReport::Units::Celsius`, and
  `internal/x.rb` holds `WeatherReport::Internal::X`.
- **Tests sit beside the code they test.** Any `*_test.rb` is a test file:
  `badger test` finds them anywhere, and they are never packaged or
  installed.
- **`require` is explicit and rooted at the project:**
  `require("lib/cli/app")`, `require("internal/punctuation")`; a dependency
  by its module path, `require("github.com/acme/geo/lib/geo")`.
- **`badger new --type tool` writes this layout.** The examples are on by
  default, and `--no-scaffold` leaves them out; the application in
  `lib/cli/` and the thin `main.rb` are always written.

**Why:** Go's idioms, which the toolchain follows (decision 0010): one
explicit entry point, a private `internal/` the language enforces, and tests
beside the code they test, so that a project reads the same everywhere and
a reader knows where to look.

**Rules out:**
- `src/` and `test/` directories.
- A `main_test.rb`: `main` is not tested.
- Code that runs when a file is required.
