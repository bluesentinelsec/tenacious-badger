# Ruby cheat sheet

The whole Ruby API of the engine on one page, after Raylib's cheat sheet:
one line for each method, with its arguments and what it returns, grouped by
module. Every method is defined in C (`src/script`); [scripting](scripting.md)
says more of each. `tools/check_ruby_cheatsheet.py` checks that this page
names every method the engine defines, and no other.

Ruby's own core library is there too, with the gems that
[scripting](scripting.md#the-gems) lists; this page holds what the engine
adds.

## `Kernel`

- `require(name)` → `true`, or `false` when it had run: runs a script of the project's script roots once, ".rb" left out or not; raises LoadError for a name outside them
- `require_relative(name)` → `true` or `false`: the same, from the directory of the file that calls it, within its root
- `print(*objects)` → `nil`: writes their strings, joined, as one record of the log; with `console`, to `$stdout`
- `puts(*objects)` → `nil`: writes their strings, a line each, as one record of the log; with `console`, to `$stdout`, an Array's elements each on a line
- `p(*objects)` → the object, an Array of them, or `nil`: writes their inspections to the log; with `console`, to `$stdout`
- `gets` → String with its `"\n"`, or `nil` at the end of the input: `$stdin.gets` (`console`)
- `warn(*messages)` → `nil`: writes them to `$stderr`, a line each (`console`)
- `exit(status = true)` → never returns: raises SystemExit; `true` is 0, `false` 1, an Integer itself (`console`)
- `abort(message = nil)` → never returns: writes the message to `$stderr`, and exits 1 (`console`)

## `Badger`

- `Badger.log(*objects)` → `nil`: writes their strings, joined by spaces, to the log at INFO
- `Badger.warn(*objects)` → `nil`: the same, at WARNING
- `Badger.error(*objects)` → `nil`: the same, at ERROR

`Badger::Error` is what the engine raises for a failure of its own.

## `Badger::Actor`

- `Badger::Actor.property(name, kind, default:, min:, max:, choices:, doc:, required:)` → the name: declares a property, with a reader and a writer; `kind` is `:bool`, `:int`, `:float`, `:string`, `:enum`, `:vec2`, `:vec3`, `:vec4`, `:color`, `:resource`, `:scene` or `:actor`
- `Badger::Actor.signal(*names)` → `nil`: declares signals, each a Symbol
- `Badger::Actor.signals` → Array of Symbols: the signals the class declares, its superclass's first
- `Badger::Actor.properties` → Array of Symbols: the class's properties, in the order declared
- `actor.id` → String: the actor's ID in its scene
- `actor.connect(signal, handler)` → the handler: calls it, or the block given, each time the signal is emitted
- `actor.disconnect(signal, handler)` → `true`, or `false` when it was not connected
- `actor.emit(signal, *arguments)` → the actor: calls each handler of the signal with the arguments, in the order connected

## `Badger::InputEvent`

An input event is given to `on_input`, and is the engine's only during it.

- `event.action` → Symbol: the action's name, `:jump`
- `event.value` → `true` for a button, a Float for a trigger, an Array of two Floats for a stick
- `event.phase` → `:started`, `:ongoing`, `:triggered`, `:completed` or `:canceled`
- `event.consume!` → `nil`: no later actor, and no lower scene, gets the event
- `event.consumed?` → `true` or `false`: whether an actor has consumed it

## `Badger::FeatureMissing`

What a script raises when it names a feature its project is not granted
(decision 0009), a `Badger::Error`: its message names the feature and how to
grant it.

- `error.feature` → String: the feature's name, `"console"`

## `Badger::Test`

The test library, which only a run of tests defines, as `badger test`
makes one ([tools](tools.md#testing-a-tool)). A test is a public method
whose name begins with `test_`, of a class under `Badger::Test`; each runs
on an instance of its own. An assertion that does not hold raises
`Badger::Test::Failure`, a `Badger::Error`, whose message says what was
expected and what was got, at the assertion's line.

- `assert_equal(expected, actual)` → `true`: `actual == expected`
- `assert_true(value)` → `true`: the value is `true` itself; `nil` and other objects are not
- `assert_false(value)` → `true`: the value is `false` itself
- `assert_includes(collection, item)` → `true`: `collection.include?(item)`, as of an Array, a Hash or a String
- `assert_raises(error_class) do ... end` → the error: the block raises an `error_class`
- `run_main(args)` → `Badger::Test::Result`: requires `main.rb` and calls a tool's `main(args)`, with the console captured and no input

## `Badger::Test::Result`

What `run_main` returns: what `badger run` would have ended with, and written.

- `result.exit_code` → Integer: 0 when `main` returns; the status of `exit`; 1 for an exception it did not rescue
- `result.stdout` → String: what it wrote to `$stdout`
- `result.stderr` → String: what it wrote to `$stderr`, and the backtrace of an exception it did not rescue

## `IO`

The `console` feature: `STDIN`, `STDOUT` and `STDERR`, also `$stdin`,
`$stdout` and `$stderr`; no script opens another. `ARGV` is an Array of the
program's arguments, as Strings. Reading from `STDOUT`, or writing to
`STDIN`, raises IOError.

- `io.puts(*objects)` → `nil`: their strings, a line each; an Array's elements each on a line
- `io.print(*objects)` → `nil`: their strings, one after another
- `io.write(*objects)` → Integer: the same, and returns the bytes written
- `io << object` → the IO: writes its string, to chain
- `io.gets` → String with its `"\n"`, the rest at the end, or `nil` after it
- `io.read` → String: the rest of the input; `""` at its end
- `io.each_line { |line| }` → the IO: each line of the input, to its end
- `io.flush` → the IO: writes out what the streams hold
- `io.fileno` → 0, 1 or 2
- `io.inspect` → `"#<IO:<STDOUT>>"`

## `SystemExit`

What `exit` and `abort` raise (`console`): no StandardError, so a bare
`rescue` lets it go. A tool's exit code is its status.

- `error.status` → Integer: the status it exits with
- `error.success?` → `true` or `false`: whether the status is 0

## Hooks an actor defines

The engine calls these on a class of `Badger::Actor` that defines them, in
the order [scripting](scripting.md#the-lifecycle) gives. Their values are
never used.

- `initialize`: the instance is made, its properties set
- `enter`: the actor entered its scene, before those under it are ready
- `ready`: the actor and every actor under it have entered
- `fixed_update(dt)`: each fixed tick of the simulation, `dt` its length in seconds
- `update(dt)`: each frame, `dt` the seconds since the last
- `late_update(dt)`: each frame, after every actor's `update`
- `on_input(event)`: an input action's event, a `Badger::InputEvent`
- `on_enabled`, `on_disabled`: the actor became enabled, or disabled
- `on_paused`, `on_resumed`: the actor's scene was paused, or resumed
- `leave`: the actor is leaving its scene
