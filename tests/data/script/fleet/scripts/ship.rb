# A ship of the fleet, which records each hook it is given.
class Ship < Badger::Actor
  property(:speed, :float, default: 2)
  property(:name, :string)

  def enter
    id = self.id
    $events.push("enter #{id}")
  end

  def ready
    id = self.id
    name = self.name
    speed = self.speed
    $events.push("ready #{id} #{name} #{speed}")
  end

  def update(dt)
    id = self.id
    $events.push("update #{id} #{dt}")
  end

  def late_update(dt)
    id = self.id
    $events.push("late #{id} #{dt}")
  end

  def on_input(event)
    id = self.id
    action = event.action
    $events.push("input #{id} #{action}")
    # The lead takes what is its to take, before its wing sees it.
    if action == :take
      event.consume!
    end
  end

  def on_paused
    id = self.id
    $events.push("paused #{id}")
  end

  def on_disabled
    id = self.id
    $events.push("disabled #{id}")
  end

  def leave
    id = self.id
    $events.push("leave #{id}")
  end
end
