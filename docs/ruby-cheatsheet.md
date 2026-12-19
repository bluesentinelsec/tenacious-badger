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

- `require(name)` → `true`, or `false` when it had run: defines a native library of the state's by its name (`"github.com/someone/weather"`), or runs a script of the project's script roots, once, ".rb" left out or not; raises LoadError for a name of neither, or outside the roots
- `require_relative(name)` → `true` or `false`: the same, from the directory of the file that calls it, within its root
- `print(*objects)` → `nil`: writes their strings, joined, as one record of the log; with `console`, to `$stdout`
- `puts(*objects)` → `nil`: writes their strings, a line each, as one record of the log; with `console`, to `$stdout`, an Array's elements each on a line
- `p(*objects)` → the object, an Array of them, or `nil`: writes their inspections to the log; with `console`, to `$stdout`
- `gets` → String with its `"\n"`, or `nil` at the end of the input: `$stdin.gets` (`console`)
- `warn(*messages)` → `nil`: writes them to `$stderr`, a line each (`console`)
- `exit(status = true)` → never returns: raises SystemExit; `true` is 0, `false` 1, an Integer itself (`console`)
- `abort(message = nil)` → never returns: writes the message to `$stderr`, and exits 1 (`console`)

## `Badger`

`Badger::Error` is what the engine raises for a failure of its own.

## `Badger::Cli`

A program's command line, over `badger/cli.h`. Declare it, then `parse`.
Adding an argument is one more `argument` or `option`. Help (`--help`), the
version (`--version`, when one was given) and a wrong command line are
written to the console and raise `SystemExit` (the `console` feature): 0 for
help and the version, 2 for a wrong command line. A bad declaration raises
`Badger::Cli::Error`, a `Badger::Error`.

- `Badger::Cli.program(name, version: nil, description: nil)` → `Badger::Cli::Program`: the program, named as it is typed, capitals included

## `Badger::Cli::Program`

- `program.argument(name, doc: nil, required: true)` → the program: a positional text, in the order they are declared
- `program.option(name, kind, short: nil, default: nil, doc: nil, required: false)` → the program: an option, `kind` one of `:flag`, `:string`, `:integer`, `:float`; `name` `:output_file` is `--output-file`; `short` is one letter
- `program.parse(args)` → `Badger::Cli::Values`: `args` is an Array of Strings, without the program's name

## `Badger::Cli::Values`

- `values[name]` → the value: a String, an Integer, a Float, or `true` or `false` for a flag; `name` is a Symbol or a String

## `Badger::Math`

Vectors, quaternions and matrices from `badger/math.h`. A failure that has
no answer raises `Badger::Math::Error`, a `Badger::Error`.

- `Badger::Math.radians(degrees)` → Float
- `Badger::Math.degrees(radians)` → Float
- `Badger::Math.clamp(value, minimum, maximum)` → Float
- `Badger::Math.lerp(from, to, t)` → Float
- `Badger::Math.smoothstep(edge0, edge1, value)` → Float
- `Badger::Math.wrap_angle(radians)` → Float
- `Badger::Math.nearly_equal(a, b, tolerance)` → `true` or `false`
- `Badger::Math.vec2(x, y)` → `Badger::Math::Vec2`
- `Badger::Math.vec3(x, y, z)` → `Badger::Math::Vec3`
- `Badger::Math.vec4(x, y, z, w)` → `Badger::Math::Vec4`
- `Badger::Math.quat(x, y, z, w)` → `Badger::Math::Quat`
- `Badger::Math.vec2_add(a, b)` → `Badger::Math::Vec2`
- `Badger::Math.vec2_sub(a, b)` → `Badger::Math::Vec2`
- `Badger::Math.vec2_scale(vector, scale)` → `Badger::Math::Vec2`
- `Badger::Math.vec2_dot(a, b)` → Float
- `Badger::Math.vec2_length(vector)` → Float
- `Badger::Math.vec2_distance(a, b)` → Float
- `Badger::Math.vec2_normalize(vector)` → `Badger::Math::Vec2`
- `Badger::Math.vec3_add(a, b)` → `Badger::Math::Vec3`
- `Badger::Math.vec3_cross(a, b)` → `Badger::Math::Vec3`
- `Badger::Math.vec3_length(vector)` → Float
- `Badger::Math.quat_identity` → `Badger::Math::Quat`
- `Badger::Math.quat_mul(a, b)` → `Badger::Math::Quat`
- `Badger::Math.quat_rotate(rotation, vector)` → `Badger::Math::Vec3`
- `Badger::Math.quat_from_axis_angle(axis, angle)` → `Badger::Math::Quat`
- `Badger::Math.mat4_identity` → `Badger::Math::Mat4`
- `Badger::Math.mat4_mul(a, b)` → `Badger::Math::Mat4`
- `Badger::Math.mat4_translation(offset)` → `Badger::Math::Mat4`
- `Badger::Math.mat4_transform_point(matrix, point)` → `Badger::Math::Vec3`
- `Badger::Math.mat4_inverse(matrix)` → `Badger::Math::Mat4`: raises when `matrix` is singular
- `Badger::Math.mat4_look_at(eye, target, up)` → `Badger::Math::Mat4`: raises when the view cannot be built

