/* badger/script.h, confinement: a project's scripts require one another
 * across its script roots, and nothing else. Every name that could reach
 * past them, or mean something other than what it says, is refused, through
 * require and require_relative alike; and the limits of a state hold. */
#include "badger/test.h"

#include "script_fixture.h"

#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/script.h"
#include "badger/str.h"
#include "badger/vfs.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The project's two roots: its scripts, and the libraries it shares. */
static const char *const confine_roots[] = {"Game/scripts", "Game/shared"};

/* ---------------------------------------------------------------------------
 * Files made as they are asked for, mounted at Game/scripts/gen.
 * ------------------------------------------------------------------------- */

/* The text of the last file opened: each is read whole and closed before
 * the next is opened. */
typedef struct confine_made
{
    char text[128];
} confine_made;

/* What a made file holds, by its name: gen/deep/N requires gen/deep/N+1, and
 * gen/many/N is empty. False for a name it does not make. */
static bool confine_make(const char *name, size_t length, char *text, size_t capacity,
                         uint64_t *size)
{
    char copy[64] = {0};
    if (length >= sizeof(copy))
    {
        return false;
    }
    for (size_t index = 0; index < length; index++)
    {
        copy[index] = name[index];
    }
    if (tb_str_equal(copy, "big.rb"))
    {
        /* Larger than a state reads: never opened, so it holds nothing. */
        text[0] = '\0';
        *size = (uint64_t)TB_SCRIPT_MOST_SOURCE + 1;
        return true;
    }
    unsigned number = 0;
    const char *digits = NULL;
    bool deep = false;
    if (tb_str_starts_with(copy, "deep/") && tb_str_ends_with(copy, ".rb"))
    {
        digits = copy + 5;
        deep = true;
    }
    else if (tb_str_starts_with(copy, "many/") && tb_str_ends_with(copy, ".rb"))
    {
        digits = copy + 5;
    }
    else
    {
        return false;
    }
    for (const char *at = digits; *at != '.'; at++)
    {
        if (*at < '0' || *at > '9' || number > 100000)
        {
            return false;
        }
        number = number * 10 + (unsigned)(*at - '0');
    }
    size_t written = deep ? tb_fmt_buffer(text, capacity, "require(\"gen/deep/%u\")\n", number + 1)
                          : tb_fmt_buffer(text, capacity, "%s", "");
    *size = written;
    return true;
}

static tb_vfs_result confine_open(void *state, const char *name, size_t length,
                                  const tb_allocator *allocator, tb_stream *stream)
{
    confine_made *made = (confine_made *)state;
    uint64_t size = 0;
    if (!confine_make(name, length, made->text, sizeof(made->text), &size))
    {
        return TB_VFS_NOT_FOUND;
    }
    tb_stream_open_memory(made->text, tb_str_length(made->text), allocator, stream);
    return TB_VFS_OK;
}

static tb_vfs_result confine_query(void *state, const char *name, size_t length, tb_vfs_info *info)
{
    confine_made *made = (confine_made *)state;
    uint64_t size = 0;
    if (!confine_make(name, length, made->text, sizeof(made->text), &size))
    {
        return TB_VFS_NOT_FOUND;
    }
    *info = TB_LITERAL(tb_vfs_info){.kind = TB_VFS_FILE, .size = size};
    return TB_VFS_OK;
}

static tb_vfs_result confine_list(void *state, const char *directory, size_t length,
                                  tb_vfs_list_function *function, void *context)
{
    (void)state;
    (void)directory;
    (void)length;
    (void)function;
    (void)context;
    return TB_VFS_NOT_FOUND;
}

static void confine_release(void *state)
{
    tb_free(state);
}

static const tb_vfs_source_functions confine_functions = {confine_open, confine_query, confine_list,
                                                          confine_release};

/* ---------------------------------------------------------------------------
 * A state over the project.
 * ------------------------------------------------------------------------- */

typedef struct confine_fixture
{
    tb_vfs *vfs;
    tb_script *script;
} confine_fixture;

static confine_fixture confine_start(void)
{
    confine_fixture fixture = {tb_vfs_create(NULL), NULL};
    script_fixture_mount(fixture.vfs, "project", "Game");
    static const char point[] = "Game/scripts/gen";
    TB_TEST_REQUIRE_UINT(
        tb_vfs_mount(fixture.vfs, point, sizeof(point) - 1,
                     TB_LITERAL(tb_vfs_source){&confine_functions, TB_NEW(confine_made)}, 1),
        ==, TB_VFS_OK);
    tb_script_config config = TB_SCRIPT_CONFIG_INIT;
    config.vfs = fixture.vfs;
    config.roots = confine_roots;
    config.root_count = 2;
    TB_TEST_REQUIRE_UINT(tb_script_create(&config, &fixture.script), ==, TB_SCRIPT_OK);
    size_t length = 0;
    const char *check = script_fixture_text("support/check.rb", &length);
    TB_TEST_REQUIRE(check != NULL);
    TB_TEST_REQUIRE_UINT(tb_script_eval(fixture.script, "check.rb", check, length), ==,
                         TB_SCRIPT_OK);
    TB_TEST_REQUIRE_UINT(tb_script_require(fixture.script, "attempts"), ==, TB_SCRIPT_OK);
    return fixture;
}

