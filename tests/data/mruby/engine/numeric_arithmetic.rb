# The engine's own tests of Integer and Float arithmetic that upstream's
# suites leave unrun: the operator methods called as methods (the VM inlines
# the operators, so only a call through __send__ reaches them), their identities
# and overflow edges, division by zero, powers, shifts and comparisons. The
# engine's Integer is 64 bits wide with no Bignum, so a result past its range
# raises RangeError.

INT_MAX = 9223372036854775807
INT_MIN = -9223372036854775807 - 1

assert('Integer#+ called as a method adds, keeps either side when the other is zero, and widens to Float') do
  assert_equal 5, 2.__send__(:+, 3)
  assert_equal 7, 0.__send__(:+, 7)
  assert_equal 7, 7.__send__(:+, 0)
  assert_equal 2.5, 2.__send__(:+, 0.5)
  assert_raise(RangeError) { INT_MAX.__send__(:+, 1) }
end

assert('Integer#- called as a method subtracts, widens to Float and raises past the range') do
  assert_equal(-1, 2.__send__(:-, 3))
  assert_equal 1.5, 2.__send__(:-, 0.5)
  assert_raise(RangeError) { INT_MIN.__send__(:-, 1) }
end

assert('Integer#* called as a method keeps the identities of 0 and 1 and raises past the range') do
  assert_equal 0, 0.__send__(:*, 12345)
  assert_equal 12345, 1.__send__(:*, 12345)
  assert_equal 0, 12345.__send__(:*, 0)
  assert_equal 12345, 12345.__send__(:*, 1)
  assert_equal 42, 6.__send__(:*, 7)
  assert_equal 3.0, 2.__send__(:*, 1.5)
  assert_raise(RangeError) { INT_MAX.__send__(:*, 2) }
end

assert('Integer#/ called as a method floors, widens to Float and refuses zero') do
  assert_equal 3, 7.__send__(:/, 2)
  assert_equal(-4, -7.__send__(:/, 2))
  assert_equal 3.5, 7.__send__(:/, 2.0)
  assert_raise(ZeroDivisionError) { 7.__send__(:/, 0) }
  assert_raise(RangeError) { INT_MIN.__send__(:/, -1) }
end

assert('Integer#div floors, refuses zero and raises on the one overflowing quotient') do
  assert_equal(-4, -7.div(2))
  assert_raise(ZeroDivisionError) { 7.div(0) }
  assert_raise(RangeError) { INT_MIN.div(-1) }
end

assert('Integer#% takes the sign of the divisor, refuses zero, and widens to Float') do
  assert_equal 0, 0 % 5
  assert_equal 1, 7 % 3
  assert_equal 2, -7 % 3
  assert_equal(-2, 7 % -3)
  assert_equal 0, INT_MIN % -1
  assert_equal 1.5, 7 % 2.75
  assert_raise(ZeroDivisionError) { 7 % 0 }
end

assert('Integer#divmod floors the quotient and refuses zero') do
  assert_equal [2, 1], 7.divmod(3)
  assert_equal [-3, 2], -7.divmod(3)
  assert_equal [-3, -2], 7.divmod(-3)
  assert_raise(ZeroDivisionError) { 7.divmod(0) }
  assert_raise(RangeError) { INT_MIN.divmod(-1) }
end

assert('Integer#divmod with a Float floors the quotient and returns a Float remainder') do
  quotient, remainder = 7.divmod(2.0)
  assert_equal 3, quotient
  assert_equal Integer, quotient.class
  assert_equal 1.0, remainder
  assert_equal Float, remainder.class
  assert_equal [-4, 1.0], -7.divmod(2.0)
  assert_equal [-4, -1.0], 7.divmod(-2.0)
  assert_equal [2, 1.5], 7.divmod(2.75)
  assert_raise(ZeroDivisionError) { 7.divmod(0.0) }
end

assert('Integer#fdiv divides as floats, and Numeric#fdiv refuses a Numeric that is no Float') do
  assert_equal 3.5, 7.fdiv(2)
  assert_raise(TypeError) { Numeric.new.fdiv(4) }
end

assert('Integer#** raises past the range, widens for Float or negative powers, and refuses non-numbers') do
  assert_equal 1024, 2 ** 10
  assert_equal 4611686018427387904, 2 ** 62
  assert_float 1.4142135623730951, 2 ** 0.5
  assert_raise(RangeError) { 2 ** 63 }
  assert_raise(RangeError) { 2 ** 64 }
  assert_raise(TypeError) { 2 ** nil }
end

assert('Integer#~, #& and #| combine bits') do
  assert_equal(-6, ~5)
  assert_equal 0, ~(-1)
  assert_equal 2, 6 & 3
  assert_equal 7, 6 | 3
  assert_equal 5, 6 ^ 3
end

