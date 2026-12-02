# A ship, for the tests of the debugger: they name its lines.
class Ship
  def initialize(name)
    @name = name
    @shots = 0
  end

  def fire(power)
    boost = power * 2
    @shots = @shots + 1
    boost + @shots
  end

  def self.make(name)
    Ship.new(name)
  end
end
