/* What the parts of a build share (badger/build.h): the session, its
 * messages, its paths, the programs it runs, and the host adapter that says
 * how this operating system builds. Private to src/builder. */
#ifndef TB_BUILD_INTERNAL_H
#define TB_BUILD_INTERNAL_H

#include "badger/build.h"
#include "badger/package.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* A list of owned strings. */
typedef struct tb_build_strings
{
    char **items;
    size_t count;
    size_t capacity;
} tb_build_strings;

void tb_build_strings_push(tb_build_strings *strings, const char *text);
void tb_build_strings_push_owned(tb_build_strings *strings, char *text);
void tb_build_strings_sort(tb_build_strings *strings);
void tb_build_strings_release(tb_build_strings *strings);

/* How this machine builds: CMake, its generator, and the C compiler. */
typedef struct tb_build_toolchain
{
    char *cmake;     /* The program to run: a name on PATH, or a path. */
    char *generator; /* -G, or NULL for CMake's default. */
    char *platform;  /* -A, or NULL. */
    char *identity;  /* What names the compiler, for the runtime's cache. */
} tb_build_toolchain;

/* The project, as the build reads it from its manifest. */
typedef struct tb_build_project
{
    char *name;
    char *binary;
    char *version;
    char *description;
    char *publisher;
    char *copyright;
    char *license;
    char *id;
    char *module;
    char *icon;   /* Relative to the project, or NULL. */
    char *type;   /* "app", "tool" or "library". */
    char *engine; /* The engine it is built with, as engine_version.h reads it, or NULL. */
    bool cpp;     /* It is in C++, whose compiler it needs beside C's. */
    char *homepage;
    char *macos_bundle_id;
    char *macos_category;
    char *linux_summary;
    char *linux_metadata_license;
    tb_build_strings linux_categories;
    tb_build_strings features;
    tb_build_strings directories; /* What `build.directories` names. */
    tb_build_data data;
    bool obfuscate;
} tb_build_project;

/* A build: its options, and what it has found and made so far. */
typedef struct tb_build_session
{
    const tb_build_options *options;
    const tb_script_console *console;
    bool color_error;
    bool native;   /* The project is compiled (build_native.c), not a tool in Ruby. */
    bool releases; /* Nothing is built, so the project is of any type and language. */
    bool zip;      /* The archive is a .zip, as the host has them or the layout asks. */
    const char *target;
    const char *configuration; /* "Release" or "Debug". */
    char *directory;           /* The project's, as given. */
    char *output;              /* out/, absolute. */
    char *work;                /* .badger/build/<target>-<configuration>, absolute. */
    char *source;              /* The runtime's source. */
    char *sdk;                 /* The runtime, installed: in the cache. In C, the engine. */
    tb_build_project project;
    tb_build_toolchain toolchain;
    bool obfuscate;
    uint8_t key[TB_PACKAGE_KEY_SIZE];
    char *key_file;    /* The key the runner compiles in, in `work`; NULL for none. */
    char *dist_name;   /* <Binary>-<version>-<target>, and -debug. */
    char *dist_folder; /* out/dist/<dist_name>. */
    char *program;     /* The program's path in the folder, with `/` between its parts. */
    char *archive;     /* The archive's path. */
} tb_build_session;

/* Starts a session: its options, its console, the host's target and its paths.
 * Release it with tb_build_session_release(). */
void tb_build_session_begin(tb_build_session *session, const tb_build_options *options);
void tb_build_session_release(tb_build_session *session);

/* ---------------------------------------------------------------------------
 * Messages (build.c).
 * ------------------------------------------------------------------------- */

/* A line on the output stream: what the build does. */
void tb_build_say(const tb_build_session *session, const char *format, ...);

/* A line on the error stream, a diagnostic colored where the stream is:
 * `file:line:column: severity: message [rule]` or `badger build: error: ...`. */
void tb_build_error(const tb_build_session *session, const char *format, ...);

/* Hands over what was said, before another program writes to the same streams. */
void tb_build_flush(const tb_build_session *session);

/* Text a program wrote, on the error stream, as it is. */
void tb_build_echo(const tb_build_session *session, const char *text, size_t length);

/* ---------------------------------------------------------------------------
 * Paths and files (build_files.c).
 * ------------------------------------------------------------------------- */

/* `first` and `second` joined with the native separator; the caller frees. */
char *tb_build_join(const char *first, const char *second);

/* Whether a path is absolute, in this system's form. */
bool tb_build_is_absolute(const char *path);

