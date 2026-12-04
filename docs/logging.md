# Logging

`badger/log.h` is logging on Python's `logging` model, adapted to C
([decision 0020](decisions/0020-python-style-logging.md)): named loggers in a
hierarchy, levels that are numbers, and handlers that each have a level and a
format of their own.

```c
tb_log *const log = tb_log_get("app.net");

tb_log_info(log, "connected to %s on port %u", host, port);
// [INFO] [app.net] connected to example.org on port 443
```

With nothing configured, that is all it takes: the root logger is at DEBUG
and has one console handler. Debug, info, warning and anything below error
go to standard output. Error and above go to standard error
([decision 0028](decisions/0028-console-log-streams.md)).

## Loggers

A logger is named with dots, as a module is: `badger.render`, `app.net`,
`app.net.http`. `tb_log_get(name)` finds it, or makes it and every ancestor
it lacks; the same name always gives the same logger, until
`tb_log_shutdown()`. The root's name is `""`, and records show it as `root`.
A name that is malformed (an empty part, as in `"app..net"`, a part that is
not UTF-8, or more than 255 bytes) gives NULL.

A logger has:

- **a level**, its threshold. A record below it is dropped before it is
  formatted, which costs one atomic read and no lock. A logger whose level
  is `TB_LOG_NOTSET`, as every new logger's is, takes its nearest
  ancestor's: `tb_log_effective_level()` says which applies, and
  `tb_log_is_enabled()` asks before work that only a record needs.
  `TB_LOG_OFF` passes nothing.
- **handlers**, up to eight, attached with `tb_log_add_handler()`.
- **propagation**, on unless turned off with `tb_log_set_propagate()`. A
  record that passes its logger's level goes to that logger's handlers, then
  to its parent's, and on up to the root's, stopping after a logger that does
  not propagate. Only the first logger's level decides; an ancestor's level
  does not filter what a descendant sent, as in Python.

## Levels

| Level | Number | How it is logged |
| --- | --- | --- |
| TRACE | 5 | `tb_log_log(log, TB_LOG_TRACE, ...)` |
| DEBUG | 10 | `tb_log_debug(log, ...)` |
| INFO | 20 | `tb_log_info(log, ...)` |
| WARNING | 30 | `tb_log_warning(log, ...)` |
| ERROR | 40 | `tb_log_error(log, ...)` |
| FATAL | 50 | `tb_log_log(log, TB_LOG_FATAL, ...)` |

The four defaults have macros of their own. TRACE and FATAL are registered
beside them, and are logged as a program's own levels are, with
`tb_log_log()`. FATAL labels a record; ending the program is the caller's
choice.

A record's level is any number from 1 to 999. A program names its own with
`tb_log_add_level(25, "AUDIT")`, as Python's `addLevelName`: a name is
upper-case letters, digits and underscores, starting with a letter, and each
number has one name and each name one number. A program registers up to 32.
A level with no name is shown as `LEVEL 25`. `tb_log_level_name()` and
`tb_log_level_named()` look levels up both ways.

## Handlers

A handler is where records go:

| Made by | Writes to |
| --- | --- |
| `tb_log_handler_create_console()` | standard output below error, standard error from error up |
| `tb_log_handler_create_stderr()` | standard error |
| `tb_log_handler_create_stdout()` | standard output |
| `tb_log_handler_open_file(path, append, &handler)` | a file it opens, empties unless `append`, and closes when freed |
| `tb_log_handler_create(write, flush, context)` | a function, given the record and its text |

Each writes a record whole, with a final newline, and flushes it before the
call returns: nothing is lost when the program crashes after it. Each has a
level of its own (`tb_log_handler_set_level()`), `TB_LOG_NOTSET` at first,
which passes everything its logger passes; one handler can take everything
while another takes only errors.

A handler is counted by reference. Its creator holds one, and each logger
it is attached to holds one; it is flushed and freed when the last goes. The
usual pattern attaches it, then releases the creator's:

```c
tb_log_handler *file = NULL;
if (tb_log_handler_open_file("game.log", true, &file) == TB_LOG_OK)
{
    (void)tb_log_add_handler(tb_log_get(""), file);
    tb_log_handler_release(file); // the root holds it now
}
```

