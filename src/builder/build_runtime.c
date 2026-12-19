#define _CRT_SECURE_NO_WARNINGS /* getenv returns borrowed storage by design. */
/* The runtime a program links, and the program (build_internal.h).
 *
 * The runtime is the engine's static library with only the features the
 * project declares (decision 0009), built from the runtime's source by
 * CMake and installed into a cache shared by every project of the user:
 * one entry for each feature set, configuration, toolchain and badger
 * version. It is built once; a later build finds it, unless the source
 * has changed since, when CMake brings it up to date. Builds that share an
 * entry take turns with a lock file.
 *
 * The program is the generic tool runner (src/tool/runner), configured
 * against that runtime with the inputs the package step wrote, and
 * installed into the folder that ships. */
#include "build_internal.h"

#include "badger/file.h"
#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/platform.h"
#include "badger/sha256.h"
#include "badger/str.h"
#include "badger/system.h"
#include "badger/version.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

/* Names a directory of the runtime's source, over everything else. */
#define TB_BUILD_ROOT_VARIABLE "BADGER_ROOT"
/* Moves the cache, over the user's cache directory. */
#define TB_BUILD_CACHE_VARIABLE "BADGER_CACHE"
/* Where an export carries the runtime's source, beside badger. */
#define TB_BUILD_ROOT_BESIDE "runtime"
/* The file the build tree writes beside badger, naming its source. */
/* Beside the executable: one line, the source tree badger build compiles. */
#define TB_BUILD_ROOT_FILE "badger-runtime-source.txt"
/* The runner's CMake project, in the runtime's source. */
#define TB_BUILD_RUNNER_PROJECT "src/tool/runner"
/* Hexadecimal digits of a cache entry's name. */
#define TB_BUILD_ENTRY_DIGITS 16
/* How long a build waits for another that holds the lock, in seconds, and
 * how old a lock may be before it is taken as left by a build that died. */
#define TB_BUILD_LOCK_WAIT_SECONDS (60 * 60)
#define TB_BUILD_LOCK_STALE_SECONDS (3 * 60 * 60)
#define TB_BUILD_NANOSECONDS_PER_SECOND 1000000000ull
/* The directories and files of the source whose change rebuilds the runtime. */
static const char *const tb_build_stamped[] = {"src", "include", "cmake", "CMakeLists.txt",
                                               "VERSION"};

/* ---------------------------------------------------------------------------
 * The runtime's source.
 * ------------------------------------------------------------------------- */

/* The directory badger is in; NULL when the system does not say. */
static char *tb_build_executable_directory(void)
{
    size_t required = 0;
    (void)tb_fs_get_location(TB_FS_EXECUTABLE, NULL, 0, &required);
    if (required == 0)
    {
        return NULL;
    }
    char *path = tb_malloc(required + 1);
    if (tb_fs_get_location(TB_FS_EXECUTABLE, path, required + 1, &required) != TB_FS_OK)
    {
        tb_free(path);
        return NULL;
    }
    return path;
}

/* Whether a directory is the runtime's source, of this badger's version. */
static bool tb_build_is_source(const char *directory)
{
    char *version_path = tb_build_join(directory, "VERSION");
    char *runner = tb_build_join(directory, TB_BUILD_RUNNER_PROJECT);
    size_t size = 0;
    uint8_t *version = tb_build_read_file(version_path, &size);
    size_t length = 0;
    while (version != NULL && length < size && version[length] != '\n' && version[length] != '\r')
    {
        length++;
    }
    bool matches = version != NULL && tb_build_is_directory(runner) &&
                   length == tb_str_length(TB_VERSION_RELEASE) &&
                   tb_str_starts_with((const char *)version, TB_VERSION_RELEASE);
    tb_free(version);
    tb_str_free(NULL, runner);
    tb_str_free(NULL, version_path);
    return matches;
}

/* The directory a file beside badger names, its first line. */
static char *tb_build_named_root(const char *executable_directory)
{
    char *file = tb_build_join(executable_directory, TB_BUILD_ROOT_FILE);
    size_t size = 0;
    uint8_t *text = tb_build_read_file(file, &size);
    tb_str_free(NULL, file);
    size_t end = 0;
    while (text != NULL && end < size && text[end] != '\n' && text[end] != '\r')
    {
        end++;
    }
    char *root = text == NULL || end == 0 ? NULL : tb_str_sub(NULL, (const char *)text, 0, end);
    tb_free(text);
    return root;
}

