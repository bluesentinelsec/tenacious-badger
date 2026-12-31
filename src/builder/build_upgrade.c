/* A project in C moved to another engine (badger/project_build.h): `badger upgrade`.
 * What there is to move to is asked of the repository, which has every release's
 * version in a small file; the engine itself is fetched by the next build. */
#include "build_native.h"

#include "badger/arena.h"
#include "badger/assert.h"
#include "badger/engine_version.h"
#include "badger/environment.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/json.h"
#include "badger/memory.h"
#include "badger/project.h"
#include "badger/project_build.h"
#include "badger/semver.h"
#include "badger/str.h"
#include "badger/text.h"

#include <stdbool.h>
#include <stddef.h>

/* Where engines are fetched from, as src/project/templates/cmake/badger.cmake has it. */
#define TB_BUILD_REPOSITORY "https://github.com/bluesentinelsec/tenacious-badger"
#define TB_BUILD_REPOSITORY_VARIABLE "BADGER_REPOSITORY"

/* Fetches a file, by CMake, which every project in C has: its address and its place are
 * given with -D. */
static const char tb_build_fetch_script[] =
    "file(DOWNLOAD \"${FROM}\" \"${TO}\" STATUS status TLS_VERIFY ON INACTIVITY_TIMEOUT 60)\n"
    "list(GET status 0 failed)\n"
    "if(failed)\n"
    "    list(GET status 1 reason)\n"
    "    file(REMOVE \"${TO}\")\n"
    "    message(FATAL_ERROR \"${FROM} could not be fetched: ${reason}\")\n"
    "endif()\n";

/* The version of the engine that a release, a commit or `latest` is, from the
 * repository. The caller frees; NULL, said, when there is none, or no network. */
static char *tb_build_fetch_version(const tb_build_session *session, const char *engine)
{
    char *repository = NULL;
    (void)tb_environment_get_string(NULL, TB_BUILD_REPOSITORY_VARIABLE, &repository);
    const char *const root = repository != NULL ? repository : TB_BUILD_REPOSITORY;
    const char *const mark = tb_engine_version_read(engine) == TB_ENGINE_VERSION_RELEASE ? "v" : "";
    char *const directory = tb_build_join(session->directory, TB_BUILD_OWN_DIRECTORY);
    char *const script = tb_build_join(directory, "fetch-version.cmake");
    char *const file = tb_build_join(directory, "fetched-version.txt");
    char *const from = tb_fmt_string(NULL, "-DFROM=%s/raw/%s%s/VERSION", root, mark, engine);
    char *const to = tb_fmt_string(NULL, "-DTO=%s", file);
    const char *const arguments[] = {from, to, "-P", script};
    size_t size = 0;
    uint8_t *bytes = NULL;
    char *version = NULL;

    if (!tb_build_make_directories(directory) ||
        !tb_build_write_file(script, tb_build_fetch_script, sizeof(tb_build_fetch_script) - 1))
    {
        tb_build_error(session, "badger upgrade: error: %s could not be written [output]\n",
                       script);
    }
    else if (tb_build_run_program(session, "asking for badger's version", session->toolchain.cmake,
                                  arguments, sizeof(arguments) / sizeof(arguments[0]), NULL))
    {
        bytes = tb_build_read_file(file, &size);
        const tb_text said = tb_text_trim(
            tb_text_make((const char *)bytes, bytes != NULL ? size : 0), TB_TEXT_WHITESPACE);
        version = tb_fmt_string(NULL, "%.*s", (int)said.length, said.length > 0 ? said.bytes : "");
        if (!tb_semver_is_valid(version))
        {
            tb_build_error(session,
                           "badger upgrade: error: %s does not have a version of badger's "
                           "[engine]\n",
                           from + sizeof("-DFROM=") - 1);
            tb_str_free(NULL, version);
            version = NULL;
        }
    }
    (void)tb_build_remove_tree(file);
    (void)tb_build_remove_tree(script);
    tb_free(bytes);
    tb_str_free(NULL, to);
    tb_str_free(NULL, from);
    tb_str_free(NULL, file);
    tb_str_free(NULL, script);
    tb_str_free(NULL, directory);
    tb_str_free(NULL, repository);
    return version;
}