static void confine_stop(confine_fixture *fixture)
{
    tb_script_destroy(fixture->script);
    tb_vfs_destroy(fixture->vfs);
}

static void confine_expect(tb_script *script, const char *check)
{
    tb_script_result result = tb_script_eval(script, "(check)", check, tb_str_length(check));
    if (result != TB_SCRIPT_OK)
    {
        TB_TEST_CONTEXT("%s: %s", check, tb_script_last_error(script)->message);
    }
    TB_TEST_EXPECT_UINT(result, ==, TB_SCRIPT_OK);
}

/* A name as a Ruby string literal: every byte that is not plain ASCII, and
 * every quote and backslash, written as an escape. */
static char *confine_literal(const char *name)
{
    char *literal = tb_str_dup(NULL, "\"");
    for (const unsigned char *at = (const unsigned char *)name; *at != '\0'; at++)
    {
        char piece[16] = {0};
        if (*at < 0x20 || *at >= 0x7f || *at == '"' || *at == '\\' || *at == '#')
        {
            (void)tb_fmt_buffer(piece, sizeof(piece), "\\x%02x", (unsigned)*at);
        }
        else
        {
            piece[0] = (char)*at;
        }
        char *longer = tb_str_cat(NULL, literal, piece);
        tb_str_free(NULL, literal);
        literal = longer;
    }
    char *closed = tb_str_cat(NULL, literal, "\"");
    tb_str_free(NULL, literal);
    return closed;
}

/* Expects a name refused from C and from Ruby, by require and by
 * require_relative, with the reason in each message. */
static void confine_refused(tb_script *script, const char *name, tb_script_result result,
                            const char *reason)
{
    TB_TEST_CONTEXT("name: %s", name);
    TB_TEST_EXPECT_UINT(tb_script_require(script, name), ==, result);
    const tb_script_error *error = tb_script_last_error(script);
    TB_TEST_EXPECT_STRING(error->class_name, ==, "LoadError");
    if (tb_str_find(error->message, 0, TB_STR_END, reason) == TB_STR_NOT_FOUND)
    {
        TB_TEST_CONTEXT("message: %s", error->message);
    }
    TB_TEST_EXPECT(tb_str_find(error->message, 0, TB_STR_END, reason) != TB_STR_NOT_FOUND);
    char *literal = confine_literal(name);
    static const char *const ways[] = {"required", "relative"};
    for (size_t way = 0; way < 2; way++)
    {
        char *check = tb_fmt_string(NULL,
                                    "message = Attempts.%s(%s)\n"
                                    "Check.that(message != nil, \"refused\")\n"
                                    "Check.that(message.include?(\"%s\"), message)",
                                    ways[way], literal, reason);
        confine_expect(script, check);
        tb_str_free(NULL, check);
    }
    tb_str_free(NULL, literal);
}

/* ---------------------------------------------------------------------------
 * Cases.
 * ------------------------------------------------------------------------- */

/* A project's scripts require libraries nested in both its roots, each once,
 * by require from the roots and by require_relative beside themselves. */
TB_TEST(script_confine, a_project_requires_across_its_roots)
{
    confine_fixture fixture = confine_start();
    TB_TEST_EXPECT_UINT(tb_script_require(fixture.script, "main"), ==, TB_SCRIPT_OK);
    confine_expect(fixture.script,
                   "Check.that($loaded == [:vector, :fighter, :formation, :wedge, :main], "
                   "$loaded.inspect)");
    confine_expect(fixture.script, "fighter = Fighter.new\nCheck.that(fighter.speed == 5, "
                                   "\"speed\")");
    confine_expect(fixture.script, "wedge = Wedge.new\nCheck.that(wedge.size == 3, \"size\")");
    /* Required again, by any name of the same file, it does not run again. */
    confine_expect(fixture.script,
                   "Check.that(Attempts.required(\"lib/math/vector.rb\") == nil, \"again\")");
    confine_expect(
        fixture.script,
        "Check.that(Attempts.relative(\"lib/./math/../math/vector\") == nil, \"again\")");
    confine_expect(fixture.script, "Check.that($loaded.length == 5, \"once\")");
    confine_stop(&fixture);
}

