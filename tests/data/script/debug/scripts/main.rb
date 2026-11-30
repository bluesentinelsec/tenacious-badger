# Flies a ship, for the tests of the debugger: they name its lines.
require("ship")

$score = 0
ship = Ship.make("wren")
first = ship.fire(3)
$score = first
second = ship.fire(4)
$score = second
