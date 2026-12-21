# 0039: Regular expressions match in linear time over a safe subset

**Date:** 2026-12-20

Builds on [0035](0035-library-benchmarks.md), which judged the library by
benchmarks of its own, and [0038](0038-string-library-benchmarks.md), whose
views and builder the matches are.

**Decision:**
- **The author gave benchmarks for a competent regex library**, which join
  the scorecard as benchmark S ([`docs/library-benchmarks.md`](../library-benchmarks.md#s-a-competent-regex-library)):
  - the syntax a program needs, and the refusal of everything else at
    compile time with where and why: backreferences, recursion, subroutine
    calls, conditionals, unbounded lookbehind, and whatever forces
    exponential matching;
  - matches on code-point boundaries, correct numbered and named groups,
    and documented rules for leftmost matches, empty matches and iteration;
  - time linear in the text for every accepted pattern, measured from 16 B
    to 1 MiB and on adversarial patterns, beside a scalar reference and a
    native rival;
  - an immutable compiled pattern shared by threads, match state the caller
    supplies and reuses, matches as views or offsets on the string library's
    types, and an independent C17 consumer;
  - errors with a location and nothing silent, no read past the input and
    no invalid UTF-8 returned, and fail-fast allocation;
  - a documented ASCII and Unicode policy, a tested set of properties, and
    case-insensitive matching tested beyond ASCII.

**Why:** A regular expression is what a program reaches for to take text
apart, and in most libraries it is also how a hostile input, or an innocent
pattern, takes a program's time: a backtracking matcher can take time
exponential in the text. The author wants the library's matcher to be
linear for every pattern it accepts, and the patterns it refuses to be
refused before anything is matched.

**How it is applied** (the implementer's reading, which the author may
change without a new record):
- **A Pike VM, leftmost-first.** Every way through the pattern is followed
  at once, a character at a time, as RE2's and Rust's NFA engines do; the
  match is the one Perl would find, so that a pattern means what a reader of
  Perl's or Python's documentation expects. Leftmost-longest (POSIX) was
  the other choice; it surprises a reader of `a|ab` more often.
- **Lookahead is bounded, and lookbehind is refused.** A lookahead's body
  matches at most 256 characters, has no groups, and holds no lookahead; it
  runs as a program of its own and its answer is kept for each position, so
  a search stays linear. All lookbehind is refused, bounded or not: the
  benchmarks ask only that unbounded lookbehind be, and bounded lookbehind
  would need a compiler of reversed programs. **Open for the author**
  (#775).
- **Bytes that are not UTF-8 match nothing**, so that what a match covers is
  always UTF-8, and a search goes past them so that a text with a bad byte
  still matches around it. The alternatives were refusing the text, which
  costs a validation of the whole text for every search, and matching a bad
  byte as U+FFFD, which returns spans that are not UTF-8.
- **`\d \w \s \b` are ASCII unless the `u` flag is set**, as in RE2 and
  Go, and unlike Rust and Python 3, where they are Unicode's by default.
  Most patterns in programs match identifiers, numbers and keys, where é in
  `\w` would be a surprise. **Open for the author**: the default could be
  turned.
- **Case-insensitive matching uses Unicode's simple case folding**, from
  `CaseFolding.txt`'s statuses C and S: `k`, `K` and KELVIN SIGN are one, as
  are `σ`, `Σ` and `ς`. Full folding (`ß` and "ss") is not offered, since it
  makes one character match two. `text.h`'s case stays ASCII's (decision
  0038): its functions change texts, which a fold of more than ASCII would
  lengthen.
- **The Unicode data is the engine's own table, generated from the Unicode
  Character Database** (version 15.0.0, as Perl's `Unicode::UCD` carries it)
  by `tools/generate_unicode_data.py` into `src/core/unicode_data.c`: the
  general categories, sixteen scripts, White_Space and the simple folds.
  Nothing is fetched or linked; the data is facts about characters, under
  the Unicode License, whose notice is in NOTICE. **For the author to
  confirm**, as decision [0029](0029-sdl-gamecontrollerdb.md) asked of SDL's
  gamepad mappings: generated data under a license of its own in the tree.
- **`$` without `m` is the end of the text alone**, as in RE2 and Rust. `\Z`
  and `\G`, whose meanings differ between engines, are refused.
- **Iteration follows Go's rule for empty matches**: an empty match where
  the last match ended is passed over, and after an empty match the next
  search begins a character later, so `\w*` on "ab cd" is "ab" and "cd".
- **Limits** keep a compiled program and its matcher bounded: counts of at
  most 1,000, groups nested 250 deep, 1,000 groups, and a program of 65,536
  instructions unless the caller raises it (at most 2^24).
- **A compiled pattern is immutable and has its own allocator**; a matcher
  has its own and allocates only when made, and when first asked for more
  groups. Running out of memory ends the program, as every allocation in
  the engine does.

**Rules out:**
- A backtracking matcher, or any feature that needs one.
- A pattern accepted that can take more than linear time in the text.
- A match that splits a character, or a span whose text is not UTF-8.
- A regular expression type of strings parallel to `tb_text`.
- A speed claimed that `tb_bench regex` does not measure.
