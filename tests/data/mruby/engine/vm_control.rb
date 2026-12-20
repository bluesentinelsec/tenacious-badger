# The engine's own tests of mruby's virtual machine (core/vm.c): how break,
# next, return and retry leave blocks and methods, the order ensure clauses
# run in, super with blocks and arguments, method_missing, and the argument
# checks of methods and lambdas, where upstream's suites leave them unrun.

class VmParent
  def greet(name, punctuation = '.', &block)
    text = "hello #{name}#{punctuation}"
    block ? block.call(text) : text
  end

  def keywords(a:, b: 2)
    [a, b]
  end
end

class VmChild < VmParent
  def greet(name, punctuation = '!')
    super
  end

  def greet_upcase(name)
    greet(name) { |text| text.upcase }
  end

  def keywords(a:, b: 3)
    super(a: a, b: b)
  end
end

class VmGhost
  def method_missing(name, *args, &block)
    if name.to_s.start_with?('ghost_')
      [name, args, block ? block.call : nil]
    else
      super
    end
  end

  def respond_to_missing?(name, include_private = false)
    name.to_s.start_with?('ghost_') || super
  end
end

assert('ensure clauses run innermost first, also on break, next and return') do
  order = []
  [1].each do
    begin
      begin
        break
      ensure
        order << :inner
      end
    ensure
      order << :outer
    end
  end
  [1].each do
    begin
      next
    ensure
      order << :next
    end
  end
  leave = lambda do
    begin
      return :returned
    ensure
      order << :return
    end
  end
  assert_equal :returned, leave.call
  assert_equal [:inner, :outer, :next, :return], order
end

assert('a value from ensure does not replace the value of the body') do
  result = begin
    :body
  ensure
    :ensure
  end
  assert_equal :body, result
end

assert('an exception raised in ensure replaces the one in flight') do
  raised = assert_raise(ArgumentError) do
    begin
      raise TypeError, 'first'
    ensure
      raise ArgumentError, 'second'
    end
  end
  assert_equal 'second', raised.message
end

assert('retry runs the begin block again') do
  attempts = 0
  result = begin
    attempts += 1
    raise 'again' if attempts < 3
    attempts
  rescue
    retry
  end
  assert_equal 3, result
end

assert('return from a proc returns from the method that made it') do
  klass = Class.new do
    def run
      [1, 2, 3].each { |x| return x * 2 if x == 2 }
      :not_reached
    end
  end
  assert_equal 4, klass.new.run
end

assert('return from a proc whose method has returned is a LocalJumpError') do
  klass = Class.new do
    def make
      proc { return 1 }
    end
  end
  orphan = klass.new.make
  assert_raise(LocalJumpError) { orphan.call }
end

assert('break from a proc whose method has returned is a LocalJumpError') do
  klass = Class.new do
    def make
      proc { break 1 }
    end
  end
  orphan = klass.new.make
  assert_raise(LocalJumpError) { orphan.call }
end

assert('break from a block ends the method that yields to it') do
  klass = Class.new do
    def each_twice
      yield 1
      yield 2
      :finished
    end
  end
  assert_equal :stopped, klass.new.each_twice { |x| break :stopped if x == 1 }
  assert_equal :finished, klass.new.each_twice { |x| next x }
end

assert('next in a block gives the block its value') do
  assert_equal [2, 0, 6], [1, 2, 3].map { |x| next 0 if x == 2; x * 2 }
end

assert('implicit super passes the arguments as they are now') do
  assert_equal 'hello bob!', VmChild.new.greet('bob')
  assert_equal 'hello bob?', VmChild.new.greet('bob', '?')
end

assert('implicit super passes the block') do
  assert_equal 'HELLO ANN!', VmChild.new.greet_upcase('ann')
end

assert('super passes keyword arguments') do
  assert_equal [1, 3], VmChild.new.keywords(a: 1)
  assert_equal [1, 5], VmChild.new.keywords(a: 1, b: 5)
end

assert('super with no superclass method is a NoMethodError') do
  klass = Class.new do
    def lonely
      super
    end
  end
  assert_raise(NoMethodError) { klass.new.lonely }
end

assert('method_missing receives the name, arguments and block') do
  ghost = VmGhost.new
  assert_equal [:ghost_call, [1, 2], :block], ghost.ghost_call(1, 2) { :block }
  assert_equal [:ghost_bare, [], nil], ghost.ghost_bare
  assert_true ghost.respond_to?(:ghost_call)
  assert_false ghost.respond_to?(:real_call)
  assert_raise(NoMethodError) { ghost.real_call }
end

assert('a missing method on nil is a NoMethodError naming it') do
  raised = assert_raise(NoMethodError) { nil.no_such_method }
  assert_equal :no_such_method, raised.name