/* The manifest's text with its "engine" another, and all else as its author wrote it. */
static char *tb_build_name_engine(const char *text, size_t length, const char *engine)
{
    const tb_json_value *root = NULL;
    tb_arena *const arena = tb_arena_create(TB_ARENA_DEFAULT_CHUNK_SIZE);
    size_t begin = 0;
    size_t end = 0;
    char *named = NULL;

    if (tb_json_parse(text, length, NULL, arena, &root, NULL) != TB_JSON_OK)
    {
        /* coverage-off: it was loaded as a manifest before */
        tb_arena_destroy(arena);
        return NULL;
        /* coverage-on */
    }
    const tb_json_value *const value = tb_json_find(root, "engine", sizeof("engine") - 1);
    if (value != NULL)
    {
        begin = tb_json_offset_of(value) + 1;
        end = begin;
        while (text[end] != '"')
        {
            end += text[end] == '\\' ? 2 : 1;
        }
        named = tb_fmt_string(NULL, "%.*s%s%.*s", (int)begin, text, engine, (int)(length - end),
                              text + end);
    }
    else
    {
        begin = tb_json_offset_of(root) + 1;
        named = tb_fmt_string(NULL, "%.*s\n  \"engine\": \"%s\",%.*s", (int)begin, text, engine,
                              (int)(length - begin), text + begin);
    }
    tb_arena_destroy(arena);
    return named;
}

/* Writes the engine in the manifest, in one step. False, said. */
static bool tb_build_write_engine(const tb_build_session *session, const char *engine)
{
    char *const path = tb_build_join(session->directory, TB_PROJECT_FILE_NAME);
    size_t size = 0;
    char *const bytes = (char *)tb_build_read_file(path, &size);
    char *const text = bytes != NULL ? tb_build_name_engine(bytes, size, engine) : NULL;
    const bool written =
        text != NULL && tb_fs_replace_file(TB_LITERAL(tb_path_view){path, tb_str_length(path)},
                                           text, tb_str_length(text)) == TB_FS_OK;
    if (!written)
    {
        tb_build_error(session, "badger upgrade: error: %s could not be written [output]\n", path);
    }
    tb_str_free(NULL, text);
    tb_free(bytes);
    tb_str_free(NULL, path);
    return written;
}

/* Whether what the caller names may be the project's engine; said, when not. */
static bool tb_build_check_named(const tb_build_session *session, const char *engine)
{
    const tb_engine_version kind = tb_engine_version_read(engine);
    if (kind == TB_ENGINE_VERSION_NONE)
    {
        tb_build_error(session,
                       "badger upgrade: error: \"%s\" is not a version of badger: use latest, a "
                       "release such as 0.14.0, a commit's 40 digits, or a directory that begins "
                       "with ./ or ../ [engine]\n",
                       engine);
        return false;
    }
    if (kind != TB_ENGINE_VERSION_DIRECTORY)
    {
        return true;
    }
    char *const directory = tb_build_join(session->directory, engine);
    const bool there = tb_build_is_directory(directory);
    if (!there)
    {
        tb_build_error(session, "badger upgrade: error: %s is not a directory [engine]\n",
                       directory);
    }
    tb_str_free(NULL, directory);
    return there;
}

/* What the project moves to when nobody says, from what it has; NULL, said, for an engine
 * that has no newest. The caller frees `version`, the newest there is. */
static const char *tb_build_newest(const tb_build_session *session, const char *own, char **version)
{
    const tb_engine_version kind = tb_engine_version_read(own);
    if (kind != TB_ENGINE_VERSION_LATEST && kind != TB_ENGINE_VERSION_RELEASE)
    {
        tb_build_error(session,
                       "badger upgrade: error: the project is built with \"%s\", which has no "
                       "newer one: name another with --engine, such as --engine latest "
                       "[engine]\n",
                       own);
        return NULL;
    }
    *version = tb_build_fetch_version(session, TB_ENGINE_VERSION_NEWEST);
    if (*version == NULL)
    {
        return NULL;
    }
    if (kind == TB_ENGINE_VERSION_LATEST)
    {
        return TB_ENGINE_VERSION_NEWEST;
    }
    tb_semver have = TB_SEMVER_INIT;
    tb_semver newest = TB_SEMVER_INIT;
    (void)tb_semver_parse(own, &have, NULL);
    (void)tb_semver_parse(*version, &newest, NULL);
    return tb_semver_compare(&newest, &have) > 0 ? *version : own;
}

