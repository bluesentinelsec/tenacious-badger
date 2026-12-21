# 0038: Strings are held to the benchmarks of a competent string library

**Date:** 2026-12-20

Builds on [0035](0035-library-benchmarks.md), which judged the library by
benchmarks of its own.

**Decision:**
- **The author gave benchmarks for a competent string library**, which join
  the scorecard as benchmark R ([`docs/library-benchmarks.md`](../library-benchmarks.md#r-a-competent-string-library)):
  - representation and ownership: views, an owned string that grows,
    C strings on demand, and a valid zero value;
  - UTF-8 correctness: validation with the offset of the error, counting,
    walking, decoding and encoding, no silent replacement, an ASCII fast
    path, and exhaustive tests;
  - the core operations: compare, find and rfind, find any and not any,
    slices, concatenation, replacement once and of all, in place where
    capacity allows, split and join as views, ASCII case, and hashing;
  - measured speed at 16 B, 64 B, 1 KiB, 64 KiB and 1 MiB, against
    `strlen`, `memcmp`, `memchr` and a scalar loop;
  - failure and contracts: allocation failure forced in tests, sizes checked
    for overflow, and immutable texts read by many threads at once;
  - a productivity layer of a builder and a formatter over an arena, UTF-16
    conversion, and a console program on the string library.
- **The speed targets are**: ASCII validation and search within about 1.5
  to 2 times `memchr`; other UTF-8 within about 3 to 4 times the ASCII path;
  and appends in amortized constant time.

**Why:** Nearly every program handles text, and the library's claim to be
the control of SDL with the productivity of Godot fails first where a
developer meets it first. The author wants strings that are fast, strict
about UTF-8 and plain about ownership, and wants each of those claims
proven by a test, as every benchmark is.

**How it is applied** (the implementer's reading, which the author may
change without a new record):
- **Views stay the primitive layer** (`text.h`), and the owned string is a
  builder (`text_builder.h`), its productivity layer: a value with a length,
  a capacity and an allocator, terminated at every moment, that hands its
  bytes over as a `tb_text` or a C string. There is no third string type.
- **UTF-8 is never repaired.** Invalid input is an error with the offset
  where it starts; there is no replacement character and no lossy mode.
- **Case is ASCII's.** Lowering, raising and comparing ignore the case of
  A to Z only, so they never change a text's length or break its UTF-8.
  Unicode's case needs tables the engine does not have, and is not offered.
- **The SIMD forms are kernels** chosen by the build for the processor, as
  the kernels of `math.h` are: SSE2 on x64, NEON on 64-bit ARM, and portable
  C elsewhere. A kernel only says how far a text is valid; one scalar walk
  makes every answer, so every form gives the same ones, and tests compare
  them with a decoder of one scalar at a time.
- **"The ASCII path" of the multi-byte target is read as the C library's
  `memchr`**, as well as the engine's own ASCII path, since the engine's
  skips 64 bytes at a time and is faster than `memchr`. Neither reading is
  met yet (#770); the scorecard says so.
- **The splitter is a value**, not an allocation: a split is a loop over
  views, and a text of `n` separators has `n + 1` parts, so that joining
  them gives it back.

**Rules out:**
- A string type that owns its bytes and cannot say who frees them.
- A UTF-8 function that substitutes, skips or accepts what Unicode calls
  ill-formed.
- Case functions that guess at a language or a locale.
- A speed claimed for strings that `tb_bench strings` does not measure.
