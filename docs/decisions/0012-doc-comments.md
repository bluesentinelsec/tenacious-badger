# 0012: Ruby is documented with plain doc comments, as Go is

**Date:** 2026-12-01

**Decision:**
- **A doc comment is the block of `#` lines directly above a declaration**,
  as Go's is: a module, class, method, constant, attribute, `property` or
  `signal`. Each line holds only its comment, and no blank line comes
  between the block and what it documents. A comment after code on its
  line, a block with a blank line under it, an `=begin ... =end` document,
  a shebang and a magic comment (`# frozen_string_literal: true`) are not
  doc comments.
- **Its text is plain prose.** Each line loses its `#` and the one space
  after it. A line that is only `#` separates paragraphs. A line indented
  further, with spaces after that one, is code, shown as written: the place
  for an example. A line that starts with `- ` begins an item of a list.
  Names of code are in backticks: `` `name` ``.
- **The first sentence is the summary**, shown wherever the declaration is
  listed. It ends at the first `.`, `!` or `?` followed by a space or the
  end of the paragraph, outside backticks and not after a single capital,
  as in "J. Smith". It stands alone and does not repeat the name, which the
  declaration beside it shows:
  - a method's says what it does: "Greets a name.";
  - a module's, class's or constant's says what it is: "The command-line
    application.".
- **Parameters, return values and errors are written in the prose**, each
  parameter named in backticks: "Returns the greeting for `name`; `loud`
  shouts it. Raises ArgumentError for an empty `name`." There are no tags.
- **A property's `doc:` is its doc**, because the data model shows it too.
  A comment above a `property` says why, and is shown after the `doc:`, a
  paragraph apart. A comment above `signal(:a, :b)` or `attr_reader(:a, :b)`
  documents each name.
- **What is shown is what is exported**, as in Go: what `main.rb` and
  `lib/` declare, outside any `internal/` directory (decision 0011), with
  public access, inside a module or class that is exported. Private and
  protected methods, `private_constant`s and `internal/` are shown only when
  asked for, as `go doc -u` shows Go's unexported names.
- **The runtime reads doc comments** with the engine's own parser
  (`badger/doc.h`, [docs/doc.md](../doc.md)), into an index that the
  terminal and the studio both show.

**Why:** The toolchain is shaped like Go's (decision 0010), and Go's doc
comments are the plainest convention that tools still read well: prose,
the first sentence a summary, nothing to learn but where to put the
comment. Ruby's own conventions compete, and both add a language inside the
comments: RDoc's markup and directives, YARD's tags and types. Tags repeat
what a method's parameters already say, and drift from them. Plain prose
follows AGENTS.md's "plain and obvious" (decision 0007), and reads the same
in the source, in a terminal and in a GUI.

**Rules out:**
- YARD tags and types (`@param`, `@return`, `@raise`, `[String]`).
- RDoc markup and directives (`:nodoc:`, `:call-seq:`, `+code+`, `*bold*`,
  `== Headings`).
- `=begin ... =end` blocks as documentation.
- A doc comment set apart from its declaration by a blank line, or written
  after code on the declaration's line.
- A summary that is not a whole sentence of its own.
