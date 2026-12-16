# 0029: Gamepads are read through SDL's database of mappings

**Date:** 2026-12-07, extended 2026-12-15

**Decision:**
- **The engine carries SDL_GameControllerDB**, the community's database of
  gamepad mappings, and reads through it every pad that the system does not
  hand over in the standard layout already. The author's aim is to support a
  wide array of gamepads without writing each one's layout by hand.
- **The database is data, not a dependency.** It is vendored at a recorded
  upstream revision under its own license, and the lines of the platform a
  library is built for are built into it. SDL is not linked, loaded or
  required: the engine reads the format with code of its own.
- **The gamepad API may change to fit it.** A pad's info says where its
  layout comes from and gives the GUID a mapping names it by, and a game or
  a player adds mappings of their own, which are read before the
  database's.

**Why:** A device's buttons and axes have numbers and no meaning, and each
maker numbers them differently. Mappings written by hand do not scale to the
pads players own. SDL's database holds thousands, kept up by the people who
own the pads, in a small text format that every SDL game already reads, and
that Steam writes for the games it starts.

**How it is applied** (the implementer's choices, which the author may
change without a new record):
- A backend reads such a pad as a joystick, numbered as SDL numbers it on
  that platform, since that is what a line's sources name. A line is found
  as SDL finds it.
- On Linux, the engine's own rules still read the pads of the kernel drivers
  they were written for and are tested with (hid-playstation,
  hid-nintendo) before the database does, since they know what its lines
  for those drivers do not. A mapping a game or a player adds comes before
  both, and the rules stay the guess for a pad nothing names.
- Windows and macOS carry their lines before they have a backend that reads
  pads through them (#596, #597): XInput, the raw HID drivers and the
  GameController framework give the standard layout themselves.

**Rules out:**
- Linking SDL, loading it, or adding it as a package dependency.
- Replacing the engine's gamepad API with SDL's.
- A layout written into the engine for a pad the database already names,
  unless the engine reads something of the pad the database's line does
  not.
