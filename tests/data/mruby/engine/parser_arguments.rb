# The engine's own tests of the parser's parameter and argument rules:
# methods with every combination of required, optional, rest, post, keyword
# and block parameters; anonymous parameters forwarded on; block parameters
# that destructure, take keywords or declare block-local variables; and
# numbered and `it` parameters. Upstream's suites leave many of these grammar
# rules unrun; each case checks what Ruby binds.

def parser_args(*args, **kw, &block)
  [args, kw, block ? block.call : nil]
end

assert('Required, optional, rest and post parameters together') do
  def parser_m1(a, b = 2, *r, c) = [a, b, r, c]
  assert_equal [1, 2, [], 3], parser_m1(1, 3)
  assert_equal [1, 5, [6], 7], parser_m1(1, 5, 6, 7)

  def parser_m2(a, b = 2, c) = [a, b, c]
  assert_equal [1, 2, 3], parser_m2(1, 3)
  assert_equal [1, 9, 3], parser_m2(1, 9, 3)

  def parser_m3(a, *r, c) = [a, r, c]
  assert_equal [1, [2], 3], parser_m3(1, 2, 3)

  def parser_m4(b = 2, *r) = [b, r]
  assert_equal [2, []], parser_m4
  assert_equal [1, [2]], parser_m4(1, 2)

  def parser_m5(b = 2, *r, c) = [b, r, c]
  assert_equal [2, [], 1], parser_m5(1)
  assert_equal [1, [2], 3], parser_m5(1, 2, 3)

  def parser_m6(*r, c) = [r, c]
  assert_equal [[1], 2], parser_m6(1, 2)
end

assert('Keyword parameters, required and optional, with a keyword rest') do
  def parser_k1(a, k: 1, j:, **rest) = [a, k, j, rest]
  assert_equal [0, 1, 2, {}], parser_k1(0, j: 2)
  assert_equal [0, 3, 2, {x: 4}], parser_k1(0, j: 2, k: 3, x: 4)
end

assert('Anonymous rest, keyword rest and block parameters are forwarded') do
  def parser_f1(*) = parser_args(*)
  assert_equal [[1, 2], {}, nil], parser_f1(1, 2)

  def parser_f2(a, *) = parser_args(a, *)
  assert_equal [[1, 2], {}, nil], parser_f2(1, 2)

  def parser_f3(**) = parser_args(**)
  assert_equal [[], {k: 1}, nil], parser_f3(k: 1)

  def parser_f4(&) = parser_args(&)
  assert_equal [[], {}, 5], parser_f4 { 5 }

  def parser_f5(...) = parser_args(...)
  assert_equal [[1], {k: 2}, 3], parser_f5(1, k: 2) { 3 }
end

assert('Arguments with a trailing comma after keywords') do
  assert_equal [[1], {k: 2}, nil], parser_args(1, k: 2,)
  assert_equal [[], {k: 2}, nil], parser_args(k: 2,)
end

assert('An array literal ending in keywords makes a trailing hash') do
  assert_equal [1, {k: 2}], [1, k: 2]
  assert_equal [{k: 2}], [k: 2]
  assert_equal [1, {k: 2}], [1, k: 2,]
end

assert('A block destructures parameters with splats') do
  assert_equal [1, [2, 3]], [[1, 2, 3]].map { |(a, *b)| [a, b] }.first
  assert_equal [1, [2], 3], [[1, 2, 3]].map { |(a, *b, c)| [a, b, c] }.first
  assert_equal 1, [[1, 2, 3]].map { |(a, *)| a }.first
  assert_equal [1, 3], [[1, 2, 3]].map { |(a, *, c)| [a, c] }.first
  assert_equal [1, 2], [[1, 2]].map { |(*b)| b }.first
  assert_equal [[1], 2], [[1, 2]].map { |(*b, c)| [b, c] }.first
  assert_equal 2, [[1, 2]].map { |(*, c)| c }.first
  assert_equal [1, 2, 3], [[1, [2, 3]]].map { |a, (b, c)| [a, b, c] }.first
end

assert('A block takes keyword parameters, a keyword rest and a block parameter') do
  pr = proc { |k: 1, **o, &b| [k, o, b ? b.call : nil] }
  assert_equal [1, {}, nil], pr.call
  assert_equal [2, {x: 3}, 4], pr.call(k: 2, x: 3) { 4 }

  pr2 = proc { |k: 1, &b| [k, b] }
  assert_equal [1, nil], pr2.call

  pr3 = proc { |a: 1, b: 2| [a, b] }
  assert_equal [1, 5], pr3.call(b: 5)

  pr4 = proc { |k:| k }
  assert_equal 6, pr4.call(k: 6)
end

assert('Block parameters with optional, rest and post parameters') do
  assert_equal [1, [], 1], proc { |a = 9, *r, k: 1| [a, r, k] }.call(1)
  assert_equal [1, [2], 3], proc { |a = 9, *r, b| [a, r, b] }.call(1, 2, 3)
  assert_equal [[1], 2], proc { |*r, b| [r, b] }.call(1, 2)
  assert_equal [1, [2], 3, {}], proc { |a = 9, *r, b, **k| [a, r, b, k] }.call(1, 2, 3)
end

assert('Block-local variables shadow outer ones') do
  x = 10
  [1].each { |a; x| x = a }
  assert_equal 10, x
  y = 20
  [1].each { |a; y, z| y = a; z = a }
  assert_equal 20, y
end

assert('An empty parameter list between bars') do
  assert_equal 3, proc { || 3 }.call
  assert_equal 4, proc { |;t| t = 4; t }.call
end

assert('Numbered parameters') do
  assert_equal [2, 3], [1, 2].map { _1 + 1 }
  assert_equal [3], [[1, 2]].map { _1 + _2 }
end

assert('An optional parameter defaults from an earlier one') do
  def parser_d(a, b = a * 2) = [a, b]
  assert_equal [2, 4], parser_d(2)
end

assert('A block parameter written as a lone ampersand') do
  def parser_amp(&) = proc(&).call
  assert_equal 7, parser_amp { 7 }
end

assert('A block parameter list ending in a comma takes the first element of an array') do
  assert_equal [1, 3], [[1, 2], [3, 4]].map { |a,| a }
  assert_equal [[1, 2]], [[[1, 2], 3]].map { |a,| a }
  assert_equal 1, proc { |a,| a }.call([1, 2])
  assert_equal 1, proc { |a,| a }.call(1, 2)
  assert_equal 1, proc { |a,| a }.arity
  assert_equal [[:opt, :a]], proc { |a,| a }.parameters
  assert_equal 1, lambda { |a,| a }.call(1)
  assert_equal [1, 2], lambda { |a,| a }.call([1, 2])
  assert_equal 1, lambda { |a,| a }.arity
  assert_raise(ArgumentError) { lambda { |a,| a }.call(1, 2) }
  assert_raise(ArgumentError) { lambda { |a,| a }.call }
end

assert('A block parameter list ending in a comma before a block-local variable still takes an array apart') do
  assert_equal [1], [[1, 2]].map { |a, ; b| b = a; b }
end

assert('A comma before a block parameter or a keyword is not an excess comma') do
  assert_equal [[1, 2]], [[1, 2]].map { |a, &b| a }
  assert_equal 1, proc { |a, &b| a }.arity
end
