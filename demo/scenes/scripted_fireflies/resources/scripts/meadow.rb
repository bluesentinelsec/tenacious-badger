# The meadow holds the fireflies, and is ready once they all are.
class Meadow < Badger::Actor
  def ready
    log = Badger::Log.get("demo.scripted_fireflies")
    log.info("The meadow is ready: its fireflies are lit.")
  end
end
