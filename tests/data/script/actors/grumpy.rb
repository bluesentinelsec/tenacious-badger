# An actor that refuses to be made.
class Grumpy < Badger::Actor
  def initialize
    raise(ArgumentError, "not today")
  end
end
