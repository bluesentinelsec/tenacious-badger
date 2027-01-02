/** @file tb_bench.h
 * @brief The in-house benchmark harness: times cases and prints one line each.
 *
 * A benchmark is a function that does a known number of operations. The
 * harness runs it several times and reports what an operation took: in the
 * fastest run, which is the run least disturbed by the rest of the machine,
 * in the middle one, and in the slow ones, with what it allocated.
 *
 * @code
 * static void push_integers(void *context)
 * {
 *     tb_array *const array = context;
 *
 *     for (size_t index = 0; index < PUSHES; index++)
 *     {
 *         TB_ARRAY_PUSH(array, int, (int)index);
 *     }
 * }
 *
 * void tb_bench_array(tb_bench *bench)
 * {
 *     const tb_bench_case cases[] = {
 *         {.name = "push", .variant = "badger", .operations = PUSHES, .run = push_integers},
 *     };
 *
 *     tb_bench_measure(bench, "array", cases, 1);
 * }
 * @endcode
 *
 * **Cases measured together are compared fairly.** tb_bench_measure() runs
 * its cases in turn, round after round, so a change in the speed of the
 * machine falls on all of them alike. Put the cases that will be compared
 * with each other, an engine function and the C library's, in one call.
 * tb_bench_compare() does the same and says how much more each costs than
 * one of them, from the rounds they shared.
 *
 * **A case can run on several threads at once.** Set `threads`, and the
 * harness starts that many, holds them until all are ready, lets them go
 * together, and times until the last has finished. `operations` is then what
 * one thread performs, so the result is the time one thread took for one of
 * its operations while the others were at work: the same as the one-thread
 * time where threads do not get in each other's way, and more where they do.
 *
 * **Quick mode keeps the benchmarks alive.** With `--quick` every case runs
 * once at a small size. CTest runs that, so a benchmark that stops compiling
 * or crashes fails the tests on every platform. No test depends on a timing.
 *
 * **Workloads at scale are a group of their own.** A module registered as
 * one of scale is left out of a run that names no module, since it takes
 * seconds and gigabytes; `--scale` runs them, and naming one runs it alone.
 */
#ifndef TB_BENCH_H
#define TB_BENCH_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief The state of one run of the benchmark executable. */
typedef struct tb_bench tb_bench;

/**
 * @brief A step of a case: its setup, the timed run, or its teardown.
 * @param context The pointer given in the case; may be NULL.
 */
typedef void tb_bench_function(void *context);

/** @brief One thing to time. */
typedef struct tb_bench_case
{
    const char *name;            /**< What is done: "insert 1000 keys". Required. */
    const char *variant;         /**< Who does it: "badger", "snprintf". Required. */
    double operations;           /**< Operations one run performs; more than zero. */
    tb_bench_function *setup;    /**< Runs before every timed run; may be NULL. */
    tb_bench_function *run;      /**< The timed run. Required. */
    tb_bench_function *teardown; /**< Runs after every timed run; may be NULL. */
    void *context;               /**< Passed to the three functions; may be NULL. */
    /** Threads that each perform `run` at the same time, up to
     * TB_BENCH_THREADS_MAX; 0 or 1 for the calling thread alone. With more
     * than one, `operations` counts what one of them performs, `run` is
     * given the same `context` on every thread, and `setup` and `teardown`
     * still run once, on the calling thread. */
    size_t threads;
} tb_bench_case;

/** @brief Most threads that a case can ask for. */
#define TB_BENCH_THREADS_MAX ((size_t)64)

/**
 * @brief Which of a case's threads is calling: 0 for the first, up to one
 * less than the case's `threads`. Always 0 in a case that runs on the calling
 * thread alone. For a `run` function whose threads have different parts.
 */
size_t tb_bench_thread_number(void);