/* A name that is absolute, holds a control character, a backslash or a
 * colon, names a device Windows keeps, ends a component with a dot or a
 * space, has an empty component, or is too long, is refused before the VFS
 * is asked. */
TB_TEST(script_confine, names_that_mean_something_else_are_refused)
{
    static const struct
    {
        const char *name;
        const char *reason;
    } cases[] = {
        {"", "an empty name"},
        {"/etc/passwd", "an absolute name"},
        {"/Game/scripts/main", "an absolute name"},
        {"lib\x01vector", "a control character"},
        {"lib\x7fvector", "a control character"},
        {"lib\nvector", "a control character"},
        {"lib\\math\\vector", "a backslash"},
        {"\\\\server\\share\\x", "a backslash"},
        {"\\\\.\\PhysicalDrive0", "a backslash"},
        {"C:/Windows/win.ini", "a colon"},
        {"C:secret", "a colon"},
        {"lib/math/vector.rb:stream", "a colon"},
        {"con", "a device"},
        {"CON.rb", "a device"},
        {"lib/nul", "a device"},
        {"aux.txt", "a device"},
        {"com1", "a device"},
        {"LPT9.rb", "a device"},
        {"conin$", "a device"},
        {"lib/math/vector.", "ends with a dot or a space"},
        {"lib /math/vector", "ends with a dot or a space"},
        {"lib//math/vector", "an empty component"},
        {"lib/", "an empty component"},
        {"..", "a name of a directory"},
        {"lib/math/.", "a name of a directory"},
    };
    confine_fixture fixture = confine_start();
    for (size_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index++)
    {
        confine_refused(fixture.script, cases[index].name, TB_SCRIPT_INVALID, cases[index].reason);
    }
    char *long_name = (char *)tb_calloc(TB_SCRIPT_MOST_NAME + 2, 1);
    for (size_t index = 0; index < TB_SCRIPT_MOST_NAME + 1; index++)
    {
        long_name[index] = 'a';
    }
    confine_refused(fixture.script, long_name, TB_SCRIPT_INVALID, "longer than");
    tb_free(long_name);
    /* A NUL is refused by Ruby itself, before the engine reads the name. */
    TB_TEST_EXPECT_UINT(
        tb_script_eval(fixture.script, "(nul)", "Attempts.required(\"a\\x00b\")", 29), ==,
        TB_SCRIPT_RAISED);
    TB_TEST_EXPECT_STRING(tb_script_last_error(fixture.script)->class_name, ==, "ArgumentError");
    confine_stop(&fixture);
}

/* No name reaches past the root it starts from: not by .., not into the other
 * root, not into the engine's content or another plugin's files, and not out
 * of the VFS; and the files outside the roots never run. */
TB_TEST(script_confine, names_that_climb_out_of_a_root_are_refused)
{
    static const char *const climbing[] = {
        "../engine/secret",        "../plugins/other/tool",           "../shared/formation",
        "lib/../../engine/secret", "lib/math/../../../engine/secret", "../../Game/engine/secret",
        "../../../../../outside",
    };
    confine_fixture fixture = confine_start();
    for (size_t index = 0; index < sizeof(climbing) / sizeof(climbing[0]); index++)
    {
        confine_refused(fixture.script, climbing[index], TB_SCRIPT_INVALID, "climbs out");
    }
    /* Names of the roots find nothing outside them. */
    TB_TEST_EXPECT_UINT(tb_script_require(fixture.script, "engine/secret"), ==,
                        TB_SCRIPT_NOT_FOUND);
    TB_TEST_EXPECT_UINT(tb_script_require(fixture.script, "secret"), ==, TB_SCRIPT_NOT_FOUND);
    TB_TEST_EXPECT_STRING(tb_script_last_error(fixture.script)->file, ==, "Game/scripts/secret.rb");
    confine_expect(fixture.script, "Check.that($secret == nil, \"the engine's file ran\")");
    confine_expect(fixture.script, "Check.that($tool == nil, \"another plugin's file ran\")");
    confine_stop(&fixture);
}

/* A name that differs only by case from a file the state has loaded is
 * refused: where the system folds case, it is the same file, and would run
 * twice. */
TB_TEST(script_confine, names_that_differ_only_by_case_are_refused)
{
    confine_fixture fixture = confine_start();
    confine_expect(fixture.script, "$loaded = []");
    TB_TEST_EXPECT_UINT(tb_script_require(fixture.script, "lib/math/vector"), ==, TB_SCRIPT_OK);
    confine_refused(fixture.script, "lib/Math/Vector", TB_SCRIPT_INVALID, "differs only by case");
    confine_refused(fixture.script, "LIB/MATH/VECTOR", TB_SCRIPT_INVALID, "differs only by case");
    confine_refused(fixture.script, "Attempts", TB_SCRIPT_INVALID, "differs only by case");
    confine_stop(&fixture);
}

