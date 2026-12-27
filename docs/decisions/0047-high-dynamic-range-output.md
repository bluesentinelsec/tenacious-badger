# 0047: High dynamic range is shown as HDR10, and is the player's to turn on

**Date:** 2026-12-26

**Decision:**
- **What is shown is HDR10**: BT.2020 primaries and PQ, ten bits a channel.
- **It is off until it is asked for**, by `display.hdr`, and runs only while the
  window's display is in its HDR mode. The engine never changes that mode.
- **The levels are the system's and the display's**, and a player's own where they
  set them.
- **One picture, two ranges.** The scene is the same up to half of white in both.
  The interface looks alike in both, at the system's own level of white.
- **Everything is drawn once, encoded as sRGB is and past 1**, and one last pass
  writes the display's encoding.

**Why:** The author's program for the graphics stack ends in it, and asked for
best practice where nothing else was said ([0037](0037-open-api-questions-follow-engines.md)).
DLSS Frame Generation takes HDR10 and not linear half floats, the other format
Windows shows. A display's owner chooses its mode, for every program on it.
Blending in sRGB's encoding keeps an interface made for standard range as it was
drawn.

**Rules out:**
- A swap chain of linear half floats (scRGB).
- Turning a display's HDR mode on or off.
- A tone curve in high dynamic range that changes the scene's shadows and middle
  tones.