To replace the root's console handler, clear the root's handlers
with `tb_log_clear_handlers(tb_log_get(""))` and add others.

## Formats

A handler's format, set with `tb_log_handler_set_format()`, is text with
fields in braces:

| Field | Is |
| --- | --- |
| `{time}` | when the record was made, in UTC: `2026-12-01T09:30:05.123Z` |
| `{level}` | the level's name: `WARNING`, `AUDIT`, `LEVEL 25` |
| `{name}` | the logger's name: `app.net`, `root` |
| `{message}` | the message |
| `{file}` | the source file's name, without its directories: `client.c` |
| `{line}` | the source line |
| `{thread}` | the number of the thread that logged, as `tb_thread_current_id()` gives it |

`{{` and `}}` are braces. A new handler's format is
`[{level}] [{name}] {message}`. A format with an unknown field or an
unmatched brace is refused. `tb_log_format_record()` writes a record in a
format, as a handler does, for a handler function or a test.

## Color

The standard error and standard output handlers color `{level}` as the
console color policy ([decision 0019](decisions/0019-console-color.md),
`badger/color.h`) decides for their stream: at a terminal unless `NO_COLOR`
or `--color never` says otherwise, and never into a pipe or a file. A level
takes the color of the nearest standard level at or below it:

| Levels | Color |
| --- | --- |
| ERROR and above, FATAL included | bold red |
| WARNING to ERROR | bold yellow |
| INFO to WARNING | plain |
| below INFO: DEBUG and TRACE | dim |

A handler's styler, set with `tb_log_handler_set_styler()`, chooses the text
written before and after `{level}` in place of that color; a styler that
leaves both empty makes the handler plain. File and function handlers are
never colored.

## Messages

`tb_log_info()` and its peers format with [badger/fmt.h](strings.md)'s
printf conversions, only after the level has passed, and add the caller's
file and line. `tb_log_write()` takes a message that is text already, such
as one from a script. A message may be of any length; it must be UTF-8
without NUL, or the call returns `TB_LOG_INVALID` and nothing is written.
`tb_log_format()` is the function the macros call, for code that has the
file and line from elsewhere.

What a call returns:

| Result | Means |
| --- | --- |
| `TB_LOG_OK` | every handler that took the record accepted it |
| `TB_LOG_FILTERED` | the level is below the logger's; nothing was formatted |
| `TB_LOG_INVALID` | a level out of range, or a message that is not UTF-8 or holds a NUL |
| `TB_LOG_IO` | a handler failed to write; every other handler still ran, and the failure was counted and reported |
| `TB_LOG_REENTRANT` | it was called from a handler, a styler or a conversion |

Most callers ignore the result: a failed log record is not a reason for the
program to fail.

### When a handler fails

