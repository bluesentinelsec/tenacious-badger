# The engine's own tests of the float formatter behind Float#to_s and the %e,
# %f and %g conversions, which upstream's suites leave unrun: zero, values
# just below one, tiny and huge exponents (three digits), default and zero
# precisions, the alternate form '#', and rounding that carries into a new
# leading digit. Expected strings are CRuby's (and C's printf).

assert('Float#to_s switches to an exponent past fifteen digits, keeping a fraction') do
  assert_equal "-0.0", -0.0.to_s
  assert_equal "100000000000000.0", 1e14.to_s
  assert_equal "1.0e+15", 1e15.to_s
  assert_equal "1.0e+16", 1e16.to_s
  assert_equal "0.0001", 0.0001.to_s
  assert_equal "1.0e-05", 1e-5.to_s
  assert_equal "1.0e-200", 1.0e-200.to_s
end

assert('%f, %e and %g without a precision use six') do
  assert_equal "1.500000", "%f" % 1.5
  assert_equal "1.500000e+00", "%e" % 1.5
  assert_equal "1.500000E+00", "%E" % 1.5
  assert_equal "1.5", "%g" % 1.5
end

assert('Zero in each conversion') do
  assert_equal "0.000000", "%f" % 0.0
  assert_equal "0.000000e+00", "%e" % 0.0
  assert_equal "0", "%g" % 0.0
end

assert('A value just below one rounds up to one') do
  assert_equal "1.000000e+00", "%e" % 0.9999999999999
  assert_equal "1.000000", "%f" % 0.9999999999999
end

assert('%g with a precision of zero keeps one significant digit') do
  assert_equal "2", "%.0g" % 1.5
  assert_equal "1e+04", "%.0g" % 12345.0
end

assert('%g picks fixed or exponent notation by the exponent') do
  assert_equal "1", "%g" % 1.0
  assert_equal "0.0001", "%g" % 0.0001
  assert_equal "1.234e-05", "%g" % 0.00001234
  assert_equal "1e-05", "%g" % 1e-5
  assert_equal "1.23457e+08", "%g" % 123456789.0
  assert_equal "1E-10", "%G" % 1e-10
  assert_equal "1.23e+03", "%.3g" % 1234.5
  assert_equal "0.1", "%.10g" % 0.1
end

assert('Three-digit exponents') do
  assert_equal "1.000000e-200", "%e" % 1e-200
  assert_equal "1.5e-300", "%g" % 1.5e-300
end

assert('The # flag keeps the decimal point and trailing zeros') do
  assert_equal "2.", "%#.0f" % 2.0
  assert_equal "1.e+04", "%#.0e" % 12345.0
  assert_equal "1.00000", "%#g" % 1.0
  assert_equal "1.00", "%#.3g" % 1.0
end

assert('Rounding carries into a new leading digit') do
  assert_equal "10.00", "%.2f" % 9.999
  assert_equal "+10.0", "%+.1f" % 9.96
  assert_equal "-10.0", "%.1f" % -9.96
  assert_equal "1.0", "%.1f" % 0.96
  assert_equal "10", "%.0f" % 9.6
  assert_equal "10", "%g" % 9.9999999
  assert_equal "1e+11", "%.2g" % 9.99e10
  assert_equal "1e-09", "%.2g" % 9.99e-10
end

assert('Signs, widths and zero padding of a Float') do
  assert_equal "+1.000000e+00", "%+e" % 1.0
  assert_equal " 1", "% g" % 1.0
  assert_equal "1.50    |", "%-8.2f|" % 1.5
  assert_equal "    1.50", "%8.2f" % 1.5
  assert_equal "00001.50", "%08.2f" % 1.5
end

assert('Huge exponents keep every digit of the mantissa') do
  assert_equal "1.000000e+100", "%e" % 1e100
  assert_equal "1.0e+100", 1e100.to_s
  assert_equal "1.0e+200", 1e200.to_s
  assert_equal "1.5e+300", 1.5e300.to_s
end

assert('Rounding %e into a new leading digit keeps the precision') do
  assert_equal "1.0e+01", "%.1e" % 9.96
  assert_equal "1.00e+03", "%.2e" % 999.9
end

assert('%e with a precision of zero has no decimal point') do
  assert_equal "1e+04", "%.0e" % 12345.0
  assert_equal "2e+00", "%.0e" % 1.5
end

assert('Zero padding a signed Float keeps every digit') do
  assert_equal "+0001.50", "%+08.2f" % 1.5
  assert_equal " 0001.50", "% 08.2f" % 1.5
  assert_equal "-0001.50", "%08.2f" % -1.5
  assert_equal "+1.50", "%+05.2f" % 1.5
end

assert('A Float keeps every bit of its double') do
  assert_equal 0.30000000000000004, 0.1 + 0.2
  assert_equal Math.ldexp(5404319552844596, -54), 0.1 + 0.2
  assert_false 0.1 + 0.2 == 0.3
  assert_equal "4.940656e-324", "%e" % 5e-324
  assert_equal "4.940656e-324", "%e" % Math.ldexp(1.0, -1074)
  assert_true Math.ldexp(1.0, -1074) > 0.0
  assert_equal 1.0, (1.0 + Math.ldexp(1.0, -52)) - Math.ldexp(1.0, -52)
  assert_false 1.0 == 1.0 + Math.ldexp(1.0, -52)
end
