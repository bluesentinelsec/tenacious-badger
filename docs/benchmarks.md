# Benchmarks

`tb_bench` times the public operations of the engine's modules. It is how a
change that claims to make something faster shows it, and how a change that
makes something slower is noticed. It is built with the project, in C17, with
no dependencies, like everything else here.

It answers the three questions the performance section of
[the library benchmarks](library-benchmarks.md#performance) asks:

- **What does a primitive add to the native call it wraps?** The `native`
  and `memory` modules, and every case with a C library rival beside it.
- **What does the productivity layer add to its primitive?** The `layers`
  module, and `tb_jobs_for()` beside a plain loop in `jobs`.
- **What do whole workloads cost at a stated scale?** The modules
  [at scale](#workloads-at-scale), which `--scale` runs.

[Where the layers stand](#where-the-layers-stand) holds what was measured.

## Running

Benchmark a Release build. A Debug build measures its assertions.

```sh
cmake -S . -B build/local-release -DCMAKE_BUILD_TYPE=Release
cmake --build build/local-release --config Release --parallel
build/local-release/bin/tb_bench            # every module but those at scale
build/local-release/bin/tb_bench table fmt  # only these
build/local-release/bin/tb_bench --scale    # the workloads at scale
```

Each line of output is a case:

```
     min ns/op         median            p95            p99          ops/s  allocs/op   cpu  peak MiB  case
        191.84         225.83         248.67         248.67      4428176.3       0.00  0.98       6.9  fmt: a log line: 2 strings, 3 ints [badger]
         27.61          28.31          28.94          28.94     35327949.4       0.00  0.98       6.9  memory: allocate and free 64 bytes [malloc]
         34.66          35.39          38.29          38.29     28258206.5       1.00  1.00       6.9  memory: allocate and free 64 bytes [tb_malloc]  +27.2% +/-4.6% over malloc
```

| Column | What it is |
| --- | --- |
| `min ns/op` | The nanoseconds one operation took in the fastest run. |
| `median` | In the middle run. |
| `p95`, `p99` | At the 95th and 99th percentiles: the fastest run that so many in a hundred were no slower than. With under 20 runs the 95th is the slowest run, and with under 100 the 99th is. |
| `ops/s` | Operations a second at the median, by every thread of the case together. |
| `allocs/op` | Blocks the engine's heap allocated for one operation, in the last run. The C library's own allocations are not the engine's and are not counted. |
| `cpu` | Processors busy while the case ran: 1.00 is one thread at work the whole time. A dash where the case ran for under a fifth of a second in all, since the system counts processor time in ticks of about 16 ms. |
| `peak MiB` | The most memory the process had held by the end of the case: its peak working set on Windows, its peak resident set elsewhere. It never falls, so it is a case's own only when the case is run alone. |
| `case` | The module, what was done, and in brackets who did it. A case that is compared with another ends with [how much more it cost](#cases-compared-with-each-other). |

| Option | Effect |
| --- | --- |
| `--repeats N` | Run every case exactly `N` times, from 1 to 1000. |
| `--quick` | Run every case once at a small size, to check that it runs. |
| `--json` | Print a record for each case, one JSON object a line, in place of the table. |
| `--memory` | Count the bytes of every allocation; see [Memory](#memory). |
| `--scale` | Run the [workloads at scale](#workloads-at-scale), and no others. |
| `--self-test` | Check the statistics against samples with known answers. |
| `--help` | List the options and the modules. |

**How often a case runs.** At least 9 times, or 3 for a workload at scale.
A group whose runs are short goes on, up to 100 runs of each case, until it
has run for a tenth of a second, so that fast cases have percentiles that
mean something and slow ones are not made slower. `--repeats` says exactly
how often instead.

**Records.** With `--json` the first line says what ran and where (the
platform, the processors, whether the build has assertions, the time), and
each line after it is a case, with every column above and the slowest run:

```json
{"tb_bench":1,"platform":"win32","processors":32,"cores":24,"assertions":false,"quick":false,"memory":false,"time":1797647031}
{"module":"native","case":"read the clock","variant":"tb_platform_clock_nanoseconds","threads":1,"operations":2000000,"samples":37,"min":13.702,"median":13.735,"p95":13.843,"p99":13.843,"max":13.843,"ops_per_second":72806168.1,"allocations":0.0000,"peak_memory":7229440,"against":"QueryPerformanceCounter","overhead":0.15098,"noise":0.00215}
```

A build with assertions says so in its first record: its numbers are of
the assertions.

## Reading the numbers

**The fastest run is the code; the median is the machine too.** Other
programs, interrupts, and a processor that slows itself down can only make a
run slower, so the fastest of several runs is the best estimate of what the
code costs. The median is what a run usually took on this machine while it
did what else it was doing, and the percentiles are how bad it got. A case
whose median is far from its fastest was disturbed, or stalls now and then:
allocation, a lock, a page touched for the first time.

**Compare cases that ran together.** Cases that are meant to be compared, an
engine function and the C library function it stands in for, are run in turn,
round after round, so that a change in the speed of the machine falls on both.
Their ratio is trustworthy on a machine where the absolute numbers are not.

**Compare two builds on one machine, back to back.** To measure a change, build
the benchmark before and after it and run the two alternately a few times.
Numbers from different machines, or from the same machine an hour apart, say
little about each other.

**Laptops and busy machines mislead.** A machine on battery, a hot one, or one
with a game running can halve the speed of a benchmark between two runs. If
the numbers of one build change from run to run by more than a few percent,
the machine is not quiet enough for small differences to mean anything.
`compare_benchmarks.py --noise` says how far they change.

## Cases compared with each other

A group of cases that do the same work two ways says how much more each
costs than one of them, the **reference**: a primitive beside the native
call it wraps, the productivity layer beside its primitive.

```
          9.10           9.30  ...  native: lock and unlock a mutex nobody else wants [tb_mutex]  -3.4% +/-1.4% over SRWLOCK
          9.44           9.89  ...  native: lock and unlock a mutex nobody else wants [SRWLOCK]
```

Each round ran both cases, one after the other, so each round gives a ratio
of their times on the same machine at the same moment. **The overhead is the
middle of those ratios, less one. The noise beside it is the middle of the
ratios' distances from it**: half the rounds were within the noise of the
overhead. An overhead smaller than its noise was not measured: the mutex
above costs what the system's does, as far as this run can tell. With under
three rounds no noise is given.

## Comparing two builds

`tools/compare_benchmarks.py` runs two builds of `tb_bench` alternately,
round after round: before, after, before, after. It lists the cases that
moved, and the ones that are new or gone.

```sh
python3 tools/compare_benchmarks.py --before old/bin/tb_bench --after build/local-release/bin/tb_bench table fmt
```

A report has this form: the medians before and after, their ratio, the
noise the case was held to, and the 95th percentiles.

```
40 cases compared over 5 rounds: 1 slower and 0 faster by more than 5% and twice their noise, 0 new, 0 gone.
slower         table: find a key that is present [badger]  5.53 -> 7.41  x1.34 (noise 3%)  p95 5.80 -> 7.92
```

**What is compared.** The medians, and the 95th percentiles beside them. A
build from before `tb_bench` printed records is compared by its fastest
runs, which is all it prints.

**When a case is said to have moved.** Both of these must hold:

1. **The rounds do not overlap.** Every round of one build is slower than
   every round of the other. Two builds of the same code overlap, unless
   chance orders all their rounds: once in ten comparisons with 3 rounds
   each, once in 126 with 5.
2. **The change is larger than the noise.** The noise of a case is the
   largest of two things, in either build: how far its rounds were apart,
   as a share of their middle; and how far its middle run was from its
   fastest within a round, which is how much the machine disturbed it even
   where there is one round only. The middles of the two builds must differ
   by more than twice the noise, and by more than the margin.

So the threshold is learned for each case from repeated runs of the same
build. A case this machine moves by a third between two runs of one program
is not reported for moving by a quarter, and a case it holds to a percent
is reported for moving by six. With under 3 rounds of either build the
report says that what it lists is a reason to run more rounds, not a
finding.

| It reports | When |
| --- | --- |
| `slower`, `faster` | The medians moved, by the rule above. |
| `slower tail`, `faster tail` | The medians did not, and the 95th percentiles did. |
| `allocates more`, `allocates less` | The blocks an operation allocates changed. This is exact, and has no noise. |
| `new`, `gone` | Only one build has the case. |

| Option | Effect |
| --- | --- |
| `--rounds N` | Run each build `N` times in turn; the default is 3. Five make chance a twelfth as likely. |
| `--repeats N` | Passed to `tb_bench`; left out, a case runs as often as `tb_bench` chooses. |
| `--margin R` | The least ratio that is reported; the default is 1.05. |
| `--summary FILE` | Append the report to a file as Markdown. |
| `--fail-above R` | End with a failure status when a case is slower by more than this ratio. |
| `--results A B` | Compare two saved outputs of `tb_bench` instead of running anything. |
| `--noise PROGRAM` | Run one build against itself, and list how far each case moved: how quiet the machine is. |
| `--write-baseline FILE`, `--baseline FILE` | See [Baselines](#baselines). |

**CI compares every pull request with the branch it goes into.** The job
"Benchmarks against the base" builds both on one runner, on Linux with GCC and
on Windows with MSVC, and writes the comparison to the page of the run. It
does not fail: a hosted runner is shared with other work, and one case in a
hundred moves by a quarter between two runs of the same code. A change that
was meant to be faster or slower says so in its pull request, with numbers
from a quiet machine.

## Baselines

A **baseline** is what `tb_bench --json` printed, in a file: once, or several
times over, each run a round. It is how a build is compared with one from
last week, on the hardware we own, without building last week's.

**No baseline is kept in the repository.** A recorded number is a number
from one machine at one time, and the next machine is another. A baseline
belongs to the machine that made it, and lives beside the checkout, not in
it: `~/.badger/benchmarks/` is where the examples below put them.

```sh
# Keep a baseline: five rounds of the build as it is, named for its machine and its commit.
python3 tools/compare_benchmarks.py --write-baseline ~/.badger/benchmarks/desktop-1a2b3c4.json \
    --after build/local-release/bin/tb_bench --rounds 5 --label "what this build is"

# The same by hand: every run appended is a round.
build/local-release/bin/tb_bench --json >> ~/.badger/benchmarks/desktop-1a2b3c4.json

# Later, compare the build of the day with it.
python3 tools/compare_benchmarks.py --baseline ~/.badger/benchmarks/desktop-1a2b3c4.json \
    --after build/local-release/bin/tb_bench --rounds 5
```

Name a baseline for its machine and its commit. The Windows desktop, the
Linux laptop, the Steam Deck and the MacBook each keep their own, and a
baseline of one is never compared with a build on another. A run of some
modules is compared with those modules of the baseline alone, so the
workloads at scale are kept the same way, by their names:
`... --rounds 3 scale_json scale_jobs`.

**A baseline was not run in turn with the build it is compared with**, so
the machine may have been busier or quieter then, and nothing in the file
can say. The comparison does what it can:

- It finds how far the cases moved as a whole, the middle of their ratios,
  says so, and judges each case by how far it moved beside the rest. A
  machine that was slower all round that day does not show as every case
  slower.
- A change that slows everything alike therefore shows as the whole having
  moved, not as cases. Compare the two builds in turn to tell it from the
  machine.
- It cannot see another program that used the memory or the disk while one
  of the two ran: the cases that work through much memory then move, and
  the small ones do not. Make and compare baselines on a machine that is
  doing nothing else, and treat what a baseline reports as a reason to
  compare the two builds in turn, never as the measurement.

## Memory

Every run reports the blocks an operation allocates, which the engine
counts itself and which costs nothing more to read
(`tb_memory_allocations_made()`). It does not count their bytes: that takes
a size kept beside every block and counters every thread shares, which
costs each allocation time and costs threads that allocate together a great
deal. So bytes are a run of their own:

```sh
build/local-release/bin/tb_bench --memory json
```

```
     min ns/op  allocs/op       bytes/op    heap peak    heap kept  peak MiB  case
          3.67       0.00            0.9      4784993            0      71.5  json: read an asset manifest [tb_json_parse]
```

| Column | What it is |
| --- | --- |
| `bytes/op` | Bytes asked of the engine's heap for one operation, freed or not. |
| `heap peak` | The most bytes a run of the case held at one time, above what was live before it: its peak memory. |
| `heap kept` | Bytes the last run left live: what the case holds on to once it is warm, its steady state. Negative where a run frees what its setup allocated. |

The counting functions are installed in front of the engine's own
(`tb_memory_set_functions()`), before anything is allocated. Each case runs
twice, and the second run's bytes are reported, of code that is warm. **The
times of such a run are of the counting too**: read its bytes, and time the
case in a run without `--memory`. Memory the system gives without the heap
(`tb_vm_reserve()`, a file the system caches) is in `peak MiB` and not in
these columns.

## Cases on several threads

A case can run on several threads at once: eight threads that all want one
mutex, or that all allocate. Its name says how many.

```
         10.58  ...  thread: lock and unlock a mutex nobody else wants [badger]
        315.20  ...  thread: lock and unlock a mutex on 8 threads at once [badger]
```

**The time is still what one thread took for one operation.** Each
thread performs the same count of operations, the harness lets all of them go
at the same moment, and the time until the last has finished is divided by
what one thread did. So a case on eight threads that reports the same number
as the case on one has threads that do not get in each other's way, and one
that reports eight times as much is doing no more work than one thread would.
Above eight times, the threads are slower together than one after another.
`ops/s` is of all the threads together, and `allocs/op` of one operation of
one thread.

Two things follow:

- **The contended numbers move from run to run** far more than the others,
  by a factor of two on a quiet machine. Which thread gets the lock next is
  the system's choice. Read them for their size, not their digits.
- **The machine needs as many free cores as the case has threads.** With
  fewer, the number measures the system's scheduler.

## The GUI's frames

`tb_bench gui` times one update of the retained GUI, `tb_gui_update()`,
over the scenes of [its budgets](gui.md#performance): two heads-up
displays, an editor's window in use and resized, a thousand buttons and
labels in view, ten thousand widgets behind a scroll frame, a list of a
hundred thousand items, a table of as many rows over a data source (and
what sorting them costs), a tree of ten thousand items, widgets
changed, made and destroyed every frame, and a game's whole interface:
the [RPG interface demo](demo.md#the-rpg-interface)'s own display with
the game in play, and its inventory with an item dragged across it. After
the harness's lines it runs each scene for 600 frames more and reports them
as a case whose samples are single frames, since a mean hides the frame that
stalls, with what a frame builds beside it:

```
      18600.00       19000.00       38100.00       51200.00        52631.6       0.00     -     104.7  gui: a complex HUD [frames]
gui	a complex HUD	frames	p50 19.0 us	p99 51.3 us	max 79.9 us	71 widgets	146 commands	0.00 allocations a frame
```

The times of a frame are the GUI's own (`tb_gui_stats::update_nanoseconds`),
so a game reads the same numbers from its own GUI while it runs.

## Workloads at scale

`tb_bench --scale` runs whole workloads at the sizes the library benchmarks
name. A run that names no module leaves them out: together they take half a
minute and more than a gibibyte of memory, and one of them writes a
gibibyte to the disk. Each is a module that runs alone by its name, and
every case says its scale in its name. Their data is made from fixed seeds,
the same in every run and on every platform.

```sh
build/local-release/bin/tb_bench --scale              # all of them
build/local-release/bin/tb_bench scale_json           # one, alone, so that its peak memory is its own
build/local-release/bin/tb_bench --memory scale_json  # what it holds
```

| Module | The workload | What is, and is not, in the number |
| --- | --- | --- |
| `scale_sprites` | 10,000 sprites drawn through the canvas: of one sheet, of 16 images in turn, and on 100 layers out of order; and a frame with none. | The CPU's work to build and batch a frame, on the null backend. **No GPU time is in it**: the null backend draws nothing. It opens a window, which a renderer needs, and is left out where there is no windowing. |
| `scale_draws` | 10,000 meshes: of 8 kinds in 4 materials, which the renderer puts together; and each of a color of its own, which it cannot. Seen by a camera and by the sun's shadows. And a frame with none. | As `scale_sprites`: the CPU's work on the null backend, with **no GPU time and no driver's** in it. |
| `scale_registry` | 10,000 types defined in the data model's registry, found by name and removed. 10,000 settings added, found, set from text, written as a file's text and loaded from it. | Nanoseconds for one entry, in an order shuffled from a seed. |
| `scale_json` | 100 MB of records written as JSON and read: a value at a time, and as a tree. A data-model document of 50 MB loaded and saved. | Megabytes a second. The writer is given a sink that keeps nothing, so it holds only its own buffer. The reader takes its text whole, in memory. `tb_data_load()` takes at most 64 MiB, so the data model's document is half the scale. |
| `scale_stream` | A gibibyte through a stream, 64 KiB at a time: from memory, into memory that grows, to a file and from it. | Mebibytes a second. In memory the gibibyte is 64 MiB sixteen times over. The file is in the temporary directory and is removed; it is left out, with a line that says so, where the disk has under 4 GiB free. Nothing is flushed, and the file is read from the system's cache: **this is the stream and the system's copy, not the disk**. |
| `scale_vfs` | 10,000 files, the nearest thing to assets today, in a package in memory and in a directory on disk: mounted, asked after, opened and read. | Nanoseconds for one file. The package's are the VFS's own work; the directory's are the machine's file system as much as the engine. |
| `scale_jobs` | 100,000 small jobs submitted by one thread, a tree of 131,071 jobs, and a loop of a million iterations, each on 1, 2, 4 and 8 workers and on a worker for each processor but one. | Each line but the first ends with what a job cost beside one worker: -50% is twice the jobs a second. The thread that submits runs jobs too, so one more thread is at work than there are workers. |
| `scale_sound` | The sound engine's: 256 oscillators, 64 voices with filters and modulation, 128 voices of chips, 32 strings, 64 whole instruments, 64 channels of three effects, 128 placed sources, 32 streams, 100,000 events, a piece of five minutes written to a WAV file, and 1,000 presets read. | Nanoseconds for a block of 256 frames, every one of which is timed. A line below says what share of a core that is at 48 kHz, how long the slowest block took of the 5.33 ms there are, and how many were late. One thread renders, as a device's does, at an ordinary priority: a slowest block holds whatever else the machine did. |

**A skipped case says so on stderr** (`tb_bench: scale_stream: left out:
...`), and is in nobody's results. CTest runs `tb_bench --quick --scale`,
which runs each at a few hundred entries and one buffer of bytes.

## Where the layers stand

What was measured, so that an overhead is written down and not guessed.
These are the Windows desktop's numbers and nobody else's: an Intel Core
i9-14900HX (24 cores, 32 logical processors) with 32 GB, Windows 11, a
Release build with MSVC, on 2026-12-18. **The machine was not quiet**: other
builds ran on it throughout. So the overheads are the ones to read, since
each is a ratio of two cases that ran in turn; the absolute times are for
their size only. Each overhead is the middle of five runs of `tb_bench`,
with the least and the most of the five beside it.

### A primitive beside the native call it wraps

The benchmarks ask that a wrapper add nothing material to a common
operation, and that what it adds be reported, without one percentage for
all.

| Primitive | Beside | Overhead | Of five runs | What it is |
| --- | --- | ---: | --- | --- |
| `tb_mutex_lock()`, `tb_mutex_unlock()` | `SRWLOCK` | -2% | -5% to +3% | None measured. 17 ns a lock and unlock. |
| `tb_thread_create()`, `tb_thread_join()` | `CreateThread` | -2% | -6% to +5% | None measured. 76 µs a thread. |
| `tb_file_write()`, 64 KiB at a time | `WriteFile` | -2% | -18% to +4% | None measured; the noise of the writes is 7%. |
| `tb_file_read()`, 64 KiB at a time | `ReadFile` | 0% | 0% to +2% | None measured. |
| `tb_platform_clock_nanoseconds()` | `QueryPerformanceCounter` | +18% | +16% to +24% | About 3 ns a reading: the counter's frequency is asked for on every call, the count is turned into nanoseconds, and the call crosses the library's boundary (#683). |
| `tb_vm_reserve()`, `tb_vm_commit()`, `tb_vm_release()` of 1 MiB | `VirtualAlloc`, `VirtualFree` | +11% | +6% to +15% | About a microsecond in nine: the page size is asked of the system on every call (#683). |
| `tb_malloc()`, `tb_free()` of 16 bytes to 4 KiB | `malloc`, `free` | +52% to +58% | +28% to +66% | About 17 ns a block: the heap counts every block that is live and every block ever made (#682). |
| `tb_malloc()`, `tb_free()` of 64 KiB | `malloc`, `free` | +16% | +9% to +16% | The same nanoseconds, of a larger cost. |
| `tb_malloc()`, `tb_free()` of 1 MiB | `malloc`, `free` | -2% | -6% to +1% | None measured. |
| `tb_malloc()` of 64 bytes on 8 threads at once | `malloc` | +43% | +38% to +52% | The counts, kept apart for each thread. |

The C library's rivals of the foundation modules (`snprintf`, `qsort`,
`strstr`, `fopen`) are beside their cases in `fmt`, `sort`, `text` and `fs`.
`strings` puts UTF-8, search, comparison, appends and hashing beside
`memchr`, `strlen`, `strstr`, `memcmp`, `memcpy` and a scalar loop, at 16
bytes to 1 MiB; [strings](strings.md#how-fast) has its numbers.
`edit` puts the line history's search beside `strstr` over the same
lines, and measures a keystroke, completion and a keymap at the sizes
library benchmark T names; [editing](editing.md#performance) has its numbers.

### The productivity layer beside its primitive

The aim is a steady-state cost within 5% of the primitive for work a
program does all the time, with the exceptions written down. **None of
these is inside it as a ratio.** Three are small against the frame they are
part of, and are the exceptions (#687); one is not (#684).

| The layer | Beside | Overhead | Of five runs | Inside 5%? |
| --- | --- | ---: | --- | --- |
| A tick of input with 16 actions mapped, read with `tb_input_action_value()` | A tick of an input with no actions, read with `tb_input_key_value()` | +213% | +206% to +225% | No, by its nature: 1.06 µs a tick beside 0.34 µs. The 0.7 µs is the sixteen actions' triggers evaluated, about 45 ns each, which the raw input does not do. At 60 ticks a second it is 0.004% of a tick. |
| `tb_input_action_value()`, the read alone | `tb_input_key_value()` | +25% | +25% to +28% | No: 1.5 ns beside 1.2 ns, a third of a nanosecond. |
| `tb_game_loop_step()`, with no window and no input | A fixed-tick loop written by hand | 325 ns beside 2 ns | | No, and the ratio means nothing against a loop of 2 ns. A frame of the loop costs 0.3 µs before the game does anything: its settings read, its events, its pacing. That is 0.002% of a frame at 60 a second. With the input the loop makes, 1.0 µs. |
| `tb_canvas_draw_sprite()`, 10,000 sprites a frame | The same quads filled by hand, one buffer write and one `tb_rhi_cmd_draw()` | +312% | +304% to +321% | **No, and this one is steady-state work**: 72 ns a sprite beside 17 ns. For 10,000 sprites that is 0.55 ms of a frame more, 3% of a frame at 60 a second (#684). |
| `tb_gui_load()` of a layout file, 1,000 widgets | The same widgets made with `tb_label()` and `tb_button()` | +262% | +219% to +268% | No, and it is not steady-state: 2.5 µs a widget beside 0.7 µs, once, when a screen is built. The file is parsed, and each property found by name. |
| `tb_jobs_for()` on 8 threads | A plain loop | | | See `jobs`: a loop body of a nanosecond is slower in parallel, and one of 30 ns is several times faster. |

### Workloads at scale

The middle run of each, from one run of `tb_bench --scale`, and the memory
from one of `tb_bench --scale --memory`. The bytes are exact; the times are
for their size.

| Workload | Measured | Memory |
| --- | --- | --- |
| 10,000 sprites of one sheet | 43 ns a sprite: 0.43 ms a frame, on the CPU | 3 allocations a frame, which are the frame's own |
| 10,000 sprites, each its own draw | 48 ns a sprite | |
| 10,000 sprites on 100 layers | 96 ns a sprite | |
| A frame with no sprites | 4.1 µs | 3 allocations |
| 10,000 types: define, find, remove | 4.5 µs, 0.32 µs, 18.9 µs each | **198 KB of heap a type: 657 MB for 10,000** (#685) |
| 10,000 settings: add, find, set, write, load | 0.35 µs, 35 ns, 0.24 µs, 0.16 µs, 2.6 µs each | 2.4 MB for 10,000 |
| 100 MB of JSON written, a value at a time | 172 MB a second | 4 KB: the writer's buffer |
| 100 MB of JSON read, an event at a time | 548 MB a second | 385 bytes, beyond the text |
| 100 MB of JSON read into a tree | 203 MB a second | **1.0 GB: ten times the text** (#685) |
| A tree of 100 MB written | 252 MB a second | 4 KB |
| A data-model document of 50 MB loaded | 57 MB a second | **1.3 GB at its peak, 813 MB kept: sixteen times the text** (#685) |
| A data-model document of 50 MB saved | 129 MB a second | 7,239 allocations a megabyte |
| 1 GiB read from a stream over memory | 25.9 GiB a second | |
| 1 GiB written to a stream that grows in memory | 2.6 GiB a second | 64 MiB, and twice that asked for as it grew |
| 1 GiB written to a file through a stream | 3.4 GiB a second, into the system's cache | 32 bytes |
| 1 GiB read from that file | 7.7 GiB a second, from the system's cache | 32 bytes |
| 10,000 files in a package: mount, query, open and read | 0.64 µs, 0.20 µs, 0.40 µs a file | 3.2 MB for the index |
| 10,000 files in a directory: query, open and read | 59 µs, 92 µs a file | |
| 100,000 small jobs from one thread | 90 ns a job on 1 worker; **129 ns on 2, 188 ns on 4, 294 ns on 8, 479 ns on 31**: slower with every worker (#686) | |
| A tree of 131,071 small jobs | 118 ns a job on 1 worker; 46 ns on 8, 2.5 times the jobs a second; 62 ns on 31 | |
| A loop of a million iterations of 30 ns | 11.8 ns an iteration on 1 worker; 3.6 ns on 8; 2.7 ns on 31, 4.3 times as fast | |

The sound engine's, by `tb_bench --scale scale_sound` on 2027-01-01, on the same machine with little
else running. Each is 20 seconds of sound in 3,750 blocks. None allocated, and no block was late but one
of the 64 whole instruments', in one run of two.

| Workload | Of a core | Slowest block, of 5.33 ms |
| --- | --- | --- |
| 256 oscillators | 23% | 4.5 ms |
| 64 voices with filters and modulation | 16% | 2.2 ms |
| 128 voices of seven chips | 10% | 1.5 ms |
| 32 modeled strings | 4% | 0.9 ms |
| 64 channels of three effects | 9% | 1.3 ms |
| 128 placed sources, all moving | 6% | 1.0 ms |
| 32 streams at 44.1 kHz | 6% | 1.4 ms |
| 64 instruments of the catalog, three notes each, with their effects | 56% | 5.3 ms in one run, 9.3 ms in the other |

| Workload | Measured | Memory |
| --- | --- | --- |
| 100,000 events | 41 ns an event | No allocation |
| Five minutes of eight parts, to a WAV file | 67 ms a second of music: 15 times as fast as it plays | 71 MB at its peak, most of it the file |
| 1,000 presets, compact | 0.71 µs each, read and released | 1.6 KB each |

## What is not measured

What the performance section asks for and nothing here gives is #688.

- **Entities.** The benchmarks ask for 100,000 and 1,000,000 entities
  iterated. There is no ECS: whether there is to be one is an open
  question of the author's.
- **Instances.** 100,000 instances drawn: `scale_draws` draws 10,000, and a frame's uploads
  hold about 85,000.
- **GPU time and GPU utilization.** Every rendering case here is on the
  null backend, and is the CPU's part alone. A GPU's time for a frame is
  #622.
- **GPU resource creation and command submission beside the native API.**
  The RHI's calls are timed on the null backend only, inside the canvas's
  cases; nothing here creates a D3D12 buffer beside the engine's.
- **Event processing.** No case feeds a window's events through the engine
  beside the system's own queue.
- **Processor utilization of short cases.** `cpu` is the process's
  processor time over the case's time, and is left blank under a fifth of a
  second. It says how many processors were busy, not which, nor why.
- **Latency of one operation.** A sample is a run of many operations, so
  the percentiles are of runs. A stall of one operation in a million shows
  as a slow run, not as itself. The GUI's frames, one sample each, are the
  exception.
- **The disk.** The file cases write to the system's cache and read from
  it. What a cold read costs is the disk's, and is not here.
- **Linux, the Steam Deck and macOS.** The tables above are one machine's.
  Their native rivals are built and run (`pthread_mutex`, `clock_gettime`,
  `mmap`), and their numbers are theirs to take.
- **A quiet machine.** The tables were taken while other builds ran. The
  ratios hold; the times want taking again.

## What is not tested

No test depends on a timing: neither a developer's machine in the middle of a
build nor a hosted CI runner is quiet enough. CTest runs `tb_bench --quick`
and `tb_bench --quick --scale`, which fail when a benchmark crashes or stops
working, on every platform; a few modules again with `--json` and with
`--memory`; and `tb_bench --self-test`, which checks the percentiles and the
overhead against samples with known answers. CI runs
`compare_benchmarks.py --self-test`, which does the same for the comparison.

## Adding a benchmark

The benchmarks of a module are in `benchmarks/core/<module>_bench.c`, in
`benchmarks/platform/` for a platform interface, or in a directory of the
module's own (`benchmarks/gui/`), behind
one function that `benchmarks/harness/tb_bench.c` calls. A case is a function
that performs a known number of operations:

```c
static void run_push(void *context)
{
    const array_state *const state = context;
    tb_array *const array = TB_ARRAY_CREATE(NULL, int);

    for (size_t index = 0; index < state->elements; index++)
    {
        TB_ARRAY_PUSH(array, int, (int)index);
    }
    tb_bench_keep(tb_array_length(array));
    tb_array_destroy(array);
}
```

- **Take sizes from `tb_bench_size()`,** which gives the full size, or a small
  one in quick mode; and bytes from `tb_bench_bytes()`.
- **Give every result to `tb_bench_keep()`,** or the compiler may remove the
  work that produced it.
- **Prepare outside the timed function.** A case has an optional setup and
  teardown that run around every timed run and are not timed.
- **Measure rivals in one call** of `tb_bench_measure()`, and unrelated cases
  in separate calls. **Where one is the reference**, the native call or the
  primitive, use `tb_bench_compare()` and say which: the others' lines then
  say what they cost beside it.
- **Time enough work.** A run should take milliseconds, not microseconds:
  repeat a small operation until it does.
- **To run a case on several threads, set `threads`.** `operations` is then
  what one thread performs. Every thread is given the same context, and
  `tb_bench_thread_number()` tells a thread which one it is. `tb_bench_keep()`
  may be called from any of them; the setup and teardown still run once.
- **A case you time yourself**, one sample an operation, as the GUI's
  frames are, is given to `tb_bench_report()`.
- **A case that cannot run here says so** with `tb_bench_skip()`: no
  window, no room on the disk.
- **A native rival is in the platform's own file.** What the system does
  without the engine is behind `benchmarks/platform/native.h`, implemented
  under `win32/`, `posix/` with `linux/` and `macos/`, and `none/`, and
  chosen by `benchmarks/CMakeLists.txt`. A case asks the table what there is
  and never which platform it is on.

For a new module, add its file to `benchmarks/CMakeLists.txt`, and its
function to `benchmarks/harness/tb_bench.h` and to the table of modules in
`benchmarks/harness/tb_bench.c`, where a workload at scale is marked as one.
