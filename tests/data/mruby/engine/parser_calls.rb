# The engine's own tests of the parser's call and definition rules: commands
# (calls without parentheses) that take blocks or are chained after one,
# calls through `::`, operator method names, endless methods with rescue
# modifiers, singleton methods on a local, `super` and `next` with
# arguments, `not`, `retry`, the `until` modifier, and `BEGIN`-less forms
# such as `__END__`. Upstream's suites leave many of these rules unrun; each
# case checks Ruby's result.

def parser_cmd(value = nil, &block)
  block ? block.call(value) : value
end

def parser_args(*args, **kw, &block)
  [args, kw, block ? block.call : nil]
end

def parser_before_end = :before_end

class ParserReceiver
  def call(*args) = [:call, *args]
  def run(value = 0, &block) = block ? block.call(value) : value
  def Shout(value = 1) = value * 10
end

assert('A command takes a do block, and the result is chained') do
  value = parser_cmd 5 do |x| x + 1 end
  assert_equal 6, value
  chained = parser_cmd 5 do |x| x end.+ 1
  assert_equal 6, chained
  chained2 = parser_cmd 5 do |x| [x] end.push(2)
  assert_equal [5, 2], chained2
  chained3 = parser_cmd 5 do |x| [x] end.map { |y| y * 3 }
  assert_equal [15], chained3
  chained4 = parser_cmd 5 do |x| [x] end.each_slice 1 do |s| s end
  assert_nil chained4
  chained5 = parser_cmd 5 do |x| 1 end::to_s
  assert_equal "1", chained5
  chained6 = parser_cmd 5 do |x| [x] end&.first
  assert_equal 5, chained6
end

assert('A command with parenthesized arguments takes a brace block') do
  value = parser_cmd (4) { |x| x * 2 }
  assert_equal 8, value
  r = ParserReceiver.new
  dotted = r.run (3) { |x| x + 1 }
  assert_equal 4, dotted
  scoped = r::run (3) { |x| x - 1 }
  assert_equal 2, scoped
end

assert('Calls through the scope operator') do
  r = ParserReceiver.new
  assert_equal 2, (r::run 2)
  assert_equal 3, r::run(3)
  assert_equal 0, r::run
  assert_equal [:call, 1, 2], r::(1, 2)
  assert_equal [:call, 1], r.(1)
  assert_equal 20, r::Shout(2)
  assert_equal 10, r.Shout
  assert_equal 2, (r::run 1 do |x| x + 1 end)
end

assert('Operator method names as symbols') do
  names = [:===, :>, :>=, :<, :<=, :!=, :>>, :<<, :-, :+, :*, :/, :%, :**, :!, :~,
           :-@, :+@, :`, :[], :[]=, :=~, :!~, :<=>, :==, :&, :|, :^]
  assert_equal ["===", ">", ">=", "<", "<=", "!=", ">>", "<<", "-", "+", "*", "/", "%",
                "**", "!", "~", "-@", "+@", "`", "[]", "[]=", "=~", "!~", "<=>", "==",
                "&", "|", "^"], names.map(&:to_s)
end

class ParserOperators
  attr_reader :log

  def initialize
    @log = []
  end

  def ===(o) = (@log << :===; true)
  def >(o) = (@log << :>; true)
  def >=(o) = (@log << :>=; true)
  def <(o) = (@log << :<; true)
  def <=(o) = (@log << :<=; true)
  def !=(o) = (@log << :!=; true)
  def >>(o) = (@log << :>>; self)
  def -(o) = (@log << :-; self)
  def *(o) = (@log << :*; self)
  def %(o) = (@log << :%; self)
  def **(o) = (@log << :**; self)
  def !() = (@log << :!; false)
  def ~() = (@log << :~; self)
  def -@() = (@log << :-@; self)
  def =~(o) = (@log << :=~; 0)
  def `(o) = (@log << :`; o)
end

assert('Operator methods are defined and called') do
  o = ParserOperators.new
  o === 1
  o > 1
  o >= 1
  o < 1
  o <= 1
  o != 1
  o >> 1
  o - 1
  o * 1
  o % 1
  o ** 1
  !o
  ~o
  -o
  o =~ 1
  assert_equal [:===, :>, :>=, :<, :<=, :!=, :>>, :-, :*, :%, :**, :!, :~, :-@, :=~], o.log
