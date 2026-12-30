/* Native modules loaded while the program runs: the fixture of
 * module_test.c, built from the same source as a shared library by
 * badger_add_module(... SHARED), loaded from beside this executable and
 * from its absolute path. This program links the shared runtime, as the
 * module does, so the two share one.
 *
 * The build names the fixture's shared library in TB_MODULE_FIXTURE_FILE,
 * its file name beside this executable; and in TB_MODULE_PLAIN_LIBRARY_FILE
 * a shared library that is no module. */
#include "badger/app.h"
#include "badger/file.h"
#include "badger/fs.h"
#include "badger/module.h"
#include "badger/path.h"
#include "badger/str.h"

#include "badger/test.h"

#ifndef TB_MODULE_FIXTURE_FILE
#error "The build names the fixture module's file in TB_MODULE_FIXTURE_FILE"
#endif

#define FIXTURE_NAME "badger.test/fixture"
#define FIXTURE_PROFILE "fixture_kiosk"

/* The fixture linked into this program. */
TB_MODULE_DECLARE(fixture);

/* Whether a sentence holds some words. */
static bool mentions(const char *sentence, const char *words)
{
    return tb_str_find(sentence, 0, TB_STR_END, words) != TB_STR_NOT_FOUND;
}

/* A registry of modules, lent a registry of profiles and a counter. */
typedef struct module_case
{
    tb_app_profiles *profiles;
    int loads;
    tb_module_registry *modules;
} module_case;

static void open_case(module_case *made)
{
    made->profiles = tb_app_profiles_create();
    made->loads = 0;
    made->modules = tb_module_registry_create(
        TB_TEMPORARY(tb_module_host, .user = &made->loads, .profiles = made->profiles));
}

static void close_case(module_case *made)
{
    tb_module_registry_destroy(made->modules);
    tb_app_profiles_destroy(made->profiles);
}

/* The fixture's absolute path, in the system's syntax: beside this
 * executable. */
static bool fixture_path(char *path, size_t capacity)
{
    char directory[4096] = {0};
    size_t required = 0;

    return tb_fs_get_location(TB_FS_EXECUTABLE, directory, sizeof(directory), &required) ==
               TB_FS_OK &&
           tb_path_join(tb_fs_native_style(),
                        TB_LITERAL(tb_path_view){directory, tb_str_length(directory)},
                        TB_LITERAL(tb_path_view){TB_MODULE_FIXTURE_FILE,
                                                 tb_str_length(TB_MODULE_FIXTURE_FILE)},
                        path, capacity, &required) == TB_PATH_OK;
}

/* The same source, built as a shared library, is loaded while the program
 * runs, from beside the executable and from its absolute path: the same
 * contract, the same profile added, and the library closed when it is
 * unloaded, so that it loads again. */
TB_TEST(module_shared, the_same_module_is_loaded_from_its_shared_library)
{
    module_case made = {0};
    tb_module_error error = TB_MODULE_ERROR_INIT;

    open_case(&made);
    TB_TEST_EXPECT_UINT(tb_module_registry_load(made.modules, TB_MODULE_FIXTURE_FILE,
                                                TB_LIBRARY_SEARCH_APPLICATION, &error),
                        ==, TB_MODULE_OK);
    TB_TEST_CONTEXT("%s", error.message);
    TB_TEST_REQUIRE_UINT(tb_module_registry_count(made.modules), ==, 1);
    const tb_module *const module = tb_module_registry_find(made.modules, FIXTURE_NAME);
    TB_TEST_REQUIRE_POINTER(module, !=, NULL);
    /* Its descriptor is the library's own, not the one linked in. */
    TB_TEST_EXPECT_POINTER(module, !=, tb_module_fixture());
    TB_TEST_EXPECT_STRING(module->version, ==, "1.2.0");
    TB_TEST_EXPECT(tb_module_registry_is_dynamic(made.modules, FIXTURE_NAME));
    TB_TEST_EXPECT_INT(made.loads, ==, 1);
    const tb_app_profile *const kiosk = tb_app_profiles_find(made.profiles, FIXTURE_PROFILE);
    TB_TEST_REQUIRE_POINTER(kiosk, !=, NULL);
    TB_TEST_EXPECT_UINT(kiosk->policy.design_height, ==, 1920);

    /* Unloaded, what it added is gone before its library is. */
    TB_TEST_EXPECT_UINT(tb_module_registry_unload(made.modules, FIXTURE_NAME, &error), ==,
                        TB_MODULE_OK);
    TB_TEST_EXPECT_INT(made.loads, ==, 0);
    TB_TEST_EXPECT_POINTER(tb_app_profiles_find(made.profiles, FIXTURE_PROFILE), ==, NULL);

    /* Loaded again, by its path this time. */
    char path[4096] = {0};
    TB_TEST_REQUIRE(fixture_path(path, sizeof(path)));
    TB_TEST_EXPECT_UINT(tb_module_registry_load(made.modules, path, TB_LIBRARY_SEARCH_PATH, &error),
                        ==, TB_MODULE_OK);
    TB_TEST_CONTEXT("%s", error.message);
    TB_TEST_EXPECT_INT(made.loads, ==, 1);
    TB_TEST_EXPECT_POINTER(tb_app_profiles_find(made.profiles, FIXTURE_PROFILE), !=, NULL);
    /* Read again from its file, it is the same module, and the only one. */
    for (int round = 0; round < 2; round++)
    {
        TB_TEST_EXPECT_UINT(tb_module_registry_reload(made.modules, FIXTURE_NAME, &error), ==,
                            TB_MODULE_OK);
        TB_TEST_CONTEXT("%s", error.message);
        TB_TEST_EXPECT_INT(made.loads, ==, 1);
        TB_TEST_EXPECT_UINT(tb_module_registry_count(made.modules), ==, 1);
        TB_TEST_EXPECT(tb_module_registry_is_dynamic(made.modules, FIXTURE_NAME));
        TB_TEST_EXPECT_POINTER(tb_app_profiles_find(made.profiles, FIXTURE_PROFILE), !=, NULL);
    }
    /* A module its host still uses stays, with its library: what it added
     * is still code that can be called. */
    made.loads = -1;
    TB_TEST_EXPECT_UINT(tb_module_registry_unload(made.modules, FIXTURE_NAME, &error), ==,
                        TB_MODULE_BUSY);
    TB_TEST_EXPECT(mentions(error.message, "still uses its profile"));
    const tb_app_profile *const kept = tb_app_profiles_find(made.profiles, FIXTURE_PROFILE);
    TB_TEST_REQUIRE_POINTER(kept, !=, NULL);
    TB_TEST_EXPECT_STRING(kept->title, ==, "Kiosk");
    made.loads = 1;
    /* Destroying the registry unloads what it holds. */
    TB_TEST_EXPECT_UINT(tb_module_registry_destroy(made.modules), ==, 0);
    made.modules = NULL;
    TB_TEST_EXPECT_INT(made.loads, ==, 0);
    TB_TEST_EXPECT_POINTER(tb_app_profiles_find(made.profiles, FIXTURE_PROFILE), ==, NULL);
    close_case(&made);
}