/* Whether a path is an existing file, or directory. */
bool tb_build_is_file(const char *path);
bool tb_build_is_directory(const char *path);

/* Makes a directory and its parents; false when it cannot. */
bool tb_build_make_directories(const char *path);

/* The directory badger is in; NULL when the system does not say. The caller
 * frees with tb_free(). */
char *tb_build_executable_directory(void);

/* One of the system's directories, or NULL where it has none. The caller frees. */
char *tb_build_location(tb_fs_location location);

/* Whether a directory is another, or lies in it, however a letter's case and the
 * separators are written, as Windows reads them. */
bool tb_build_is_within(const char *directory, const char *parent);

/* Removes a file, or a directory and all it holds; true when nothing is left. */
bool tb_build_remove_tree(const char *path);

/* Every file under `directory`, by its path relative to it with `/` between
 * parts, in the order of their bytes, descending into directories whose
 * names `skip` does not refuse; links are left out and counted. */
typedef bool tb_build_skip_function(const char *name, bool is_directory);
bool tb_build_list_files(const char *directory, tb_build_skip_function *skip,
                         tb_build_strings *files, size_t *links);

/* A file read whole; NULL when it cannot be. The caller frees with tb_free(). */
uint8_t *tb_build_read_file(const char *path, size_t *size);

/* Writes bytes as a file, replacing it; false when it cannot. */
bool tb_build_write_file(const char *path, const void *bytes, size_t size);

/* Writes a Windows icon of a PNG's image at each size Windows shows
 * (build_icon.c); false when the PNG cannot be read or the icon written. */
bool tb_build_write_icon(const char *png_path, const char *ico_path);

/* The part of a path after its last separator, in the path. */
const char *tb_build_leaf(const char *path);

/* The SHA-256 of bytes, as 64 lowercase hexadecimal digits, into `hex`. */
void tb_build_sha256_hex(const void *bytes, size_t size, char hex[65]);

/* ---------------------------------------------------------------------------
 * Other programs (build_toolchain.c).
 * ------------------------------------------------------------------------- */

/* Runs a program with arguments, in `directory` or NULL. Its output is
 * kept and shown only when it fails, unless the build is verbose. True when
 * it ran and exited 0; otherwise says why, after `what`. */
bool tb_build_run_program(const tb_build_session *session, const char *what, const char *program,
                          const char *const *arguments, size_t count, const char *directory);

/* Runs a program and keeps its standard output; NULL when it did not run or
 * failed. The caller frees. */
char *tb_build_capture(const char *program, const char *const *arguments, size_t count);

/* Finds CMake and the C compiler; false, said with what to install. */
bool tb_build_find_toolchain(tb_build_session *session);

void tb_build_toolchain_release(tb_build_toolchain *toolchain);

/* Whether a build leaves objects as they were when a header in this directory changes.
 * MSBuild's file tracking leaves out all that lies in a user's application data and
 * temporary directory, so a build of what is there starts clean. */
bool tb_build_misses_headers(const tb_build_session *session, const char *directory);

/* Adds -G and -A, where the toolchain has them, to a CMake command line. */
void tb_build_generator_arguments(const tb_build_session *session, tb_build_strings *arguments);

/* ---------------------------------------------------------------------------
 * The host adapter (build_host_<os>.c, chosen by CMake).
 * ------------------------------------------------------------------------- */

/* The processor this program was compiled for, as targets name it: a
 * string literal, so that each host's target is a constant. */
#if defined(__aarch64__) || defined(_M_ARM64)
#define TB_BUILD_HOST_ARCH "arm64"
#elif defined(__x86_64__) || defined(_M_X64)
#define TB_BUILD_HOST_ARCH "x64"
#else
#define TB_BUILD_HOST_ARCH "unknown"
#endif

/* Where a system's desktop finds what it shows of a program. */
typedef enum tb_build_desktop
{
    TB_BUILD_DESKTOP_RESOURCES, /* Windows: in the program itself. */
    TB_BUILD_DESKTOP_BUNDLE,    /* macOS: in the Name.app the program is in. */
    TB_BUILD_DESKTOP_ENTRY      /* Linux: in files under share/. */
} tb_build_desktop;

