# The engine's own tests of Kernel's methods in mruby's core (core/kernel.c):
# inspect, <=>, block_given?, initialize_copy, respond_to? and the case
# equality of splatted when clauses, where upstream's suites leave them unrun.

$kernel_block_given_at_top_level = block_given?

class KernelInspected
  def initialize(value)
    @value = value
  end
end

class KernelSelfReferent
  def initialize
    @me = self
  end
end

assert('block_given? at the top level of a file is false') do
  assert_false $kernel_block_given_at_top_level
end

assert('Object#inspect shows the instance variables') do
  assert_match '#<KernelInspected:0x* @value=1>', KernelInspected.new(1).inspect
  assert_match '#<KernelInspected:0x* @value="text">', KernelInspected.new('text').inspect
end

assert('Object#inspect without instance variables is to_s') do
  o = Object.new
  assert_equal o.to_s, o.inspect
end

assert('Object#inspect of an object that holds itself stops at the repeat') do
  assert_match '#<KernelSelfReferent:0x* @me=#<KernelSelfReferent:0x* ...>>',
               KernelSelfReferent.new.inspect
end

assert('Object#inspect is to_s when to_s is overridden') do
  klass = Class.new do
    def initialize
      @hidden = 1
    end

    def to_s
      'shown'
    end
  end
  assert_match '#<*:0x*>', klass.new.inspect
  assert_equal 'shown', klass.new.to_s
end

assert('Kernel#__inspect_recursive? is false outside inspect') do
  assert_false Object.new.__inspect_recursive?
end

assert('Kernel#<=> is 0 for equal objects and nil otherwise') do
  o = Object.new
  assert_equal 0, o <=> o
  assert_nil o <=> Object.new
end

assert('Kernel#<=> that == calls back ends in nil') do
  klass = Class.new do
    def ==(other)
      (self <=> other) == 0
    end
  end
  a = klass.new
  assert_nil a <=> klass.new
end

assert('block_given? in a method sees its block') do
  klass = Class.new do
    def plain
      block_given?
    end

    def with_closure
      keep = proc { 1 }
      keep.call
      block_given?
    end

    def in_a_block
      [1].map { block_given? }.first
    end

  end
  o = klass.new
  assert_true o.plain {}
  assert_false o.plain
  assert_true o.with_closure {}
  assert_false o.with_closure
  assert_true o.in_a_block {}
  assert_false o.in_a_block
end

assert('Kernel#initialize_copy accepts the receiver or an object of its class') do
  o = Object.new
  assert_same o, o.__send__(:initialize_copy, o)
  assert_same o, o.__send__(:initialize_copy, Object.new)
end

assert('Kernel#initialize_copy rejects an object of another class') do
  assert_raise_with_message(TypeError, 'initialize_copy should take same class object') do
    Object.new.__send__(:initialize_copy, 1)
  end
end

assert('respond_to? asks respond_to_missing? when the method is missing') do
  klass = Class.new do
    def respond_to_missing?(name, include_private)
      name == :ghost
    end
  end
  assert_true klass.new.respond_to?(:ghost)
  assert_false klass.new.respond_to?(:other)
  assert_true klass.new.respond_to?(:to_s)
end

assert('Object#inspect of an object whose to_s is undefined') do
  klass = Class.new do
    undef_method :to_s
  end
  assert_match '#<*:0x*>', klass.new.inspect
end

assert('a splatted when clause compares with each element') do
  result = case 2
           when *(1..3) then :in_range
           else :outside
           end
  assert_equal :in_range, result
  result = case 5
           when *(1..3) then :in_range
           else :outside
           end
  assert_equal :outside, result
end

assert('a splatted when clause of an object without to_a compares with it') do
  result = case 3
           when *String then :string
           else :other
           end
  assert_equal :other, result
  result = case 3
           when *Integer then :integer
           else :other
           end
  assert_equal :integer, result
end

assert('a splatted when clause of nil matches nothing') do
  result = case nil
           when *nil then :matched
           else :unmatched
           end
  assert_equal :unmatched, result
end

assert('hash of an integer too wide to be immediate follows its value') do
  big = 2**62
  assert_equal big.hash, (2**62).hash
  assert_equal big.object_id, (2**62).object_id
end

class KernelDefinedMethods
  define_method(:defined_in_the_class_body) do
    block_given?
  end

  def define_given(name)
    self.class.define_method(name) do
      block_given?
    end
  end
end

assert('block_given? in a define_method body asks the method the body was written in') do
  o = KernelDefinedMethods.new
  assert_false o.defined_in_the_class_body
  assert_false(o.defined_in_the_class_body { 1 })
  o.define_given(:defined_without_a_block)
  assert_false(o.defined_without_a_block { 1 })
  o.define_given(:defined_with_a_block) { 1 }
  assert_true o.defined_with_a_block
end
