module Enemy
  # A turret that jams when a frame takes more than a second.
  class Turret < Badger::Actor
    def update(dt)
      if dt > 1
        raise(RuntimeError, "jammed")
      end
    end
  end
end