/* Finds the runtime's source: BADGER_ROOT, the export's runtime/ beside
 * badger, or the source tree that the build tree's badger names. */
static bool tb_build_find_source(tb_build_session *session)
{
    const char *named = getenv(TB_BUILD_ROOT_VARIABLE);
    if (named != NULL && named[0] != '\0')
    {
        if (tb_build_is_source(named))
        {
            session->source = tb_str_dup(NULL, named);
            return true;
        }
        tb_build_error(session,
                       "badger build: error: %s=%s is not the source of Tenacious Badger %s: name "
                       "a checkout of that version [runtime]\n",
                       TB_BUILD_ROOT_VARIABLE, named, TB_VERSION_RELEASE);
        return false;
    }
    char *directory = tb_build_executable_directory();
    if (directory != NULL)
    {
        char *beside = tb_build_join(directory, TB_BUILD_ROOT_BESIDE);
        char *tree = tb_build_named_root(directory);
        if (tb_build_is_source(beside))
        {
            session->source = beside;
            beside = NULL;
        }
        else if (tree != NULL && tb_build_is_source(tree))
        {
            session->source = tree;
            tree = NULL;
        }
        tb_str_free(NULL, tree);
        tb_str_free(NULL, beside);
        tb_str_free(NULL, directory);
    }
    if (session->source != NULL)
    {
        return true;
    }
    tb_build_error(session,
                   "badger build: error: the runtime's source was not found, which badger build "
                   "compiles for the project: set %s to a checkout of Tenacious Badger %s, from "
                   "https://github.com/bluesentinelsec/tenacious-badger [runtime]\n",
                   TB_BUILD_ROOT_VARIABLE, TB_VERSION_RELEASE);
    return false;
}

/* ---------------------------------------------------------------------------
 * The cache.
 * ------------------------------------------------------------------------- */

/* The cache's directory: BADGER_CACHE, or badger's in the user's cache. */
static char *tb_build_cache_root(void)
{
    const char *named = getenv(TB_BUILD_CACHE_VARIABLE);
    if (named != NULL && named[0] != '\0')
    {
        return tb_str_dup(NULL, named);
    }
    size_t required = 0;
    (void)tb_fs_get_location(TB_FS_USER_CACHE, NULL, 0, &required);
    if (required == 0)
    {
        return NULL;
    }
    char *base = tb_malloc(required + 1);
    if (tb_fs_get_location(TB_FS_USER_CACHE, base, required + 1, &required) != TB_FS_OK)
    {
        tb_free(base);
        return NULL;
    }
    char *root = tb_build_join(base, "badger");
    tb_free(base);
    return root;
}

/* What an entry of the cache is for, as text: its name is a hash of it. */
static char *tb_build_entry_identity(const tb_build_session *session)
{
    char *features = tb_str_dup(NULL, "");
    for (size_t index = 0; index < session->project.features.count; index++)
    {
        char *longer =
            tb_fmt_string(NULL, "%s%s;", features, session->project.features.items[index]);
        tb_str_free(NULL, features);
        features = longer;
    }
    const tb_build_toolchain *toolchain = &session->toolchain;
    char *identity = tb_fmt_string(
        NULL,
        "badger %s\nsource %s\nfeatures %s\nconfiguration %s\ntarget %s\ngenerator %s %s\n"
        "compiler %s\n",
        TB_VERSION_RELEASE, session->source, features, session->configuration, session->target,
        toolchain->generator == NULL ? "" : toolchain->generator,
        toolchain->platform == NULL ? "" : toolchain->platform,
        toolchain->identity == NULL ? "" : toolchain->identity);
    tb_str_free(NULL, features);
    return identity;
}

/* Hashes what names a file and when it changed into the stamp. */
static void tb_build_stamp_path(tb_sha256_state *hash, const char *source, const char *name)
{
    char *path = tb_build_join(source, name);
    tb_fs_info info = {0};
    if (tb_fs_query((tb_path_view){path, tb_str_length(path)}, &info) == TB_FS_OK)
    {
        char *line =
            tb_fmt_string(NULL, "%s %llu %lld %u\n", name, (unsigned long long)info.size,
                          (long long)info.modified_seconds, (unsigned)info.modified_nanoseconds);
        tb_sha256_update(hash, line, tb_str_length(line));
        tb_str_free(NULL, line);
    }
    tb_str_free(NULL, path);
}

