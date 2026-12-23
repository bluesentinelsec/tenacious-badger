# Scripting

Games script the engine in Ruby. The runtime is mruby, the embeddable Ruby
of the Ruby language's author, which the engine carries in `src/mruby` as its
own code: built by the engine's CMake, held to the engine's warnings,
analyzers, sanitizers, formatting and foundation checks, and changed as the
engine needs. It is not a dependency that the engine tracks: there is no
upstream to merge from, and no patch set to keep apart.

Scripts run on the game thread. An mruby state is single-threaded: one thread
at a time calls into it, and nothing in it is shared with another state.

## Running scripts

`badger/script.h` is the engine's interface to the runtime. A script state
reads a game's Ruby from a [VFS](vfs.md), under the project's **script
roots**, and compiles each file as it reads it:

```c
tb_script_config config = TB_SCRIPT_CONFIG_INIT;
config.vfs = vfs;
static const char *const roots[] = {"Game/scripts", "Game/shared"};
config.roots = roots;
config.root_count = 2;
config.log = log;
tb_script *script = NULL;
if (tb_script_create(&config, &script) == TB_SCRIPT_OK)
{
    if (tb_script_require(script, "main") != TB_SCRIPT_OK)
    {
        const tb_script_error *error = tb_script_last_error(script);
        tb_log_error(log, "%s:%d: %s (%s)", error->file,
                      (int)error->line, error->message, error->class_name);
    }
    tb_script_destroy(script);
}
```

| Ruby | What it does |
| --- | --- |
| `require("lib/ship")` | Runs the first `<root>/lib/ship.rb` of the roots, in their order, the first time, and returns true; after that, returns false. ".rb" may be written or left out. A name a native library of the state has, `require("github.com/someone/weather")`, defines that library's classes instead ([below](#native-libraries-ruby-defined-in-c)). |
| `require_relative("engine")` | The same, from the directory of the file that calls it, in its root. |
| `print`, `puts`, `p` | Write one record each to the state's log, at INFO; with no log, nowhere. They return what Ruby's return. |
| `Badger::Log` | The engine's loggers, by name: `Badger::Log.get("app.net").info("connected to #{host}")`. See [logging](logging.md#ruby). |
| `Badger::Cli` | A program's command line, over `badger/cli.h` ([decision 0025](decisions/0025-ruby-binds-a-c-api.md)). `program.argument` and `program.option` declare, `program.parse(args)` reads. The program name is printed as given, capitals included ([decision 0026](decisions/0026-cli-name-is-not-a-binary.md)). |
| `Badger::Math` | Vectors, quaternions and matrices from `badger/math.h`, by the C function's name without `tb_`. |

Names are VFS names, under the rules below. A file that requires itself, through any chain of others, raises a LoadError
that names every file of the cycle, and none of them counts as required. A
file that is not there raises LoadError; one that does not compile raises
SyntaxError with its file and line. What a script raises and does not
rescue comes back to C as a `tb_script_error`: the exception's class and
message, the VFS file and line where it was raised, and the backtrace, one
`file:line:in method` frame a line. An exception raised in a required file
reaches the script that required it with its backtrace whole, so that script
may rescue it.

**Confined to the project's roots.** A script requires only files under
the project's script roots, so it never reaches another mount of the VFS,
the engine's own content, or another plugin's files. A name is refused,
with a LoadError (`TB_SCRIPT_INVALID` from C), before the VFS is asked, when
it:

- climbs, with `..`, out of the root it starts from, even into another root;
- is absolute (`/Game/x`), or empty, or longer than 1024 bytes;
- holds a control character, a backslash (`\\server`, `\\.\device`), or a
  colon (`C:`, `file:stream`);
- names a device Windows keeps, in any case and with any extension: `CON`,
  `PRN`, `AUX`, `NUL`, `COM0` to `COM9`, `LPT0` to `LPT9`, `CLOCK$`, `CONIN$`
  and `CONOUT$`;
- has an empty component, or one that ends with a dot or a space, which
  Windows drops;
- names a directory (`..`, `lib/.`);
- differs only by case from a file the state has loaded: where the system
  folds case they are one file, which would run twice.

A NUL is refused by Ruby itself, with an ArgumentError. A directory mounted
on disk does not follow links ([VFS](vfs.md)), so a link in it, to a file or
a directory outside its root, is not found.

**Limits.** A state reads no script larger than 16 MiB
(`TB_SCRIPT_MOST_SOURCE`), nests requires no deeper than 32
(`TB_SCRIPT_MOST_DEPTH`), and loads no more than 4096 files
(`TB_SCRIPT_MOST_FILES`). Past one, the require raises a LoadError that says
which, and C gets `TB_SCRIPT_LIMIT`.