/* A script larger than a state reads, requires nested deeper than it allows,
 * and more files than it loads, are each a LoadError that says which. */
TB_TEST(script_confine, the_limits_of_a_state_hold)
{
    confine_fixture fixture = confine_start();
    TB_TEST_EXPECT_UINT(tb_script_require(fixture.script, "gen/big"), ==, TB_SCRIPT_LIMIT);
    TB_TEST_EXPECT(tb_str_find(tb_script_last_error(fixture.script)->message, 0, TB_STR_END,
                               "larger than") != TB_STR_NOT_FOUND);

    TB_TEST_EXPECT_UINT(tb_script_require(fixture.script, "gen/deep/0"), ==, TB_SCRIPT_RAISED);
    TB_TEST_EXPECT_STRING(tb_script_last_error(fixture.script)->class_name, ==, "LoadError");
    TB_TEST_EXPECT(tb_str_find(tb_script_last_error(fixture.script)->message, 0, TB_STR_END,
                               "nested deeper") != TB_STR_NOT_FOUND);

    confine_expect(fixture.script, "index = 0\n"
                                   "$limit = nil\n"
                                   "while $limit == nil && index < 5000\n"
                                   "  name = \"gen/many/#{index}\"\n"
                                   "  begin\n"
                                   "    require(name)\n"
                                   "  rescue LoadError => error\n"
                                   "    $limit = error.message\n"
                                   "  end\n"
                                   "  index = index + 1\n"
                                   "end\n"
                                   "Check.that($limit != nil, \"no limit\")\n"
                                   "Check.that($limit.include?(\"more files\"), $limit)");
    TB_TEST_EXPECT_UINT(tb_script_require(fixture.script, "gen/many/4999"), ==, TB_SCRIPT_LIMIT);
    confine_stop(&fixture);
}

/* Roots are names of the VFS, at most TB_SCRIPT_MOST_ROOTS of them; none may
 * be absolute, end with a slash, climb, or hold what a name may not. No
 * roots at all is one root: the whole VFS. */
TB_TEST(script_confine, roots_are_names_of_the_vfs)
{
    tb_vfs *vfs = tb_vfs_create(NULL);
    tb_script_config config = TB_SCRIPT_CONFIG_INIT;
    config.vfs = vfs;
    static const char *const bad[] = {"/Game",         "Game/",   "Game/../x", "Game/./scripts",
                                      "Game\\scripts", "C:/Game", "con",       "Game//x"};
    tb_script *script = NULL;
    for (size_t index = 0; index < sizeof(bad) / sizeof(bad[0]); index++)
    {
        const char *roots[1] = {bad[index]};
        config.roots = roots;
        config.root_count = 1;
        TB_TEST_CONTEXT("root: %s", bad[index]);
        TB_TEST_EXPECT_UINT(tb_script_create(&config, &script), ==, TB_SCRIPT_INVALID);
        TB_TEST_EXPECT(script == NULL);
    }
    const char *missing[1] = {NULL};
    config.roots = missing;
    TB_TEST_EXPECT_UINT(tb_script_create(&config, &script), ==, TB_SCRIPT_INVALID);
    config.roots = NULL;
    TB_TEST_EXPECT_UINT(tb_script_create(&config, &script), ==, TB_SCRIPT_INVALID);
    const char *many[TB_SCRIPT_MOST_ROOTS + 1] = {0};
    for (size_t index = 0; index < TB_SCRIPT_MOST_ROOTS + 1; index++)
    {
        many[index] = "Game";
    }
    config.roots = many;
    config.root_count = TB_SCRIPT_MOST_ROOTS + 1;
    TB_TEST_EXPECT_UINT(tb_script_create(&config, &script), ==, TB_SCRIPT_INVALID);

    /* The whole VFS: a name finds its file wherever it is. */
    script_fixture_mount(vfs, "project", "Game");
    config.roots = NULL;
    config.root_count = 0;
    TB_TEST_REQUIRE_UINT(tb_script_create(&config, &script), ==, TB_SCRIPT_OK);
    TB_TEST_EXPECT_UINT(tb_script_require(script, "Game/engine/secret"), ==, TB_SCRIPT_OK);
    TB_TEST_EXPECT_UINT(tb_script_require(script, "../x"), ==, TB_SCRIPT_INVALID);
    TB_TEST_EXPECT_STRING(tb_script_result_name(TB_SCRIPT_LIMIT), ==, "limit");
    tb_script_destroy(script);
    tb_vfs_destroy(vfs);
}
