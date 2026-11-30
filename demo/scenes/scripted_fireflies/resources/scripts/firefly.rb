# A firefly that wanders a figure of eight and glows as it goes. Each is an
# actor of fireflies.scene.json whose script component names Firefly; the
# scene sets its properties, and the engine calls its hooks.
class Firefly < Badger::Actor
  property(:center, :vec2, doc: "The middle of its figure, in design pixels from the middle.")
  property(:radius, :float, default: 100.0, min: 0.0, doc: "How far it wanders from the middle.")
  property(:speed, :float, default: 1.0, min: 0.0, doc: "Turns of its figure a second, about.")
  property(:phase, :float, doc: "Where in its figure it starts.")
  property(:color, :color, doc: "The color of its glow.")
  signal(:flashed)

  def ready
    @time = self.phase
    @glow = 0.0
    @bright = false
    # The demo reads where it is from here; it is updated in place.
    @position = [0.0, 0.0]
  end

  def fixed_update(dt)
    @time = @time + dt * self.speed * Math::PI / 2.0
    center = self.center
    radius = self.radius
    @position[0] = center[0] + radius * Math.cos(@time)
    @position[1] = center[1] + radius * Math.sin(2.0 * @time) / 2.0
    @glow = 0.5 + 0.5 * Math.sin(@time * 3.0)
    bright = @glow > 0.95
    if bright && @bright == false
      self.emit(:flashed, self.id)
    end
    @bright = bright
  end
end
