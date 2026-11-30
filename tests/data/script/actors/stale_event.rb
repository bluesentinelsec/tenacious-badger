# An input event is the engine's only during its on_input: kept, it refuses.
refused = false
begin
  $event.action
rescue Badger::Error => error
  refused = true
end
Check.that(refused, "an event used after its on_input")