**What scripts can reach.** The language, its core library, the gems below,
and `Badger`. No class or method reaches a file, a stream, the network, a
process, the clock or the environment: `File`, `IO`, `Dir`, `Time`,
`Random`, `ENV`, `Process`, `system`, `exec`, `spawn`, `open`, `load`,
`exit`, `eval` and `binding` do not exist, a backtick raises
NotImplementedError, and so does `instance_eval`, `class_eval` or
`module_eval` of a String: no String is compiled as code but a script read
through the VFS, and what a developer types into the debugger. The tests check each. A script that never returns holds its
thread: a budget of instructions, or a watchdog, is to come (#490).

**Memory.** The Ruby heap comes from the configuration's allocator, or the
engine's heap. When it has no memory to give, the script that asked raises
NoMemoryError, the call returns `TB_SCRIPT_NO_MEMORY`, and the state goes on.

## Native libraries: Ruby defined in C

A native module gives Ruby its classes by defining them in C when a script
requires it (decision [0036](decisions/0036-packages.md)): a Ruby author
calls them and never writes a C signature. `badger/script.h` has the API,
in its group "Ruby defined in C"; `src/script/script_native.c` has the code.

```ruby
require("github.com/someone/weather")
station = Weather::Station.new("Seattle")
reading = station.reading
```

**The primitive layer** defines in a state now, without mruby's headers:

| C | What it does |
| --- | --- |
| `tb_script_define_class(script, &class)` | A class of a full name (`Weather::Station`), its methods each a C function of a fixed number of arguments, of its instances or of the class itself; the modules of its path are made where they are not |
| `tb_script_define_error(script, name)` | A subclass of `Badger::Error`, for the class's methods to raise and scripts to rescue |
| `tb_script_call_integer`, `_float`, `_string`, `_bool` | A method's argument; one of another class leaves a TypeError pending that names the argument and the method |
| `tb_script_call_set_object`, `tb_script_call_object` | The C object an instance wraps: given in `initialize`, released by the class's `release` when the instance is collected or its state destroyed |
| `tb_script_return_integer`, `_float`, `_string`, `_bool` | What the method returns; `nil` when it gives nothing |
| `tb_script_call_raise(call, "Weather::Error", message)` | An error raised when the function returns; NULL for `Badger::Error` itself |

**A method never longjmps through C.** What a helper would raise is left
pending in the call, and raised in Ruby once the function returns, the
first one only. A method's own cleanup always runs. A count of arguments
other than its own is an ArgumentError before the function is called.

**The productivity layer** is a registry of native libraries
(`tb_script_libraries`), each a name and the function that defines it. A
state is given one in its configuration (`libraries`), and `require` finds
a library there by its name before it looks for a file:

- **The name** is the library's import name: its native module's path,
  `github.com/someone/weather`, or that path and the library's name in a
  package of several, `github.com/someone/kit/audio`. It is a name a script
  may require, without ".rb" and without a component `.` or `..`.
- **Once in a state.** The first `require` runs the definitions and
  returns true; the next returns false. A state that does not require a
  library does not have it, and its definitions are not run there.
- **A name of nothing** raises LoadError, `TB_SCRIPT_NOT_FOUND` from C,
  whose message names what was asked, the file looked for, and whether the
  state has no library of the name or was given no libraries.
- **Definitions that fail** raise LoadError with why. The state still
  counts as holding the library, since it may have defined a part of it.

**Reloading.** A native module adds its library to the registry its host
lends it (`tb_module_host::ruby`) and removes it in `unload`. What a state
defined is never torn out of it: its methods point into the module's code.
So `tb_script_libraries_remove()` refuses with `TB_SCRIPT_IN_USE` while a
state that required the library is not destroyed, and a module asks
`tb_script_libraries_users()` first and refuses to unload, with
`TB_MODULE_BUSY`. Once the states are gone the module unloads, is taken
again, adds its library again, and the states made afterwards define the
new code ([modules](modules.md#reloading)).

**Not done:** a superclass other than Object; arguments that are optional,
keywords or a block; values other than nil, booleans, Integers, Floats and
Strings; methods of a module that is not a class (#747).

## Actors

An actor's behavior is a script class of `Badger::Actor`, which the actor's
`script` component names by its full name (`Ship`, `Enemy::Turret`). The class
declares its **properties**, which a scene sets, and its **signals**, which it
emits; the engine makes an instance of it for each actor and calls its
**hooks**, as Godot calls a node's. Every method of the Ruby API is defined
in C, and written plainly in Ruby, as AGENTS.md's "Ruby style" asks
([decision 0007](decisions/0007-plain-ruby.md)); the
[cheat sheet](ruby-cheatsheet.md) lists them all on one page.

```ruby
class Ship < Badger::Actor
  property(:speed, :float, default: 12.0, min: 0.0, doc: "Its top speed, in meters a second.")
  property(:mode, :enum, choices: [:cruise, :attack])
  property(:hull, :resource, required: true)
  signal(:destroyed, :hit)

  def ready
    self.connect(:hit) do |damage|
      if damage > 10
        self.emit(:destroyed)
      end
    end
  end

  def update(dt)
    if self.speed > 100.0
      id = self.id
      log = Badger::Log.get("game.ships")
      log.warning("#{id} flies too fast")
    end
  end

  def on_input(event)
    if event.action == :brake
      self.speed = 0.0
      event.consume!
    end
  end
end
```

**Properties.** `property(name, kind)` declares one, with a reader and a
writer, and with the keywords `default:`, `min:`, `max:`, `choices:`, `doc:`
and `required:`. The kinds are the data model's: `:bool`, `:int`, `:float`,
`:string`, `:enum` (whose values are Symbols), `:vec2`, `:vec3`, `:vec4`,
`:color` (Arrays of Floats), `:resource`, `:scene` and `:actor` (Strings). A
property without a default has its kind's own, as a file's field does. A
declaration the data model could not hold raises in the class body: a name
that is not `a-z 0-9 _`, a default of the wrong kind or out of the range,
choices on a kind without them, or `required:` on a kind whose default will
do. A subclass starts with its superclass's properties and signals.

**Types in the registry.** Given the data model's registry
(`tb_script_config::registry`), each class registers a struct type, named by
the class and of origin `"script"`, of a field for each property in the
order declared, its superclass's first. That is the type a scene's `script`
component checks its `properties` against ([data model](data-model.md#scripts-and-the-game-module)),
and that writes them in full. A class whose name a type has already refuses
to be defined, with a TypeError. Types stay in the registry when the state
is destroyed, as documents checked by them may outlive it.

**Instances.** `tb_script_instance_create()` makes one from the class's name,
the actor's ID (`id` in Ruby) and the component's checked `properties`. Each
property takes its value from the component, or its default, a copy of its
own, and then `initialize` runs. A value not of its property's kind, as a
scene loaded before its class registered keeps, raises TypeError, and the
instance is not made. An instance is released with
`tb_script_instance_destroy()`, or with its state.

**Signals.** `signal(:name, ...)` declares them. `connect(signal, handler)`,
or `connect(signal)` with a block, adds a handler, anything that responds to
`call`, and returns it; `disconnect(signal, handler)` removes it;
`emit(signal, *arguments)` calls the handlers in the order they were
connected. A signal the class does not declare raises ArgumentError. C
connects a function with `tb_script_instance_connect()`, which takes its
turn among Ruby's handlers, and emits with `tb_script_instance_emit()`; a C
handler is called no more once its instance is destroyed, though Ruby may
still hold the object.

**Failure.** What the engine fails at raises `Badger::Error`, as an input
event used after its `on_input` does; a wrong argument raises Ruby's own
ArgumentError or TypeError.

## The lifecycle

An actor's hooks are those of [decision 0004](decisions/0004-script-lifecycle.md).
Each is called when the class defines it, and one it does not define costs
nothing. **A hook's value is never used**: a hook that decides something
says so on its argument, as `event.consume!` does. A hook that raises is
logged with its actor's ID and the backtrace, and the game goes on; the next
call runs as usual. Only a raise in `initialize` stops the instance from
being made.

| Ruby | C | When |
| --- | --- | --- |
| `initialize` | `tb_script_instance_create()` | The actor enters its scene: the instance is made, its properties set |
| `enter` | `tb_script_instance_enter()` | After `initialize`, from the top of the tree down, before any actor under it is ready |
| `ready` | `tb_script_instance_ready()` | The actor and every actor under it have entered: children first |
| `fixed_update(dt)` | `tb_script_instance_fixed_update()` | Each fixed tick of the simulation, `dt` its length |
| `update(dt)` | `tb_script_instance_update()` | Each frame, `dt` the seconds since the last |
| `late_update(dt)` | `tb_script_instance_late_update()` | Each frame, after every actor's `update` |
| `on_input(event)` | `tb_script_instance_input()` | An input action's event, until an actor consumes it |
| `on_enabled`, `on_disabled` | `tb_script_instance_enabled()`, `_disabled()` | The actor became enabled or disabled: `tb_actor_set_enabled()` |
| `on_paused`, `on_resumed` | `tb_script_instance_paused()`, `_resumed()` | The actor's scene was paused or resumed: an overlay above it came or went |
| `leave` | `tb_script_instance_leave()` | The actor is leaving: removed, or its scene stopped; children first |

**A frame, in order.**

1. Input: each input event reaches the scenes on the stack that are not
   paused, from the top down, and in each the enabled actors in the order
   they entered, until one calls `event.consume!`.
2. Each fixed tick the frame holds: `fixed_update(dt)` of the enabled
   actors, in the order they entered.
3. `update(dt)` of the enabled actors, in the order they entered.
4. `late_update(dt)` of the same, once every `update` has run.
5. What hooks changed takes effect at the end of each walk: actors removed
   `leave`, children first; scenes spawned are `ready`, children first.

**Input events.** `on_input` is given a `Badger::InputEvent`: `action` is
the action's name, a Symbol; `value` is `true` for a button, a Float for a
trigger, and an Array of Floats for a stick; `phase` is `:started`,
`:ongoing`, `:triggered`, `:completed` or `:canceled`, as `badger/input.h`
has them. `consume!` takes the event: no later actor, and no lower scene,
gets it. One event object serves every `on_input` of a state, so that input
allocates nothing a call; it is the engine's only during the call, and used
afterwards it raises `Badger::Error`.

**In a scene.** `tb_script_scene_behavior()` gives the behavior that runs a
scene's `script` components ([data model](data-model.md#what-runs-on-a-scene)):
each gets an instance of its class when its actor enters, and its hooks are
called in the order above; the instance is destroyed when the actor leaves.
An instance that cannot be made, and a hook that raises, is logged as an
error with its actor's ID and the backtrace, and the scene goes on. Require
the scripts before the scene loads, so that their classes' types check its
components' properties. `tb_actor_behavior_state(scene, actor, "script")`
gives an actor's instance, for C to connect to its signals, and
`tb_script_instance_floats()` reads back numbers it holds, a position or a
color, for C to draw.

A scene's own hooks and the game's (`on_enter(params)`, `boot(args)` and the
rest of decision 0004) are to come: #473.

## Features

A **feature** is an optional part of the runtime, with the Ruby it defines
(decision 0009). The engine knows each by its name and version;
`tb_script_feature_count()`, `tb_script_feature_at()` and
`tb_script_feature_find()` list them.

| Feature | Version | What it defines |
| --- | --- | --- |
| `console` | 0.1.0 | `ARGV`; `STDIN`, `STDOUT` and `STDERR`, of class `IO`, and `$stdin`, `$stdout` and `$stderr`; `gets`, `warn`, `exit` and `abort`, and `puts`, `print` and `p` on `$stdout`; `IOError` and `SystemExit` |

**Compiled in, then granted.** CMake's `TB_SCRIPT_FEATURES` chooses which
features a build compiles in; it defaults to every one, as the `badger`
host has them all. A state is granted those its configuration names in
`features`, what the project declares in `project.json`'s `features`; a name
the engine does not know, or one it knows but this build does not carry, is
refused when the state is made, and `tb_script_features_check()` says which
name before then.

**Missing loudly.** What a state is not granted is not defined:
`Object.const_defined?(:ARGV)` and `respond_to?(:exit, true)` are false, so
a library can ask. A script that names it anyway raises
`Badger::FeatureMissing`, a `Badger::Error`, whose message names the
feature and how to grant it, and whose `feature` is its name:

```text
ARGV needs the feature console, which this project does not grant: add "console" to "features" in project.json
```

A name of no feature at all raises the NameError or NoMethodError it always
did. Without `console`, `puts`, `print` and `p` write to the log, as they
always have.

**The console** reads and writes the configuration's `tb_script_console`,
three functions and a context: the process's standard streams by default
(`tb_script_standard_console()`), or a caller's, as a test's or a GUI's.
Its names, and what they do, are Ruby's: `puts` writes an Array's elements
each on a line, `gets` returns a line with its `"\n"` and `nil` at the end
of the input, and `exit` raises `SystemExit`, which a bare `rescue` lets go,
so a tool's exit code is the status of the `SystemExit` that ends it
(`tb_script_error`'s `exit_status`). `Kernel#gets` reads `$stdin`, never the
files `ARGV` names. The [cheat sheet](ruby-cheatsheet.md) has each method.

## A project's data

`Badger::Data` reads the files of a project's `data/` directory by their
names under it: `Badger::Data.read("words/hello.txt")` is the bytes of
`data/words/hello.txt`, and `Badger::Data.exist?(name)` says whether it is
there. It reads through the state's VFS, so a project sees the same files
the same way wherever it runs: from its directory in `badger run` and
`badger test`, and from its package once `badger build` has shipped it
([tools](tools.md#data)). It is not a feature: a program reads only its own
data, never the host's files. A name that is missing, a directory, or not a
path under `data/` raises `Badger::Data::Error`, a `Badger::Error`.

## Bytecode

`tb_script_compile()` compiles a file's source to bytecode without running
it, keeping its name and lines, so that a backtrace of the code reads as one
of its source does. A state configured with `bytecode` runs a script's
bytecode where its source is not: `require("lib/cli/app")` runs
`lib/cli/app.mrb` when the VFS has no `lib/cli/app.rb`, and the file is
known by the source's name. `badger build` ships a tool's Ruby that way
([tools](tools.md#a-shipped-tool)). A state reads bytecode only when it is
asked to: the VM runs bytecode without verifying it, so only a VFS of files
the engine's own compiler wrote may hold it.

## Tests of a project's Ruby

A state whose configuration sets `test` defines `Badger::Test`, the test
library `badger test` runs ([tools](tools.md#testing-a-tool)); no other
state has the name. A caller requires the test files, then
`tb_script_test_count()` collects the tests they define: each class under
`Badger::Test` in the order defined, and each of its public `test_` methods
in the order of their names. `tb_script_test_name()` names one,
`Class#test_name`, and `tb_script_test_run()` runs it on an instance of its
own and says whether it passed, failed an assertion
(`Badger::Test::Failure`, with the file and line of the assertion in
`tb_script_last_error()`), or raised anything else.

## Sessions: Ruby an entry at a time

A **session** (`tb_script_session`) evaluates entries at the top level of a
state, one after another, as a REPL does, with what one entry assigns kept
for the next. It is the primitive under the [Ruby REPL](repl.md)
(`badger/ruby_repl.h`), and a program builds a console of a shape of its
own from it ([decision 0041](decisions/0041-ruby-repl.md)).

| Function | What it does |
| --- | --- |
| `tb_script_session_create`, `_destroy` | Make one on a state, named for its errors (`"(repl)"`); a state has one at a time. |
| `tb_script_session_eval` | Evaluate an entry: its value as `inspect` writes it, with its class, or the error in `tb_script_last_error()`, its lines counted on from the entries before. `_` is the last value. |
| `tb_script_session_check` | Whether an entry is whole, wants more (an open `def`, block, bracket, string or here document), or is wrong whatever follows, from the parser's own state. Runs nothing. |
| `tb_script_session_tokens` | The entry's tokens and what each is (keyword, constant, number, string, symbol, regular expression, variable, comment), for colors. |
| `tb_script_session_names` | The names in reach at the top level: locals, methods, constants, globals, instance variables and keywords. |
| `tb_script_session_members` | A receiver's public methods, or a module's constants, found without calling anything: a local, `self`, an instance variable, a global, a constant path or a literal. |
| `tb_script_files` | The scripts and directories a `require` may name in a directory of the state's roots. |

Entries are evaluated as mruby's own `mirb` evaluates them: one compile
context keeps the locals' names, and the top frame keeps their values
between entries. An entry with a syntax error runs nothing and adds no
local; an entry that raises keeps the locals it assigned before the raise.

## Interrupting Ruby that runs

`tb_script_interrupt()` asks the Ruby running in a state to stop, from any
thread or from a signal's handler: it stores one atomic value. The running
code raises `Interrupt` at its next backward branch, or the next block or
method it enters, so every loop and every recursion hears it, and the call
that ran it returns `TB_SCRIPT_RAISED` with the class and backtrace in
`tb_script_last_error()`. A REPL's Ctrl+C is made of it, and so is a
window's Stop button or a watchdog.

- **`Interrupt` is an `Exception` and no `StandardError`**, as CRuby's is:
  `rescue => error` lets it through, an `ensure` runs, and only
  `rescue Interrupt` stops it.
- **A request made while nothing runs is kept** for the next Ruby that
  runs. `tb_script_interrupt_clear()` forgets it, as a REPL does before
  each entry so that a Ctrl+C pressed between entries stops none.
- **Code in C is not stopped** until it returns to Ruby: a long call of C
  hears the interrupt when it does.
- **It costs no measurable time**: one atomic load at each backward branch
  and each entry, which a loop of thirty million turns does not show.

## Debugging

`badger/script.h` carries a source-level debugger for a state's Ruby, as a C
API, so that a command line (`badger debug`, #485) and a code editor drive
the same one. It is built on two hooks of the engine's mruby: one before each
instruction the VM runs, and one as an exception begins to unwind.

| Function | What it does |
| --- | --- |
| `tb_script_debugger_attach`, `_detach` | Attach one debugger to a state, with the function called when execution stops; detach it, or destroy the state. |
| `tb_script_debugger_break_line` | Break at `file:line`: a VFS name, or its end after a slash (`ship.rb`). |
| `tb_script_debugger_break_method` | Break as a method is entered: `fire`, `Ship#fire`, or `Ship.make`, a class's own. |
| `tb_script_debugger_watch` | Stop when an expression's value changes: `$score`, `Game.state.lives`. |
| `tb_script_debugger_delete` | Delete a breakpoint or a watch. |
| `tb_script_debugger_frame_count`, `_frame`, `_select` | The backtrace of the stop, innermost first: file, line and method of each; choose the frame to look at. |
| `tb_script_debugger_variable_count`, `_variable` | The selected frame's locals, or its self's instance variables, by name, as `inspect` gives them. |
| `tb_script_debugger_evaluate` | Ruby evaluated in the selected frame: its self, instance variables, locals and globals. |

A breakpoint may have a condition, Ruby evaluated in the frame each time it
is reached: it stops only when the condition is true, or raises, so the stop
shows why. The stop function returns how to go on: continue, step (to the
next line, into a call), next (to the next line of this frame or a caller),
or finish (out of this frame). With `break_on_raise`, an exception stops
execution where it is raised, before any frame unwinds, once however many
loops of the VM it unwinds through; the script then rescues it, or not, as
it would without a debugger.

Execution stops inside the call into Ruby that reached the line, on the
thread that runs the script, and stays stopped while the stop function runs.
A game keeps its window answering by pumping its events from there. The
debugger's own Ruby (conditions, expressions, watches) runs with the hooks
set aside, so it never stops itself, and an exception in flight is set aside
while it runs. An expression reads a frame's locals but does not assign
them.

**Development builds only.** CMake's `TB_SCRIPT_DEBUGGER` (on by default)
builds the hooks into every configuration but Release. A Release build
compiles no call into the VM's dispatch, and attaching reports
`TB_SCRIPT_UNAVAILABLE`; `tb_script_debugger_available()` says which a build
is. Where it is built and no debugger is attached, the cost is one test of a
pointer an instruction.

## Ruby style, checked

The runtime's [Ruby formatter](ruby-format.md) checks that the project's
Ruby is written as AGENTS.md's "Ruby style" asks, as `badger format --check`
checks a project: every `.rb` file the project owns is formatted and breaks
no rule, and every ```` ```ruby ```` block of the docs and `@code{.rb}`
block of a public header, each a source of its own whose lines map back to
its document's, is formatted and breaks no rule but those of a file. It
runs in every build's tests, as the `ruby_style` cases
(`tests/ruby_format/ruby_style_test.c`). It cannot see whether a method's
value is used, so an explicit `return`, and `self.`, are for review. mruby's
own Ruby (`src/mruby`), the tests of mruby's language support
(`tests/data/mruby`), which exist to prove the forms the style rules out,
and a script that tests what the engine makes of one that does not parse
are out of its scope. `tools/check_ruby_cheatsheet.py` checks that the
[cheat sheet](ruby-cheatsheet.md) names every method the engine defines in
C, and no other; it runs in CI and as the ctest cases
`source_checks.ruby_cheatsheet*`.

A declaration is documented by the plain `#` lines directly above it, its
first sentence the summary, as Go's are ([decision
0012](decisions/0012-doc-comments.md)); `badger/doc.h` reads them
([doc](doc.md)).

## Where it came from

The runtime began as mruby 3.4.0, released on 20 April 2025:

| | |
| --- | --- |
| Tag | `3.4.0` of https://github.com/mruby/mruby |
| Commit | `a309524d0bc90eef077a24634db2495a6f68e318` |
| Release archive | `https://github.com/mruby/mruby/archive/refs/tags/3.4.0.tar.gz`, SHA-256 `183711c7a26d932b5342e64860d16953f1cc6518d07b2c30a02937fb362563f8`, identical to the tree at the tag |
| License | MIT, Copyright (c) 2010- mruby developers: `src/mruby/LICENSE` |

The commit that brought it in holds the release's files unchanged, so that
every later change shows as a diff from upstream. mruby's MIT license and
copyright notice travel with the engine: `NOTICE` names them, and the SDK and
every desktop export carry the license as `licenses/mruby/LICENSE`, which the
packaging scripts check.

## What it holds

| Path | What it is | From upstream's |
| --- | --- | --- |
| `src/mruby/include/` | The runtime's headers, private to the engine. Nothing of mruby is in `include/badger`. | `include/` |
| `src/mruby/core/` | The virtual machine, the garbage collector, and the built-in classes. | `src/` |
| `src/mruby/mrblib/` | The part of the built-in classes written in Ruby. | `mrblib/` |
| `src/mruby/compiler/` | The compiler from Ruby source to bytecode: the lexer and parser (`parse.y`, `y.tab.c`, `lex.def`) and the code generator. | `mrbgems/mruby-compiler/core/` |
| `src/mruby/gems/<gem>/` | Each gem the engine carries, its C and its Ruby side by side. | `mrbgems/mruby-<gem>/{src,mrblib}` |
| `src/mruby/gems.c`, `gems.h` | Starts mrblib and the gems, in order, and ends the gems. Upstream's build wrote this for each configuration. | |
| `tools/mrbc/` | `badger-mrbc`, which compiles Ruby to bytecode at build time; the engine compiles a project's with `tb_script_compile()`, from `core/dump.c`. | `mrbgems/mruby-bin-mrbc/` |
| `tests/data/mruby/` | mruby's own Ruby test suites, unchanged, which `tests/mruby` runs. | `test/`, `mrbgems/*/test` |

## The gems

A gem is part of the language's library. The engine carries the ones a game
script needs to feel like Ruby, and leaves out every gem that reaches outside
the state:

| Gem | Why |
| --- | --- |
| `compar-ext`, `enum-ext`, `string-ext`, `numeric-ext`, `array-ext`, `hash-ext`, `range-ext`, `proc-ext`, `symbol-ext`, `object-ext`, `kernel-ext`, `class-ext` | The methods of the built-in classes that Ruby programmers expect (`String#start_with?`, `Array#sum`, `Hash#dig`, `Integer()`...). Pure computation. |
| `fiber`, `enumerator` | Fibers, the coroutines on which a script waits across frames, and the enumerators built on them. |
| `error` | `mrb_protect_error` and kin, through which the engine calls into a script and catches what it raises. |
| `sprintf` | `format` and `String#%`. |
| `struct` | `Struct`. |
| `math` | `Math`. |

Left out on purpose: `io`, `dir`, `socket`, `errno`, `exit`, `sleep` (a
script reaches files, the network, the process and time only through the
engine), `time` and `random` (the engine's clock and its seeded generators
keep a game deterministic), `eval`, `binding`, `method`, `metaprog` and
`objectspace` (not needed yet; each is a small addition when a game needs
it), and `bigint`, `rational`, `complex`, `pack`, `set`, `encoding`, and the
command-line programs. Adding a gem is a change to `TB_MRUBY_GEMS` in
`src/mruby/CMakeLists.txt`, `gems.c` and `gems.h`, its sources and tests, and
this table.

## Its configuration

mruby was written for many configurations, chosen by macros. The engine
builds one, the same on every platform, set in
`src/mruby/include/mrbconf.h`:

- **Values are NaN-boxed** (`MRB_NAN_BOXING`): a value is 64 bits, a
  double as it is, or one of the NaNs no arithmetic makes holding an
  integer, a symbol or a pointer. A Float keeps every bit of its double and
  costs no object, as numbers do in Lua and GDScript (decision 0037); only a
  NaN's payload is lost, every NaN being the one quiet NaN. Integers are 64
  bits: those from -2^31 to 2^31 - 1 are held in the value, and wider ones
  in an object of their own, which costs an allocation (a loop of 40-bit
  arithmetic runs about twice as long as it did under word boxing, when
  integers to 2^62 were held in the value). A pointer must fit in 48 bits,
  as every user-space address on x64 and arm64 does on Windows, macOS and
  Linux.
- **No preallocated symbols** (`MRB_NO_PRESYM`): symbols are made when the
  state starts. Preallocating them is a build step that runs CRuby. A
  symbol's number is therefore its state's own, so the runtime keeps no
  table of symbols in static storage: whatever sends a symbol by number,
  such as `Class#new`'s bytecode, holds it in its state, and states may be
  opened on several threads at once.
- **A switch dispatches instructions** (`MRB_USE_VM_SWITCH_DISPATCH`):
  computed goto is not ISO C.
- **Strings are UTF-8** (`MRB_UTF8_STRING`): lengths and indexes count
  characters, as everywhere in the engine.
- **No stdio** (`MRB_NO_STDIO`): the runtime opens no file and writes no
  stream; what a script prints goes through the engine.
- **String literals are copied** (`MRB_NO_DEFAULT_RO_DATA_P`): whether a
  pointer is in read-only data is not a question the runtime asks the platform.
- **The debugger's hooks are the engine's own** (`TB_SCRIPT_DEBUGGER`), in
  place of upstream's `MRB_USE_DEBUG_HOOK`: `mrb_state` holds a code fetch
  hook and a raise hook, which the VM calls only in a build that defines
  `TB_SCRIPT_DEBUGGER`. The fields are in every build, so the state's layout
  never depends on the configuration.

The code of every other configuration has been removed, as `unifdef` would
remove it. `tools/mruby_config.py` lists every macro the configuration
settles; `--check`, run with the tests and in CI, fails if a source tests one
of them again, and `--apply` removes what such a test guards.

## How it is built

mruby's own build is a set of rake tasks run by CRuby. The engine's is CMake
alone (`src/mruby/CMakeLists.txt`):

1. **badger-mrbc** is built from the runtime's C and the engine's core and
   platform modules. It reads Ruby files through `badger/fs.h`, compiles them
   as one program, and writes the bytecode as a C array. It cannot link the
   engine library, which holds the bytecode it makes.
2. **mrblib and each gem's Ruby** are compiled by it into
   `generated/mruby/*.c`.
3. **The runtime** compiles into the object library `tb_mruby`, whose objects
   both engine libraries and the test programs built from the engine's
   sources take. A sanitizer build compiles an instrumented twin for the
   sanitized tests.

Every source is compiled with the engine's warnings, as errors, on MSVC, GCC
and Clang, and with the static analyzers in the analysis builds. Allocation
goes through the engine's allocator: `mrb_default_allocf` is
`tb_try_realloc` and `tb_free`, so running out of memory raises
`NoMemoryError` in the script instead of ending the process, and the tests'
leak checks see every block a state keeps.

Cross-compiling, or building with the default platform adapter (whose every
function ends the process), the build cannot run `badger-mrbc`; build it
natively first and name it with `-DTB_MRBC=<path>`, as CI's default-adapter
job does.

### Bytecode is read, not trusted

The loader (`src/mruby/core/load.c`) reads bytecode as untrusted input:
every read goes through a reader that knows how many bytes are left, so
truncated or corrupted bytecode is refused without reading past its end. The
tests load every cut of the compiler's bytecode, and thousands of random
mutations of it, from copies of exactly their length, under AddressSanitizer
in the sanitizer builds. Running bytecode is another matter: like every
mruby, the VM executes the instructions it is given without verifying them,
so bytecode the engine runs must come from the engine's own compiler: built
in, or cooked into the game's packages. A script from anywhere else, such as
a mod, is loaded as Ruby source, which the compiler turns into bytecode it
made itself.

### The one suppression

The runtime has a single warning suppression, approved by the author on
2026-11-29: GCC's `-Wanalyzer-va-arg-type-mismatch`, around the definition of
`mrb_vformat()` in `src/mruby/core/error.c`, and on GCC only. `mrb_vformat()`
is mruby's printf: it reads each argument as its format string says. GCC's
analyzer follows a call such as `mrb_raisef(mrb, E_ARGUMENT_ERROR, "%d", n)`
into it and tries every case of its switch for each argument, so it reports
the `va_arg` of a case that the constant format never reaches as a mismatch.
The format is data the analyzer cannot read; the arguments of every call
match it. No other warning, analyzer finding, or check is suppressed or
excluded anywhere in the engine.

## The parser

`src/mruby/compiler/y.tab.c` is generated from the grammar,
`src/mruby/compiler/parse.y`, by lrama, the LALR parser generator mruby uses,
which is written in Ruby. The engine builds without Ruby, so the parser is
generated when the grammar changes and committed beside it. Never edit
`y.tab.c`: change `parse.y` and generate it again, with Ruby and lrama 0.6.9
(the version mruby 3.4.0 carries in `tools/lrama`):

```sh
python tools/generate_mruby_parser.py --lrama <mruby-3.4.0>/tools/lrama/exe/lrama
```

The script runs lrama, removes its `#line` directives, rewrites the few
parts of lrama's skeleton that the engine's warnings and analyzers flag
(each found exactly once, or it stops: the parser's stacks start
zero-initialized, and code that this grammar leaves dead goes), resolves the
conditionals that the configuration settles (which removes the skeleton's
debugging output and its `alloca` and `malloc`: `parse.y` gives it the
engine's allocator), records the grammar's SHA-256 in the first line, and
formats the result. `--check`, run with the tests and in CI, needs no Ruby:
it fails when `parse.y` is not the grammar `y.tab.c` records.

The parser's skeleton is lrama's copy of Bison's, under the GPL with the
special exception that lets a parser it generates be distributed under any
license; the generated parser is the engine's under mruby's MIT license.

Two additions serve tools that read Ruby without running it, such as the
Ruby formatter ([ruby-format](ruby-format.md)), and change nothing for a
program that runs:

- `mrb_parser_set_token_hook()` reports each token, comment and embedded
  document the lexer reads.
- The parser state's `canonical` flag makes `mrb_generate_code()` compile
  two spellings of one meaning alike, for comparing programs: a
  condition's parentheses and `!` folded into its branch or loop, and an
  assignment or return of an `if` moved into its branches. A program
  compiled so assumes `!` is `BasicObject#!`, and is compared, never run.
  It lives in `codegen.c`, so the grammar and `y.tab.c` are unchanged.

One addition to the runtime serves a REPL's completion: `mrb_gv_foreach()`
calls a function for each global variable, as upstream's `mrb_iv_foreach()`
does for an object's instance variables ([sessions](#sessions-ruby-an-entry-at-a-time)).
Another stops Ruby that runs: `mrb_interrupt()` sets an atomic field of
the state, which the VM checks at each backward branch and `OP_ENTER`, and
raises `Interrupt`, a class `mrb_init_exception()` defines under
`Exception` ([interrupting](#interrupting-ruby-that-runs)).

Where mruby 3.4.0 read the language otherwise than CRuby, the engine's
parser follows CRuby (decision 0037):

- `"#@name"`, `"#@@name"` and `"#$name"` interpolate as `"#{@name}"` does.
  The lexer reads them so, with no rule of the grammar changed; a `#` before
  an `@` or `$` that begins no variable stays in the string. The project's
  style still writes `#{@name}`.
- Block parameters that end in a comma, `|a,|`, take an Array apart as
  `|a, *|` does, while the block's arity stays that of `|a|` and a lambda's
  takes exactly one argument. The code generator marks it in the bit of
  `OP_ENTER`'s argument spec above the 23 that mruby uses
  (`MRB_ASPEC_EXCESS_COMMA`, `mruby/proc.h`).
- A Float is read from text to the nearest double: `mrb_read_float` finds
  the number and `tb_decimal_parse()` reads it, counting every digit.

`lex.def`, the table of keywords that gperf generated from `keywords`, is
maintained by hand: the engine builds without gperf, and the keywords of the
language change rarely. Change both together.

## Tests

`tests/mruby/mruby_suite_test.c` runs mruby's own suites, the core's and every
carried gem's, each file in a state of its own after upstream's assertion
library, as upstream's `mrbtest` does. They are the evidence that the
engine's changes to the runtime keep the language what it was, and they count
towards the runtime's coverage, which is held to the same bar as the rest of
`src/`.

`tests/script/script_test.c` and `tests/script/script_actor_test.c` test the
binding through `badger/script.h` alone: requiring, errors and backtraces,
logging, what scripts can reach and running out of memory, then actor classes
and their types in the registry, instances made from a scene's checked
`script` component, hooks, and signals between Ruby and C.
`tests/script/script_testing_test.c` tests `Badger::Test`: which states
define it, the order tests are collected in, each assertion passing and
failing at its own line, and `run_main` over a fixture tool
(`tests/data/script/tested`).
`tests/script/script_debug_test.c` runs scripted debugger sessions over a
fixture project (`tests/data/script/debug`), and checks each stop in order
and what it shows; in a Release build it checks that the debugger says it
is not there.
`tests/script/script_native_test.c` tests Ruby defined in C
(`script_native.*`): a library registered, required and called with each
kind of argument and value; required twice, defined once; not defined in a
state that does not require it; a name of nothing raising with the name;
a library a state holds refused removal, and added again for the states
made afterwards; each error of a method raised in Ruby; objects released
when collected; definitions that fail, and those refused, with why. The
kit's library is required and called in `module_kit.*` and
`module_kit_shared.*`, linked in and loaded.
`tests/mruby/mruby_api_test.c` holds the C entry points that no Ruby method
reaches, among them compiling that runs out of memory at each allocation in
turn, which must leave nothing behind.
