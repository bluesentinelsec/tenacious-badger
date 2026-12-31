/** @file pack.h
 * @brief Directories and files packed into one package (badger/package.h): the assets of a
 * program, compressed, and obfuscated where a key is given, in one file that a VFS mounts
 * (badger/vfs.h).
 *
 * @code
 * const tb_pack_entry entries[] = {{"data", "/home/me/star-road/data"}};
 * const tb_pack_options options = {.entries = entries, .entry_count = 1};
 * tb_pack_report report = {0};
 * if (!tb_pack_write_file(&options, "/home/me/star-road.bpk", &report))
 * {
 *     tb_fmt_print_error("%s\n", report.problem);
 * }
 * @endcode
 *
 * tb_pack_write() and tb_pack_write_file() are the primitives: they are given each path,
 * each name and the key. tb_project_pack(), which `badger pack` is, is the productivity
 * layer over them: it finds the key as a project's build does, and says what it did.
 * badger_target_files() in CMake packs what a program carries, and needs neither.
 *
 * The same files make the same package on every machine, unless it is obfuscated: each
 * obfuscated package draws a salt of its own.
 *
 * @par Threading
 * Thread-safe: a call holds nothing that another shares.
 */
#ifndef TB_PACK_H
#define TB_PACK_H

#include "badger/api.h"
#include "badger/build.h"
#include "badger/color.h"
#include "badger/script.h"
#include "badger/stream.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief What to pack, and its name there. */
typedef struct tb_pack_entry
{
    /** Required: a file's name in the package, or what a directory's files are under; ""
     * packs a directory's files at the package's root. */
    const char *name;
    const char *path; /**< Required: a file or a directory, in UTF-8. */
} tb_pack_entry;

/** @brief What to pack, and how. Everything is borrowed for the call. */
typedef struct tb_pack_options
{
    const tb_pack_entry *entries; /**< NULL with a count of 0, which makes an empty package. */
    size_t entry_count;           /**< Number of `entries`. */
    /** The TB_PACKAGE_KEY_SIZE (badger/package.h) bytes to obfuscate with; NULL for a
     * package that is not obfuscated. */
    const uint8_t *key;
} tb_pack_options;

/** @brief Bytes of tb_pack_report::problem. */
#define TB_PACK_PROBLEM_CAPACITY 1024

/** @brief What was packed, or why it was not. */
typedef struct tb_pack_report
{
    size_t files;       /**< Files in the package. */
    uint64_t file_size; /**< Bytes of those files. */
    uint64_t size;      /**< Bytes of the package. */
    /** Links, and what else is neither a file nor a directory, which are left out. */
    size_t left_out;
    char problem[TB_PACK_PROBLEM_CAPACITY]; /**< On failure, the path and why; cut to fit. */
} tb_pack_report;

/**
 * @brief Pack files into a stream. Each is compressed, unless its name says that it is
 * already, as a PNG is, and held whole in memory as it is packed.
 * @param options Required.
 * @param sink Required stream, open for writing, borrowed. It is not closed.
 * @param[out] report Required.
 * @return false, with report->problem said, for a path that cannot be read, a name that is
 * no name in a package or is there twice, entries that hold no file at all, or a stream
 * that refuses what it is given.
 */
TB_API bool tb_pack_write(const tb_pack_options *options, tb_stream *sink, tb_pack_report *report);

/**
 * @brief Pack files into a file, which is replaced whole or left as it was.
 * @param options Required.
 * @param path Required: the package's path, in no directory that is packed into it.
 * @param[out] report Required.
 * @return false, with report->problem said, as tb_pack_write(), and for a path that lies in
 * what it packs or cannot be written.
 */
TB_API bool tb_pack_write_file(const tb_pack_options *options, const char *path,
                               tb_pack_report *report);

/** @brief A pack as `badger pack` makes one. Zero-initialize with
 * #TB_PROJECT_PACK_OPTIONS_INIT. */
typedef struct tb_project_pack_options
{
    /** Required, borrowed for the call: the directory that relative paths are from,
     * absolute, and that keeps the key in `.badger/package.key`. It need be no project. */
    const char *directory;
    /** Required, borrowed: each `NAME=PATH`, or a path by itself, whose name in the package
     * is the path as it is given, or its last part where it is not beneath `directory`. */
    const char *const *entries;
    size_t entry_count; /**< Number of `entries`; at least 1. */
    const char *output; /**< Required, borrowed: the package to write. */
    /** Whether to obfuscate, and with which key; tb_build_files::data is not read. */
    tb_build_files files;
    /** As tb_project_build_options::console (badger/project_build.h). */
    const tb_script_console *console;
    tb_color_when color; /**< When diagnostics are colored. */
} tb_project_pack_options;

/** @brief Options with every field at its default. */
#define TB_PROJECT_PACK_OPTIONS_INIT                                                               \
    {NULL, NULL, 0, NULL, TB_BUILD_FILES_INIT, NULL, TB_COLOR_AUTO}

/**
 * @brief Pack directories and files into one package, for a program that mounts it with
 * tb_vfs_mount_archive_file(): a level, a mod, or content that is downloaded.
 * @param options Required.
 * @return #TB_BUILD_EXIT_SUCCESS; #TB_BUILD_EXIT_FAILURE, said; or #TB_BUILD_EXIT_USAGE for
 * options that contradict, said.
 */
TB_API int tb_project_pack(const tb_project_pack_options *options);

#endif
