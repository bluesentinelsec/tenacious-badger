# The engine's own tests of rounding to a number of digits, which upstream's
# suites leave unrun: Float#floor, #ceil, #truncate and #round with positive
# and negative ndigits, Integer's with negative ndigits, and their edges (zero,
# a precision beyond a double's, infinities, and results past the 64-bit
# Integer range, which raise RangeError in an engine with no Bignum).

INT_MAX = 9223372036854775807
INT_MIN = -9223372036854775807 - 1

assert('Float#floor and #ceil to positive digits keep a Float') do
  assert_float 1.23, 1.234567.floor(2)
  assert_float 1.24, 1.234567.ceil(2)
  assert_float(-1.24, -1.234567.floor(2))
  assert_float(-1.23, -1.234567.ceil(2))
end

assert('Float#floor and #ceil beyond a double precision return the receiver') do
  assert_equal 1.234567, 1.234567.floor(16)
  assert_equal 1.234567, 1.234567.ceil(20)
end

assert('Float#floor and #ceil of zero') do
  assert_equal 0, 0.0.floor
  assert_equal 0, 0.0.ceil(-2)
  assert_equal 0.0, 0.0.floor(2)
  assert_equal Float, 0.0.ceil(2).class
end

assert('Float#floor and #ceil to negative digits give an Integer with trailing zeros') do
  assert_equal 34500, 34567.89.floor(-2)
  assert_equal 34600, 34567.89.ceil(-2)
  assert_equal 0, 34567.89.floor(-5)
  assert_equal 100000, 34567.89.ceil(-5)
  assert_equal(-34600, -34567.89.floor(-2))
end

assert('Float#floor of a value past the Integer range raises RangeError') do
  assert_raise(RangeError) { 1e20.floor }
  assert_raise(RangeError) { -1e20.ceil }
  assert_raise(RangeError) { 1e20.to_i }
end

assert('Float#floor and #ceil of an infinity or NaN raise FloatDomainError') do
  assert_raise(FloatDomainError) { Float::INFINITY.floor }
  assert_raise(FloatDomainError) { (-Float::INFINITY).ceil(-1) }
  assert_raise(FloatDomainError) { Float::NAN.floor }
end

assert('Float#truncate to digits rounds toward zero') do
  assert_float 1.23, 1.234567.truncate(2)
  assert_float(-1.23, -1.234567.truncate(2))
  assert_equal 34500, 34567.89.truncate(-2)
  assert_equal(-34500, -34567.89.truncate(-2))
end

assert('Float#round to digits rounds half away from zero') do
  assert_float 1.235, 1.234567.round(3)
  assert_equal 34600, 34567.89.round(-2)
  assert_equal(-34600, -34567.89.round(-2))
  assert_equal 3, 2.5.round
  assert_equal(-3, -2.5.round)
end

assert('Float#round beyond the precision of a double returns the receiver or zero') do
  assert_equal 1.5, 1.5.round(18)
  assert_equal 0, 1.5.round(-18)
  assert_equal 0, 123456.0.round(-20)
end

assert('Float#round of an infinity or NaN to positive digits returns it, and to none raises') do
  assert_equal Float::INFINITY, Float::INFINITY.round(2)
  assert_true Float::NAN.round(1).nan?
  assert_raise(FloatDomainError) { Float::INFINITY.round }
  assert_raise(FloatDomainError) { Float::NAN.round(-1) }
end

assert('Integer#floor, #ceil, #round and #truncate with non-negative digits return the receiver') do
  assert_equal 12345, 12345.floor(2)
  assert_equal 12345, 12345.ceil
  assert_equal 12345, 12345.round(0)
  assert_equal 12345, 12345.truncate(1)
end

assert('Integer#ceil to negative digits rounds toward positive infinity') do
  assert_equal 12400, 12345.ceil(-2)
  assert_equal(-12300, -12345.ceil(-2))
end

assert('Integer#floor to negative digits rounds toward negative infinity') do
  assert_equal 12300, 12345.floor(-2)
  assert_equal(-12400, -12345.floor(-2))
end

assert('Integer#truncate to negative digits rounds toward zero') do
  assert_equal 12300, 12345.truncate(-2)
  assert_equal(-12300, -12345.truncate(-2))
end

assert('Integer#round to negative digits rounds a remainder above half away from zero') do
  assert_equal 12400, 12375.round(-2)
  assert_equal(-12400, -12375.round(-2))
end

assert('Integer rounding to more digits than an Integer holds gives zero') do
  assert_equal 0, 12345.floor(-20)
  assert_equal 0, 12345.round(-20)
  assert_equal 0, -12345.truncate(-25)
end

assert('Integer rounding whose result is past the Integer range raises RangeError') do
  assert_raise(RangeError) { INT_MAX.ceil(-18) }
  assert_raise(RangeError) { INT_MIN.floor(-18) }
  assert_raise(RangeError) { INT_MAX.round(-14) }
  assert_raise(RangeError) { INT_MIN.round(-14) }
end

assert('Integer#round to negative digits rounds a remainder below half down, and half away from zero') do
  assert_equal 10, 12.round(-1)
  assert_equal 10, 14.round(-1)
  assert_equal 20, 15.round(-1)
  assert_equal(-20, -15.round(-1))
  assert_equal(-10, -12.round(-1))
  assert_equal 30, 25.round(-1)
end

assert('Integer#ceil and #floor of a multiple of the digits keep it') do
  assert_equal 10, 10.ceil(-1)
  assert_equal(-10, -10.ceil(-1))
  assert_equal 10, 10.floor(-1)
  assert_equal(-10, -10.floor(-1))
  assert_equal 20, 11.ceil(-1)
  assert_equal(-20, -11.floor(-1))
end

assert('Integer rounding to digits wider than an Integer gives zero, or raises RangeError past the range') do
  assert_equal 0, 1.round(-19)
  assert_equal 0, 4999999999999999999.round(-19)
  assert_raise(RangeError) { 5000000000000000000.round(-19) }
  assert_raise(RangeError) { INT_MIN.round(-19) }
  assert_equal 0, INT_MAX.round(-20)
  assert_equal 0, 1.truncate(-19)
  assert_equal 0, 1.floor(-20)
  assert_equal 0, -1.ceil(-20)
  assert_equal 0, 0.ceil(-20)
  assert_raise(RangeError) { 1.ceil(-19) }
  assert_raise(RangeError) { 1.ceil(-20) }
  assert_raise(RangeError) { -1.floor(-20) }
end
