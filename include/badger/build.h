/** @file build.h
 * @brief A tool project shipped as one native program: what `badger build`
 * does (decision 0022, docs/badger-build.md).
 *
 * tb_build_run() checks the project and the toolchain, compiles the
 * project's Ruby to bytecode, writes its package with its `data/`, builds
 * the runtime as a static library with only the features the project
 * declares (once, cached), links a generic tool runner with the package,
 * and lays out what ships:
 *
 * @code
 * out/dist/<Binary>-<version>-<os>-<arch>/          the program, LICENSE, NOTICES, README.md
 * out/dist/<Binary>-<version>-<os>-<arch>.zip       or .tar.gz, with its .sha256
 * @endcode
 *
 * The developer supplies a C compiler and CMake (decision 0009); a missing
 * one is a message that says what to install.
 *
 * @code
 * tb_build_options options = TB_BUILD_OPTIONS_INIT;
 * options.directory = "/home/me/weather";   // absolute
 * int code = tb_build_run(&options);        // 0 when it shipped
 * @endcode
 *
 * @par Threading
 * A build is stage-owned by the thread that calls it, and runs other
 * programs (CMake and the compiler) as it goes. Two builds of one project
 * at once are not supported; two builds that share the runtime cache wait
 * for one another.
 */
#ifndef TB_BUILD_H
#define TB_BUILD_H

#include "badger/api.h"
#include "badger/color.h"
#include "badger/script.h"

#include <stdbool.h>
#include <stddef.h>

/** @brief The exit code of a build that shipped. */
#define TB_BUILD_EXIT_SUCCESS 0
/** @brief The exit code of a build that could not ship, said as a diagnostic. */
#define TB_BUILD_EXIT_FAILURE 1
/** @brief The exit code of options that contradict one another or the manifest. */
#define TB_BUILD_EXIT_USAGE 2

/** @brief Where the program's data goes. */
typedef enum tb_build_data
{
    TB_BUILD_DATA_DEFAULT, /**< As the manifest's `build.data` says: `embed` unless it says
                              otherwise. */
    TB_BUILD_DATA_EMBED,   /**< Compiled into the program. */
    TB_BUILD_DATA_ARCHIVE  /**< In `<binary>.bpk` beside the program. */
} tb_build_data;

/** @brief How the files that belong to a program ship with it, and the key they are obfuscated
 * with. At most one of the four that give a key is given, and any of them asks for
 * obfuscation. Zero-initialize with #TB_BUILD_FILES_INIT for what the manifest says. */
typedef struct tb_build_files
{
    tb_build_data data; /**< Where they go. */
    /** Obfuscate them, as the manifest's `build.obfuscate` may also ask. With no key given,
     * it is made from the password in the environment's `BADGER_PACKAGE_PASSWORD`, or else
     * read from `.badger/package.key` in the project, which is made once. */
    bool obfuscate;
    /** The file of the key, 64 hexadecimal digits, made when it is missing; NULL for none.
     * Borrowed. */
    const char *key_file;
    /** A password the key is made from, borrowed; NULL for none. Never
     * compiled in: the key is the SHA-256 of a fixed label and it. */
    const char *password;
    /** A file whose first line is the password, borrowed; NULL for none. */
    const char *password_file;
    /** A fresh random key for this build only. */
    bool random_key;
} tb_build_files;

/** @brief What the manifest says, with nothing given. */
#define TB_BUILD_FILES_INIT {TB_BUILD_DATA_DEFAULT, false, NULL, NULL, NULL, false}

/** @brief How to build. Zero-initialize with #TB_BUILD_OPTIONS_INIT. */
typedef struct tb_build_options
{
    /** Required, borrowed for the call: the project's directory, absolute. */
    const char *directory;
    /** Where results go, borrowed; NULL for `out` in the project. A relative
     * path is from the project's directory. */
    const char *output;
    /** How its data ships. */
    tb_build_files files;
    /** An unoptimized build with symbols, in place of a release build. */
    bool debug;
    /** The target, as `windows-x64`, borrowed; NULL for the host's. Only the
     * host's is implemented. */
    const char *target;
    /** Write what each step runs, and the output of CMake and the compiler
     * as they write it. */
    bool verbose;
    /** Where the build says what it does, on the output stream, and its
     * diagnostics, on the error stream; borrowed; NULL for the process's
     * standard streams. */
    const tb_script_console *console;
    /** When the diagnostics are colored, as tb_tool_options::color says. */
    tb_color_when color;
} tb_build_options;

/** @brief Options with every field at its default. */
#define TB_BUILD_OPTIONS_INIT                                                                      \
    {NULL, NULL, TB_BUILD_FILES_INIT, false, NULL, false, NULL, TB_COLOR_AUTO}

/**
 * @brief Build a tool project to ship, for the host.
 *
 * Checks come first, each a diagnostic in decision 0010's shape on the
 * console's error stream: the target, the manifest (a `tool`, with a
 * binary, a semantic version and features this badger knows), the options,
 * and the toolchain. Then the Ruby is compiled, a syntax error being a
 * diagnostic with its file and line; the runtime is built, or taken from
 * the cache; the program is linked; and the folder, the archive and its
 * checksum are written. Each step says what it does on the output stream.
 * @param options Required; `options->directory` is required.
 * @return #TB_BUILD_EXIT_SUCCESS; #TB_BUILD_EXIT_FAILURE, said; or
 * #TB_BUILD_EXIT_USAGE for options that contradict, said.
 * @par Threading Stage-owned by the calling thread for the build.
 */
TB_API int tb_build_run(const tb_build_options *options);

/**
 * @brief The host's target, as `badger build` names it: `<os>-<arch>`, such
 * as `windows-x64`, `macos-arm64` or `linux-x64`.
 * @return A string with static storage duration; never NULL.
 * @par Threading Thread-safe.
 */
TB_API const char *tb_build_host_target(void);

#endif
