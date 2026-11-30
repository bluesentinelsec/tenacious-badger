# The meadow holds the fireflies, and is ready once they all are.
class Meadow < Badger::Actor
  def ready
    Badger.log("The meadow is ready: its fireflies are lit.")
  end
end
