# A ship that falls apart each frame.
class Wreck < Badger::Actor
  def update(dt)
    raise(RuntimeError, "it fell apart")
  end
end