/* A hash of the source's files, their names, sizes and times: what changes
 * when the source does. */
static char *tb_build_source_stamp(const char *source)
{
    tb_sha256_state hash = {0};
    tb_sha256_init(&hash);
    for (size_t index = 0; index < sizeof(tb_build_stamped) / sizeof(char *); index++)
    {
        const char *name = tb_build_stamped[index];
        char *path = tb_build_join(source, name);
        if (tb_build_is_directory(path))
        {
            tb_build_strings files = {0};
            size_t links = 0;
            (void)tb_build_list_files(path, NULL, &files, &links);
            for (size_t file = 0; file < files.count; file++)
            {
                char *relative = tb_fmt_string(NULL, "%s/%s", name, files.items[file]);
                tb_build_stamp_path(&hash, source, relative);
                tb_str_free(NULL, relative);
            }
            tb_build_strings_release(&files);
        }
        else
        {
            tb_build_stamp_path(&hash, source, name);
        }
        tb_str_free(NULL, path);
    }
    static const char digits[] = "0123456789abcdef";
    uint8_t digest[TB_SHA256_SIZE] = {0};
    tb_sha256_final(&hash, digest);
    char hex[TB_SHA256_SIZE * 2 + 1] = {0};
    for (size_t index = 0; index < TB_SHA256_SIZE; index++)
    {
        hex[index * 2] = digits[digest[index] >> 4];
        hex[index * 2 + 1] = digits[digest[index] & 0xf];
    }
    return tb_str_dup(NULL, hex);
}

/* Takes the entry's lock, waiting for another build that holds it; false,
 * said, when it waits too long. */
static bool tb_build_lock(const tb_build_session *session, const char *lock)
{
    const tb_path_view view = {lock, tb_str_length(lock)};
    const uint64_t start = tb_platform_clock_nanoseconds();
    bool said = false;
    for (;;)
    {
        tb_file file = {0};
        tb_fs_result made =
            tb_file_open(view, TB_FILE_WRITE | TB_FILE_CREATE | TB_FILE_EXCLUSIVE, &file);
        if (made == TB_FS_OK)
        {
            (void)tb_file_close(&file);
            return true;
        }
        tb_fs_info info = {0};
        const int64_t now =
            tb_platform_utc_nanoseconds() / (int64_t)TB_BUILD_NANOSECONDS_PER_SECOND;
        if (made == TB_FS_EXISTS && tb_fs_query(view, &info) == TB_FS_OK &&
            now - info.modified_seconds > TB_BUILD_LOCK_STALE_SECONDS)
        {
            (void)tb_fs_remove(view);
            continue;
        }
        if (made != TB_FS_EXISTS ||
            tb_platform_clock_nanoseconds() - start >
                TB_BUILD_LOCK_WAIT_SECONDS * TB_BUILD_NANOSECONDS_PER_SECOND)
        {
            tb_build_error(session,
                           "badger build: error: the runtime's cache could not be locked: %s; "
                           "remove it if no badger build is running [runtime]\n",
                           lock);
            return false;
        }
        if (!said)
        {
            tb_build_say(session, "Waiting for another badger build that is building the "
                                  "runtime\n");
            said = true;
        }
        tb_platform_sleep(TB_BUILD_NANOSECONDS_PER_SECOND);
    }
}

/* The processors to build on, as text for --parallel. */
static char *tb_build_parallel(void)
{
    tb_system_processors processors = {0};
    tb_system_get_processors(&processors);
    return tb_fmt_string(NULL, "%zu", processors.logical_count);
}