assert('Integer#<< shifts left, and right for a negative count, raising past the range') do
  assert_equal 5, 5 << 0
  assert_equal 0, 0 << 70
  assert_equal 40, 5 << 3
  assert_equal 2, 8 << -2
  assert_equal 4611686018427387904, 1 << 62
  assert_equal INT_MIN, -1 << 63
  assert_raise(RangeError) { 1 << 63 }
  assert_raise(RangeError) { 1 << 64 }
  assert_raise(RangeError) { -2 << 63 }
  assert_raise(RangeError) { -1 << 64 }
  assert_raise(RangeError) { 1 << INT_MIN }
end

assert('Integer#>> shifts right, and left for a negative count, keeping the sign') do
  assert_equal 8, 8 >> 0
  assert_equal 0, 0 >> 3
  assert_equal 2, 8 >> 2
  assert_equal(-2, -8 >> 2)
  assert_equal 0, 8 >> 64
  assert_equal(-1, -8 >> 64)
  assert_equal(-1, -8 >> 200)
  assert_equal 32, 8 >> -2
  assert_raise(RangeError) { 1 >> -63 }
  assert_raise(RangeError) { 1 >> INT_MIN }
end

assert('Float#+, #- and #* called as methods take Float or Integer operands') do
  assert_equal 3.5, 1.5.__send__(:+, 2.0)
  assert_equal 3.5, 1.5.__send__(:+, 2)
  assert_equal(-0.5, 1.5.__send__(:-, 2.0))
  assert_equal(-0.5, 1.5.__send__(:-, 2))
  assert_equal 3.0, 1.5.__send__(:*, 2.0)
  assert_equal 3.0, 1.5.__send__(:*, 2)
end

assert('Float#% and #divmod follow the divisor at infinity and NaN, and refuse zero') do
  assert_equal 1.5, 1.5 % Float::INFINITY
  assert_true (1.5 % Float::NAN).nan?
  assert_equal [3, 1.0], 7.0.divmod(2)
  assert_equal [-4, 1.0], -7.0.divmod(2)
  assert_raise(ZeroDivisionError) { 1.0.divmod(0.0) }
end

assert('Float#divmod of a quotient past the Integer range keeps it a Float') do
  quotient, modulus = 1e20.divmod(1.0)
  assert_equal Float, quotient.class
  assert_equal 1e20, quotient
  assert_equal 0.0, modulus
end

assert('Numeric#eql? requires the same class and value') do
  assert_true 1.eql?(1)
  assert_false 1.eql?(1.0)
  assert_true 1.0.eql?(1.0)
  assert_false 1.0.eql?(1)
  number = Numeric.new
  assert_true number.eql?(number)
  assert_false number.eql?(Numeric.new)
end

assert('Numeric#finite? holds for a number that is not a Float') do
  assert_true Numeric.new.finite?
end

assert('Float#hash is the same for 0.0 and -0.0, and for equal floats') do
  assert_equal 0.0.hash, -0.0.hash
  assert_equal 1.5.hash, (3.0 / 2).hash
  assert_true({ 1.5 => :x }.key?(1.5))
end

assert('Integer and Float comparisons called as methods') do
  assert_true 1.__send__(:<, 2)
  assert_false 2.__send__(:<, 1)
  assert_true 2.__send__(:<=, 2)
  assert_false 3.__send__(:<=, 2)
  assert_true 3.__send__(:>, 2)
  assert_false 2.__send__(:>, 3)
  assert_true 2.__send__(:>=, 2)
  assert_false 1.__send__(:>=, 2)
  assert_true 1.5.__send__(:<, 2)
  assert_true 2.5.__send__(:>=, 2.5)
  assert_true 1.__send__(:<, 1.5)
end

assert('Integer and Float comparisons with a non-number raise, and <=> answers nil') do
  assert_raise(ArgumentError) { 1.__send__(:<, nil) }
  assert_raise(ArgumentError) { 1.__send__(:<=, "2") }
  assert_raise(ArgumentError) { 1.__send__(:>, :a) }
  assert_raise(ArgumentError) { 1.5.__send__(:>=, []) }
  assert_nil(1 <=> nil)
  assert_nil(1.5 <=> "1.5")
end

assert('Integer#<=> asks a Numeric of another kind to compare, and reverses its answer') do
  other = Class.new(Numeric) do
    def <=>(x)
      x.is_a?(Integer) ? 1 : nil
    end
  end.new
  assert_equal(-1, 5 <=> other)
  assert_true 5 < other
  assert_nil(5.0 <=> Class.new(Numeric) { def <=>(x); nil; end }.new)
end

assert('Integer comparisons outside the immediate range use the full value') do
  big = 4611686018427387904
  assert_equal 1, big <=> 1
  assert_equal(-1, 1 <=> big)
  assert_equal [1, big, INT_MAX], [INT_MAX, big, 1].sort
  assert_equal [INT_MIN, -1.5, big], [big, -1.5, INT_MIN].sort
end

assert('Integer#&, #| and #^ refuse what is not an Integer') do
  assert_raise(TypeError) { 6 & 2.0 }
  assert_raise(TypeError) { 6 | nil }
  assert_raise(TypeError) { 6 ^ 1.5 }
  assert_raise(TypeError) { 6.__send__(:&, "2") }
end
