# The engine's own tests of how the parser reads numeric literals: every
# base and prefix, digit separators, exponents and signs. Upstream's suites
# write few of these forms, so much of the lexer's number scanning is theirs
# alone; each value is the one Ruby reads.

assert('Hexadecimal literals, with either case and separators') do
  assert_equal 255, 0xff
  assert_equal 255, 0XFF
  assert_equal 0xabcd, 0xab_cd
  assert_equal(-16, -0x10)
end

assert('Binary literals, with separators') do
  assert_equal 5, 0b101
  assert_equal 10, 0B1010
  assert_equal 0xaa, 0b1010_1010
end

assert('Decimal literals with the 0d prefix') do
  assert_equal 1000, 0d1000
  assert_equal 1000, 0D1_000
end

assert('Octal literals, with and without the 0o prefix') do
  assert_equal 15, 017
  assert_equal 15, 0o17
  assert_equal 15, 0O1_7
  assert_equal 15, 0_17
  assert_equal 0, 00
end

assert('Zero alone, and zero before a method call') do
  assert_equal 0, 0
  assert_equal "0", 0.to_s
  assert_equal 0, -0
end

assert('Decimal integers with separators') do
  assert_equal 1000000, 1_000_000
  assert_equal(-1000, -1_000)
end

assert('Integer literals past 32 and 64 bits') do
  assert_equal 4294967296, 0x1_0000_0000
  assert_equal 9223372036854775807, 0x7fff_ffff_ffff_ffff
  assert_equal(-2147483649, -2147483649)
end

assert('Float literals with points, exponents and separators') do
  assert_float 0.5, 0.5
  assert_float 1500.0, 1.5e3
  assert_float 1500.0, 1.5E+3
  assert_float 0.015, 1.5e-2
  assert_float 100.0, 1e2
  assert_float 0.0, 0e0
  assert_float 0.0, 0.0
  assert_float 1000.0001, 1_000.000_1
  assert_float 10000000000.0, 1e1_0
end

assert('A point before a method name ends an integer') do
  assert_equal "3", 3.to_s
  assert_equal [0, 1], 2.times.to_a
end

assert('A negative float raised to a power negates the power') do
  assert_float(-4.0, -2.0 ** 2)
  assert_float(-8.0, -2.0 ** 3)
  assert_equal(-4, -2 ** 2)
end

assert('A keyword right after a number is not a suffix') do
  value = 1if true
  assert_equal 1, value
  other = 2rescue 0
  assert_equal 2, other
  rescued = (raise "x" rescue 3)
  assert_equal 3, rescued
end

assert('A number followed by a range operator') do
  assert_equal [1, 2, 3], (1..3).to_a
  assert_equal [1, 2], (1...3).to_a
  assert_float 1.5, (1.5..2).begin
end

assert('A Float is read from text exactly, to the nearest double') do
  assert_equal Math.ldexp(5181497684667136, -1082), "1e-310".to_f
  assert_equal Math.ldexp(5181497684667136, -1082), 1e-310
  assert_equal Math.ldexp(7205759403792794, -56), "0.1".to_f
  assert_equal Math.ldexp(4503599627370496, -1126), "5e-324".to_f
  assert_equal Math.ldexp(4503599627370496, -1126), "2.4703282292062328e-324".to_f
  assert_equal 0.0, "2.4703282292062327e-324".to_f
  assert_equal Math.ldexp(9007199254740990, -1075), "2.2250738585072011e-308".to_f
  assert_equal Math.ldexp(9007199254740991, 971), "1.7976931348623157e308".to_f
  assert_equal Math.ldexp(7641605111999506, -89), "123456789012345678901234567890e-40".to_f
  assert_equal Math.ldexp(5404319552844596, -54), "0.30000000000000004".to_f
end
