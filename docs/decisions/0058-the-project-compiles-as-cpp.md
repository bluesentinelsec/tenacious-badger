# 0058: MSVC, GCC and Clang each compile the whole project as C++

**Date:** 2026-12-30

**Decision:**
- **Microsoft's C++ compiler, g++ on Linux and clang++ on macOS each compile Tenacious
  Badger**: the libraries, the tools, the studio, the demos and the tests, not the public
  headers alone.
- **The project stays C17, and is built, released and packaged as C.** Building it as C++
  is asked for, with `TB_BUILD_AS_CPP`.
- **CI builds it as C++ on each desktop platform and runs its tests.** Reading the sources
  is not enough: what is written in both languages must also do the same in both.
- **What the two languages spell differently is spelled once**, in `badger/language.h`, and
  sources use that spelling. No source asks which language it is in to do another thing.
- **A table by index has every index, in order from 0**, and a check of ours says so.
  Microsoft's C++ has no entry by index, and would build a wrong table without a word.

**Why:** The author expects it of the project, as part of its working with C++. A check
that only read the sources, with clang-cl in place of Microsoft's compiler, was not that:
that compiler refuses values made in place and entries by index, which the others take.
Building and testing also finds faults that reading does not.

**Rules out:**
- An exception for one compiler, or for the tests.
- Writing the engine in C++, or shipping a build of it as C++.
- C written for C alone, in any file but the examples and consumers, which stand for other
  people's programs in C.
