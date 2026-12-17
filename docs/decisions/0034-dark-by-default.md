# 0034: An interface is dark when no preference is given

**Date:** 2026-12-17

Refines [0032](0032-the-gui.md), which gave every application a light and
a dark appearance on a toggle and left the default open.

**Decision:** Dark is the default appearance. Where neither the
application nor its user has stated a preference, the GUI is drawn dark.

**Why:** The author's direction of 2026-12-17, after seeing both
appearances of the engine's look. The suite's first users make games and
the tools of games, where dark interfaces are the habit.

**How it is applied** (the implementer's choices, which the author may
change without a new record):
- The `interface.appearance` setting defaults to `dark`.
- Every application profile with a window defaults to dark. An application
  that wants light says so in its description, and a user's saved choice
  wins over both.
- `tb_gui_set_look()` still takes its appearance from the caller: the
  primitive layer has no default to hold.

**What it rules out:**
- A profile, a demo or a tool that is light unless told otherwise.