/**
 * @brief Time a group of cases and print a line for each.
 *
 * Each line is what one operation took, in nanoseconds, in the fastest run,
 * the middle one, and at the 95th and 99th percentiles; the operations a
 * second that the middle makes; what an operation allocated; and the
 * case's module, name and variant. Nothing is run or printed when the
 * module was not asked for on the command line.
 *
 * @param bench The run; required non-null.
 * @param module Name of the module the cases belong to; required non-null.
 * @param cases The cases; required non-null. They run in turn in each round.
 * @param count Number of cases; at least one.
 */
void tb_bench_measure(tb_bench *bench, const char *module, const tb_bench_case *cases,
                      size_t count);

/**
 * @brief tb_bench_measure(), and how much more each case costs than one of
 * them: a primitive beside the native call it wraps, or the productivity
 * layer beside its primitive.
 *
 * The cases run in turn in each round, so each round gives every case's time
 * beside the reference's on the same machine at the same moment. The
 * overhead reported is the middle of those ratios, less one, and the noise
 * beside it is the middle of their distances from it: half the rounds were
 * within the noise of the overhead. An overhead smaller than its noise was
 * not measured.
 *
 * @param bench The run; required non-null.
 * @param module Name of the module the cases belong to; required non-null.
 * @param cases The cases; required non-null.
 * @param count Number of cases; at least two.
 * @param reference Index of the case the others are compared with.
 */
void tb_bench_compare(tb_bench *bench, const char *module, const tb_bench_case *cases, size_t count,
                      size_t reference);

/**
 * @brief Report a case the caller timed itself, one sample for each
 * operation: the frames of a scene, whose slowest matter as much as their
 * middle. It is printed as a measured case is.
 *
 * @param bench The run; required non-null.
 * @param module Name of the module; required non-null.
 * @param name What was done; required non-null.
 * @param variant Who did it, or what the samples are; required non-null.
 * @param nanoseconds The samples; required non-null. They are sorted in place.
 * @param count Number of samples; at least one.
 * @param allocations Blocks the engine allocated over all the samples.
 */
void tb_bench_report(tb_bench *bench, const char *module, const char *name, const char *variant,
                     uint64_t *nanoseconds, size_t count, uint64_t allocations);

/**
 * @brief Whether a module was asked for, to skip preparing data nobody times.
 * @param bench The run; required non-null.
 * @param module Name of the module; required non-null.
 * @return true when tb_bench_measure() would run cases of this module: it
 * was named, or none was and it is not one of scale, or `--scale` was given
 * and it is.
 */
bool tb_bench_wants(const tb_bench *bench, const char *module);

/**
 * @brief The size a case should work at: the full size, or a small one in
 * quick mode.
 * @param bench The run; required non-null.
 * @param full_size Size of the real measurement.
 * @return `full_size`, or at most a few hundred in quick mode.
 */
size_t tb_bench_size(const tb_bench *bench, size_t full_size);

/**
 * @brief The bytes a case should move: all of them, or a small buffer's
 * worth in quick mode.
 * @param bench The run; required non-null.
 * @param full_bytes Bytes of the real measurement.
 * @return `full_bytes`, or at most 64 KiB in quick mode.
 */
uint64_t tb_bench_bytes(const tb_bench *bench, uint64_t full_bytes);

/**
 * @brief Whether the run prints records for a program to read, so that a
 * benchmark keeps what it prints for people to itself.
 * @param bench The run; required non-null.
 */
bool tb_bench_prints_json(const tb_bench *bench);

/**
 * @brief Say why a case was left out: no window here, no room on the disk.
 * The line goes to stderr, so it is in nobody's results.
 * @param bench The run; required non-null.
 * @param module Name of the module; required non-null.
 * @param reason What was left out and why, in a sentence; required non-null.
 */
void tb_bench_skip(const tb_bench *bench, const char *module, const char *reason);

/** @brief Bytes that hold any path the benchmarks make, with its NUL. */
#define TB_BENCH_PATH_CAPACITY ((size_t)32768)

