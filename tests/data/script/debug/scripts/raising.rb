# Raises and rescues, for the tests of the debugger: they name its lines.
def jam(ship)
  raise(ArgumentError, "jammed")
end

caught = nil
begin
  jam(1)
rescue ArgumentError => error
  caught = error.message
end
$caught = caught
