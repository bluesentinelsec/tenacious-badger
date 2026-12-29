# 0053: A software renderer, whose shaders are C built into the engine

**Date:** 2026-12-28

**Decision:**
- **The engine gets a software renderer**: a backend of the RHI that draws on the CPU,
  with no graphics API, on every platform.
- **Its shaders are the engine's own**, written as portable C by the shader compiler and
  built with the engine. It does not interpret the compiler's form, and makes no machine
  code while it runs.
- **It draws with four lanes at once**, by a kernel for SSE2, one for NEON and one in
  portable C, on every core a machine has, and on one.
- **Its aim is 15 to 20 frames a second on the Windows desktop**, for the best picture
  that costs little. It gives up what costs much: a high internal resolution, many
  lights, rays, reflections of the screen and heavy post-processing.
- **Portability comes before speed**: it keeps to the engine's window, thread and job
  interfaces, and to nothing of one system's own.

**Why:** For fun and for comparison, and because it brings a new platform (a phone, a
browser, a console) to where testing can begin before it has a backend of its own. C runs
wherever the engine is built. Consoles, phones and browsers allow no code made at run
time, and interpreting a shader costs many times what running it does.

**Rules out:**
- A just-in-time compiler for shaders.
- Shaders a program makes while it runs, on this backend: one is unavailable there, and
  the renderer falls back or says why.
- Work on this backend's speed that ties it to one system.

**Replaces:** the "compiler's own form" that `AGENTS.md` named for the software renderer.
