# The engine's own tests of how format and String#% pick their arguments, which
# upstream's sprintf suite leaves unrun: numbered (%1$s), named (%<x>s and
# %{x}) and * widths and precisions, and the ArgumentError each misuse raises
# (mixing the styles, flags in the wrong place, missing arguments, a malformed
# or incomplete specifier).

assert('Numbered arguments pick by position, in any order') do
  assert_equal "a b", "%1$s %2$s" % ["a", "b"]
  assert_equal "b a", "%2$s %1$s" % ["a", "b"]
  assert_equal "a a", "%1$s %1$s" % ["a"]
end

assert('Named arguments take a width and precision on either side of the name') do
  assert_equal "1    |", "%-5<a>s|" % [{ a: 1 }]
  assert_equal "  1.0", "%<a>5.1f" % [{ a: 1 }]
  assert_equal "x=1", "x=%{a}" % [{ a: 1 }]
end

assert('A * width or precision is taken from the arguments') do
  assert_equal "    1", "%*d" % [5, 1]
  assert_equal "1    |", "%-*d|" % [5, 1]
  assert_equal "1    |", "%*d|" % [-5, 1]
  assert_equal "1.50", "%.*f" % [2, 1.5]
  assert_equal "1.500000", "%.*f" % [-1, 1.5]
end

assert('Mixing numbered, named and unnumbered arguments raises ArgumentError') do
  assert_raise(ArgumentError) { "%s %1$s" % ["a"] }
  assert_raise(ArgumentError) { "%1$s %s" % ["a"] }
  assert_raise(ArgumentError) { "%<a>s %1$s" % [{ a: 1 }] }
  assert_raise(ArgumentError) { "%1$s %<a>s" % [{ a: 1 }] }
  assert_raise(ArgumentError) { "%s %<a>s" % [{ a: 1 }] }
  assert_raise(ArgumentError) { "%<a>s %s" % [{ a: 1 }] }
  assert_raise(ArgumentError) { "%{a} %s" % [{ a: 1 }] }
end

assert('A numbered argument given twice, or a second name, raises ArgumentError') do
  assert_raise(ArgumentError) { "%1$1$s" % ["a"] }
  assert_raise(ArgumentError) { "%<a><b>s" % [{ a: 1, b: 2 }] }
end

assert('A named argument needs exactly one Hash, which holds the name') do
  assert_raise(KeyError) { "%<x>s" % [{}] }
  assert_raise(ArgumentError) { "%<a>s" % [1] }
  assert_raise(ArgumentError) { format("%<a>s", { a: 1 }, 2) }
end

assert('Flags after a width or precision, and a second precision, raise ArgumentError') do
  assert_raise(ArgumentError) { "%5#d" % [1] }
  assert_raise(ArgumentError) { "%5 d" % [1] }
  assert_raise(ArgumentError) { "%.2 d" % [1] }
  assert_raise(ArgumentError) { "%.2.3f" % [1.0] }
  assert_raise(ArgumentError) { "%-%" % [] }
end

assert('Too few arguments, a malformed conversion or a trailing % raise ArgumentError') do
  assert_raise(ArgumentError) { "%s %s" % ["a"] }
  assert_raise(ArgumentError) { "%2$s" % ["a"] }
  assert_raise(ArgumentError) { format() }
  assert_raise(ArgumentError) { "%z" % [] }
  assert_raise(ArgumentError) { "abc%" % [] }
end

assert('A width or precision too large to hold raises ArgumentError') do
  assert_raise(ArgumentError) { "%99999999999d" % [1] }
  assert_raise(ArgumentError) { "%.99999999999d" % [1] }
end