A handler that cannot write, such as a file on a full or vanished disk,
never stops logging, as in Python, where `logging.raiseExceptions` is off
and `Handler.handleError` reports the failure and carries on
([decision 0020](decisions/0020-python-style-logging.md#addendum-2026-12-02-a-failing-handler-is-reported-and-logging-carries-on)):

- the record still goes to every other handler, and the call returns
  `TB_LOG_IO`, which the caller may ignore;
- the handler is tried again with the next record, and works again as soon
  as its destination does;
- each failure to write or to flush is counted, and
  `tb_log_handler_failures()` says how many there have been;
- the first is said on standard error, written straight to the stream and
  never through a logger, so it cannot recurse; after it, one line at most
  every 10 seconds for each handler, so a dead disk does not flood the
  console:

```
log: a handler failed to write a record of "app.net" (failures so far: 1); logging carries on, and says this at most once every 10 seconds for each handler
```

## Threads

Every function but `tb_log_shutdown()` is thread-safe. One process-wide lock
is held while a record goes to its handlers, so a handler gets whole records
one at a time, in the order they took the lock, and never two at once; a
handler function needs no lock of its own for that. Configuration takes the
same lock, so a record sees a change wholly or not at all, and threads may
log while another configures. Writers to the standard streams outside this
module may come between records, never within one.

A handler, a styler and a format conversion run inside the module. A call
from one of them back into it, on the same thread, returns
`TB_LOG_REENTRANT` (or NULL from `tb_log_get()`) and does nothing; reads,
such as `tb_log_level_of()`, are answered. They must return normally, and
must not wait for another thread that logs. Logging is not safe in a signal
handler.

`tb_log_shutdown()` flushes every handler, frees every logger, and puts the
module back as it started. It is for the end of a program, and for tests,
which call it at the end of each case. No other thread may use the module
while it runs, and every `tb_log` is invalid after it.

## Ruby

`Badger::Log` is the same loggers, defined in C over this API (decision
0007); the [cheat sheet](ruby-cheatsheet.md#badgerlog) lists every method.
A message is one String, made with Ruby's own interpolation:

```ruby
log = Badger::Log.get("app.net")
log.info("connected to #{host} on #{port}")
log.log(:trace, "sent #{count} bytes")

Badger::Log.add_level(25, :audit)
log.log(:audit, "#{user} signed in")

log.level = :warning
errors = Badger::Log::Handler.stderr
errors.format = "{time} {level} {name}: {message}"
errors.level = :error
log.add_handler(errors)
```

A level is a Symbol of a registered name in lower case (`:info`, `:audit`)
or an Integer. Each record carries the Ruby file and line that logged it. A
invalid argument raises `Badger::Log::Error`, a `Badger::Error`: a malformed
name, a level that is not registered, a format with an unknown field, a
message that is not UTF-8. A handler that fails to write or flush raises
nothing: the engine reports and counts it, as [When a handler
fails](#when-a-handler-fails) says, and `handler.failures` tells how many
there have been. A record below its logger's level is no failure either;
each returns `nil`.

Ruby makes the console handler, and standard error and standard output
handlers. It makes no handler
that calls Ruby, because a record may be written from any thread, and a
script state belongs to one; nor one that writes a file, which would reach
past the project's files (#564).

`print`, `puts` and `p` write to the script state's own logger, as before
([scripting](scripting.md#running-scripts)).

## Subsystems

The renderer, the RHI and the script state log to the `tb_log` given in
their options (`tb_renderer_options.log`, `tb_rhi_device_options.log`,
`tb_script_config.log`); NULL writes nowhere. A program gives each the
logger it wants, such as `tb_log_get("badger.render")`, and configures that
logger and its ancestors as it likes.

## Writing the log to a file

The root's handler, `tb_fmt_print_error()` and the crash reporter all write
to standard error, and the programs' results go to standard output. Where
nothing reads those streams they are lost: a game started from a launcher
or a desktop shortcut, and every Windows program run under Proton, whose
streams go nowhere a player or a developer can see. The studio takes
`--log-file FILE` for that, before any command or after `studio`:

```
badger --log-file badger.log
proton run badger.exe --demo shapes --card --log-file badger.log --frames 120
```

The file is made, or emptied, before the program writes anything, and both
streams go to it from then on, unbuffered, in the order they are written;
nothing reaches the console. A file that cannot be made, such as one in a
directory that does not exist, is an error that ends the program before it
starts, said on standard error. The file is open for others to read while
the program runs, so `tail -f` follows it.

A program of its own does the same: read its command line, call
`tb_process_write_output_to()` ([platforms](platforms.md#output-to-a-file))
with the file, then start. Moving the streams rather than adding a file
handler catches what the logger never sees: a C runtime's assertion, and a
crash's stack.

Unreal writes its log to `Saved/Logs/<Game>.log` whether asked or not, and
`-log` opens a console for it as well. The engine writes no file unless asked:
the file is the developer's choice, named on the command line.

## Testing

`tests/core/log_test.c` covers the levels and thresholds, custom levels and
the registry's bounds, the hierarchy, inheritance and propagation, several
handlers with their own levels and formats, byte for byte, every format
field and calendar dates, the styler, reference counting, failing handlers,
file handlers, reentrancy from handlers and conversions, and threads that log
while another reconfigures, each record whole and none lost. A probe checks
the standard error and standard output handlers in a child process. The
tests run under ASan, UBSan and TSan where supported, alongside Debug and
Release on all three platforms, and are held to the
[coverage](testing.md#coverage) that every source of the engine is.
