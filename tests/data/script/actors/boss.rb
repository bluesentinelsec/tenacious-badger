require("ship")

class Boss < Ship
  property(:phase, :int, default: 1)
  signal(:enraged)
end
