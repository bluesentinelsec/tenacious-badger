# 0007: The Ruby API is defined in C, and Ruby is written plainly

**Date:** 2026-11-30

**Decision:**
- **The engine's Ruby API is implemented in C** over the public C API. Ruby source inside the engine is kept to small conveniences that cost nothing, each with a comment saying why it is not C.
- **Ruby code uses no syntactic sugar by default.** It is explicit, even painfully obvious, and written for a human to read: the rules in AGENTS.md's "Ruby style". In short:
  - parentheses on calls;
  - `if`/`else` only;
  - named block parameters;
  - one step per statement;
  - explicit `return` and `self.`;
  - no metaprogramming.
- **A one-page cheat sheet of the Ruby API**, like Raylib's, is kept in `docs/ruby-cheatsheet.md` and updated with every change to the API.

**Why:**
- Defining the API in C gives granular control over memory and performance.
- Plain Ruby is friendly to read, for people and for the next agent.

**Rules out:**
- Engine logic written in Ruby.
- Statement modifiers, `unless`, the ternary operator, `&:symbol`, `||=`, safe navigation and percent literals.
- `send`, `method_missing`, `define_method` and reopened classes in games, demos and plugins.