end

class ParserAliased
  def plus(o) = o + 1
  alias ** plus
  alias_method :%, :plus
  undef_method :plus
end

assert('Operators can be aliased') do
  assert_equal 3, ParserAliased.new ** 2
  assert_equal 4, ParserAliased.new % 3
end

assert('An endless method with a rescue modifier') do
  def parser_e1 = raise("x") rescue 1
  assert_equal 1, parser_e1
  def parser_e2 = parser_cmd raise("y") rescue 2
  assert_equal 2, parser_e2
  def parser_e3() = parser_cmd 3
  assert_equal 3, parser_e3
  o = Object.new
  def o.e4 = raise("z") rescue 4
  assert_equal 4, o.e4
  def o.e5 = parser_cmd raise("w") rescue 5
  assert_equal 5, o.e5
  def o.e6() = parser_cmd 6
  assert_equal 6, o.e6
end

assert('Endless operator methods') do
  o = Object.new
  def o.==(other) = true
  def o.[](i) = i * 2
  assert_true(o == 1)
  assert_equal 4, o[2]
end

assert('A singleton method on a local variable') do
  local = Object.new
  def local.greet
    "hi"
  end
  assert_equal "hi", local.greet
end

class ParserBase
  def value(a, b = 0) = a + b
end

class ParserDerived < ParserBase
  def value(a, b = 0)
    super a, 10
  end
end

assert('super as a command with arguments') do
  assert_equal 11, ParserDerived.new.value(1)
end

assert('next with several values makes an array') do
  assert_equal [[1, 2]], [0].map { next 1, 2 }
  assert_equal [[3, 4]], [0].map { next *[3, 4] }
end

assert('break and return with several values') do
  assert_equal [1, 2], [0].each { break 1, 2 }
  def parser_ret
    return 1, 2
  end
  assert_equal [1, 2], parser_ret
end

assert('not with parentheses') do
  assert_false(not(true))
  assert_true(not())
  assert_true((not false))
end

assert('A negated command') do
  value = (!parser_cmd false)
  assert_true value
end

assert('retry runs the begin block again') do
  tries = 0
  begin
    tries += 1
    raise "again" if tries < 3
  rescue
    retry
  end
  assert_equal 3, tries
end

assert('The until modifier') do
  i = 0
  i += 1 until i >= 4
  assert_equal 4, i
end

assert('An ensure clause with an empty body') do
  ran = false
  value = begin
  ensure
    ran = true
  end
  assert_nil value
  assert_true ran
end

assert('A ternary over identifiers, written without spaces') do
  a = 1
  b = 2
  t = false
  assert_equal 2, t ? a : b
end

assert('Hash arguments and blocks passed by name') do
  assert_equal [[1], {a: 1}, nil], parser_args(1, :a => 1)
  assert_equal [[], {"k" => 1}, nil], parser_args("k" => 1)
end

assert('A conditional with an empty parenthesized condition') do
  value = if () then 1 else 2 end
  assert_equal 2, value
  count = 0
  count += 1 while () || count < 2
  assert_equal 2, count
end

assert('A method call with a symbol key from an operator name') do
  h = {"+": 1, if: 2, def: 3}
  assert_equal 1, h[:+]
  assert_equal 2, h[:if]
  assert_equal 3, h[:def]
end

assert('A global variable with a special name') do
  $_ = 1
  assert_equal 1, $_
  $_parser_underscore = 2
  assert_equal 2, $_parser_underscore
end

assert('Code after __END__ is not compiled') do
  assert_equal :before_end, parser_before_end
end

assert('A begin block with a while or until modifier runs its body before the first test') do
  j = 0
  begin
    j += 1
  end until true
  assert_equal 1, j
  k = 0
  begin
    k += 1
  end while false
  assert_equal 1, k
  n = 0
  begin
    n += 1
  end while n < 3
  assert_equal 3, n
  m = 0
  begin
    m += 1
  rescue
    m = -1
  end until true
  assert_equal 1, m
end

assert('A parenthesized statement with a modifier tests before it runs') do
  j = 0
  (j += 1) until true
  assert_equal 0, j
  j += 1 while false
  assert_equal 0, j
end

__END__
this is not Ruby {{{ and is never parsed