/* Configures, builds and installs the runtime into the entry. */
static bool tb_build_runtime_into(tb_build_session *session, const char *entry)
{
    char *build = tb_build_join(entry, "build");
    char *features = tb_str_dup(NULL, "-DTB_SCRIPT_FEATURES=");
    for (size_t index = 0; index < session->project.features.count; index++)
    {
        char *longer = tb_fmt_string(NULL, "%s%s%s", features, index == 0 ? "" : ";",
                                     session->project.features.items[index]);
        tb_str_free(NULL, features);
        features = longer;
    }
    tb_build_strings configure = {0};
    tb_build_strings_push(&configure, "-S");
    tb_build_strings_push(&configure, session->source);
    tb_build_strings_push(&configure, "-B");
    tb_build_strings_push(&configure, build);
    tb_build_generator_arguments(session, &configure);
    tb_build_strings_push_owned(
        &configure, tb_fmt_string(NULL, "-DCMAKE_BUILD_TYPE=%s", session->configuration));
    static const char *const libraries_only[] = {
        "-DTB_BUILD_STUDIO=OFF",      "-DTB_BUILD_SHADERS=OFF",    "-DTB_BUILD_TESTS=OFF",
        "-DTB_BUILD_DATA_TOOL=OFF",   "-DTB_BUILD_BENCHMARKS=OFF", "-DTB_BUILD_SHARED_LIBRARY=OFF",
        "-DTB_WINDOWS_SELF_SIGN=OFF", "-DTB_EMBED_FONTS=none",     "-DTB_BUILD_EXAMPLES=OFF",
    };
    for (size_t index = 0; index < sizeof(libraries_only) / sizeof(char *); index++)
    {
        tb_build_strings_push(&configure, libraries_only[index]);
    }
    tb_build_strings_push_owned(&configure, features);
    char *parallel = tb_build_parallel();
    const char *const compile[] = {"--build",    build,   "--config", session->configuration,
                                   "--parallel", parallel};
    const char *const install[] = {"--install", build,       "--config", session->configuration,
                                   "--prefix",  session->sdk};
    const char *cmake = session->toolchain.cmake;
    bool built =
        tb_build_run_program(session, "configuring the runtime", cmake,
                             (const char *const *)configure.items, configure.count, NULL) &&
        tb_build_run_program(session, "building the runtime", cmake, compile,
                             sizeof(compile) / sizeof(char *), NULL) &&
        tb_build_run_program(session, "installing the runtime", cmake, install,
                             sizeof(install) / sizeof(char *), NULL);
    tb_str_free(NULL, parallel);
    tb_build_strings_release(&configure);
    tb_str_free(NULL, build);
    return built;
}

/* Builds the runtime into its entry unless it is there and its source has
 * not changed; the entry's lock held. */
static bool tb_build_runtime_locked(tb_build_session *session, const char *entry)
{
    char *stamp_path = tb_build_join(entry, "stamp");
    char *stamp = tb_build_source_stamp(session->source);
    size_t size = 0;
    uint8_t *kept = tb_build_read_file(stamp_path, &size);
    char *config = tb_build_join(session->sdk, "lib");
    bool current = kept != NULL && size == tb_str_length(stamp) &&
                   tb_str_starts_with((const char *)kept, stamp) && tb_build_is_directory(config);
    tb_free(kept);
    tb_str_free(NULL, config);
    bool good = true;
    if (current)
    {
        tb_build_say(session, "Runtime: cached, with %s\n",
                     session->project.features.count == 0 ? "no features" : "its features");
    }
    else
    {
        tb_build_say(session,
                     "Building the runtime (%s, %s) once for this feature set; later "
                     "builds take it from the cache\n",
                     session->configuration, session->target);
        (void)session->console->flush(session->console->context);
        good = tb_build_runtime_into(session, entry) &&
               tb_build_write_file(stamp_path, stamp, tb_str_length(stamp));
    }
    tb_str_free(NULL, stamp);
    tb_str_free(NULL, stamp_path);
    return good;
}

