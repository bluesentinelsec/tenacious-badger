# 0066: A program's code in C is not hot reloaded

**Date:** 2026-12-31

**Decision:**
- **A program in C or C++ is built again and started again** when its code changes. `badger run`
  does both.
- **Hot reload of code is Ruby's.** What a program loads while it runs (settings, assets, shaders,
  scenes) reloads whatever the program is written in.
- **Ruby is where rapid development leads.** Developers are steered to it as the longer goal. C
  stays complete, for video games and for programs that need its speed.

**Why:** The author weighed replacing a project's own C code while it runs and dropped it. Ruby gives
it without a compiler, and a build in C is quick to start again.

**Rules out:**
- Loading a project's C code as a shared library into a running `badger` to replace it.
- Leaving a step of making, testing, packaging or releasing a program to Ruby alone: C has each.
