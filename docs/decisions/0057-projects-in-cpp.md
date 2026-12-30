# 0057: A project in C++ is a project in C with `.cpp` files, compiled as C++20

**Date:** 2026-12-30

**Decision:**
- **`badger new --language cpp`** makes a game or a command-line tool in C++. The
  layout, the commands and the manifest are those of a project in C (decision
  [0056](0056-projects-in-c.md)), with `main.cpp` and `*_test.cpp`.
- **The code is C++20**, with no extensions of a compiler's. The engine's API is the C
  one, called as it is: there is no layer of C++ over it.
- **C and C++ mix.** Either language's files are found in a project that enables both,
  and its entry point is a `main.c` or a `main.cpp`.
- **A program needs no library of the compiler's**: the C++ runtime is linked in on
  Windows and Linux, and is the system's own on macOS.
- **What is written is plain, modern C++**: values and classes, no macros or casts of C,
  and no more of the language than its reader has to know.

**Why:** The author asked for C++ projects, for badger to interoperate with C++, and for
badger itself to stay C. Descriptions with named members are how the engine's API is meant
to be read, and C++20 is the first C++ that has them. One layout for both languages means
one toolchain to learn and to test.

The standard, the file ending and the static runtime follow the common practice of engines
and CMake projects, by decision [0037](0037-open-api-questions-follow-engines.md); the author may
change any of them.

**Rules out:**
- A C++ wrapper of the engine, kept beside the C API.
- A layout or a command of C++'s own.
- Asking a player to install a C++ runtime.
