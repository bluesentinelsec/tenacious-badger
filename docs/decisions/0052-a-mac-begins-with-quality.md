# 0052: A Mac begins with the quality preset

**Date:** 2026-12-28

**Decision:**
- **A Mac drawing through Metal begins with the quality preset**, by the rules of
  decision [0051](0051-a-preset-to-begin-with.md): it is a default beneath every choice,
  which the studio takes by itself and an application asks for.
- **Its player goes down from there**, to balanced and then to performance.
- **Rays stay off on a Mac whose GPU has no hardware for them**, an M1's among them
  (decision [0049](0049-the-steam-deck-first.md)), the quality preset or not.

**Why:** The author would sooner see the best picture first on a machine that can hold
it: an M1 Max keeps 30 frames a second with this preset at 3840 by 2160, drawn at 3690
wide on average. This settles what 0051 left open.

**Rules out:**
- Choosing the preset by a Mac's model.
