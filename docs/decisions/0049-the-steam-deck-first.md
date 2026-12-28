# 0049: The Steam Deck is what the graphics are optimized for

**Date:** 2026-12-27

**Decision:**
- **The Steam Deck is the lowest hardware the engine supports**, and the renderer
  is made fast on it first. What helps it helps every machine.
- **The order** is: a scene heavy enough to measure in, the costs it shows, effects
  that need no rays, then rays on Vulkan. macOS follows: the GPU's time, the
  presets, MetalFX, and rays last.
- **Rays on the Deck belong to the quality preset**, with the aim of holding 30
  frames a second with them on. The other presets draw without them.
- **On an M1 rays are off by default**, since it has no hardware for them.
- **No path tracing and no frame generation on the Deck.** Apple's frame
  interpolation is tried on the Mac after MetalFX.
- **MetalFX is an optional upscaler on macOS.** It is part of the system, so the
  engine ships nothing for it. The engine's own stays the default unless MetalFX
  measures better.

**Why:** The author wants a modern picture on the Steam Deck and on macOS, and
accepts that weaker hardware gives some of it up. A light scene hid what is slow:
in the courtyard's fair the Deck spent two thirds of the quality preset's frame
on lights that did not reach the pixels they were worked out for.

**Rules out:**
- An effect that only a desktop GPU can afford, with nothing in its place on the
  Deck.
- Calling a preset done by what it costs in a light scene.
