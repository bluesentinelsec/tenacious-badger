require_relative("engine")
$order.push(:ship)

class Ship
  def speed
    return Engine::SPEED
  end
end
