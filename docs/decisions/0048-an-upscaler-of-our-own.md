# 0048: The engine's own upscaler serves every platform, and other vendors' wait for hardware

**Date:** 2026-12-27

**Decision:**
- **The upscaler every platform has is the engine's own**, written in HLSL as any
  shader of the engine is, and drawn on every backend. It is made good enough to
  play with, not only to fall back on.
- **NVIDIA's stay an optional extra** where their hardware is ([0045](0045-ray-tracing-and-dlss.md),
  [0046](0046-low-latency-and-frame-generation.md)).
- **AMD's FSR and Anti-Lag 2 and Intel's XeSS are deferred** until there is a
  Radeon and an Arc to test them on. Nothing of theirs is fetched until then.
- **Three profiles for the Steam Deck and macOS**: performance, for 60 frames a
  second where it can; balanced, between frame rate and picture; and quality, for
  the best picture at about 30. The Steam Deck gives up more, as its screen is
  small.
- **The upscaler is judged by measuring it**, in motion as well as still, against
  the same scene drawn with many samples a pixel.

**Why:** The author wants the most benefit on the most platforms, without shipping
libraries of others or features that nobody here can test. A shader of our own
runs on the Steam Deck and on a Mac as it does on Windows.

**Rules out:**
- A vendor's upscaler as the only good one on any platform.
- Porting a vendor's upscaler, though its license allows it.
- Frame generation of the engine's own, until the numbers from both machines say
  whether it is worth its work.
