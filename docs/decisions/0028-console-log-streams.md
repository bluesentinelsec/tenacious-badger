# 0028: A console log sends errors to standard error and the rest to standard output

**Date:** 2026-12-04

**Decision:**
- **The default console handler splits a record by its level.** Debug, info,
  warning, trace, and any custom level below error go to standard output.
  Error, fatal, and any custom level at or above error go to standard error.
- **That is the root's handler when nothing is configured.**
  `tb_log_handler_create_console()` makes another with the same split.
  `Badger::Log::Handler.console` is that function.
- **A handler made for one stream stays on that stream.**
  `tb_log_handler_create_stderr()` writes every record it accepts to
  standard error. `tb_log_handler_create_stdout()` writes every record it
  accepts to standard output.

**Why:** The author does not want every console record on standard error.
A person reading a program's output should see its progress there, and its
failures on the error stream.

**Rules out:**
- A default that writes debug, info and warning to standard error.
- Folding error into standard output because the other levels moved.

**Replaces:** the defaults bullet of
[0020](0020-python-style-logging.md), which sent every record to standard
error. The rest of 0020 stands.
