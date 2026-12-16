# 0032: The GUI is our own, shaped like Tkinter, and looks after Apple's

**Date:** 2026-12-16

Confirms and extends the direction of issue #330 (a retained GUI after
Tkinter, grid as its only layout, layout files in JSON).

**Decision:**
- **We own the full GUI experience.** A program made with the suite is
  self-contained: it uses the engine's own widgets and menus, and no native
  GUI API of the operating system. It will not look native to its
  platform. That is accepted, as long as the GUI is pleasing to look at and
  inspires confidence.
- **The API resembles Python's Tkinter**, because it is easy and flexible.
- **Grid layout is built in as the layout of widgets.** Every GUI needs
  logical containers of widgets, so that widgets can be arranged in nearly
  any way.
- **Tabs, notebooks and the like** are provided, for applications heavy on
  windows and menus.
- **An application can render to a 3D surface inside its GUI**, as
  multi-media applications and 3D game development tools need.
- **Under the hood the GUI is specified in a declarative text format**,
  probably JSON. The format must support hot reload, and the idioms of
  visual design that designer tooling will need later.
- **A light and a dark appearance ship out of the box, on a toggle**, drawn
  in the engine's embedded fonts. **Solarized Light and Solarized Dark**
  ship too.
- **Where a matter of looks is otherwise open, emulate Apple's approach to
  GUI design**, which the author finds pleasing.
- **The applications it must be able to make:** a menu of much content, as
  Netflix's; menus of a game collection, as the Mega Man X collections';
  and game development tools, as Tiled, or Unity's front end.
- **Backward compatibility is not a constraint** while the toolkit is
  shaped: legacy code may be refactored or deleted, with its tests.

**Why:** The author's direction of 2026-12-16. One toolkit that draws
itself looks and behaves the same on every platform, can be hosted in a
game, and can be designed visually by a tool built with it. Tkinter's API
is the easiest the author knows. Apple's interfaces are the model of
looks.

**How it is applied** (the implementer's choices, which the author may
change without a new record):
- The toolkit is the `gui` module (`badger/gui.h`), with its primitive
  layer (widgets, the grid, events, styles, paint) and its productivity
  layer (looks, appearances, and the application runner's GUI).
- A **look** is a named family of themes with a light and a dark
  appearance. `badger` is the engine's own, after Apple's; `solarized` is
  Ethan Schoonover's palette. The earlier flat tool themes stay, as
  `classic`.
- The 3D surface is a widget kind, `surface`, whose rectangle the renderer
  draws the scene in.
- Apple's artwork and fonts are not used: the look is drawn in the
  engine's embedded fonts, with shapes of its own.

**Rules out:**
- Native controls, menus or dialogs of the operating system in a GUI made
  with the toolkit.
- `pack` and `place` layouts.
- A GUI that exists only as code, with no declarative form.
- A look that only works dark, or only light.
- Copying Apple's icons, fonts or artwork.
