# The engine's own tests of format and String#% that upstream's sprintf suite
# leaves unrun: the integer conversions in every base with their flags,
# prefixes, widths and precisions, negative numbers in two's complement, %c,
# %s and %p with widths and precisions, %%, and the conversions of non-Integer
# arguments. Expected strings are CRuby's.

assert('%x, %X, %o and %b write a positive Integer in their base') do
  assert_equal "ff", "%x" % 255
  assert_equal "FF", "%X" % 255
  assert_equal "10", "%o" % 8
  assert_equal "101", "%b" % 5
  assert_equal "101", "%B" % 5
  assert_equal "0", "%x" % 0
end

assert('The # flag prefixes a non-zero number with its base') do
  assert_equal "0xff", "%#x" % 255
  assert_equal "0XFF", "%#X" % 255
  assert_equal "010", "%#o" % 8
  assert_equal "0b101", "%#b" % 5
  assert_equal "0B101", "%#B" % 5
  assert_equal "0", "%#x" % 0
  assert_equal "0", "%#o" % 0
  assert_equal "010", "%#.3o" % 8
end

assert('A negative number in a base other than ten is two\'s complement after ..') do
  assert_equal "..f01", "%x" % -255
  assert_equal "..F01", "%X" % -255
  assert_equal "..f", "%x" % -1
  assert_equal "..70", "%o" % -8
  assert_equal "..7", "%o" % -1
  assert_equal "..1011", "%b" % -5
  assert_equal "0x..f01", "%#x" % -255
end

assert('A two\'s complement number is padded to a left-aligned width') do
  assert_equal "..f01   |", "%-8x|" % -255
end

assert('The + and space flags sign a decimal number') do
  assert_equal "+5", "%+d" % 5
  assert_equal " 5", "% d" % 5
  assert_equal "-5", "%+d" % -5
  assert_equal "+3   |", "%-+5d|" % 3
  assert_equal "  -12", "%5d" % -12
  assert_equal "-0012", "%05d" % -12
end

assert('Precision and width pad an Integer with zeros and spaces') do
  assert_equal "000ff", "%.5x" % 255
  assert_equal "   000ff", "%8.5x" % 255
  assert_equal "ff      |", "%-8x|" % 255
  assert_equal "000000ff", "%08x" % 255
  assert_equal "", "%.0d" % 0
  assert_equal "0", "%#.0o" % 0
  assert_equal "  007", "%5.3d" % 7
end

assert('An integer conversion takes a Float, floored toward zero, or a numeric String') do
  assert_equal "ff", "%x" % 255.9
  assert_equal "2", "%d" % 2.5
  assert_equal "31", "%d" % "0x1f"
  assert_equal "c", "%x" % "12"
  assert_raise(TypeError) { "%d" % nil }
  assert_raise(ArgumentError) { "%d" % "twelve" }
end

assert('%c writes a character given as a code or a one-character String') do
  assert_equal "A", "%c" % 65
  assert_equal "a", "%c" % "a"
  assert_equal "  A", "%3c" % 65
  assert_equal "A  |", "%-3c|" % 65
  assert_equal "a", "%0c" % "a"
end

assert('%s and %p take a width and a precision, which cuts the string') do
  assert_equal "   ab", "%5s" % "ab"
  assert_equal "ab   |", "%-5s|" % "ab"
  assert_equal "a", "%.1s" % "ab"
  assert_equal "    a", "%5.1s" % "ab"
  assert_equal "a    |", "%-5.1s|" % "ab"
  assert_equal "ab", "%1s" % "ab"
  assert_equal "nil", "%p" % [nil]
  assert_equal "   :a", "%5p" % [:a]
  assert_equal "[1, 2]", "%s" % [[1, 2]]
end

assert('%% writes a percent sign, and a % before a line end is kept') do
  assert_equal "%", "%%" % []
  assert_equal "100%", "%d%%" % 100
  assert_equal "a%\nb", "a%\nb" % []
end

assert('Arguments beyond those the format uses are ignored') do
  assert_equal "1 2", "%s %s" % [1, 2, 3]
end

assert('The + and space flags sign a negative number in any base, without two\'s complement') do
  assert_equal "-ff", "%+x" % -255
  assert_equal "+ff", "%+x" % 255
  assert_equal "-ff", "% x" % -255
  assert_equal " ff", "% x" % 255
  assert_equal "-101", "%+b" % -5
  assert_equal "-10", "%+o" % -8
  assert_equal "-0xff", "%+#x" % -255
end

assert('A two\'s complement number is padded to a right-aligned width') do
  assert_equal "   ..f01", "%8x" % -255
  assert_equal "    ..f01", "%9x" % -255
  assert_equal "..f01", "%3x" % -255
end

assert('A two\'s complement number fills its precision and zero padding with its sign digit') do
  assert_equal "..110101", "%08b" % -11
  assert_equal "..11111011", "%.10b" % -5
  assert_equal "            ..fffff5", "%20.8x" % -11
  assert_equal "..fffff5            ", "%-20.8x" % -11
end