/* A name is in a registry once, whichever way each module came: the one
 * loaded second is refused before its load is called, and its library
 * closed. */
TB_TEST(module_shared, a_name_is_taken_once_whichever_way_it_came)
{
    module_case made = {0};
    tb_module_error error = TB_MODULE_ERROR_INIT;

    open_case(&made);
    TB_TEST_REQUIRE_UINT(tb_module_registry_add(made.modules, tb_module_fixture(), NULL), ==,
                         TB_MODULE_OK);
    TB_TEST_EXPECT_UINT(tb_module_registry_load(made.modules, TB_MODULE_FIXTURE_FILE,
                                                TB_LIBRARY_SEARCH_APPLICATION, &error),
                        ==, TB_MODULE_DUPLICATE);
    TB_TEST_EXPECT(mentions(error.message, FIXTURE_NAME));
    TB_TEST_EXPECT(mentions(error.message, "already"));
    TB_TEST_EXPECT_INT(made.loads, ==, 1);
    TB_TEST_EXPECT_UINT(tb_module_registry_count(made.modules), ==, 1);
    TB_TEST_EXPECT(!tb_module_registry_is_dynamic(made.modules, FIXTURE_NAME));
    close_case(&made);
}

/* A module loaded from its library that refuses to load is not kept, and
 * its library is closed: here, its profile's name is taken. */
TB_TEST(module_shared, a_loaded_module_that_refuses_is_not_kept)
{
    module_case made = {0};
    tb_module_error error = TB_MODULE_ERROR_INIT;
    tb_app_profile taken = *tb_app_profile_desktop();

    open_case(&made);
    taken.name = FIXTURE_PROFILE;
    TB_TEST_REQUIRE(tb_app_profiles_add(made.profiles, &taken));
    TB_TEST_EXPECT_UINT(tb_module_registry_load(made.modules, TB_MODULE_FIXTURE_FILE,
                                                TB_LIBRARY_SEARCH_APPLICATION, &error),
                        ==, TB_MODULE_REFUSED);
    TB_TEST_EXPECT(mentions(error.message, "registered already"));
    TB_TEST_EXPECT_UINT(tb_module_registry_count(made.modules), ==, 0);
    TB_TEST_EXPECT_INT(made.loads, ==, 0);
    TB_TEST_EXPECT_POINTER(tb_app_profiles_find(made.profiles, FIXTURE_PROFILE), ==, &taken);
    close_case(&made);
}

/* A library is a module only by its entry; one that is not there is not
 * loaded; and a module is never looked for among the system's libraries. */
TB_TEST(module_shared, a_library_that_is_no_module_is_not_loaded)
{
    module_case made = {0};
    tb_module_error error = TB_MODULE_ERROR_INIT;

    open_case(&made);
    TB_TEST_EXPECT_UINT(tb_module_registry_load(made.modules, TB_MODULE_PLAIN_LIBRARY_FILE,
                                                TB_LIBRARY_SEARCH_APPLICATION, &error),
                        ==, TB_MODULE_ENTRY_MISSING);
    TB_TEST_EXPECT(mentions(error.message, "tb_module_entry"));
    TB_TEST_EXPECT(mentions(error.message, "badger_add_module"));
    TB_TEST_EXPECT_UINT(tb_module_registry_load(made.modules, "tb_no_such_module.library",
                                                TB_LIBRARY_SEARCH_APPLICATION, &error),
                        ==, TB_MODULE_UNAVAILABLE);
    TB_TEST_EXPECT(mentions(error.message, "tb_no_such_module.library"));
    TB_TEST_EXPECT_UINT(tb_module_registry_load(made.modules, TB_MODULE_FIXTURE_FILE,
                                                TB_LIBRARY_SEARCH_SYSTEM, &error),
                        ==, TB_MODULE_INVALID);
    TB_TEST_EXPECT(mentions(error.message, "never from the system"));
    TB_TEST_EXPECT_UINT(tb_module_registry_load(made.modules, TB_MODULE_FIXTURE_FILE,
                                                TB_LIBRARY_SEARCH_SYSTEM, NULL),
                        ==, TB_MODULE_INVALID);
    TB_TEST_EXPECT_UINT(tb_module_registry_count(made.modules), ==, 0);
    TB_TEST_EXPECT_INT(made.loads, ==, 0);
    close_case(&made);
}
