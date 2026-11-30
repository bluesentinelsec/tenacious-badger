# The tests' checks: each raises, with what it checked, when that is false.
module Check
  def self.that(passed, what)
    if passed != true
      raise(RuntimeError, "check failed: #{what}")
    end
    return nil
  end
end