## `Badger::Math::Vec2`

- `vector.x` → Float
- `vector.y` → Float

## `Badger::Math::Vec3`

- `vector.x` → Float
- `vector.y` → Float
- `vector.z` → Float

## `Badger::Math::Vec4`

- `vector.x` → Float
- `vector.y` → Float
- `vector.z` → Float
- `vector.w` → Float

## `Badger::Math::Quat`

- `rotation.x` → Float
- `rotation.y` → Float
- `rotation.z` → Float
- `rotation.w` → Float

## `Badger::Math::Mat4`

- `matrix.column(index)` → `Badger::Math::Vec4`: `index` is 0, 1, 2 or 3

## `Badger::Data`

The files of the project's `data/` directory, by their names under it, read
through the VFS: from the project's directory in `badger run` and
`badger test`, and from the program's package once `badger build` has
shipped it ([tools](tools.md#data)). Each failure raises
`Badger::Data::Error`, a `Badger::Error`.

- `Badger::Data.read(name)` → String: the bytes of `data/<name>`, whole: `Badger::Data.read("words/hello.txt")`; raises for a name that is missing, a directory, or not a path under `data/`
- `Badger::Data.exist?(name)` → `true` or `false`: whether `data/<name>` is a file

## `Badger::Log`

The engine's loggers, on Python's model ([logging](logging.md), decision
0020): named with dots in a hierarchy, the root `""`. A level is a Symbol of
a registered name, `:debug`, `:info`, `:warning`, `:error`, `:trace`,
`:fatal` or one a program adds, or an Integer; `:notset` and `:off` are
thresholds only. A message is one String, made with interpolation. An
invalid argument raises `Badger::Log::Error`, a `Badger::Error`; a handler
that fails to write raises nothing, and is reported and counted instead.

- `Badger::Log.get(name)` → `Badger::Log`: the logger of a name, made with its ancestors if it is new; `""` is the root
- `Badger::Log.add_level(level, name)` → the name: registers a level, an Integer from 1 to 999, with a Symbol: `Badger::Log.add_level(25, :audit)`
- `log.debug(message)` → `nil`: writes the message at DEBUG, if the logger's level passes it
- `log.info(message)` → `nil`: the same, at INFO
- `log.warning(message)` → `nil`: the same, at WARNING
- `log.error(message)` → `nil`: the same, at ERROR
- `log.log(level, message)` → `nil`: the same, at any level: `log.log(:audit, "#{user} signed in")`
- `log.name` → String: the whole name, `"root"` for the root
- `log.level` → Symbol or Integer: the logger's own threshold; `:notset` when it takes its parent's
- `log.level=(level)` → the level: sets the threshold
- `log.effective_level` → Symbol or Integer: the threshold that applies, its own or its nearest ancestor's
- `log.enabled?(level)` → `true` or `false`: whether a record of the level would pass
- `log.propagates?` → `true` or `false`: whether its records go on to its parent's handlers
- `log.propagate=(flag)` → the flag: turns that on or off
- `log.add_handler(handler)` → the logger: attaches a `Badger::Log::Handler`; at most eight
- `log.remove_handler(handler)` → the logger: detaches it
- `log.clear_handlers` → the logger: detaches every handler
- `log.handler_count` → Integer: the logger's own handlers

## `Badger::Log::Handler`

Where records go, with a level and a format of its own: fields in braces,
`{time}`, `{level}`, `{name}`, `{message}`, `{file}`, `{line}` and
`{thread}`.

- `Badger::Log::Handler.console` → `Badger::Log::Handler`: debug, info and warning to standard output; error and above to standard error
- `Badger::Log::Handler.stderr` → `Badger::Log::Handler`: writes to standard error, a line a record
- `Badger::Log::Handler.stdout` → `Badger::Log::Handler`: writes to standard output
- `handler.level` → Symbol or Integer: its threshold, `:notset` to pass all its logger passes
- `handler.level=(level)` → the level: sets it
- `handler.format` → String: its format, at first `"[{level}] [{name}] {message}"`
- `handler.format=(format)` → the format: sets it
- `handler.flush` → the handler: delivers what it holds; a failure is counted, not raised
- `handler.failures` → Integer: how many times it has failed to write a record or to flush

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
