# The engine's own tests of the parser's assignment rules: multiple
# assignment with nesting and splats, every target an assignment takes
# (index, attribute, scoped constant, top-level constant), operator
# assignment to each of them, and right-hand sides that are commands or carry
# a rescue modifier. Upstream's suites leave many of these grammar rules
# unrun; each case checks Ruby's result.

def parser_pair(value)
  [value, value * 2]
end

def parser_id(value)
  value
end

class ParserBox
  attr_accessor :value

  def initialize(value)
    @value = value
  end

  # An attribute named like a constant, set and read with a dot.
  def Upper
    @upper
  end

  def Upper=(value)
    @upper = value
  end

  def [](index)
    @value + index
  end

  def []=(index, value)
    @value = index + value
  end
end

module ParserScope
  VALUE = 1
end

assert('A multiple assignment takes a command call') do
  a, b = parser_pair 3
  assert_equal [3, 6], [a, b]
end

assert('A parenthesized target list') do
  (a, b) = 1, 2
  assert_equal [1, 2], [a, b]
  ((c, d)) = [3, 4]
  assert_equal [3, 4], [c, d]
  (e, f), g = [5, 6], 7
  assert_equal [5, 6, 7], [e, f, g]
end

assert('A target list with a trailing comma takes the first value') do
  a, = 1, 2
  assert_equal 1, a
  b, c, = [3, 4, 5]
  assert_equal [3, 4], [b, c]
end

assert('Anonymous and named splats among the targets') do
  a, *, c = 1, 2, 3, 4
  assert_equal [1, 4], [a, c]
  *, d = 1, 2, 3
  assert_equal 3, d
  e, *f, g = 1, 2, 3, 4
  assert_equal [1, [2, 3], 4], [e, f, g]
  *h, i = 1, 2
  assert_equal [[1], 2], [h, i]
  j, * = 5, 6
  assert_equal 5, j
  * = 7
end

assert('Index, attribute and constant targets in a multiple assignment') do
  list = [0, 0]
  box = ParserBox.new(0)
  list[0], box.value = 1, 2
  assert_equal [1, 0], list
  assert_equal 2, box.value
  box::value, box.Upper = 3, 4
  assert_equal 3, box.value
  assert_equal 4, box.Upper
  ParserScope::MASSIGNED, ::ParserTopMassigned = 5, 6
  assert_equal 5, ParserScope::MASSIGNED
  assert_equal 6, ParserTopMassigned
end

assert('Single assignment to a scoped name, a constant attribute and a top-level constant') do
  box = ParserBox.new(0)
  box::value = 1
  assert_equal 1, box.value
  box.Upper = 2
  assert_equal 2, box.Upper
  ParserScope::ASSIGNED = 3
  assert_equal 3, ParserScope::ASSIGNED
  ::ParserTopAssigned = 4
  assert_equal 4, ParserTopAssigned
end

assert('Operator assignment with a command on the right') do
  total = 1
  total += parser_id 2
  assert_equal 3, total
  list = [10]
  list[0] += parser_id 5
  assert_equal [15], list
  box = ParserBox.new(1)
  box.value += parser_id 1
  assert_equal 2, box.value
  box.Upper = 1
  box.Upper *= parser_id 3
  assert_equal 3, box.Upper
  box::value -= parser_id 1
  assert_equal 1, box.value
  box&.value += parser_id 4
  assert_equal 5, box.value
end

assert('Operator assignment to attributes, scoped names and indexes') do
  box = ParserBox.new(1)
  box.Upper = 10
  box.Upper += 1
  assert_equal 11, box.Upper
  box::value += 2
  assert_equal 3, box.value
  box[1] += 1
  assert_equal 6, box.value
end

assert('Every operator has an assignment form') do
  v = 2
  v **= 3
  assert_equal 8, v
  v >>= 1
  assert_equal 4, v
  v <<= 2
  assert_equal 16, v
  v /= 4
  assert_equal 4, v
  v %= 3
  assert_equal 1, v
  v ^= 3
  assert_equal 2, v
  v &= 3
  assert_equal 2, v
  v |= 5
  assert_equal 7, v
  v -= 1
  assert_equal 6, v
  v *= 2
  assert_equal 12, v
  w = nil
  w ||= 1
  w &&= w + 1
  assert_equal 2, w
end

assert('Operator assignment with a safe navigation receiver') do
  box = ParserBox.new(1)
  box&.value ||= 5
  assert_equal 1, box.value
  box&.value &&= 7
  assert_equal 7, box.value
end

assert('A rescue modifier on the right of an assignment') do
  a = raise("x") rescue 1
  assert_equal 1, a
  b = parser_id(raise("y")) rescue 2
  assert_equal 2, b
  c = [raise("z")] rescue 3
  assert_equal 3, c
  d = 0
  d += raise("w") rescue 4
  assert_equal 4, d
end

assert('A rescue modifier on a command assigned') do
  a = parser_id raise("x") rescue 5
  assert_equal 5, a
end

assert('Safe navigation calls, with and without arguments and blocks') do
  none = nil
  assert_nil none&.size
  assert_nil none&.fetch(1)
  assert_nil none&.map { |x| x }
  list = [1, 2]
  assert_equal 2, list&.size
  assert_equal [2, 4], list&.map { |x| x * 2 }
end

assert('A method chain may continue on the next line after a leading dot') do
  list = [3, 1, 2]
  result = list
    .sort
    .map { |x| x * 10 }
  assert_equal [10, 20, 30], result
  none = nil
  safe = none
    &.size
  assert_nil safe
end

assert('A method chain may continue past comments') do
  result = [1, 2]
    # a comment between links
    .map { |x| x + 1 }
  assert_equal [2, 3], result
end

assert('An empty parenthesized expression is nil') do
  value = ()
  assert_nil value
  assert_nil(())
  assert_equal [nil], [()]
end

assert('A top-level constant reference') do
  assert_equal Object, ::Object
  assert_equal 1, ::ParserScope::VALUE
end

assert('Operator assignment through safe navigation on nil does nothing and gives nil') do
  none = nil
  result = (none&.value += parser_id(1))
  assert_nil result
  result = (none&.value ||= 5)
  assert_nil result
  result = (none&.value &&= 7)
  assert_nil result
  calls = []
  none&.value += calls.push(1).size
  assert_equal [], calls
end
