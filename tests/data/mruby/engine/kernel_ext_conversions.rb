# The engine's own tests of the conversion functions and call introspection of
# the kernel-ext gem that upstream's suite leaves unrun: Integer() of an
# Integer, of values with a base that is not a String, and of values no
# conversion accepts; caller with a level past the stack or a length of zero;
# and __method__ inside a block of a method.

assert('Integer() of an Integer returns it') do
  assert_equal 5, Integer(5)
  assert_equal(-7, Integer(-7))
end

assert('Integer() with a base takes only a String') do
  assert_raise(ArgumentError) { Integer(5, 2) }
  assert_raise(ArgumentError) { Integer(nil, 2) }
  assert_raise(ArgumentError) { Integer(1.5, 2) }
  assert_equal 5, Integer("101", 2)
end

assert('Integer() of a value with no conversion to Integer raises TypeError') do
  assert_raise(TypeError) { Integer(Object.new) }
  assert_raise(TypeError) { Integer([1]) }
  assert_raise(TypeError) { Integer(true) }
  assert_raise(TypeError) { Integer(nil) }
end

def tb_caller_depth_probe
  [caller(0, 0), caller(10_000), caller(10_000..10_001)]
end

assert('caller of no frames is empty, and past the stack is nil') do
  empty, beyond, beyond_range = tb_caller_depth_probe
  assert_equal [], empty
  assert_nil beyond
  assert_nil beyond_range
end

def tb_method_name_in_block
  [1].map { __method__ }.first
end

def tb_method_name_in_proc
  proc { __method__ }.call
end

assert('__method__ inside a block names the method that holds the block') do
  assert_equal :tb_method_name_in_block, tb_method_name_in_block
  assert_equal :tb_method_name_in_proc, tb_method_name_in_proc
end
