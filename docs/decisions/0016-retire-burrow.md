# 0016: Burrow is retired; badger and the runtime are the project's outputs

**Date:** 2026-12-01

**Decision:**
- **Burrow, the graybox first-person shooter, is deprecated and deleted**: its
  executable, its game library, its content, its tests and its demo in the
  studio.
- **The project's key outputs are:**
  1. the `badger` executable, which works both as a command line and as a GUI
     application (the studio);
  2. the badger runtime, as a shared and a static library with public headers;
  3. whatever executables the tests need.
- **What Burrow shared moves into the runtime**, with its tests: code that is
  general rather than particular to the game. The world grid texture, the
  first-person controller and the check that a change of the graphics device
  keeps the frame moved; the room, the HUD, the menus, the controls and the
  settings were the game's, and went with it.
- **The desktop exports are badger's**, with the identifier
  `io.github.bluesentinelsec.badger`: a Windows ZIP, `Badger.app` on macOS and a
  Linux archive, checked in CI as Burrow's were.
- **The studio and its demos keep the runtime honest**, in Burrow's place.

In the author's words: "You may delete burrow on a feature PR, and move its
shared code into the badger runtime. Update any tests that are broken by this
change."

**Why:** The project is a rapid application development suite (decision
0008): the runtime, and `badger` as its studio and toolchain. A showcase game
kept in C, beside demos that are to become Ruby projects, duplicated what the
studio proves and held code the runtime should own.

**Rules out:**
- A showcase game built in this repository beside the studio.
- Exports of anything but `badger`.
- Game code kept in the tree for a game that is gone.

The proof that the runtime supports first-person 3D games returns as a small
first-person demo in Ruby, once scripting can drive one (#552).
