# 0055: A program ships as one executable

**Date:** 2026-12-29

**Decision:**
- **A program's release is one executable, statically linked**: the runtime is linked
  in, and the program carries its files inside it.
- **The platform's libraries are found and loaded while it runs**: the graphics APIs
  (Direct3D, Vulkan, OpenGL, Metal), X11's, Wayland's and the sound's. Only the system's
  base libraries are linked, which the toolchain links by default and every machine has:
  `kernel32` and its peers (`user32`, `gdi32`, `shell32`, `ole32`, `advapi32`) on Windows,
  the C library on Linux, `libSystem` on macOS.
- **On Windows, a game ships the NVIDIA libraries it needs beside its executable**, in
  `streamline/`, with their licenses. They stay out of the repository.
- **The foundry demo is the first program released this way.**

**Why:** One file is easy to give, to run and to keep whole. NVIDIA's libraries are
NVIDIA's, signed by it, and cannot be linked in; nearly every game ships them beside its
executable.

**Rules out:**
- A release that needs its engine library or a directory of data beside it.
- Linking a graphics API, X11, Wayland or a vendor's library.
- Carrying NVIDIA's libraries inside an executable, or committing them.

**Replaces:** nothing. It says for every program what
[0045](0045-ray-tracing-and-dlss.md) said of one that ships DLSS, and what
[0022](0022-badger-build.md) said of a tool.
