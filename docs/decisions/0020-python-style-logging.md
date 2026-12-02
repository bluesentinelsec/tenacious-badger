# 0020: Logging follows Python's `logging`: named loggers, numeric levels, handlers and formats

**Date:** 2026-12-01

**Decision:**
- **The model is Python's `logging`, adapted to C** (`badger/log.h`):
  - **Loggers are named with dots, in a hierarchy.** `tb_log_get("app.net")`
    finds or makes a logger, and the same name always gives the same one,
    until `tb_log_shutdown()`. The root is `""`, shown as `root`. A record
    goes to its logger's handlers, then to each ancestor's, until a logger
    that does not propagate.
  - **Levels are numbers.** The defaults are DEBUG 10, INFO 20, WARNING 30
    and ERROR 40. A program registers levels of its own, a number and an
    upper-case name, as Python's `addLevelName`.
  - **TRACE 5 and FATAL 50 are registered levels, not defaults.** The engine
    registers them beside the four, and they are logged as any custom level
    is: `tb_log_log(log, TB_LOG_TRACE, ...)` in C and `log.log(:trace, ...)`
    in Ruby. FATAL labels a record; it never ends the program.
  - **A logger has a threshold**, its own or, when it has none, its nearest
    ancestor's. **A handler is a destination** (standard error, standard
    output, a file, or a function), with a threshold and a format of its
    own; a logger has up to eight.
  - **A format names fields in braces**: `{time}`, `{level}`, `{name}`,
    `{message}`, `{file}`, `{line}` and `{thread}`. `{time}` is UTC, in ISO
    8601 with milliseconds. A new handler's format is
    `[{level}] [{name}] {message}`.
- **The defaults:** with nothing configured, the root is at DEBUG and has one
  handler, standard error, so every record a program writes is seen.
- **Thread safety:** every function but `tb_log_shutdown()` is thread-safe.
  One process-wide lock is held while a record goes to its handlers, so a
  handler gets whole records one at a time, and configuration changes take
  the same lock. A record below its logger's threshold takes no lock and is
  not formatted. A handler, a styler, or a format conversion that calls back
  into the module is refused with `TB_LOG_REENTRANT`, never deadlocked.
- **Formatting:** printf's conversions in C (badger/fmt.h), through macros
  that add the file and line: `tb_log_info(log, "loaded %s", name)`. In
  Ruby, a message is one String, made with Ruby's own interpolation:
  `log.info("connected to #{host}")`.
- **Color comes from the console color policy** (decision 0019). The
  standard error and standard output handlers color `{level}` when the
  policy colors their stream: ERROR and above red, WARNING yellow, INFO
  plain, DEBUG and TRACE dim, and a custom level as the nearest standard
  level at or below it. A handler's styler, a function that chooses the
  text around `{level}`, replaces that color.
- **Ruby, defined in C (decision 0007):** `Badger::Log.get("app.net")` gives
  a logger, with `debug`, `info`, `warning`, `error` and `log(level,
  message)`, and its level, propagation and handlers configured from Ruby.
  `Badger.log`, `Badger.warn` and `Badger.error` are removed: under the
  one-name rule, a script logs one way. An invalid argument raises
  `Badger::Log::Error`, a `Badger::Error`; a failing handler does not (see
  the addendum).
- **Subsystems are given their logger.** The renderer, the RHI and the
  script state log to the `tb_log` in their options, as before; the category
  of the earlier design is the logger's name.

**Why:** In the author's words: "This log library should emulate logging
best practices from languages such as Python. Key characteristics I'm
looking for:
- Support default log levels: debug, info, warning, error
- Support custom log levels
- Caller needs granular control over log format and destination
- Sensible defaults should be provided (set the default log level to debug)
- I think our logging library needs to be thread safe, or at least, designed
  knowing that logs will be invoked from threads
- Logging needs to feel ergonomic
- Logging should support string interpolation"

**Rules out:**
- A logger per object that its creator configures and destroys, and the
  exact-category filter, which the earlier `badger/log.h` had.
- A default threshold above DEBUG.
- Severity as an enumeration that a program cannot extend.
- TRACE and FATAL as functions of their own beside the four defaults, and
  any second way to log from Ruby.
- A background thread or queue: a record is written before the call returns.
- A color policy of the logging module's own.

## Addendum 2026-12-02: a failing handler is reported, and logging carries on

**Date:** 2026-12-02

**Decision:** A handler that fails to write or flush never raises into Ruby,
and never fails a C caller beyond the documented `TB_LOG_IO` result. As in
Python, with `logging.raiseExceptions` off and `Handler.handleError`, the
failure is reported on standard error, written straight to the stream so
that it cannot recurse into logging. It is said at most once every 10
seconds for each handler, so that a dead disk does not flood the console.
Every failure is counted, and `tb_log_handler_failures()` and
`handler.failures` expose the count. `log.info` and the other level methods
no longer raise `Badger::Log::Error` for a failed write. An invalid
argument, such as a level with no name, still raises.

**Why:** The author chose "report failure and carry on", as Python's logging
does.

**Rules out:**
- An exception from logging into a game or a tool because a destination
  failed.
- A report for every failed record.
- Reporting a logging failure through a logger.
