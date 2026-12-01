# 0013: The Ruby formatter writes one form; it rewrites what it can and reports what it cannot

**Date:** 2026-12-01

**Decision:**
- **Where Ruby allows several spellings of one thing, the formatter writes
  exactly one**, as gofmt does for Go and `gofmt -s` simplifies. The forms it
  chooses are AGENTS.md's "Ruby style", and, where that is silent, the ones
  listed in [`docs/ruby-format.md`](../ruby-format.md#one-form-for-each-thing).
- **It rewrites every spelling it can rewrite safely**: `unless` becomes `if
  !`, a modifier becomes an `if` block, a ternary that is a statement or a
  variable's value becomes an `if`, `and` becomes `&&`, single quotes become
  double, a call gains its parentheses, and the rest of the list.
- **Safely means the program does not change.** A rewrite is kept only when
  the result compiles, with the engine's mruby, to the same program as the
  source. The comparison counts as one program two spellings that mean one
  thing: a condition with its `!` and parentheses folded into the branch or
  the loop, and an assignment or a return moved into the branches of the
  `if` that gives its value. Those are the only spellings it counts as one,
  and each is listed in the docs.
- **What it cannot rewrite safely, it reports** as a diagnostic with its
  rule, as before: `x rescue y`, `||=`, `&.`, multiple assignment,
  `&:symbol`, `->`, `%i`, a ternary inside an expression, and the rest.

**Why:** The author wants `badger format` to keep every project consistently
formatted, enforcing the project's idioms as gofmt enforces Go's: where Ruby
permits several forms, one is chosen, and a tool writes it rather than a
person.

**Rules out:**
- Options or configuration for the formatter's forms.
- Rewrites that change what a program does, even in a corner: a rewrite the
  comparison cannot prove is reported instead.
- Reporting a spelling the formatter can rewrite.
