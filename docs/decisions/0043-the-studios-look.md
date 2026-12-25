# 0043: The studio and every plugin are drawn by the player's look

**Date:** 2026-12-22

Applies [0032](0032-the-gui.md), whose GUI has a light and a dark
appearance and follows Apple's guidelines where a matter of looks is open,
to the studio of [0008](0008-badger-is-the-studio.md) and the native plugins
of [0042](0042-native-plugins.md). Keeps [0034](0034-dark-by-default.md):
dark until the player chooses.

**Decision:**
- **The studio uses the GUI's own looks.** The author asked that the host's
  GUI be drawn with the project's intended GUI primitives and productivity
  layer, in the modern look AGENTS.md defines after Apple's Human Interface
  Guidelines, in the engine's embedded fonts, with the looks the engine
  ships: Badger light and dark, and Solarized.
- **The studio has one appearance across plugins.** A plugin looks like the
  studio it runs in, and follows the player's choice of look as the studio
  does.

**Why:** The studio is the runtime's showcase and the home of its tools. A
host drawn in a game's theme of its own, or a plugin drawn in colors of its
own, would make each tool look like another program and would test none of
the GUI's looks. Drawing the studio by the looks a game or a desktop
application gets keeps those looks honest.

**How it is applied** (the implementer's reading, which the author may
change without a new record):
- **The shell follows `interface.look` and `interface.appearance`** through
  `tb_gui_follow_look_settings()`, the productivity layer over
  `tb_gui_set_look()`, which the application runner calls too. The host's
  theme file gives its screens sizes and fonts only. Every color, of the
  home screen's rows, its cards' focus, the load's progress and the
  ground, comes from the look's palette. The game theme of beveled bronze
  is no longer the studio's; it stays a theme a game may use.
- **Text is in the interface's family**, Source Sans 3 of the engine's
  embedded fonts, titles in its semibold, with no serif body and no
  italics. Code is in the monospace role, JetBrains Mono.
- **The options choose the look.** An Interface tab sets the appearance,
  light or dark, and the look, Badger, Solarized or Classic, by variables
  bound to the settings and applied as every option is.
- **A plugin's GUI is made by the host.** `tb_host_context_create_gui()`,
  `tb_host_context_draw_gui()` and `tb_host_context_destroy_gui()` give it
  the studio's fonts, look, appearance, interface scale, text size and
  clipboard, and keep it following them. Its primitives stay open to a
  plugin that wants another way.
- **The ground is the look's color exactly.** The renderer's clear color is
  the scene's, tone mapped as a sky is, so a look's window color given as
  the clear would not be that color on the screen. The host clears with the
  color that shows as the look's (`tb_renderer_display_clear()`, the
  inverse of the output transform) behind the home screen and every
  plugin's GUI, as the application runner does, and a menu over a scene
  dims it with the look's shadow. Overlays the studio draws in immediate
  mode, such as the developer kit's inspector, take their colors from the
  same look (`tb_gui_engine_look()`).

**What it rules out:** a theme or colors of the studio's own beside the
looks; a plugin with fonts, colors or a scale that do not follow the
player's; and a look chosen for the studio apart from the one the
settings name.
