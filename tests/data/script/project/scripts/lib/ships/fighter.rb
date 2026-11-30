# A library that requires another of its root, beside it.
require_relative("../math/vector")
$loaded.push(:fighter)

class Fighter
  def speed
    vector = Vector.new
    return vector.length
  end
end