/**
 * @brief Make an empty directory of the benchmark's own under the system's
 * temporary directory, for the files a case writes.
 * @param[out] directory Receives its path; #TB_BENCH_PATH_CAPACITY bytes.
 * @return true when it was made. The caller removes it, empty, with
 * tb_fs_remove(), once it has removed what it put there.
 */
bool tb_bench_temp_directory(char *directory);

/**
 * @brief The path of a name in a directory, in the platform's syntax.
 * @param directory The directory; required non-null.
 * @param name The name; required non-null.
 * @param[out] path Receives the path; #TB_BENCH_PATH_CAPACITY bytes.
 * @return true when it fits.
 */
bool tb_bench_temp_path(const char *directory, const char *name, char *path);

/**
 * @brief Use a result, so that the compiler cannot remove the work that
 * produced it. The values are summed and the sum is printed at the end.
 * @param value Any result of the timed work.
 * @par Threading Thread-safe; the threads of a case may each call it.
 */
void tb_bench_keep(uint64_t value);

/**
 * @brief The next number of a fixed pseudo-random sequence, the same in every
 * run and on every platform, for data that should not be orderly.
 * @param state The sequence; required non-null. Start it at any value.
 */
uint64_t tb_bench_random(uint64_t *state);

/**
 * @brief Every index below a count once, in an order that a seed decides:
 * the same in every run and on every platform, for lookups that should not
 * follow the order things were made in.
 * @param[out] order Receives the indexes; `count` of them; required non-null.
 * @param count How many.
 * @param seed Which order.
 */
void tb_bench_shuffle(size_t *order, size_t count, uint64_t seed);

/**
 * @brief Run every benchmark. Used by the entry point.
 * @param argument_count Number of command-line arguments, as main() gets it.
 * @param arguments The arguments: `--quick`, `--repeats N`, `--json`,
 * `--memory`, `--scale`, `--self-test`, `--help`, and the names of the
 * modules to run; none runs all but those of scale.
 * @return The exit status of the process.
 */
int tb_bench_main(int argument_count, char **arguments);

/* -------------------------------------------------------------------------
 * The benchmarks of each module. tb_bench_main() calls them all; add a new
 * one here, in tb_bench.c, and in CMakeLists.txt.
 * ------------------------------------------------------------------------- */

/** @brief Benchmarks of badger/ap.h. */
void tb_bench_ap(tb_bench *bench);
/** @brief Benchmarks of badger/array.h. */
void tb_bench_array(tb_bench *bench);
/** @brief Benchmarks of badger/atom.h. */
void tb_bench_atom(tb_bench *bench);
/** @brief Benchmarks of the atomic values of badger/platform.h. */
void tb_bench_atomic(tb_bench *bench);
/** @brief Benchmarks of badger/bit.h. */
void tb_bench_bit(tb_bench *bench);
/** @brief Command lookup benchmarks for badger/cli.h. */
void tb_bench_cli(tb_bench *bench);
/** @brief Benchmarks of badger/decimal.h and the floating-point conversions of fmt.h. */
void tb_bench_decimal(tb_bench *bench);
/** @brief Benchmarks of badger/fmt.h. */
void tb_bench_fmt(tb_bench *bench);
/** @brief Benchmarks of badger/frame_memory.h, beside the heap. */
void tb_bench_frame_memory(tb_bench *bench);
/** @brief Benchmarks of badger/hash.h. */
void tb_bench_hash(tb_bench *bench);
/** @brief Benchmarks of the scheduler of badger/jobs.h. */
void tb_bench_jobs(tb_bench *bench);
/** @brief Benchmarks of badger/memory.h, badger/arena.h, and badger/allocator.h. */
void tb_bench_memory(tb_bench *bench);
/** @brief Benchmarks of badger/pool.h, beside the heap and the C library. */
void tb_bench_pool(tb_bench *bench);
/** @brief Benchmarks of badger/ring.h. */
void tb_bench_ring(tb_bench *bench);
/** @brief Benchmarks of badger/math.h and badger/geometry.h. */
void tb_bench_math(tb_bench *bench);
/** @brief Benchmarks of badger/rng.h. */
void tb_bench_rng(tb_bench *bench);
/** @brief Benchmarks of badger/sort.h, beside the C library's qsort. */
void tb_bench_sort(tb_bench *bench);
/** @brief Benchmarks of badger/table.h. */
void tb_bench_table(tb_bench *bench);
/** @brief The string library benchmarks: badger/utf8.h, badger/text.h,
 * badger/text_builder.h and badger/hash.h at five sizes, beside the C library
 * and scalar references. */
