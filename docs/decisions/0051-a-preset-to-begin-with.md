# 0051: A program begins with a preset its GPU can hold

**Date:** 2026-12-28

**Decision:**
- **An integrated GPU begins with the balanced preset**, a Steam Deck's among them. A
  GPU of its own begins with the settings as they are defined.
- **The preset is a default, not a choice.** It lies beneath the game's file of defaults,
  the player's file, the command line and the options menu, and the player's file does
  not keep it.
- **The studio does so by itself; an application asks for it.** A preset holds a rate
  below most displays', which suits a game that is heavy to draw and nothing else.
- **What says the GPU is integrated is the graphics API**, never a list of names.

**Why:** The author's three presets are for the Steam Deck and the Mac, and a handheld
that starts as a desktop does draws a few frames a second until its player finds the
options menu. Decision 0049 has the Deck come first.

**Rules out:**
- Limiting the frame rate of a tool or a light game because of the chip it runs on.
- Treating Apple's GPUs as slow because they share memory: Metal's devices do not say
  they are integrated, and the Mac's own default waits for its presets to be tuned.
