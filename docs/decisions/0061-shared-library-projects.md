# 0061: A library in C is a shared library that carries badger

**Date:** 2026-12-30

**Decision:**
- **`badger new --type library` makes a shared library** in C or C++, beside `app`, a game or
  other program with a window, and `tool`, a command-line program. In Ruby a `library` stays
  what decision 0010 says, and is not made yet.
- **The three are used alike.** `build`, `test`, `package`, `upgrade` and their flags mean the same
  for each. `run` alone is refused for a library, and says why.
- **badger is linked into it statically**, and hidden: a program that links the library needs no
  badger, and sees none of its functions.
- **Its interface is in C**, whatever it is written in, under `include/<name>/`, with one macro
  that marks what is given.
- **Its package is a CMake package**, for debug and for release, with its headers.

**Why:** The author wants libraries made as programs are. What a library's user has to know of how
it was made is best nothing, and C is what every language calls.

**Rules out:**
- C++ classes across the library's boundary, in what badger writes.
- Linking a library to a shared `badger`, which its users would have to ship too. A
  [native module](0033-shared-code.md) is what extends a program's own badger.
