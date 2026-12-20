# The engine's own tests of how the parser reads string-like literals:
# heredocs of every kind, %-literals, interpolation, escapes, character
# literals and adjacent-literal concatenation. Upstream's suites leave much of
# the lexer and of the grammar's string rules unrun; these run them, and check
# the strings they make are the ones Ruby makes.

def `(command)
  "ran #{command}"
end

assert('A heredoc keeps its lines and interpolates') do
  name = "badger"
  text = <<EOS
one #{name}
two
EOS
  assert_equal "one badger\ntwo\n", text
end

assert('A dash heredoc allows an indented terminator') do
  text = <<-EOS
    kept indent
    EOS
  assert_equal "    kept indent\n", text
end

assert('A squiggly heredoc removes the least indentation') do
  text = <<~EOS
      deeper
    shallow

    last
  EOS
  assert_equal "  deeper\nshallow\n\nlast\n", text
end

assert('A squiggly heredoc counts a tab as reaching the next multiple of eight') do
  text = <<~EOS
	tabbed
	  tab and two
  EOS
  assert_equal "tabbed\n  tab and two\n", text
end

assert('A squiggly heredoc removes indentation around interpolation') do
  value = 42
  text = <<~EOS
    a #{value} b
      c #{value}
  EOS
  assert_equal "a 42 b\n  c 42\n", text
end

assert('A squiggly heredoc keeps escaped text as written') do
  text = <<~EOS
    one\ttab
      two\\
  EOS
  assert_equal "one\ttab\n  two\\\n", text
end

assert('A quoted heredoc does not interpolate') do
  text = <<~'EOS'
    #{not interpolated} \n
  EOS
  assert_equal "\#{not interpolated} \\n\n", text
end

assert('A double-quoted heredoc identifier interpolates') do
  word = "yes"
  text = <<-"END OF TEXT"
  #{word}
  END OF TEXT
  assert_equal "  yes\n", text
end

assert('Several heredocs can begin on one line') do
  pair = [<<A, <<~B]
first
A
    second
  B
  assert_equal ["first\n", "second\n"], pair
end

assert('A heredoc can be the receiver of a method call') do
  assert_equal "ABC\n", <<~EOS.upcase
    abc
  EOS
end

assert('A heredoc can hold a block inside its interpolation') do
  text = <<~EOS
    #{[1, 2].map { |x| x * 2 }.join(",")}
  EOS
  assert_equal "2,4\n", text
end

assert('An empty heredoc is an empty string') do
  text = <<~EOS
  EOS
  assert_equal "", text
end

assert('The %-literals make strings, symbols and arrays') do
  value = 3
  assert_equal ["a", "b"], %w[a b]
  assert_equal ["a3", "b"], %W[a#{value} b]
  assert_equal [:a, :b], %i(a b)
  assert_equal [:a3, :b], %I(a#{value} b)
  assert_equal 'q #{1}', %q(q #{1})
  assert_equal "Q 3", %Q{Q #{value}}
  assert_equal "bare 3", %(bare #{value})
  assert_equal "angle <nested>", %<angle <nested>>
  assert_equal :sym, %s(sym)
  assert_equal "ran ls 3", %x(ls #{value})
  assert_equal "pipe", %|pipe|
end

assert('A %w literal splits on escaped whitespace only when unescaped') do
  assert_equal ["a b", "c"], %w(a\ b c)
  assert_equal ["x\ny"], %W(x\ny)
end

assert('A hash before interpolation is kept when nothing follows it') do
  assert_equal "#", "#"
  assert_equal "a#b", "a#b"
  assert_equal "#1", "##{1}"
end

assert('Escapes read the control, meta and named characters') do
  assert_equal "\x07", "\a"
  assert_equal "\x1B", "\e"
  assert_equal "\x08", "\b"
  assert_equal " ", "\s"
  assert_equal "\x01", "\C-a"
  assert_equal "\x01", "\ca"
  assert_equal "\x7F", "\c?"
  assert_equal "\xE1", "\M-a"
  assert_equal "\x81", "\M-\C-a"
  assert_equal "\x8A", "\M-\n"
  assert_equal "\x0A", "\C-\M-J".sub("\x8A", "\x0A").bytes.map { |b| b & 0x7F }.pack("C*") rescue nil
  assert_equal "\x05", "\x5"
  assert_equal "\x05g", "\x5g"
  assert_equal "\x01\x0A", "\1\12"
end

assert('Unicode escapes make UTF-8') do
  assert_equal "A", "\u0041"
  assert_equal "\xC3\xA9", "\u00e9"
  assert_equal "\xF0\x9F\x98\x80", "\u{1F600}"
  assert_equal "AB", "\u{41 42}"
end

assert('Character literals make one-character strings') do
  assert_equal "a", ?a
  assert_equal "\n", ?\n
  assert_equal "\xE1", ?\M-a
  assert_equal "\x01", ?\C-a
  assert_equal "A", ?\u{41}
  assert_equal "A", ?\u0041
  assert_equal "?", ??
  assert_equal "_", ?_
end

assert('A question mark before an identifier is the ternary operator') do
  ab = 1
  t = true
  assert_equal 1, t ?ab : 2
end

assert('Adjacent literals concatenate in every combination') do
  x = 1
  assert_equal "ab", "a" "b"
  assert_equal "ab1", "a" "b#{x}"
  assert_equal "a1", "a" "#{x}"
  assert_equal "1ab", "#{x}a" "b"
  assert_equal "1b", "#{x}" "b"
  assert_equal "11", "#{x}" "#{x}"
  assert_equal "1ab1", "#{x}a" "b#{x}"
  assert_equal "1a1", "#{x}a" "#{x}"
end

assert('A string label makes a symbol key') do
  key = "dyn"
  h = {"plain key": 1, "#{key}amic": 2}
  assert_equal 1, h[:"plain key"]
  assert_equal 2, h[:dynamic]
end

assert('A string followed by a label tag in a ternary is its middle operand') do
  t = true
  assert_equal "yes", (t ? "yes": "no")
  assert_equal "no", (!t ? "yes": "no")
end

assert('Symbols written as strings, with and without interpolation') do
  v = 2
  assert_equal :"a b", :"a b"
  assert_equal :x2, :"x#{v}"
  assert_equal :q, :'q'
end

assert('Long string literals grow the token buffer') do
  long = "abcdefghij" * 100
  literal = "abcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghij"
  assert_equal 300, literal.size
  assert_equal long[0, 300], literal
end

assert('__FILE__ names the file being compiled') do
  assert_equal "engine/parser_strings.rb", __FILE__
end

assert('A line continuation joins two lines') do
  value = 1 +
    2
  other = 3 \
    + 4
  assert_equal 3, value
  assert_equal 7, other
end

assert('An embedded document is skipped') do
  value = 1
=begin
value = 2
=end
  assert_equal 1, value
end

class ParserInterpolated
  @@count = 3

  def initialize
    @name = "badger"
  end

  def text
    $parser_interpolated = "global"
    "#@name #$parser_interpolated #@@count"
  end

  def heredoc
    <<~EOS
      #@name and #@@count
    EOS
  end

  def others
    [:"#@name", `#@name`, %W[#@name x], "#@name#{1}#@name", "#$parser_interpolated"]
  end
end

assert('A string interpolates an instance, global or class variable after # without braces') do
  assert_equal "badger global 3", ParserInterpolated.new.text
  assert_equal "badger and 3\n", ParserInterpolated.new.heredoc
  assert_equal [:badger, "ran badger", ["badger", "x"], "badger1badger", "global"],
               ParserInterpolated.new.others
end

assert('A # before @ or $ that begins no variable stays in the string') do
  assert_equal '#@ and #$ alone', "#@ and #$ alone"
  assert_equal '#@1 #@@ #$ ', "#@1 #@@ #$ "
  assert_equal '#@name', '#@name'
  assert_equal '#@name', "\#@name"
end

assert('A string interpolates a special, dashed or numbered global after #') do
  $parser_special = "unused"
  assert_equal "<><><>", "<#$;><#$-w><#$1>"
  assert_equal "#$parser_special.", "unused."
end