/* The version of what was fetched of an engine; empty for nothing. The caller frees. */
static char *tb_build_fetched_version(tb_build_session *session, const char *engine)
{
    if (tb_engine_version_read(engine) == TB_ENGINE_VERSION_DIRECTORY)
    {
        /* It is the user's own, and no copy of badger's. */
        return tb_str_dup(NULL, "");
    }
    char *const engines = tb_build_join(session->directory, TB_BUILD_ENGINES);
    tb_str_free(NULL, session->sdk);
    session->sdk = tb_build_join(engines, engine);
    tb_str_free(NULL, engines);
    return tb_build_engine_version(session);
}

/* Removes what was fetched of an engine, unless it is of the version to keep. False,
 * said. */
static bool tb_build_forget_engine(tb_build_session *session, const char *engine, const char *keep)
{
    char *const had = tb_build_fetched_version(session, engine);
    const bool stays = had[0] == '\0' || (keep != NULL && tb_str_equal(had, keep));
    const bool good = stays || tb_build_remove_tree(session->sdk);

    if (!good)
    {
        tb_build_error(session,
                       "badger upgrade: error: %s could not be removed: is a file in it open? "
                       "[output]\n",
                       session->sdk);
    }
    tb_str_free(NULL, had);
    return good;
}

/* Says what the project is built with from now on. */
static void tb_build_say_moved(const tb_build_session *session, const char *to, const char *version,
                               const char *had, bool same)
{
    const char *const binary = session->project.binary;
    char *said = NULL;

    if (version == NULL)
    {
        said = tb_fmt_string(NULL, "%s is built with the badger in %s\n", binary, to);
    }
    else if (same && (tb_str_equal(had, version) || tb_str_equal(to, version)))
    {
        said = tb_fmt_string(NULL, "%s is built with badger %s already\n", binary, version);
    }
    else
    {
        said = tb_fmt_string(NULL, "%s is built with badger %s from its next build on%s%s\n",
                             binary, version, had[0] != '\0' ? ", in place of " : "", had);
    }
    tb_build_echo(session, said, tb_str_length(said));
    tb_str_free(NULL, said);
}

/* Moves the project from one engine to another, `version` being the other's; NULL for a
 * directory. False, said. */
static bool tb_build_move_engine(tb_build_session *session, const char *own, const char *to,
                                 const char *version)
{
    const bool same = tb_str_equal(own, to);
    char *const had = tb_build_fetched_version(session, own);
    /* What `latest` stood for before goes, and so does an engine left behind. */
    const bool good = (same || tb_build_write_engine(session, to)) &&
                      (same || tb_build_forget_engine(session, own, NULL)) &&
                      tb_build_forget_engine(session, to, version);

    if (good)
    {
        tb_build_say_moved(session, to, version, had, same);
    }
    tb_str_free(NULL, had);
    return good;
}

/* Moves a loaded project to the engine asked for; NULL for the newest. False, said. */
static bool tb_build_upgrade(tb_build_session *session, const char *asked)
{
    const char *const own =
        session->project.engine != NULL ? session->project.engine : TB_ENGINE_VERSION_NEWEST;
    const char *to = asked;
    char *version = NULL;

    if (to == NULL)
    {
        to = tb_build_newest(session, own, &version);
    }
    else if (tb_engine_version_read(to) != TB_ENGINE_VERSION_DIRECTORY)
    {
        /* One that is not there is found out before the manifest names it. */
        version = tb_build_fetch_version(session, to);
        to = version != NULL ? to : NULL;
    }
    const bool good = to != NULL && tb_build_move_engine(session, own, to, version);
    tb_str_free(NULL, version);
    return good;
}

int tb_project_upgrade(const tb_project_build_options *options)
{
    tb_build_native native = TB_ZERO;
    tb_build_session *const session = &native.session;

    TB_ASSERT(options != NULL && options->directory != NULL);
    native.options.directory = options->directory;
    native.options.verbose = options->verbose;
    native.options.console = options->console;
    native.options.color = options->color;
    tb_build_session_begin(session, &native.options);
    session->native = true;
    const bool good = tb_build_load_project(session) &&
                      (options->engine == NULL || tb_build_check_named(session, options->engine)) &&
                      tb_build_find_toolchain(session) &&
                      tb_build_upgrade(session, options->engine);
    tb_build_flush(session);
    tb_build_native_release(&native);
    return good ? TB_BUILD_EXIT_SUCCESS : TB_BUILD_EXIT_FAILURE;
}
