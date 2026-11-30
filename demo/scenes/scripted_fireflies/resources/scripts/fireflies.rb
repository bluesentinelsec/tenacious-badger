# Fireflies that wander a meadow in figures of eight and glow as they go.
# Each is an actor of fireflies.scene.json whose script component names
# Firefly; the scene sets its properties, and the engine calls its hooks.

class Firefly < Badger::Actor
  property :center, :vec2, doc: "The middle of its figure, in design pixels from the middle."
  property :radius, :float, default: 100, min: 0, doc: "How far it wanders from the middle."
  property :speed, :float, default: 1, min: 0, doc: "Turns of its figure a second, about."
  property :phase, :float, doc: "Where in its figure it starts."
  property :color, :color, doc: "The color of its glow."
  signal :flashed

  def ready
    @time = phase
    @glow = 0.0
    @position = center.dup
    @bright = false
  end

  def fixed_update(seconds)
    @time += seconds * speed * 2 * Math::PI / 4
    @position = [center[0] + radius * Math.cos(@time),
                 center[1] + radius * Math.sin(2 * @time) / 2]
    @glow = 0.5 + 0.5 * Math.sin(@time * 3)
    bright = @glow > 0.95
    emit(:flashed, id) if bright && !@bright
    @bright = bright
  end
end

# The meadow holds the fireflies, and is ready once they all are.
class Meadow < Badger::Actor
  def ready
    Badger.log("The meadow is ready: its fireflies are lit.")
  end
end
