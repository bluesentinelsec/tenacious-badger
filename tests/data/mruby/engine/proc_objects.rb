# The engine's own tests of mruby's Proc (core/proc.c): copies, equality,
# hashes, arity and lambda, and closures made inside aliased methods, where
# upstream's suites leave them unrun.

class ProcAliased
  def make(base)
    [1, 2].map { |x| x + base }
  end
  alias remade make
end

assert('a block made inside an aliased method closes over its locals') do
  assert_equal [11, 12], ProcAliased.new.remade(10)
end

assert('Proc#dup and Proc#clone run the same code') do
  base = 5
  pr = proc { |x| x + base }
  assert_equal 7, pr.dup.call(2)
  assert_equal 8, pr.clone.call(3)
  assert_equal Proc, pr.dup.class
end

assert('Proc#initialize_copy leaves a proc that already has a body unchanged') do
  pr = proc { :first }
  pr.__send__(:initialize_copy, proc { :second })
  assert_equal :first, pr.call
end

assert('Proc#initialize_copy rejects what is not a proc') do
  assert_raise_with_message(ArgumentError, 'not a proc') do
    proc {}.__send__(:initialize_copy, 1)
  end
end

assert('Proc#== and eql? compare the code, not the object') do
  make = -> { proc { |x| x } }
  a = make.call
  b = make.call
  assert_true a == b
  assert_true a.eql?(b)
  assert_false proc { 1 } == proc { 2 }
  assert_false proc { 1 } == 1
  assert_false proc { 1 }.eql?(:one)
end

assert('Proc#hash is equal for procs of the same code') do
  make = -> { proc { |x| x } }
  assert_equal make.call.hash, make.call.hash
  assert_kind_of Integer, proc {}.hash
end

assert('lambda without a block is an ArgumentError') do
  assert_raise_with_message(ArgumentError, 'tried to create Proc object without a block') do
    lambda
  end
end

assert('lambda of a lambda is that lambda') do
  l = ->(x) { x }
  assert_same l, lambda(&l)
end

assert('lambda of a proc is a lambda copy of it') do
  # mruby's behavior; CRuby 3.3 refuses a block that is not a literal.
  pr = proc { |x, y| [x, y] }
  l = lambda(&pr)
  assert_true l.lambda?
  assert_false pr.lambda?
  assert_equal [1, nil], pr.call(1)
end

assert('Proc#arity counts required, optional, rest and post arguments') do
  assert_equal 0, proc { 1 }.arity
  assert_equal 0, proc {}.arity
  assert_equal 2, proc { |a, b| a }.arity
  assert_equal(-2, proc { |a, *b| a }.arity)
  assert_equal 1, proc { |a, b = 1| a }.arity
  assert_equal(-2, ->(a, b = 1) { a }.arity)
  assert_equal 2, ->(a, b) { a }.arity
  assert_equal(-3, ->(a, *b, c) { a }.arity)
end

assert('Proc.new of a subclass makes an instance of it and runs its initialize') do
  $proc_subclass_initialized = false
  klass = Class.new(Proc) do
    def initialize
      $proc_subclass_initialized = true
    end
  end
  pr = klass.new { 42 }
  assert_equal klass, pr.class
  assert_true $proc_subclass_initialized
  assert_equal 42, pr.call
end
