# 0030: Low-level primitives, and opinionated high-level APIs over them

**Date:** 2026-12-15

**Decision:**
- **A subsystem offers low-level primitives** that callers use for whatever
  they need. A primitive reports what happened and decides nothing for its
  caller.
- **Over them it offers opinionated high-level APIs, for productivity.** They
  do unasked what a finished program is expected to do, and follow the best
  practice of game development and of rapid application development.
- **Gamepads are the first written to it.** The gamepad system says when a
  pad comes and goes, in an event, and leaves it to the caller how to handle
  one. The game loop handles it for a game that has no wish to, and tells
  the game.
- **It is a guiding principle**, the tenth of `AGENTS.md`.

**Why:** The author wants both: the freedom to build anything from parts
that do not presume, and not to write the same handling in every project. A
gamepad unplugged in the middle of a game is the case that prompted it: what
to do is the game's to decide, and most games should do the same thing.

**How it is applied** (the implementer's reading, which the author may
change without a new record):
- A high-level API is built only from the primitives, so that nothing it
  does is out of a caller's reach.
- Each of its opinions is a setting, an option or a callback, and it tells
  its caller what it did.
- For gamepads, the opinions are a pad given to a player as it comes, a pad
  that comes back given to the player who lost it, and a game paused while
  a player whose pad went has taken up no other
  (`gameplay.pause_when_gamepad_disconnects`).

**Rules out:**
- A high-level API that is the only way to do something.
- A primitive that decides for its caller what a caller might want to
  decide.
- A default behavior that cannot be turned off.
