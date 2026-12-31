/* The engine a project in C is built with (build_native.h): which it is, where it is,
 * and its files. The project's own cmake/badger.cmake fetches it as CMake configures,
 * so that a build without badger has the same one. */
#include "build_native.h"

#include "badger/engine_version.h"
#include "badger/environment.h"
#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/str.h"
#include "badger/text.h"

#include <stdbool.h>
#include <stddef.h>

/* Names the engine of every build, over the project's own. */
#define TB_BUILD_ENGINE_VARIABLE "BADGER_ENGINE"
/* What an installed engine has, and its source does not. */
#define TB_BUILD_ENGINE_PACKAGE "lib/cmake/TenaciousBadger/TenaciousBadgerConfig.cmake"
/* What says the version of an installed engine, and how; its source has a file with
 * nothing else. */
#define TB_BUILD_ENGINE_HEADER "include/badger/version.h"
#define TB_BUILD_ENGINE_DEFINE "#define TB_VERSION_RELEASE \""
#define TB_BUILD_ENGINE_VERSION_FILE "VERSION"

/* An engine named by its directory: absolute, with slashes, which CMake reads on every
 * system. */
static char *tb_build_engine_directory(const tb_build_session *session, const char *named)
{
    char *const path = tb_build_is_absolute(named) ? tb_str_dup(NULL, named)
                                                   : tb_build_join(session->directory, named);
    for (size_t index = 0; path[index] != '\0'; index++)
    {
        path[index] = path[index] == '\\' ? '/' : path[index];
    }
    return path;
}

bool tb_build_choose_engine(tb_build_native *native, const char *named)
{
    tb_build_session *const session = &native->session;
    const char *const own =
        session->project.engine != NULL ? session->project.engine : TB_ENGINE_VERSION_NEWEST;
    char *from_environment = NULL;
    bool good = true;

    (void)tb_environment_get_string(NULL, TB_BUILD_ENGINE_VARIABLE, &from_environment);
    if (named == NULL && from_environment != NULL && from_environment[0] != '\0')
    {
        named = from_environment;
    }
    const char *const chosen = named != NULL ? named : own;
    native->engine_is_other = !tb_str_equal(chosen, own);
    const tb_engine_version kind = tb_engine_version_read(chosen);
    if (kind != TB_ENGINE_VERSION_NONE && kind != TB_ENGINE_VERSION_DIRECTORY)
    {
        native->engine = tb_str_dup(NULL, chosen);
        char *const engines = tb_build_join(session->directory, TB_BUILD_ENGINES);
        session->sdk = tb_build_join(engines, chosen);
        tb_str_free(NULL, engines);
    }
    else
    {
        native->engine = tb_build_engine_directory(session, chosen);
        native->engine_is_directory = true;
        session->sdk = tb_str_dup(NULL, native->engine);
        good = tb_build_is_directory(native->engine);
    }
    if (!good)
    {
        tb_build_error(session,
                       "badger build: error: the engine is \"%s\", which is no release, such as "
                       "0.14.0, nor latest, nor a directory that has one [engine]\n",
                       chosen);
    }
    tb_str_free(NULL, from_environment);
    return good;
}

bool tb_build_engine_is_installed(const tb_build_session *session)
{
    char *const package = tb_build_join(session->sdk, TB_BUILD_ENGINE_PACKAGE);
    const bool installed = tb_build_is_file(package);
    tb_str_free(NULL, package);
    return installed;
}

char *tb_build_engine_file(const tb_build_session *session, const char *installed,
                           const char *source)
{
    return tb_build_join(session->sdk, tb_build_engine_is_installed(session) ? installed : source);
}

char *tb_build_engine_version(const tb_build_session *session)
{
    char *const path =
        tb_build_engine_file(session, TB_BUILD_ENGINE_HEADER, TB_BUILD_ENGINE_VERSION_FILE);
    size_t size = 0;
    char *const bytes = (char *)tb_build_read_file(path, &size);
    tb_text version = tb_text_make(bytes, bytes != NULL ? size : 0);

    if (tb_build_engine_is_installed(session))
    {
        const size_t define =
            tb_text_find(version, 0, TB_TEXT_END, TB_TEXT(TB_BUILD_ENGINE_DEFINE));
        const size_t start = define + sizeof(TB_BUILD_ENGINE_DEFINE) - 1;
        const size_t end = define == TB_TEXT_NOT_FOUND
                               ? TB_TEXT_NOT_FOUND
                               : tb_text_find_char(version, start, TB_TEXT_END, '"');
        version = end == TB_TEXT_NOT_FOUND ? tb_text_make(NULL, 0)
                                           : tb_text_make(version.bytes + start, end - start);
    }
    version = tb_text_trim(version, TB_TEXT_WHITESPACE);
    char *const copy =
        tb_fmt_string(NULL, "%.*s", (int)version.length, version.length > 0 ? version.bytes : "");
    tb_free(bytes);
    tb_str_free(NULL, path);
    return copy;
}

bool tb_build_engine_licenses(const tb_build_session *session, tb_build_strings *licenses)
{
    const bool installed = tb_build_engine_is_installed(session);
    const char *const inside = installed ? "licenses" : "resources/fonts/licenses";
    char *const directory = tb_build_join(session->sdk, inside);
    tb_build_strings files = {0};
    size_t links = 0;
    const bool listed = tb_build_list_files(directory, NULL, &files, &links);

    for (size_t index = 0; index < files.count; index++)
    {
        tb_build_strings_push_owned(licenses,
                                    tb_fmt_string(NULL, "%s/%s", inside, files.items[index]));
    }
    if (!installed)
    {
        tb_build_strings_push(licenses, "resources/fonts/README.md");
        tb_build_strings_push(licenses, "src/mruby/LICENSE");
    }
    tb_build_strings_release(&files);
    tb_str_free(NULL, directory);
    return listed;
}

char *tb_build_engine_identity(const tb_build_native *native)
{
    const tb_build_session *const session = &native->session;
    /* In an archive of the source, git wrote the commit it is of. */
    char *const version =
        tb_build_engine_file(session, TB_BUILD_ENGINE_HEADER, TB_BUILD_ENGINE_VERSION_FILE);
    char *const commit =
        tb_build_engine_file(session, TB_BUILD_ENGINE_HEADER, "cmake/source-commit.txt");
    size_t version_size = 0;
    size_t commit_size = 0;
    uint8_t *const version_bytes = tb_build_read_file(version, &version_size);
    uint8_t *const commit_bytes = tb_build_read_file(commit, &commit_size);
    char *const identity = tb_fmt_string(
        NULL, "%.*s%.*s", (int)version_size, version_bytes != NULL ? (char *)version_bytes : "",
        (int)commit_size, commit_bytes != NULL ? (char *)commit_bytes : "");

    tb_free(commit_bytes);
    tb_free(version_bytes);
    tb_str_free(NULL, commit);
    tb_str_free(NULL, version);
    return identity;
}
