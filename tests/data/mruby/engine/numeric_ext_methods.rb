# The engine's own tests of the numeric-ext gem's methods that upstream's
# suite leaves unrun: Integer#remainder and Float#remainder (which take the
# sign of the receiver), Integer#pow with a modulus and its argument errors,
# Integer#digits of zero and with an invalid base, and Integer#size.

INT_MIN = -9223372036854775807 - 1

assert('Integer#remainder takes the sign of the receiver') do
  assert_equal 1, 7.remainder(3)
  assert_equal(-1, -7.remainder(3))
  assert_equal 1, 7.remainder(-3)
  assert_equal 0, INT_MIN.remainder(-1)
  assert_float 2.0, 7.remainder(2.5)
  assert_raise(ZeroDivisionError) { 7.remainder(0) }
end

assert('Float#remainder takes the sign of the receiver') do
  assert_float 1.5, 7.5.remainder(2)
  assert_float(-1.5, -7.5.remainder(2))
  assert_float 1.5, 7.5.remainder(-2.0)
  assert_equal 7.5, 7.5.remainder(Float::INFINITY)
end

assert('Integer#pow with a modulus reduces as it goes') do
  assert_equal 24, 3.pow(5, 73)
  assert_equal 0, 3.pow(5, 1)
  assert_equal 1, 3.pow(0, 7)
  assert_equal 554286, (2**40).pow(2, 1000003)
end

assert('Integer#pow with a modulus needs Integers and a non-zero modulus') do
  assert_raise(TypeError) { 2.pow(1.5, 3) }
  assert_raise(TypeError) { 2.pow(3, 1.5) }
  assert_raise(ZeroDivisionError) { 2.pow(3, 0) }
end

assert('Integer#digits of zero, and with a base below two') do
  assert_equal [0], 0.digits
  assert_equal [1, 1], 3.digits(2)
  assert_raise(ArgumentError) { 10.digits(-1) }
  assert_raise(ArgumentError) { 10.digits(1) }
  assert_raise(ArgumentError) { 10.digits(0) }
end

assert('Integer#size is the bytes of an Integer') do
  assert_equal 8, 1.size
end

assert('Integer#pow with a modulus past 32 bits multiplies without overflow') do
  assert_equal 4611686016279904257, (2**31).pow(3, 2**62 + 1)
  assert_equal 1, (2**62).pow(2, 2**62 - 1)
  assert_equal 2, (-2).pow(3, 5)
  assert_equal 9223372036854775806, 9223372036854775806.pow(3, 9223372036854775807)
end
