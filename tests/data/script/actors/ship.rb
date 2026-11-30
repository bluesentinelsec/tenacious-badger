# An actor of every property kind and every hook, which records each call.
class Ship < Badger::Actor
  property(:speed, :float, default: 12, min: 0, doc: "Its top speed.")
  property(:lives, :int, default: 3, min: 1, max: 9)
  property(:name, :string, default: "Swift")
  property(:armed, :bool)
  property(:mode, :enum, choices: [:cruise, "attack"], default: :attack)
  property(:heading, :vec3, default: [0, 1, 0])
  property(:tint, :color)
  property(:hull, :resource, required: true)
  signal(:destroyed, :hit)

  def initialize
    $made.push([self.id, self.speed])
  end

  def enter
    $calls.push([:enter, self.id])
  end

  def ready
    $calls.push([:ready, self.id])
  end

  def fixed_update(dt)
    $calls.push([:fixed_update, dt])
  end

  def update(dt)
    $calls.push([:update, dt])
  end

  def late_update(dt)
    $calls.push([:late_update, dt])
  end

  def on_input(event)
    $calls.push([:on_input, event.action, event.value, event.phase])
    # Kept to show that an event is used only during its on_input.
    $event = event
    if event.action == :take
      event.consume!
    end
  end

  def on_enabled
    $calls.push([:on_enabled, self.id])
  end

  def on_disabled
    $calls.push([:on_disabled, self.id])
  end

  def on_paused
    $calls.push([:on_paused, self.id])
  end

  def on_resumed
    $calls.push([:on_resumed, self.id])
  end

  def leave
    $calls.push([:leave, self.id])
    $ship = self
  end
end
