# The engine's own tests of mruby's exceptions (core/error.c): the forms of
# raise, the messages and backtraces exceptions carry, and the formatting
# that builds messages from C, where upstream's suites leave them unrun.

assert('Exception#to_s is the class name when no message was given') do
  assert_equal 'Exception', Exception.new.to_s
  assert_equal 'RuntimeError', RuntimeError.new.message
end

assert('Exception#inspect shows the message and the class, or the class alone') do
  assert_equal 'boom (RuntimeError)', RuntimeError.new('boom').inspect
  assert_equal 'RuntimeError', RuntimeError.new.inspect
end

assert('Exception#set_backtrace keeps an array of strings and returns it') do
  e = RuntimeError.new('x')
  trace = ['a.rb:1', 'b.rb:2']
  assert_same trace, e.set_backtrace(trace)
  assert_equal ['a.rb:1', 'b.rb:2'], e.backtrace
  assert_equal [], e.set_backtrace([])
  assert_equal [], e.backtrace
end

assert('Exception#set_backtrace rejects what is not an array of strings') do
  e = RuntimeError.new('x')
  assert_raise_with_message(TypeError, 'backtrace must be Array of String') do
    e.set_backtrace(1)
  end
  assert_raise_with_message(TypeError, 'backtrace must be Array of String') do
    e.set_backtrace(['a.rb:1', 2])
  end
end

assert('raise with an exception object and a message raises a copy with that message') do
  original = ArgumentError.new('first')
  raised = assert_raise(ArgumentError) { raise original, 'second' }
  assert_equal 'second', raised.message
  assert_equal 'first', original.message
  assert_not_same original, raised
end

assert('raise with an exception object alone raises that object') do
  original = ArgumentError.new('only')
  raised = assert_raise(ArgumentError) { raise original }
  assert_same original, raised
end

assert('raise with a class and a message raises a new instance with that message') do
  raised = assert_raise(IndexError) { raise IndexError, 'out' }
  assert_equal IndexError, raised.class
  assert_equal 'out', raised.message
end

assert('raise with neither an exception class nor an exception object is a TypeError') do
  assert_raise_with_message(TypeError, 'exception class/object expected') { raise 1 }
  assert_raise(TypeError) { raise 'message', 'extra' }
end

assert('raise with a class whose instances are not exceptions raises an exception') do
  # mruby raises Exception itself here; CRuby a TypeError, which is one.
  assert_raise(Exception) { raise Object }
end

assert('raise with no argument is a RuntimeError') do
  assert_raise(RuntimeError) { raise }
end

assert('fail is raise') do
  assert_raise_with_message(KeyError, 'gone') { fail KeyError, 'gone' }
end

assert('break leaves a block that a C method yields to') do
  assert_equal 20, [1, 2, 3].index { |x| break x * 10 if x == 2 }
  assert_equal :stopped, [3, 1, 2].sort { |a, b| break :stopped }
  assert_equal 7, Array.new(3) { |i| break 7 }
end

assert('deep recursion raises SystemStackError') do
  def error_recurse_forever(n)
    error_recurse_forever(n + 1) + 1
  end
  raised = assert_raise(SystemStackError) { error_recurse_forever(0) }
  assert_equal 'stack level too deep', raised.message
end

assert('a frozen object refuses a singleton method') do
  o = Object.new
  class << o; end
  o.freeze
  assert_raise(FrozenError) do
    def o.late; end
  end
end

assert('a frozen object refuses a removed instance variable') do
  o = Object.new
  o.freeze
  assert_raise(FrozenError) { o.remove_instance_variable(:@x) }
end

assert('redefining a named Struct replaces it') do
  first = Struct.new('ErrorRedefined', :a)
  second = Struct.new('ErrorRedefined', :b)
  assert_not_same first, second
  assert_same second, Struct::ErrorRedefined
  assert_equal [:b], Struct::ErrorRedefined.members
end

assert('mrb_format copies a % that ends the format') do
  assert_equal 'tail%', TestVFormat.z('tail%')
  assert_equal 'tail%!', TestVFormat.z('tail%!')
end

assert('mrb_format copies a backslash that ends the format') do
  assert_equal 'tail\\', TestVFormat.z('tail\\')
end

assert('mrb_format rejects an unknown specifier') do
  assert_raise_with_message(ArgumentError, 'malformed format string - %q') do
    TestVFormat.z('bad %q')
  end
end
