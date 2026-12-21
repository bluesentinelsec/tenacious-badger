# Regular expressions

`badger/regex.h` finds patterns in UTF-8 text. It matches in time linear in
the text for every pattern it accepts, and it accepts exactly the syntax that
allows that: a pattern that would need a backtracking matcher is refused when
it is compiled, with where it is and why. The header is the API reference;
this page is the syntax, the rules of a match, the Unicode policy and what it
costs. Decision [0039](decisions/0039-regex-library.md) records the choices,
and benchmark S of the [scorecard](library-benchmarks.md#s-a-competent-regex-library)
holds the proofs.

| Layer | Functions | Use it for |
| --- | --- | --- |
| Primitive | `tb_regex_compile`, `tb_regex_matcher_create`, `tb_regex_find` | One search from a position, with the spans of the groups asked for, allocating nothing |
| Productivity | `tb_regex_iterate` and `tb_regex_next`, `tb_regex_replace`, `tb_regex_search` | Every match in order, replacing through a template, one search with no matcher to keep |

```c
tb_regex *regex = NULL;
tb_regex_error error = TB_REGEX_ERROR_INIT;

if (tb_regex_compile(NULL, TB_TEXT("(?<key>\\w+)=(?<value>\\d+)"), NULL, &regex, &error) !=
    TB_REGEX_OK)
{
    tb_fmt_print_error("at byte %zu: %s\n", error.offset, error.message);
    return;
}
tb_regex_matcher *matcher = tb_regex_matcher_create(NULL, regex);
tb_regex_iterator matches = tb_regex_iterate(matcher, text);
tb_regex_span groups[3] = {0};

while (tb_regex_next(&matches, groups, 3))
{
    const tb_text key = tb_regex_span_text(text, groups[1]); /* a view, not a copy */
    ...
}
tb_regex_matcher_destroy(matcher);
tb_regex_destroy(regex);
```

`examples/regex_search` is a whole program on it: `grep -on` with named
groups, a replacement template, and a mark under a refused pattern.

## Ownership and threads

- **A compiled pattern is immutable.** `tb_regex_compile` makes it from the
  allocator it is given, copies the pattern's text, and keeps nothing of the
  caller's. Its owner releases it with `tb_regex_destroy`, after every
  matcher made for it. Any number of threads match with one pattern at once,
  with no lock.
- **A matcher is the state of a match**, made for one pattern by
  `tb_regex_matcher_create` from an allocator of its own. It belongs to one
  thread at a time, and is reused for any number of searches over any texts.
  It allocates when it is made, and again only the first time it is asked
  for more groups than before; after that, a search allocates nothing.
- **A match is spans**: byte offsets into the caller's text, which outlive
  it. `tb_regex_span_text` turns a span into a `tb_text` that borrows the
  text, and is valid while the text is. A span of a group that did not take
  part is `TB_REGEX_NO_MATCH` at both ends, and its text is empty with no
  bytes.
- **Running out of memory ends the program**, as every allocation in the
  engine does ([memory](memory.md)). Nothing in a search can fail.

## Syntax

The syntax is the common core of Perl, PCRE, RE2 and Rust. Patterns are
UTF-8, and a pattern that is not is refused.

| Form | Matches |
| --- | --- |
| `a`, `é`, `漢` | That character |
| `\x41`, `\x{1F9A1}` | The character with that code point, in hexadecimal |
| `\t \n \r \f \v \a \e \0` | Tab, newline, carriage return, form feed, vertical tab, bell, escape, NUL |
| `\.`, `\\`, `\(` | Any punctuation, escaped, is itself |
| `.` | Any character but a newline; with `s`, any character |
| `[abc]`, `[a-z]`, `[^a-z]` | A character in the class, or not in it; `]` first, or `-` first or last, is itself |
| `[[:alpha:]]`, `[[:^digit:]]` | A POSIX class, ASCII only: `alnum alpha ascii blank cntrl digit graph lower print punct space upper word xdigit` |
| `\d \w \s` | A digit, a word character, white space ([Unicode](#unicode)) |
| `\D \W \S` | Any other character |
| `\p{L}`, `\pL`, `\p{Greek}` | A character with the property ([below](#properties-and-scripts)) |
| `\P{L}`, `\p{^L}` | A character without it |
| `xy` | `x` then `y` |
| `x\|y` | `x`, or else `y` |
| `x*`, `x+`, `x?` | Zero or more, one or more, zero or one, as many as will match |
| `x{n}`, `x{n,}`, `x{n,m}` | Exactly `n`, at least `n`, from `n` to `m`; each count at most 1,000 |
| `x*?`, `x+?`, `x??`, `x{n,m}?` | The same, as few as will match |
| `^`, `$` | The start and the end of the text; with `m`, of a line too |
| `\A`, `\z` | The start and the end of the text, whatever the flags |
| `\b`, `\B` | A word boundary, or anywhere else |
| `(x)` | A group that captures, numbered from 1 by its `(` |
| `(?<name>x)`, `(?P<name>x)`, `(?'name'x)` | A group that captures, with a name; names are ASCII letters, digits and `_`, not first a digit |
| `(?:x)` | A group that does not capture |
| `(?=x)`, `(?!x)` | Whether `x` matches next, or does not, taking nothing ([lookahead](#lookahead)) |
| `(?imsu)`, `(?i-s)` | Turn flags on, or off after `-`, to the end of the group |
| `(?i:x)` | Flags for `x` alone |

The flags are also options of `tb_regex_compile`:

| Flag | Option | Effect |
| --- | --- | --- |
| `i` | `TB_REGEX_IGNORE_CASE` | Letters match whatever their case ([case](#case)) |
| `m` | `TB_REGEX_MULTILINE` | `^` and `$` match at each line's start and end too |
| `s` | `TB_REGEX_DOT_ALL` | `.` matches a newline |
| `u` | `TB_REGEX_UNICODE_CLASSES` | `\d \w \s \b` are Unicode's |

### What is refused

Each of these is refused by `tb_regex_compile` with a result, the byte
offset and length of what is refused, and a message that says why and what
to write instead. None of them can be matched in linear time.

| Refused | Result |
| --- | --- |
| Backreferences: `\1`, `\k<name>`, `\g1`, `(?P=name)` | `TB_REGEX_UNSUPPORTED` |
| Lookbehind: `(?<=x)`, `(?<!x)` | `TB_REGEX_UNSUPPORTED` |
| Recursion and subroutine calls: `(?R)`, `(?1)`, `(?&name)`, `(?P>name)` | `TB_REGEX_UNSUPPORTED` |
| Conditionals: `(?(1)x\|y)` | `TB_REGEX_UNSUPPORTED` |
| Atomic groups and possessive repetition: `(?>x)`, `x*+` | `TB_REGEX_UNSUPPORTED` |
| A lookahead that can match more than 256 characters: `(?=a*)` | `TB_REGEX_UNBOUNDED` |
| A group that captures inside a lookahead, a lookahead inside another | `TB_REGEX_UNSUPPORTED` |
| `\Z`, `\G`, `\C`, octal escapes, comments `(?#...)`, the `x` flag | `TB_REGEX_UNSUPPORTED` |
| A mistake: an unclosed group or class, a range out of order, nothing to repeat, `{` with no count | `TB_REGEX_SYNTAX` |
| An unknown property or POSIX class | `TB_REGEX_UNKNOWN_PROPERTY` |
| Two groups of one name | `TB_REGEX_DUPLICATE_NAME` |
| A count above 1,000; groups nested deeper than 250; more than 1,000 groups; a program past its limit | `TB_REGEX_TOO_LARGE` |
| A pattern that is not UTF-8 | `TB_REGEX_INVALID_UTF8` |

A repetition is written out when it is compiled: `(?:a{1000}){1000}` would
be a million instructions. The program limit, 65,536 instructions unless
`tb_regex_options.program_limit` says otherwise (at most 2^24), bounds both
the time a search takes for each character and the memory a matcher holds.

## A match

- **Leftmost-first.** A search finds the match that begins earliest, and of
  those that begin there, the one a backtracking matcher such as Perl's
  would find first: alternatives in order, greedy repetition preferring
  more, lazy repetition fewer. `a|ab` on "ab" is "a"; `(a|ab)(c|bcd)(d*)` on
  "abcd" is "abcd", with groups "a", "bcd" and "".
- **Groups.** A group that took part in the match is the span of its last
  repetition; one that did not is `TB_REGEX_NO_MATCH`. `(a)|(b)` on "b" has
  group 1 absent and group 2 "b"; `((a)|(b))+` on "ab" has group 2 "a" from
  the first repetition and group 3 "b" from the last.
- **Empty matches** are matches. `x*` on "ab" matches the empty text at 0, 1
  and 2.
- **Every match, in order** (`tb_regex_next`), follows Go's rule: each search
  begins where the last match ended; an empty match where the last match
  ended is passed over; and after an empty match the next search begins a
  character later. Matches never overlap. `\w*` on "ab cd" is "ab" and "cd".
- **A search from a later start** (`tb_regex_find` with `start` above 0)
  still sees the text before it: `^` does not match there, and `\b` looks at
  the character before. A start must not fall inside a character.
- **`$` without `m` is the end of the text only**, as in RE2 and Rust. Perl's
  `$` also matches before a newline that ends the text; write `\n?$` for
  that.

### Lookahead

A lookahead tests what follows a position without taking it. Its body may
match at most 256 characters (`TB_REGEX_LOOKAHEAD_LIMIT`), it has no groups
of its own, and no lookahead is inside another. A lookahead is run as a
program of its own from the position it is at, and its answer is kept for
that position, so it costs at most the bound for each character of the
text, and a search stays linear. Lookbehind is not offered: decision 0039
says why, and #775 asks whether bounded lookbehind should be.

## Unicode

- **A match never splits a character.** Spans begin and end on character
  boundaries, and `.`, a class and `\P{...}` each match a whole character.
- **Bytes that are not UTF-8 match nothing**: not `.`, not `[^a]`, not
  `\P{L}`. A search goes past them, so a text with a bad byte still matches
  around it, and what a match covers is always valid UTF-8. U+FFFD is a
  character like any other and is matched as one; a bad byte is not U+FFFD.
- **The classes `\d \w \s` and `\b` are ASCII's** unless the `u` flag is set:
  `\d` is `[0-9]`, `\w` is `[0-9A-Za-z_]`, `\s` is `[\t\n\v\f\r ]`, and `\b`
  is a boundary between those word characters and anything else. ASCII is
  the default because most patterns in programs match identifiers, numbers
  and keys, where é in `\w` would be a surprise, and the ASCII classes are a
  table of 128 bits. With `u`, `\d` is `\p{Nd}`, `\w` is
  `[\p{L}\p{M}\p{Nd}\p{Pc}]`, `\s` is `\p{White_Space}`, and `\b` is a
  boundary between those word characters and anything else.
- **POSIX classes are ASCII's** always.

### Properties and scripts

The properties are Unicode's general categories, a set of scripts, and white
space, from the Unicode Character Database, version 15.0.0. A name is
matched loosely, as UAX #44 says: case, spaces, `_` and `-` are ignored, and
an `Is` before it is allowed, so `\p{Lu}`, `\p{uppercase letter}` and
`\p{IsUppercase_Letter}` are the same. `Script=` and `sc=` may come before a
script, and `General_Category=` and `gc=` before a category.

| Kind | Names |
| --- | --- |
| Categories | `L` (Letter), `Lu`, `Ll`, `Lt`, `Lm`, `Lo`; `M` (Mark), `Mn`; `N` (Number), `Nd`, `Nl`, `No`; `P` (Punctuation), `Pc`, `Pd`, `Ps`, `Pe`, `Po`; `S` (Symbol), `Sm`, `Sc`; `Z` (Separator), `Zs` |
| Scripts | `Latin`, `Greek`, `Cyrillic`, `Armenian`, `Hebrew`, `Arabic`, `Devanagari`, `Bengali`, `Thai`, `Georgian`, `Hangul`, `Hiragana`, `Katakana`, `Han`, `Common`, `Inherited` |
| Others | `White_Space`, `Any`, `ASCII` |

The tables are generated by `tools/generate_unicode_data.py` from the
Unicode Character Database that Perl's `Unicode::UCD` carries, into
`src/core/unicode_data.c`, under the Unicode License (NOTICE). A script or a
category not listed is a new row of the generator.

### Case

With `i`, a character matches every character of its simple case fold
(Unicode's `CaseFolding.txt`, statuses C and S): `k` matches `K` and the
KELVIN SIGN, `σ` matches `Σ` and `ς`, `ß` matches `ẞ`. A fold never changes
a match's length in characters, so `ß` does not match "ss": full case
folding would need a match to take one character for two. A class is folded
before it is negated, so `(?i)[^a-z]` matches neither `A` nor `K`.

## Cost

Matching is a Pike VM: every way through the pattern is followed at once, a
character at a time, with at most one thread at each instruction. A search
costs time in proportion to the text's length times the program's size, and
a matcher's memory is in proportion to the program's size times the groups
asked for. There is nothing to tune, and no pattern the library accepts
takes longer.

Before the VM runs, a search skips to where a match can begin: a pattern
that is only characters is found by `tb_text_find`; a pattern that begins
with characters skips to them the same way whenever no thread is alive;
otherwise the bytes every match can begin with are found, and a pattern
that begins with `\A` is tried only at the start.

`tb_bench regex` measures it at 16 B, 1 KiB, 64 KiB and 1 MiB. On an Apple
M1 Max (release build, macOS's `regexec` as the native rival), per byte of
text:

| Case | badger | Reference | Rival `regexec` |
| --- | --- | --- | --- |
| A literal not in the text | 0.02 ns, as `memchr` of its first byte | `strstr` 0.31 ns, `tb_text_find` 0.02 ns | 0.02 ns |
| `[0-9]+`, every match | 1.8 ns | a loop a byte at a time 0.4 ns | 70 ns |
| `(?:cat\|dogs?\|birds?)` | 14 ns | | 27 ns |
| `(\w+)=(\w+)`, three spans | 42 ns | | 165 ns |
| `\w+(?=[,;])` | 34 ns | `\w+[,;]` 31 ns | |
| `\p{L}+` on ASCII; 2-byte; 3-byte; 4-byte text | 29; 27; 15; 5.4 ns | | |
| `(?s).+` on ASCII; 2-byte; 3-byte; 4-byte text | 27; 22; 11; 10 ns | | |
| `(a*)*b`; `(a\|aa)*b`; `(?:a?){30}a{30}b` on "aaa…" | 46; 72; 754 ns | | |

- **The time per byte is the same at every size**, the adversarial patterns
  included: the cost is linear. A backtracking matcher takes exponential
  time on the last three.
- **Multi-byte text costs less per byte and more per character**: the VM
  takes a step per character, so 3-byte text is half the time per byte of
  ASCII and about 1.5 times the time per character.
- **Lookahead** costs about 10% over the same pattern without it.
- **Patterns with classes cost 10 to 40 ns a byte**, which is the price of
  following every thread a character at a time; a lazy DFA, as RE2 has,
  would take the common case to a few nanoseconds (#774).
- **Compiling** takes 1.2 µs for a literal, 2.8 µs for an e-mail pattern,
  17 µs for `\p{L}+`, whose class has 660 ranges, and 69 µs for
  `(?u)\b\w+\b`, which builds Unicode's word class.
