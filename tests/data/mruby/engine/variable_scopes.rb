# The engine's own tests of mruby's variables (core/variable.c): instance
# variable tables as they fill, empty and are copied, class variables found
# through superclasses and modules, constant lookup and the names of classes
# held by anonymous modules, where upstream's suites leave them unrun.

class VariableFour
  def initialize
    @a = 1
    @b = 2
    @c = 3
    @d = 4
  end

  def add_e
    @e = 5
  end

  def values
    [@a, @b, @c, @d, @e]
  end
end

module VariableCounted
  @@count = 10

  def count
    @@count
  end

  def bump
    @@count += 1
  end
end

class VariableBase
  @@shared = :base

  def shared
    @@shared
  end

  def shared=(value)
    @@shared = value
  end

  def self.shared_from_class_method
    @@shared
  end

  def missing
    @@never_set
  end
end

class VariableDerived < VariableBase
  include VariableCounted

  def derived_shared
    @@shared
  end
end

assert('an instance variable reuses a removed slot of a full table') do
  o = VariableFour.new
  assert_equal 2, o.remove_instance_variable(:@b)
  o.add_e
  assert_equal [1, nil, 3, 4, 5], o.values
end

assert('removing an instance variable missing from a full table is a NameError') do
  o = VariableFour.new
  assert_raise(NameError) { o.remove_instance_variable(:@missing) }
  assert_equal [1, 2, 3, 4, nil], o.values
end

assert('an object whose instance variables were all removed copies to one with none') do
  o = Object.new
  o.instance_exec { @only = 1 }
  o.remove_instance_variable(:@only)
  copy = o.dup
  assert_raise(NameError) { copy.remove_instance_variable(:@only) }
end

assert('remove_instance_variable rejects names that are not instance variable names') do
  o = Object.new
  assert_raise(NameError) { o.remove_instance_variable('@'.to_sym) }
  assert_raise(NameError) { o.remove_instance_variable('@1x'.to_sym) }
  assert_raise(NameError) { o.remove_instance_variable(:plain) }
end

assert('an object of a class without instance variables cannot set one') do
  # mruby raises ArgumentError; CRuby a FrozenError for an Integer.
  assert_raise(ArgumentError) { 1.instance_exec { @x = 1 } }
end

assert('class variables are found through superclasses') do
  d = VariableDerived.new
  assert_equal :base, d.shared
  assert_equal :base, d.derived_shared
  assert_equal :base, VariableBase.shared_from_class_method
end

assert('assigning a class variable of a superclass changes it there') do
  d = VariableDerived.new
  d.shared = :changed
  assert_equal :changed, VariableBase.new.shared
  d.shared = :base
end

assert('class variables of an included module are found from the class') do
  d = VariableDerived.new
  assert_equal 10, d.count
  d.bump
  assert_equal 11, d.count
end

assert('an uninitialized class variable is a NameError') do
  assert_raise(NameError) { VariableBase.new.missing }
end

assert('a constant looked up in an object that is not a class is a TypeError') do
  not_a_module = 1
  assert_raise(TypeError) { not_a_module::Anything }
end

assert('const_missing is called for a missing constant') do
  klass = Class.new do
    def self.const_missing(name)
      [:missing, name]
    end
  end
  assert_equal [:missing, :Nothing], klass::Nothing
  assert_equal [:missing, :Other], klass.const_get(:Other)
end

assert('a class held by an anonymous module is named after it') do
  outer = Module.new
  inner = Class.new
  outer.const_set(:Inner, inner)
  assert_match '#<Module:0x*>::Inner', inner.name
end

assert('a class removed from the anonymous module that held it has no name') do
  outer = Module.new
  inner = Class.new
  outer.const_set(:Gone, inner)
  outer.__send__(:remove_const, :Gone)
  assert_nil inner.name
end

assert('modules that hold each other still inspect') do
  a = Module.new
  b = Module.new
  a.const_set(:B, b)
  b.const_set(:A, a)
  assert_kind_of String, a.inspect
  assert_kind_of String, b.inspect
end

assert('clone copies instance variables and singleton methods') do
  o = Object.new
  o.instance_exec { @kept = :kept }
  def o.extra
    @kept
  end
  copy = o.clone
  assert_equal :kept, copy.extra
end

assert('clone of a class copies its constants and class methods') do
  klass = Class.new do
    const_set(:VALUE, 3)

    def self.twice
      self::VALUE * 2
    end
  end
  copy = klass.clone
  assert_equal 6, copy.twice
  assert_equal 3, copy::VALUE
end
