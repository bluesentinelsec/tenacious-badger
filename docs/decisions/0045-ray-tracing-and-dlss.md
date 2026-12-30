# 0045: Ray tracing and DLSS come to Windows first, loaded at run time, in four levels

**Date:** 2026-12-26

**Decision:**
- **Windows, through D3D12, is where ray tracing and DLSS are built.** macOS,
  Linux and every other backend report them unavailable, with a reason, and
  draw the raster lighting mode. They are stubs until the author asks for more.
- **Both are toggled and graded while a program runs**, each by itself:

  | Level | Ray tracing | DLSS |
  | --- | --- | --- |
  | off | Raster, with shadow maps | The engine's temporal upscaler |
  | low | Shadows | Performance |
  | medium | And reflections | Balanced |
  | high | And bounced light | Quality |
  | ultra | Path tracing | DLAA: the output's own resolution |

- **DLSS is reached through NVIDIA Streamline**, loaded while the program runs
  by the engine's dynamic-library interface (`badger/library.h`), and never
  linked. Without its libraries, or without the hardware, DLSS is an
  unavailable capability.
- **NVIDIA's libraries are not committed.** This repository is public. A
  script fetches a pinned release and checks its digest. A program that ships
  DLSS carries the libraries beside its executable, and owes NVIDIA what its
  license asks: attribution, and notice before a commercial release.
- **C++ is allowed for this one purpose, if C cannot reach Streamline.** It
  would then be an opt-out feature of the build, on by default, that needs a
  C++ compiler, in a directory of its own behind a C interface. The project
  stays C first.
- **Demo assets under CC0 are fetched by a script**, with digests, rather than
  committed; a few small files are committed so that every demo runs without
  the rest. (Replaced by [0054](0054-demo-assets-in-the-repository.md): they are
  committed.)
- **A setting offers only what can happen.** An option that names a feature
  the machine or the build lacks is not shown as a choice that works.

**Why:** The reference machine has the hardware, and the author wants to see
and measure what each level buys at 3840 by 2160. Loading at run time keeps the
runtime free of link-time dependencies, as every platform library is.

**Rules out:**
- Linking NVIDIA's static library into the runtime.
- C++ anywhere outside the vendor bridge.
- DLSS Frame Generation in this step: it requires Reflex, which is not adopted.