bool tb_build_prepare_runtime(tb_build_session *session)
{
    if (!tb_build_find_source(session))
    {
        return false;
    }
    char *root = tb_build_cache_root();
    if (root == NULL)
    {
        tb_build_error(session,
                       "badger build: error: the user's cache directory is unknown: set "
                       "%s to a directory for badger's cache [runtime]\n",
                       TB_BUILD_CACHE_VARIABLE);
        return false;
    }
    char *identity = tb_build_entry_identity(session);
    char hex[65] = {0};
    tb_build_sha256_hex(identity, tb_str_length(identity), hex);
    hex[TB_BUILD_ENTRY_DIGITS] = '\0';
    char *runtimes = tb_build_join(root, "runtime");
    char *entry = tb_build_join(runtimes, hex);
    char *lock = tb_fmt_string(NULL, "%s.lock", entry);
    char *about = tb_build_join(entry, "identity.txt");
    session->sdk = tb_build_join(entry, "sdk");
    bool good = tb_build_make_directories(entry) &&
                tb_build_write_file(about, identity, tb_str_length(identity));
    if (!good)
    {
        tb_build_error(session,
                       "badger build: error: the runtime's cache %s could not be made "
                       "[runtime]\n",
                       entry);
    }
    if (good && tb_build_lock(session, lock))
    {
        good = tb_build_runtime_locked(session, entry);
        (void)tb_fs_remove((tb_path_view){lock, tb_str_length(lock)});
    }
    else
    {
        good = false;
    }
    tb_str_free(NULL, about);
    tb_str_free(NULL, lock);
    tb_str_free(NULL, entry);
    tb_str_free(NULL, runtimes);
    tb_str_free(NULL, identity);
    tb_str_free(NULL, root);
    return good;
}

/* ---------------------------------------------------------------------------
 * The program.
 * ------------------------------------------------------------------------- */

bool tb_build_link_program(tb_build_session *session)
{
    char *project = tb_build_join(session->source, TB_BUILD_RUNNER_PROJECT);
    char *build = tb_build_join(session->work, "cmake");
    char *inputs = tb_build_join(session->work, "inputs");
    tb_build_strings configure = {0};
    tb_build_strings_push(&configure, "-S");
    tb_build_strings_push(&configure, project);
    tb_build_strings_push(&configure, "-B");
    tb_build_strings_push(&configure, build);
    tb_build_generator_arguments(session, &configure);
    tb_build_strings_push_owned(
        &configure, tb_fmt_string(NULL, "-DCMAKE_BUILD_TYPE=%s", session->configuration));
    tb_build_strings_push_owned(&configure,
                                tb_fmt_string(NULL, "-DCMAKE_PREFIX_PATH=%s", session->sdk));
    tb_build_strings_push_owned(
        &configure, tb_fmt_string(NULL, "-DTB_RUNNER_BINARY=%s", session->project.binary));
    tb_build_strings_push_owned(&configure, tb_fmt_string(NULL, "-DTB_RUNNER_INPUTS=%s", inputs));
    tb_build_strings_push_owned(&configure,
                                tb_fmt_string(NULL, "-DTB_RUNNER_KEY_FILE=%s",
                                              session->obfuscate ? session->key_file : ""));
    tb_build_host_runner_arguments(session, &configure);
    /* Built clean, two sources and a link: a make that tells time by the
     * second, as macOS's does, would keep an object from a build of the
     * same second, such as one in the other data mode. */
    const char *const compile[] = {"--build", build, "--config", session->configuration,
                                   "--clean-first"};
    tb_build_strings install = {0};
    tb_build_strings_push(&install, "--install");
    tb_build_strings_push(&install, build);
    tb_build_strings_push(&install, "--config");
    tb_build_strings_push(&install, session->configuration);
    tb_build_strings_push(&install, "--prefix");
    tb_build_strings_push(&install, session->dist_folder);
    if (tb_build_host()->strip && !session->options->debug)
    {
        tb_build_strings_push(&install, "--strip");
    }
    const char *cmake = session->toolchain.cmake;
    tb_build_say(session, "Linking %s\n", session->program);
    (void)session->console->flush(session->console->context);
    bool linked =
        tb_build_run_program(session, "configuring the program", cmake,
                             (const char *const *)configure.items, configure.count, NULL) &&
        tb_build_run_program(session, "building the program", cmake, compile,
                             sizeof(compile) / sizeof(char *), NULL) &&
        tb_build_run_program(session, "installing the program", cmake,
                             (const char *const *)install.items, install.count, NULL);
    if (linked)
    {
        char *program = tb_build_join(session->dist_folder, session->program);
        linked = tb_build_host_sign(session, program);
        tb_str_free(NULL, program);
    }
    tb_build_strings_release(&install);
    tb_build_strings_release(&configure);
    tb_str_free(NULL, inputs);
    tb_str_free(NULL, build);
    tb_str_free(NULL, project);
    return linked;
}
