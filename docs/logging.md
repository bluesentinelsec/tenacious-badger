# Logging

`badger/log.h` is logging on Python's `logging` model, adapted to C
([decision 0020](decisions/0020-python-style-logging.md)): named loggers in a
hierarchy, levels that are numbers, and handlers that each have a level and a
format of their own. A record carries [fields](#fields), keys and values
beside its message, and a handler writes it as text, as JSON or as
`key=value` pairs ([formatters](#formatters)).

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
- **fields** it carries, set with `tb_log_set_fields()`, which every record
  it and its descendants emit has ([fields](#fields)).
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
| `tb_log_handler_open_file(path, options, &handler)` | a file it opens, adds to unless its options say to empty it, [rotates](#rotating-a-file) at a size if they give one, and closes when freed |
| `tb_log_handler_create(write, flush, context)` | a function, given the record, its fields with it, and its text |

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
if (tb_log_handler_open_file("game.log", NULL, &file) == TB_LOG_OK)
{
    (void)tb_log_add_handler(tb_log_get(""), file);
    (void)tb_log_handler_release(file); // the root holds it now
}
```

With no options the file is added to and never rotated. The options are a
`tb_log_file_options`, zero for every default: `truncate` empties the file
when it is opened, and `maximum_size` and `kept_files` rotate it.

To replace the root's console handler, clear the root's handlers
with `tb_log_clear_handlers(tb_log_get(""))` and add others.

## Fields

A field is a key and a value that a record carries beside its message, for
the program that reads the log: which asset, how many bytes, how long it
took. A value is text, a signed integer, an unsigned integer, a number or a
boolean.

```c
const tb_log_field fields[] = {
    tb_log_field_text("asset", path),
    tb_log_field_unsigned("bytes", size),
    tb_log_field_number("seconds", elapsed),
    tb_log_field_boolean("cached", false),
};
tb_log_info_fields(log, fields, 4, "cooked %s", name);
```

A call gives its fields as an array and its count: to `tb_log_write()`,
`tb_log_format()` and `tb_log_vformat()`, which are plain functions that any
language calls, and through `tb_log_debug_fields()`, `tb_log_info_fields()`,
`tb_log_warning_fields()`, `tb_log_error_fields()` and `tb_log_log_fields()`,
which add the caller's file and line as `tb_log_info()` does. A
`tb_log_field` is a public structure: `tb_log_field_text()` and its peers
fill one in, and so does a designated initializer, which is how text with a
length rather than a terminator is given. `TB_LOG_FIELDS(...)` writes the
array and its count where they are used:

```c
tb_log_info_fields(log, TB_LOG_FIELDS(tb_log_field_text("host", host),
                                      tb_log_field_unsigned("port", port)),
                   "connected");
```

**A logger carries fields too.** `tb_log_set_fields(log, fields, count)`
gives a logger fields that every record it emits has, and every record its
descendants emit. A service says what it is once, on the root:

```c
(void)tb_log_set_fields(tb_log_get(""), TB_LOG_FIELDS(tb_log_field_text("service", "assetd"),
                                                      tb_log_field_unsigned("pid", pid)));
```

A record's fields are its logger's ancestors', the root's first, then its
logger's own, then the call's. Each key is there once: where a key is given
more than once the last given stays, so a call overrides its logger and a
logger its ancestors. A logger's fields are set as a whole, and replaced as
a whole, so a record has them all or none of them; a count of 0 removes
them. `tb_log_field_count()` says how many a logger itself carries.

| Rule | Is |
| --- | --- |
| A key | 1 to 63 bytes: an ASCII letter or `_`, then ASCII letters, digits, `_`, `.` and `-`. Every formatter writes it as it is |
| Keys that are taken | `time`, `level`, `name`, `message`, `file`, `line` and `thread`: the names of a record's own parts, which the formatters write as keys |
| Text | Any bytes with a length, a NUL among them. It is not checked: a formatter writes U+FFFD in place of each byte that is not part of well-formed UTF-8, and a function handler is given the bytes as they are |
| How many | 32 for a call, and 32 for a logger |
| A field that breaks a rule | The call returns `TB_LOG_INVALID`, or `TB_LOG_TOO_LARGE` for too many, and nothing is written. `tb_log_fields_check()` asks beforehand |
| Lifetime | A call borrows its fields, their keys and their text until it returns. `tb_log_set_fields()` copies what it is given. A handler's record lends its fields for the handler's call only |

A record below its logger's level is dropped before its fields are looked
at, as before its message is formatted.

**A function handler reads the fields** from its record: `record->fields`
and `record->field_count`, the loggers' and the call's together, each key
once, to send them wherever the program likes.

```c
static bool ship(void *context, const tb_log_record *record, const char *text, size_t length)
{
    for (size_t index = 0; index < record->field_count; index++)
    {
        const tb_log_field *const field = &record->fields[index];
        // field->key, field->type, and the member of the union that it names
    }
    return true;
}
```

## Formatters

A handler turns a record into a line with its formatter, chosen with
`tb_log_handler_set_formatter()`:

| Formatter | Writes |
| --- | --- |
| `TB_LOG_FORMATTER_TEXT` | text in the handler's [format](#the-text-format); what a new handler has |
| `TB_LOG_FORMATTER_JSON` | one [JSON object](#json-lines) on a line |
| `TB_LOG_FORMATTER_LOGFMT` | [`key=value` pairs](#key-and-value-pairs) on a line |
| `TB_LOG_FORMATTER_FUNCTION` | whatever [a function of the program's](#a-formatter-of-the-programs-own) writes |

One logger may feed a console handler in text and a file handler in JSON.
A handler keeps its format, its styler and its color while it has another
formatter, and uses them again when it is given the text formatter back.

### The text format

A handler's format, set with `tb_log_handler_set_format()`, is text with
placeholders in braces:

| Placeholder | Is |
| --- | --- |
| `{time}` | when the record was made, in UTC: `2026-12-01T09:30:05.123Z` |
| `{level}` | the level's name: `WARNING`, `AUDIT`, `LEVEL 25` |
| `{name}` | the logger's name: `app.net`, `root` |
| `{message}` | the message |
| `{file}` | the source file's name, without its directories: `client.c` |
| `{line}` | the source line |
| `{thread}` | the number of the thread that logged, as `tb_thread_current_id()` gives it |
| `{fields}` | each field as ` key=value`, a space before each, the value written as the [pairs](#key-and-value-pairs) write it; nothing for a record with no fields |

`{{` and `}}` are braces. A new handler's format is
`[{level}] [{name}] {message}`, `TB_LOG_DEFAULT_FORMAT`, which writes no
fields. `TB_LOG_FIELDS_FORMAT` is the same with `{fields}` after the
message: `[INFO] [app.net] connected host=example.org port=443`. A format
with an unknown placeholder or an unmatched brace is refused.
`tb_log_format_record()` writes a record in a format, as a handler does,
for a handler function or a test.

### JSON lines

```json
{"time":"2026-12-01T09:30:05.123Z","level":"INFO","name":"app.cook","file":"cooker.c","line":42,"thread":7,"message":"cooked hero","asset":"hero.png","bytes":88213,"seconds":0.25,"cached":false}
```

One object on one line. Its members are, in this order: `time`, as `{time}`
is written; `level`, the level's name; `name`, the logger's; `file`, the
source file's name, left out when it is not known; `line`, left out when it
is 0; `thread`; `message`; then each field under its key. Every key is
there once, so a strict parser reads every line.

| A value | Is written as |
| --- | --- |
| Text, and the record's own strings | A string. `"` and `\` are escaped; a control character is `\n`, `\r`, `\t`, `\b`, `\f` or `\u00XX`; each byte that is not part of well-formed UTF-8 is U+FFFD. Anything else is written as it is, in UTF-8 |
| An integer, signed or not | Its decimal digits, exactly. A reader that keeps numbers as `double` loses digits past 2^53 |
| A number | The shortest decimal that reads back as the same `double`, as [`tb_decimal_shortest()`](strings.md) writes it: `1.0`, `0.1`, `1e+16` |
| An infinity or NaN | `null`: JSON cannot say them |
| A boolean | `true` or `false` |

`tb_log_format_record_json()` writes a record this way into a buffer.

### Key and value pairs

```
time=2026-12-01T09:30:05.123Z level=INFO name=app.cook file=cooker.c line=42 thread=7 message="cooked hero" asset=hero.png bytes=88213 seconds=0.25 cached=false
```

The format that Heroku named logfmt: the same pairs as the JSON object, in
the same order, with a space between. Text is written bare when it is not
empty and holds no space, no control character, no `"`, no `=`, no `\`, and
only well-formed UTF-8. Any other text is written between `"`, escaped as a
JSON string is. Integers, numbers and booleans are written as JSON writes
them, but that an infinity is `inf` or `-inf` and NaN is `nan`.
`tb_log_format_record_logfmt()` writes a record this way into a buffer.

### A formatter of the program's own

`tb_log_handler_set_formatter_function(handler, function, context)` gives a
handler a function that writes the line. The handler keeps its destination,
its level and its file's rotation. The function is given the record and a
sink, and calls the sink with the bytes of the line, any number of times;
the handler adds the newline. The sink is a `badger/fmt.h` sink too:

```c
static void as_csv(void *context, const tb_log_record *record, tb_log_sink *sink, void *output)
{
    (void)context;
    (void)tb_fmt_write(sink, output, "%s,%s,", record->level_name, record->name);
    sink(output, record->message, record->length);
}
```

It runs under the logging lock, as a styler does, and may not log.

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
never colored, and neither is a line that the JSON formatter, the pairs or
a formatter function writes.

## Messages

`tb_log_info()` and its peers format with [badger/fmt.h](strings.md)'s
printf conversions, only after the level has passed, and add the caller's
file and line. `tb_log_write()` takes a message that is text already, such
as one from a script. A message may be of any length; it must be UTF-8
without NUL, or the call returns `TB_LOG_INVALID` and nothing is written.
`tb_log_format()` is the function the macros call, for code that has the
file and line from elsewhere. All three take the call's
[fields](#fields) after the message's place: `NULL, 0` for none, which is
what `tb_log_info()` and its peers pass.

What a call returns:

| Result | Means |
| --- | --- |
| `TB_LOG_OK` | every handler that took the record accepted it |
| `TB_LOG_FILTERED` | the level is below the logger's; nothing was formatted |
| `TB_LOG_INVALID` | a level out of range, a message that is not UTF-8 or holds a NUL, or a field whose key or type is malformed |
| `TB_LOG_TOO_LARGE` | more fields than a call may give |
| `TB_LOG_IO` | a handler failed to write, or to rotate its file; every other handler still ran, and the failure was counted and reported |
| `TB_LOG_REENTRANT` | it was called from a handler, a styler, a formatter function or a conversion |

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
- each failure to write, to flush or to [rotate](#rotating-a-file) is
  counted, and `tb_log_handler_failures()` says how many there have been;
- the first is said on standard error, written straight to the stream and
  never through a logger, so it cannot recurse; after it, one line at most
  every 10 seconds for each handler, so a dead disk does not flood the
  console:

```
log: a handler failed to write a record of "app.net" (failures so far: 1); logging carries on, and says this at most once every 10 seconds for each handler
```

## Rotating a file

A file handler whose options give a `maximum_size` keeps its file under
that size, and keeps `kept_files` older files beside it:

```c
const tb_log_file_options options = {.maximum_size = 10 * 1024 * 1024, .kept_files = 5};
tb_log_handler *file = NULL;
if (tb_log_handler_open_file("assetd.log", &options, &file) == TB_LOG_OK)
{
    (void)tb_log_handler_set_formatter(file, TB_LOG_FORMATTER_JSON);
    (void)tb_log_add_handler(tb_log_get(""), file);
    (void)tb_log_handler_release(file);
}
```

- **When.** A record that would take the file past `maximum_size` rotates
  it first, so the file never passes that size. A record is never split: one
  longer than the size is written whole, in a file of its own. What the file
  held when it was opened counts. A `maximum_size` of 0 never rotates.
- **What a rotation does.** The file is closed. Each kept file is renamed
  to the next number, `assetd.log.1` to `assetd.log.2` and so on, and the
  oldest is replaced. The file becomes `assetd.log.1`, and a new, empty
  `assetd.log` is opened. With `kept_files` 0 the file is emptied and
  nothing is kept. There may be at most 999 kept files. Files past
  `kept_files` that an earlier run left are not touched.
- **When told.** `tb_log_handler_rotate(handler)` rotates now, whatever the
  size: the primitive under `maximum_size`, for a program that rotates by a
  rule of its own, such as at midnight or on a signal. It returns
  `TB_LOG_INVALID` for a handler that writes no file.
- **A rotation that fails loses nothing.** Where a file cannot be renamed
  or the new one cannot be opened, as when the directory may no longer be
  written to or a kept file's name is taken by a directory, the handler
  opens the same file again and writes the record after what it holds. The failure is counted and reported as a
  failed write is ([when a handler fails](#when-a-handler-fails)), and the
  call that logged returns `TB_LOG_IO`. The handler writes on to the same
  file, past its size, and tries the rotation again with a later record, at
  most once every 10 seconds, so that a file that cannot be rotated is not
  closed and opened for every record.
- **Threads.** A rotation happens under the logging lock, as a write does:
  no record is written to a file that is being rotated, and none is lost
  between two files.
- **The path.** The handler copies it. A relative path is taken from the
  working directory at each rotation, as `tb_file_open()` takes it: a
  program that changes its working directory gives an absolute path.

The size is kept by counting what the handler writes. Another program that
writes to the same file, or empties it, is not seen.

## The two layers

Each function is of the primitive layer or of the productivity layer
([principle 10](../AGENTS.md#guiding-principles)), and names its
counterpart. The primitives do what they are told and decide nothing. The
productivity layer is built from them, and each thing it does unasked is an
option.

| Productivity layer | What it decides | Primitive under it | How the decision is taken back |
| --- | --- | --- | --- |
| `tb_log_debug()`, `tb_log_info()`, `tb_log_warning()`, `tb_log_error()`, `tb_log_log()`, and each with `_fields` | The message is formatted with printf's conversions; the file and line are the caller's | `tb_log_write()`: bytes that are a message already, with the file, the line and the fields all given. `tb_log_format()` and `tb_log_vformat()` format and then do the same | Call `tb_log_write()` |
| The root logger's console handler, at DEBUG | A program that configures nothing sees its records | `tb_log_handler_create_console()`, `tb_log_add_handler()`, `tb_log_set_level()` | `tb_log_clear_handlers(tb_log_get(""))`, then add others |
| `tb_log_set_fields()` | A logger adds fields to every record | The fields of a call, to `tb_log_write()` | Set none: a record then has only what its call gave |
| `tb_log_handler_set_formatter()` | The handler formats each record it takes | `tb_log_format_record()`, `tb_log_format_record_json()`, `tb_log_format_record_logfmt()`: a record into a buffer | `tb_log_handler_set_formatter_function()`, or a function handler that formats for itself |
| `tb_log_handler_create_console()`, `tb_log_handler_create_stderr()`, `tb_log_handler_create_stdout()`, `tb_log_handler_open_file()` | Where a line goes, and that it is flushed | `tb_log_handler_create()`: a function given each record and its line | Write the function |
| `tb_log_file_options.maximum_size` | The file is rotated at a size | `tb_log_handler_rotate()` | Leave `maximum_size` 0 and call it |
| The color of `{level}` on a standard stream | The console color policy colors it | `tb_log_handler_set_styler()` | A styler that leaves both strings empty |

The rest are primitives with no layer over them: loggers and their levels
(`tb_log_get()`, `tb_log_set_level()`, `tb_log_set_propagate()`), the level
registry (`tb_log_add_level()`), the fields' constructors and
`tb_log_fields_check()`, and a handler's own level, flush and failures.

## Threads

Every function but `tb_log_shutdown()` is thread-safe. One process-wide lock
is held while a record goes to its handlers, so a handler gets whole records
one at a time, in the order they took the lock, and never two at once; a
handler function needs no lock of its own for that. Configuration takes the
same lock, so a record sees a change wholly or not at all, and threads may
log while another configures. Writers to the standard streams outside this
module may come between records, never within one.

A handler, a styler, a formatter function and a format conversion run inside
the module. A call from one of them back into it, on the same thread, returns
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
past the project's files (#564). Fields and formatters are in C only so
far: a Ruby record carries the fields its logger was given in C, and none
of its own.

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
the standard error and standard output handlers in a child process.

`tests/core/log_fields_test.c` covers fields: what a function handler is
given of a call's and of the loggers', their order, a key given again, the
rules for keys, as many fields as the loggers and a call may give, each
formatter byte for byte, a formatter function, and threads that log with
fields while another sets a logger's. One case parses every line the JSON
formatter wrote with the engine's strict JSON parser, which refuses a key
given twice, and checks that each value reads back as what was logged:
text with quotes, control characters, a NUL and bytes that are not UTF-8,
integers to their last digit, and numbers to their last bit.

`tests/core/log_file_test.c` covers rotation: at a size, with files kept
and with none, a record longer than the size, a file that held something
already, rotation when told, a rotation that fails and the records that
are written all the same, a formatter function on a rotating file, and
threads that log to one file while it rotates, every record in one of the
files, whole and once.

The tests run under ASan, UBSan and TSan where supported, alongside Debug
and Release on all three platforms, and are held to the
[coverage](testing.md#coverage) that every source of the engine is.
`tb_bench log` times a record with and without fields through each
formatter ([benchmarks](benchmarks.md)).