void tb_bench_strings(tb_bench *bench);
/** @brief The regular expression benchmarks: badger/regex.h at four sizes, beside
 * the C library, scalar references and the system's regexec, with compile time
 * and adversarial patterns. */
void tb_bench_regex(tb_bench *bench);
/** @brief The editing benchmarks: a keystroke in buffers of three sizes and from a
 * terminal to the line drawn, history searches of 10 000 and 100 000 entries
 * beside strstr, completion of up to 100 000 candidates, and a keymap's keys. */
void tb_bench_edit(tb_bench *bench);
/** @brief Benchmarks of the Ruby REPL (badger/ruby_repl.h): an entry
 * evaluated through a session and through the REPL, an entry's tokens read at
 * 80 bytes and 4 KiB, a key typed with the entry's colors taken, and Tab after
 * a receiver. */
void tb_bench_repl(tb_bench *bench);
/** @brief Benchmarks of the searches of badger/str.h and badger/text.h. */
void tb_bench_text(tb_bench *bench);
/** @brief Benchmarks of the mutex and the condition variable of badger/thread.h. */
void tb_bench_thread(tb_bench *bench);
/** @brief Benchmarks of the clock, the sleep, and the wait of badger/platform.h. */
void tb_bench_time(tb_bench *bench);
/** @brief Benchmarks of whole files in badger/fs.h, beside the C library's streams. */
void tb_bench_fs(tb_bench *bench);
/** @brief Benchmarks of badger/log.h. */
void tb_bench_log(tb_bench *bench);
/** @brief Benchmarks of the checking functions of badger/memory_debug.h. */
void tb_bench_memory_debug(tb_bench *bench);
/** @brief Benchmarks of badger/path.h. */
void tb_bench_path(tb_bench *bench);
/** @brief Benchmarks of badger/utf8.h. */
void tb_bench_utf8(tb_bench *bench);
/** @brief Benchmarks of badger/virtual_memory.h and of arenas that reserve. */
void tb_bench_vm(tb_bench *bench);
/** @brief Benchmarks of streams over memory in badger/stream.h, beside memcpy. */
void tb_bench_stream(tb_bench *bench);
/** @brief Benchmarks of Base64 in badger/base64.h. */
void tb_bench_base64(tb_bench *bench);

