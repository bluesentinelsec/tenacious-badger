# Ruby's handlers are blocks, or anything that responds to call; they run in
# the order connected, with what emit is given, until disconnected.
$heard = []
first = $ship.connect(:hit) do |damage, by|
  $heard.push([:first, damage, by])
end
second = lambda do |*arguments|
  $heard.push([:second] + arguments)
end
$ship.connect(:hit, second)
$ship.connect(:enraged) do
  $heard.push(:enraged)
end

emitted = $ship.emit(:hit, 5, :laser)
Check.that(emitted.equal?($ship), "emit gives back the actor")
Check.that($ship.disconnect(:hit, first) == true, "disconnected")
Check.that($ship.disconnect(:hit, first) == false, "disconnected once")
Check.that($ship.disconnect(:destroyed, first) == false, "never connected")
$ship.emit(:hit, 1)
$ship.emit(:enraged)
$ship.emit(:destroyed)

expected = [[:first, 5, :laser], [:second, 5, :laser], [:second, 1], :enraged]
Check.that($heard == expected, "what the handlers heard")
