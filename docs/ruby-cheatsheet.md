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
- `print(*objects)` → `nil`: writes their strings, joined, as one record of the log
- `puts(*objects)` → `nil`: writes their strings, a line each, as one record of the log
- `p(*objects)` → the object, an Array of them, or `nil`: writes their inspections to the log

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
