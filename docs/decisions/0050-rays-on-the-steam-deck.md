# 0050: What the Steam Deck gives up for rays

**Date:** 2026-12-28

**Decision:**
- **The quality preset traces shadows, reflections and bounced light**, all three,
  wherever the device has ray queries. The other presets trace nothing.
- **Soft light shares rays, sharp light does not.** Bounced light and the shadows of the
  lights past the first four have a ray for each two by two pixels in that preset.
  Reflections and the first four lights' shadows keep one for every pixel.
- **The size of the picture gives way next.** Dynamic resolution takes it down to 0.65 of
  the output, and the engine's upscaler makes up the rest.
- **What is seen through keeps its rays**, and traces a light's shadow only where the
  light would be seen.

**Why:** The author wants about 30 frames a second on the Deck with the best picture it
can draw. In the courtyard's fair, at 1280 by 800, the preset took 29.5 ms of the GPU's
time on average, drawn 832 pixels wide, and none of 567 frames took over 33.3 ms. Before
these steps the same effects took 41.9 ms at 853 wide with lower quality groups. Beside
a ray for every pixel, the shared ones were hard to tell apart in the pictures compared.

**Rules out:**
- Turning an effect off on the Deck for its cost while a coarser form of it fits.
- A preset that says nothing of the lighting: a rate cannot be held by one that does not
  know whether rays are traced.
