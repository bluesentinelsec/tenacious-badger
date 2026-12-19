# Examples

An example is a program under `examples/` that consumes the library as an
outside project does: through its public headers, linked with `badger` or
`badger_static`, with no private header, no engine source and no host. The
examples are how [the library benchmarks](library-benchmarks.md) are
proven: the reference application of each kind of program is one.

An example is not a demo. A demo is a scene the studio runs, built into
`badger` ([demo](demo.md)). An example has its own `main`, would build in a
repository of its own, and never uses `badger/host.h`.

## What an example is made of

A directory of `examples/` with a `CMakeLists.txt` is an example. Nothing
lists them: a directory added is found.

```cmake
cmake_minimum_required(VERSION 3.25)
project(hello LANGUAGES C)
include("${CMAKE_CURRENT_LIST_DIR}/../cmake/BadgerExample.cmake")

badger_example(hello SOURCES main.c)
badger_example_test(hello says_the_version
    PROPERTIES PASS_REGULAR_EXPRESSION "^Tenacious Badger [0-9]+\.[0-9]+\.[0-9]+")
```

- `badger_example(<name> SOURCES <file>... [INCLUDES <directory>...] [DATA
  <directory>])` makes two programs from the same sources: `<name>`, linked
  with the static library, and `<name>_shared`, linked with the shared one.
  An example passes only when both do. `DATA` names a directory that is
  copied beside each program as `<name>.data`, which the program finds from
  where it is itself (`TB_FS_EXECUTABLE`), as a shipped program does.
- `badger_example_test(<name> <test> [ARGS <argument>...] [PROPERTIES
  <property> <value>...])` runs both programs as tests:
  `examples.<name>.<test>` and `examples.<name>.<test>.shared`. A program
  passes by exiting with 0, or by what CTest's properties say of it.
- `badger_example_module(<name> MODULE <module> SOURCES <file>...
  [FILE_DEFINITION <macro>])` gives an example a
  [native module](modules.md), built from the same sources both ways:
  `<module>_linked`, linked into `<name>`, and `<module>`, a shared library
  beside `<name>_shared`, which loads it. `FILE_DEFINITION` names a macro
  that `<name>_shared` alone is compiled with, the module's file name, by
  which the program tells that it loads its module.

An example's sources include `badger/*.h` and the C library, and nothing
else of this tree. Its tests need no window and no GPU: a program with a
window takes a number of frames to run and the null renderer, as
[an application](applications.md#testing-an-application) does.

## Two builds

Every example is built twice, and CI runs both on Windows, macOS and Linux.

**In this tree**, with everything else. `TB_BUILD_EXAMPLES` follows
`TB_BUILD_TESTS`: on when the library is the top-level project, and off
when another project embeds it or a build asks for the libraries alone.

```
cmake --preset debug
cmake --build --preset debug
ctest --test-dir build/debug -R "^examples\."
```

**Alone, against an installed SDK.** `tools/build_examples.py` copies the
examples out of the checkout, so that nothing of the library's tree is
beside them, and configures, builds and tests each one against the
installed headers and libraries.

```
cmake --install build/debug --prefix stage/sdk
python tools/build_examples.py --prefix stage/sdk --configuration Debug
python tools/build_examples.py --prefix stage/sdk --configuration Debug --only hello
```

One example is built by hand the same way, as any consumer is
([consuming](consuming.md)):

```
cmake -S examples/hello -B build/hello -DCMAKE_PREFIX_PATH=stage/sdk
cmake --build build/hello
```

## Adding an example

1. Make `examples/<name>/` with a `CMakeLists.txt` as above and its
   sources.
2. Keep what it does apart from its `main`, so that its tests call it in
   the process that tests it.
3. Give it tests that pass with no window and no GPU.
4. If it proves a library benchmark, name it in that benchmark's row of the
   [scorecard](library-benchmarks.md).

## The examples

| Example | What it shows |
| --- | --- |
| `hello` | The smallest consumer: a program that says the version of the library it was built with |
| `module` | A [native module](modules.md) from outside the tree, and the program that takes it: the module adds a profile, a component and its behavior, a file format, a command, a kind of widget and a look, and the program uses each, reloads the module and unloads it. `module` links the module in; `module_shared` loads it from the shared library beside it |
