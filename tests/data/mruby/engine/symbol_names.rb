# The engine's own tests of Symbol names that upstream's suites leave unrun:
# which names Symbol#inspect writes bare and which it quotes (global, instance
# and class variable names, operators, method names with ? ! =, and names no
# literal could spell), Symbol#name of packed (short) and stored names,
# Symbol#<=>, and the longest name a Symbol may have. Expected strings are
# CRuby's.

assert('Symbol#inspect writes a global variable name bare, and a malformed one quoted') do
  assert_equal ':$a', :"$a".inspect
  assert_equal ':$1', :"$1".inspect
  assert_equal ':$12', :"$12".inspect
  assert_equal ':$-w', :"$-w".inspect
  %w[~ * $ ? ! @ / \\ ; , . = : < > " & ` ' + 0].each do |special|
    name = "$" + special
    assert_equal ":" + name, name.to_sym.inspect, name
  end
  assert_equal ':"$"', :"$".inspect
  assert_equal ':"$1a"', :"$1a".inspect
  assert_equal ':"$a b"', :"$a b".inspect
end

assert('Symbol#inspect writes instance and class variable names bare') do
  assert_equal ':@a', :"@a".inspect
  assert_equal ':@@a', :"@@a".inspect
  assert_equal ':"@"', :"@".inspect
  assert_equal ':"@1"', :"@1".inspect
  assert_equal ':"@a?"', :"@a?".inspect
end

assert('Symbol#inspect writes operator names bare') do
  %w[< << <= <=> > >> >= =~ == === * ** ! != !~ + - +@ -@ | & ^ / % ~ ` [] []=].each do |op|
    assert_equal ":" + op, op.to_sym.inspect, op
  end
end

assert('Symbol#inspect quotes what is not an operator') do
  %w(= => [ [x <<< ==~).each do |name|
    assert_equal ':"' + name + '"', name.to_sym.inspect, name
  end
end

assert('Symbol#inspect writes a method name ending in ? ! or = bare') do
  assert_equal ':a?', :"a?".inspect
  assert_equal ':a!', :"a!".inspect
  assert_equal ':a=', :"a=".inspect
  assert_equal ':_x', :"_x".inspect
  assert_equal ':Const', :"Const".inspect
  assert_equal ':"a?="', :"a?=".inspect
  assert_equal ':"A?"', :"A?".inspect
end

assert('Symbol#inspect quotes an empty name and names no identifier spells') do
  assert_equal ':""', :"".inspect
  assert_equal ':"foo bar"', :"foo bar".inspect
  assert_equal ':"9a"', :"9a".inspect
end

assert('Symbol#name is a frozen String for packed and stored names alike') do
  short = :ab.name
  assert_equal "ab", short
  assert_true short.frozen?
  long = :abcdefghijklmnop.name
  assert_equal "abcdefghijklmnop", long
  assert_true long.frozen?
  assert_true :+.name.frozen?
end

assert('Symbol#<=> orders by name, and answers nil for a non-Symbol') do
  assert_nil(:a <=> 1)
  assert_equal 0, :a <=> :a
  assert_equal(-1, :a <=> :b)
  assert_equal 1, :b <=> :a
  assert_equal(-1, :ab <=> :abc)
  assert_equal 1, :abc <=> :ab
  assert_equal(-1, :abcdefghijkl <=> :abcdefghijkm)
end

assert('A Symbol name must be shorter than 65535 bytes') do
  assert_equal 65534, ("a" * 65534).to_sym.size
  assert_raise(ArgumentError) { ("a" * 65535).to_sym }
end

assert('Symbol#inspect quotes || and &&, which are not method names') do
  assert_equal ':"||"', :"||".inspect
  assert_equal ':"&&"', :"&&".inspect
  assert_equal ':|', :"|".inspect
  assert_equal ':&', :"&".inspect
end