typedef struct tb_build_host_info
{
    const char *os;                /* "windows", "macos" or "linux". */
    const char *executable_suffix; /* ".exe" or "". */
    const char *library_directory; /* Where a package has shared libraries: "bin" or "lib". */
    const char *library_prefix;    /* "lib" or "". */
    const char *library_suffix;    /* ".dll", ".dylib" or ".so". */
    bool zip;                      /* Archives are .zip; otherwise .tar.gz. */
    bool strip;                    /* A release program is stripped as it is installed. */
    /* `<os>-<arch>`, a constant made when compiled: reading it needs no
     * lock (tb_build_host_target()). */
    const char *target;
    tb_build_desktop desktop;
} tb_build_host_info;

/* This operating system's. */
const tb_build_host_info *tb_build_host(void);

/* Whether a project is a shared library, which nothing runs. */
bool tb_build_is_library(const tb_build_project *project);

/* The file name of what a project makes, its program or its library, on this system. The
 * caller frees. */
char *tb_build_product_name(const tb_build_project *project);

/* Finds the C compiler and how CMake reaches it, into the toolchain: the
 * generator, the platform and the identity. A host may also find CMake
 * where PATH does not, when `toolchain->cmake` is NULL. False, said with
 * exactly what to install. */
bool tb_build_host_find_compiler(tb_build_session *session);

/* Signs the program, or macOS's bundle, where the platform signs, once it is in
 * the folder that ships: ad hoc on macOS; nothing on Linux. Windows signs a
 * project in C here, and a tool in Ruby as it links. False, said. */
bool tb_build_host_sign(tb_build_session *session, const char *program);

/* The CMake definitions a host adds to the runner's configuration, such as
 * Windows' signing and resources. */
void tb_build_host_runner_arguments(tb_build_session *session, tb_build_strings *arguments);

/* ---------------------------------------------------------------------------
 * The steps.
 * ------------------------------------------------------------------------- */

/* Reads and checks the manifest (build_project.c); false, said. */
bool tb_build_load_project(tb_build_session *session);

void tb_build_project_release(tb_build_project *project);

/* Compiles the Ruby and writes the package with the data (build_package.c):
 * the generated runner inputs in `work`, and in archive mode the package in
 * the folder that ships. False, said. */
bool tb_build_make_package(tb_build_session *session);

/* Resolves where the data goes, whether it is obfuscated and with which key
 * (build_key.c), into the session's `obfuscate` and `key`. An exit code:
 * TB_BUILD_EXIT_SUCCESS, or another, said. */
int tb_build_resolve_key(tb_build_session *session);

/* Writes the session's key as a key file, unless it is there. False, said. */
bool tb_build_write_key(tb_build_session *session, const char *path);

/* Writes the key where the runner of a tool in Ruby reads it to compile it in, into the
 * session's `key_file`. Nothing where the data is not obfuscated. False, said. */
bool tb_build_hand_key_to_runner(tb_build_session *session);

/* Finds the runtime's source, and builds the runtime into the cache unless
 * it is there (build_runtime.c). False, said. */
bool tb_build_prepare_runtime(tb_build_session *session);

/* Configures, builds and installs the runner into the folder that ships
 * (build_runtime.c). False, said. */
bool tb_build_link_program(tb_build_session *session);

/* Names what ships, and makes its folder anew, with nothing older under its name
 * (build_dist.c). False, said. */
bool tb_build_prepare_dist(tb_build_session *session);

/* Writes LICENSE, NOTICES and the README into the folder; then, by the second,
 * the archive, its checksum and the dist manifest (build_dist.c). False, said. */
bool tb_build_write_documents(const tb_build_session *session);
bool tb_build_write_dist(tb_build_session *session);

/* Both, and says where the results are. */
bool tb_build_finish_dist(tb_build_session *session);

/* Removes the folder, the archive and what is beside it. */
void tb_build_remove_dist(const tb_build_session *session);

/* ---------------------------------------------------------------------------
 * The engine a project in C is built with, at the session's `sdk` (build_engine.c).
 * ------------------------------------------------------------------------- */

/* Whether it is an installed one, already compiled, and not its source. */
bool tb_build_engine_is_installed(const tb_build_session *session);

/* A file of it, which the caller frees: `installed` in one that is installed, and
 * `source` in its source. */
char *tb_build_engine_file(const tb_build_session *session, const char *installed,
                           const char *source);

/* Its version, which the caller frees; empty where it does not say. */
char *tb_build_engine_version(const tb_build_session *session);

/* The license of each thing of others that it carries, by its path in the engine.
 * False when they cannot be listed. */
bool tb_build_engine_licenses(const tb_build_session *session, tb_build_strings *licenses);

#endif