end

assert('methods check how many arguments they are given') do
  klass = Class.new do
    def two(a, b); end
    def at_least_one(a, *rest); end
    def one_or_two(a, b = 1); end
  end
  o = klass.new
  assert_raise(ArgumentError) { o.two(1) }
  assert_raise(ArgumentError) { o.two(1, 2, 3) }
  assert_raise(ArgumentError) { o.at_least_one }
  assert_raise(ArgumentError) { o.one_or_two(1, 2, 3) }
end

assert('methods check their keyword arguments') do
  o = VmParent.new
  assert_raise(ArgumentError) { o.keywords }
  assert_raise(ArgumentError) { o.keywords(a: 1, c: 2) }
  assert_equal [1, 2], o.keywords(a: 1)
  assert_equal [1, 2], o.keywords(**{ a: 1 })
end

assert('lambdas check their arguments; procs do not') do
  l = ->(a, b) { [a, b] }
  assert_raise(ArgumentError) { l.call(1) }
  assert_raise(ArgumentError) { l.call(1, 2, 3) }
  pr = proc { |a, b| [a, b] }
  assert_equal [1, nil], pr.call(1)
  assert_equal [1, 2], pr.call(1, 2, 3)
  assert_equal [1, 2], pr.call([1, 2])
end

assert('a block takes rest, post and keyword parameters') do
  pr = proc { |a, *rest, z, key: :none, **others, &blk| [a, rest, z, key, others] }
  assert_equal [1, [2, 3], 4, :none, {}], pr.call(1, 2, 3, 4)
  assert_equal [1, [], 2, :k, { x: 1 }], pr.call(1, 2, key: :k, x: 1)
end

assert('yield passes arrays apart to a block of several parameters') do
  klass = Class.new do
    def pair
      yield [1, 2]
    end
  end
  assert_equal 3, klass.new.pair { |a, b| a + b }
  assert_equal [1, 2], klass.new.pair { |a| a }
end

assert('__send__ calls a method by name with arguments and a block') do
  assert_equal 'hello x.', VmParent.new.__send__(:greet, 'x')
  assert_equal 'HELLO Y.', VmParent.new.__send__(:greet, 'y') { |t| t.upcase }
end

assert('a while loop with break gives its value, and next skips ahead') do
  i = 0
  seen = []
  result = while i < 10
    i += 1
    next if i.odd?
    seen << i
    break :done if i >= 6
  end
  assert_equal :done, result
  assert_equal [2, 4, 6], seen
end

assert('until and loop end as their conditions say') do
  n = 0
  n += 1 until n == 4
  assert_equal 4, n
  count = 0
  value = loop do
    count += 1
    break count * 10 if count == 3
  end
  assert_equal 30, value
end

assert('an exception crosses many method frames to its rescue') do
  klass = Class.new do
    def deep(n)
      n.zero? ? raise(IndexError, 'bottom') : deep(n - 1)
    end
  end
  raised = assert_raise(IndexError) { klass.new.deep(50) }
  assert_equal 'bottom', raised.message
end

class VmKeywordParent
  def keywords(a:, b: 2, **rest)
    [a, b, rest]
  end

  def mixed(x, y = 1, *more, a:, b: 2)
    [x, y, more, a, b]
  end
end

class VmKeywordChild < VmKeywordParent
  def keywords(a:, b: 3)
    super
  end

  def mixed(x, y = 5, *more, a:, b: 4)
    a = a * 10
    super
  end
end

class VmKeywordRestChild < VmKeywordParent
  def keywords(a:, **rest)
    super
  end
end

class VmKeywordBlockChild < VmKeywordParent
  def keywords(a:, b: 3)
    [1].map do |unused|
      super
    end.first
  end
end

assert('implicit super passes keyword arguments as they are now') do
  assert_equal [1, 3, {}], VmKeywordChild.new.keywords(a: 1)
  assert_equal [1, 5, {}], VmKeywordChild.new.keywords(a: 1, b: 5)
  assert_equal [7, 5, [], 10, 4], VmKeywordChild.new.mixed(7, a: 1)
  assert_equal [7, 8, [9], 10, 6], VmKeywordChild.new.mixed(7, 8, 9, a: 1, b: 6)
end

assert('implicit super passes the remaining keywords with the named ones') do
  assert_equal [1, 2, {c: 3}], VmKeywordRestChild.new.keywords(a: 1, c: 3)
  assert_equal [1, 5, {}], VmKeywordRestChild.new.keywords(a: 1, b: 5)
end

assert('implicit super in a block passes the method\'s keyword arguments') do
  assert_equal [1, 3, {}], VmKeywordBlockChild.new.keywords(a: 1)
end
