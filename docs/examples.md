# Examples

An example is a program under `examples/` that consumes the library as an
outside project does: through its public headers, linked with `badger` or
`badger_static`, with no private header, no engine source and no host. The
examples are how [the library benchmarks](library-benchmarks.md) are
proven: the reference application of each kind of program is one.

An example is not a demo. A demo is a scene the studio runs, built into
`badger` ([demo](demo.md)). An example has its own `main`, would build in a
repository of its own, and never uses `badger/host.h`.

Every public function an example may call is on one page,
[the C cheat sheet](c-cheatsheet.md), which opens with the calls each
common task takes.

## What an example is made of

A directory of `examples/` with a `CMakeLists.txt` is an example. Nothing
lists them: a directory added is found.

```cmake
cmake_minimum_required(VERSION 3.25)
project(hello LANGUAGES C)
include("${CMAKE_CURRENT_LIST_DIR}/../cmake/BadgerExample.cmake")

badger_example(hello SOURCES main.c)
badger_example_test(hello says_the_version
    PROPERTIES PASS_REGULAR_EXPRESSION "^Tenacious Badger [0-9]+\\.[0-9]+\\.[0-9]+")
```

- `badger_example(<name> SOURCES <file>... [INCLUDES <directory>...] [DATA
  <directory>] [SHADERS])` makes two programs from the same sources:
  `<name>`, linked with the static library, and `<name>_shared`, linked
  with the shared one. An example passes only when both do. `DATA` names a
  directory that is copied beside each program as `<name>.data`, which the
  program finds from where it is itself (`TB_FS_EXECUTABLE`), as a shipped
  program does. `SHADERS` says the example draws: each program is given the
  engine's shader libraries, in `Shaders/` beside it
  ([consuming](consuming.md#a-program-that-draws-the-shader-libraries)).
  `WITHOUT` names subsystems of the library that the program linked
  statically must hold none of, since it calls none: `ruby`, `windowing`,
  `rhi`, `renderer`, `gui`
  ([what a static program holds](consuming.md#what-a-static-program-holds)).
  An example of several programs calls `badger_example()` once for each.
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
[an application](applications.md#testing-an-application) does. Where there
is no window system at all, as on a machine with no display, such a program
leaves with 77, which its test takes for skipped (`SKIP_RETURN_CODE 77`);
what it does is tested apart from its window, by a program that needs none.

In this tree, a program that says `WITHOUT` has one more test,
`examples.<name>.holds_only_what_it_calls`: its static program is read for
what it holds of the library, and fails when it holds a subsystem it named.
The test's output says the program's size.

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
| `hello` | The smallest consumer: a program that says the version of the library it loaded and the one it was built with, and stops if the two do not go together |
| `window` | A graphical program from primitives alone: its own window, renderer, GUI and loop, with no application runner; a button, a label, and the engine's shader libraries beside it. `window_counter_test` tests what it does with no window |
| `isolation` | Eight programs, one for each primitive that stands alone: a window with no Ruby VM (`isolation_window`), a file read with no runner (`isolation_file`), a thread with no renderer (`isolation_thread`), an image decoded with no GPU device (`isolation_image`), a GPU buffer on the null backend with no scene (`isolation_gpu_buffer`), the data model with no project (`isolation_data`), an instrument with no sound device (`isolation_instrument`), and a simulation with no window (`isolation_simulation`); and a console program on the application runner, which holds no window, renderer, GUI, sound or loop (`isolation_console_app`). Each includes only the headers of what it uses, and says what its static program must not hold |
| `minimal_desktop` | The smallest meaningful desktop application (library benchmark D), on the application runner: a window with a label and a button that switches between the light and the dark appearance, a preference the runner keeps. 45 lines of code, 4 concepts, nothing released by hand. It takes `--renderer=null --frames=3` as any program on the runner does |
| `minimal_game` | The smallest meaningful game (library benchmark D), on the application runner with the game profile: three actions mapped to keys and a gamepad, a sprite they move in fixed ticks, drawn in the design's units, and a sound. 55 lines of code in the game and 9 in its entry, 6 concepts, 1 release by hand. `minimal_game_test` plays the same application with no player: it opens it, steps it on a clock of its own, feeds its loop keys, and checks where the sprite is and that the sound played, offline |
| `piano` | An instrument of [the catalog](synthesis.md) played on the computer's keyboard, with the mouse, or from a MIDI keyboard ([bands](bands.md#playing-live)): the letters are the keys, Space the pedal, the arrows the octave and the force. It shows what a program that is played needs to answer quickly, a line each, and says in its window how long the last key took. `piano_test` presses its keys and listens, with no window and no device |
| `headless_synth` | Music with no window, no device and no host: an instrument read from a file, a phrase written as a sequence, and both rendered to a WAV file. A preset with something wrong in it is refused with its line and what was expected |
| `chiptune` | A tune for the sound chips of five machines at once, with an echo and a crusher in the mix. It is composed in C, kept as a [sequence](sequences.md#the-file) that may be changed by hand, read again and rendered, each track to a file of its own where that is asked for. `chiptune_test` proves that a tune that was saved and read is the same sound, sample for sample |
| `listening` | What only a listener can judge: 35 phrases that show what each of the library's instruments must do, written in a small notation (`phrases.c`), rendered to WAV files, and put on a page that plays them and says of each what to listen for |
| `score_player` | A [MusicXML](music.md) score read, performed, given instruments, and played on the default device with its bar shown, or rendered to a WAV file; and written again, which is rendered by its test to the very same sound. Its score, `badger-blues.musicxml`, is the project's own |
| `game_sound` | What a game does with [sound](audio.md): a fire, a brook and a cart heard from where they are, music that goes on through one door and crosses over at the next, a horn heard through more sparks than there are voices, a pause, and volumes that are settings. Its sounds are made as it starts and given to the facade by `open_file`, so it carries no files. `game_sound_test` walks it with no window and listens |
| `instrument_workshop` | [Instruments](synthesis.md#instruments) made by hand: a control for each parameter, made from the table that describes it, so that an instrument of any type can be worked on; keys to play it; its file, which is heard again whenever a text editor saves it; and a phrase written to a WAV file. `instrument_workshop_test` does all of it with no window |
| `synth_three_ways` | One small synthesizer written three times: from the signal primitives alone, on a [band](bands.md), and on a band with an oscillator and a mix of its own. It writes the three files, which are the same music, and prints what each cost the processor. `synth_three_ways_test` compares them as sound and counts what each took to write |
| `minimal_service` | A daemon in one description: a program with no front on the application runner, which does its work at a period and stops cleanly when the system asks. Its static program holds no window, renderer, GUI, sound or game loop |
| `carried_files` | A program that is [one file](consuming.md#a-program-that-is-one-file): what it reads is packed and linked into it by `badger_target_files()`, and read through a VFS by its name, as a file on disk is |
| `minimal_console` | The smallest meaningful console program (library benchmark D): it takes arguments, counts the lines, words and bytes of a file, reports why it could not, and exits with a status. Its header counts its lines, its API concepts and its manual resource operations |
| `file_transform` | The console reference application (library benchmark F): commands that convert line endings, encode and decode Base64, compress and decompress gzip, and compute checksums, from a file or standard input to a file or standard output, through streams in bounded memory. Options come from the command line, the environment and a configuration file; errors have one shape and a status each; Ctrl+C cancels and leaves no partial file; progress is drawn when standard error is a terminal. Its logic is apart from its `main`, and `file_transform_tests` runs the whole program in its own process, including more than 4 GiB through it in under a quarter of a megabyte |
| `text_search` | The string library's console program (library benchmark R): it finds a word in a UTF-8 file, as `grep -n` does, with the column counted in characters. It refuses a file that is not UTF-8 with the offset of the first bad byte, splits the file into lines without copying them, ignores ASCII case through a lowered copy, and builds what it prints with a text builder |
| `regex_search` | The regex library's console program (library benchmark S): it finds a regular expression in a UTF-8 file, as `grep -on` does, with the column counted in characters and each group that took part named, or writes the file with every match replaced through a template. A refused pattern is shown with a mark under where it is wrong and the reason. It compiles the pattern once and matches every line with one matcher |
| `mini_repl` | A REPL wired from the editing primitives (library benchmark T): named values set, got and listed, Tab completing commands and then names, Ctrl+R searching what was entered, an entry ending in a backslash going on to the next line, and `keys` listing every key from the keymap. On a terminal the line editor draws it, given the program's history, completion and keymap; with `--keys` the same primitives are driven by keystrokes and no terminal, which is how its tests run it |
| `ruby_console` | A program's developer console: the [Ruby REPL](repl.md) embedded in a program of its own. The program keeps a thermostat in C and defines a class in C, `Thermostat`, that the console reads and sets from Ruby; a command of its own, `.status`, beside the REPL's; Tab completing the class's methods. On a terminal the REPL edits each entry, from a pipe it reads them plainly, and with `--keys` each keystroke is handed to it with no terminal, which is how its tests drive it |
| `ruby_desktop` | A desktop application whose window is the [Ruby REPL](repl.md#in-a-window): a transcript over an input, entries run on a thread of their own so that the window goes on while one runs and Ctrl+C stops it, and a command of the program's own, `.theme`, that switches between light and dark. `exit` ends the program with its status. Its test draws three frames with the null renderer |
| `module` | A [native module](modules.md) from outside the tree, and the program that takes it: the module adds a profile, a component and its behavior, a file format, a command, a kind of widget, a look and a native library of Ruby, and the program uses each, a script requiring the library and calling the class it defines in C, reloads the module and unloads it. `module` links the module in; `module_shared` loads it from the shared library beside it |

**The programs of sound have a tour.** `python tools/sound_tour.py` builds them and runs each, one
after the other, saying what it is and what to try; `--only piano` runs one of them, and `--list`
names them. Its test, `examples.sound_tour.runs_every_program`, runs them all unseen and unheard.