/** @brief Benchmarks of textures' blocks in badger/block_compression.h. */
void tb_bench_block_compression(tb_bench *bench);
/** @brief Benchmarks of meshes' levels of detail in badger/mesh_levels.h. */
void tb_bench_mesh_levels(tb_bench *bench);
/** @brief Benchmarks of ChaCha20 in badger/chacha20.h. */
void tb_bench_chacha20(tb_bench *bench);
/** @brief Benchmarks of CRC-32 and Adler-32 in badger/checksum.h. */
void tb_bench_checksum(tb_bench *bench);
/** @brief Benchmarks of SHA-256 and HMAC-SHA256 in badger/sha256.h. */
void tb_bench_sha256(tb_bench *bench);
/** @brief Benchmarks of DEFLATE compression in badger/deflate.h. */
void tb_bench_deflate(tb_bench *bench);
/** @brief Benchmarks of DEFLATE decompression in badger/deflate.h. */
void tb_bench_inflate(tb_bench *bench);
/** @brief Benchmarks of reading and writing TAR archives with badger/tar.h. */
void tb_bench_tar(tb_bench *bench);
/** @brief Benchmarks of writing and reading ZIP archives with badger/zip.h. */
void tb_bench_zip(tb_bench *bench);
/** @brief Benchmarks of reading packages with badger/package.h, plain and obfuscated. */
void tb_bench_package(tb_bench *bench);
/** @brief Benchmarks of opening files through badger/vfs.h. */
void tb_bench_vfs(tb_bench *bench);
/** @brief Benchmarks of reading and writing PNG files with badger/bitmap.h. */
void tb_bench_png(tb_bench *bench);
/** @brief Benchmarks of reading and writing JSON with badger/json.h. */
void tb_bench_json(tb_bench *bench);
/** @brief Benchmarks of reading XML with badger/xml.h. */
void tb_bench_xml(tb_bench *bench);
/** @brief Benchmarks of the parts of badger/dsp.h. */
void tb_bench_dsp(tb_bench *bench);
/** @brief Benchmarks of effects of the engine's types. */
void tb_bench_effect(tb_bench *bench);
/** @brief Benchmarks of making a sequence ready and playing it. */
void tb_bench_sequence(tb_bench *bench);

/** @brief Benchmarks of MIDI messages and files. */
void tb_bench_midi(tb_bench *bench);
/** @brief Mixing: many voices, placed ones and streams. @param bench The run. */
void tb_bench_mixer(tb_bench *bench);

/** @brief A band of 64 instruments, at work and at rest. @param bench The run. */
void tb_bench_band(tb_bench *bench);
/** @brief Benchmarks of a mixer of 64 channels. */
void tb_bench_sound_graph(tb_bench *bench);

/** @brief Benchmarks of instruments of the engine's types, playing and idle. */
void tb_bench_instrument(tb_bench *bench);
/** @brief Benchmarks of checking a score with badger/musicxml.h. */
void tb_bench_musicxml(tb_bench *bench);
/** @brief Benchmarks of badger/xp.h. */
void tb_bench_xp(tb_bench *bench);
/** @brief Benchmarks of badger/gui.h: its updates over the scenes of the GUI
 * competency benchmark, and their frames in percentiles. */
void tb_bench_gui(tb_bench *bench);
/** @brief The platform's primitives beside the system's own: a mutex, the
 * clock, a thread, a file and virtual memory (benchmarks/platform/native.h). */
void tb_bench_native(tb_bench *bench);
/** @brief The productivity layer beside the primitives it is built from:
 * mapped actions, the game loop, the canvas, and a layout file. */
void tb_bench_layers(tb_bench *bench);

/* The workloads at scale, which a run that names no module leaves out. */

/** @brief 10,000 sprites through the canvas, on the null backend. */
void tb_bench_scale_sprites(tb_bench *bench);

/**
 * @brief Meshes drawn through the renderer, on the null backend
 * (benchmarks/render/draws_bench.c).
 * @param bench The run; required non-null.
 */
void tb_bench_scale_draws(tb_bench *bench);
/** @brief 10,000 types in the data model's registry, and 10,000 settings. */
void tb_bench_scale_registry(tb_bench *bench);
/** @brief 100 MB of JSON written and read, as a stream and as a tree. */
void tb_bench_scale_json(tb_bench *bench);
/** @brief 1 GiB through a stream, in memory and in a file. */
void tb_bench_scale_stream(tb_bench *bench);
/** @brief 10,000 files mounted and opened through the VFS. */
void tb_bench_scale_vfs(tb_bench *bench);
/** @brief 100,000 small jobs on 1, 2, 4 and 8 threads, and on every processor. */
void tb_bench_scale_jobs(tb_bench *bench);
/** @brief The sound engine: voices, instruments, channels, sources and streams a block at a time,
 * and a piece and presets whole. */
void tb_bench_scale_sound(tb_bench *bench);

#endif
