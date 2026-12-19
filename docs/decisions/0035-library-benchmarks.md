# 0035: The library is judged by benchmarks of its own, and breaking changes are free until 1.0.0

**Date:** 2026-12-18

Builds on [0023](0023-rad-suite.md), which made the project a rapid
application development suite, and on
[0030](0030-primitives-and-opinions.md), which gave every API a primitive
layer and an opinionated one.

**Decision:**
- **The library is held to a set of benchmarks** of its API quality, its
  productivity and its capability, which the author gave on this date. They
  are kept in [`docs/library-benchmarks.md`](../library-benchmarks.md) with
  what proves each one.
- **The idioms the benchmarks codify are principles** of `AGENTS.md`, 11 to
  16: a library that stands alone; subsystems that start only what they
  document; opinions replaced one at a time; game development expertise
  that is offered and never imposed; an API that is easy to hold and honest
  about failure; and an API made better now and stable at 1.0.0.
- **The author cares most for** API quality, all-purpose primitives,
  opinionated productivity layers, the composability of the two, and
  expertise in the domain of video games.
- **Breaking changes are permitted until 1.0.0.** The author cares less for
  keeping an API than for making it right while that is still cheap.
- **Windows, macOS and Linux are the platforms.** Web and mobile stay stubs
  for now.

**Why:** The author wants the control of SDL, the simplicity of Raylib, the
productivity of Godot and the systems of Unreal in one library that requires
no one application architecture, and wants that claim tested and not
asserted. A rapid application development framework with a game developer's
expertise is a different thing from a game engine that also makes tools:
`libbadger` alone must build a command-line utility, a daemon, a desktop
application, a 2D game, a 3D game, an editor, and a framework of someone's
own. Benchmarks say what that means in programs that build and tests that
run.

**How it is applied** (the implementer's reading, which the author may
change without a new record):
- A benchmark is met only by a test that runs with the suite. A page of the
  documentation that says a thing is possible proves nothing.
- Reference applications are **examples**: programs under `examples/` that
  consume the library as an outside project does, built in the tree and
  alone against an installed SDK.
- The benchmarks' numbers (calls for a task, half the code, 5% of
  overhead) are targets to measure against, kept where a
  measurement shows them reachable and changed where one shows them wrong.
  None is met by hiding a decision in a one-liner.
- The benchmarks' own milestones give the order: the library architecture,
  the productivity architecture, game development expertise, the escape
  hatches.
- The benchmarks' weights give a score out of a hundred, which the
  scorecard reports; the conditions that fail the library outright are in
  `AGENTS.md`.
- Every public API is experimental until 1.0.0. The maturities stable and
  deprecated exist and are used from then.
- A benchmark that asks for what an open question of `AGENTS.md` leaves
  open (an ECS, the scope of physics, widgets for console GUIs) is scored
  as not met and waits for the author; it is not decided by an implementer
  to raise the score.

**Rules out:**
- A feature that works only through the `badger` host, the studio or Ruby.
- A productivity API whose opinions are replaced all at once or not at all.
- A primitive that needs a high-level system started first.
- Game-specific machinery as a prerequisite of a desktop tool or a daemon.
- A deprecated alias, a compatibility shim or a second spelling kept for
  old callers before 1.0.0.
- Calling a benchmark met on the strength of a description.
