# 0046: Low latency and frame generation, behind interfaces no vendor owns

**Date:** 2026-12-26

**Decision:**
- **NVIDIA Reflex and DLSS Frame Generation are adopted**, through the same
  Streamline release as DLSS, on the same terms ([0045](0045-ray-tracing-and-dlss.md)):
  fetched by the script, loaded while the program runs, never linked, and
  never committed.
- **Low latency is the engine's, and Reflex is one way to it.** A game asks
  for `off`, `on` or `boost`. Where a vendor's library can run, it paces the
  frames; elsewhere the engine keeps the queue of frames short by itself. It
  is on by default.
- **A frame begins before its input is read.** What waits for the right moment
  to begin waits there, so that the input a frame shows is as new as it can be.
- **Frame generation is a multiple of the frames drawn**, off, or 2 and more,
  up to what the machine reports. It turns low latency on, which it needs.
- **The interface is given apart from the scene**, so that text and menus are
  not smeared in the frames made between.
- **Generation stops where there is no game to show**: while paused, in menus,
  and while the window changes size.
- **The frames drawn, the frames shown and the latency are said apart.** A
  generated frame makes motion smoother and answers no input: no readout of
  the engine's calls the frames shown the frame rate without saying so.

**Why:** Ray tracing at 3840 by 2160 leaves few frames a second. Upscaling and
generated frames give them back, and a short queue keeps the game answering
its player while they do. A game asks for what it wants of a frame, not for a
vendor.

**Rules out:**
- A setting named after a vendor's product where the engine offers the same by
  itself.
- Generated frames with low latency off.
- Counting generated frames as frames drawn in a measurement.
