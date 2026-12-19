/* Native modules: a fixture linked into this program, taken by a registry
 * by its descriptor; what it adds seen through the registry its host lends
 * it; unloaded and taken again; and each descriptor a registry refuses,
 * with what it says. The same fixture loaded from its shared library is in
 * module_shared_test.c. */
#include "badger/app.h"
#include "badger/module.h"
#include "badger/str.h"

#include "tb_test.h"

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
        &(tb_module_host){.user = &made->loads, .profiles = made->profiles});
}

static void close_case(module_case *made)
{
    tb_module_registry_destroy(made->modules);
    tb_app_profiles_destroy(made->profiles);
}

/* The runtime names itself by one address, every time. */
TB_TEST(module_registry, the_runtime_has_one_name)
{
    TB_TEST_EXPECT_POINTER(tb_module_runtime(), !=, NULL);
    TB_TEST_EXPECT_POINTER(tb_module_runtime(), ==, tb_module_runtime());
    TB_TEST_EXPECT_POINTER(tb_module_fixture()->runtime(), ==, tb_module_runtime());
}

/* A module linked in is taken by its descriptor: checked, loaded, and
 * listed; what it added is in the registry it was lent; and unloading it
 * takes that away again. */
TB_TEST(module_registry, a_module_linked_in_adds_what_it_brings_and_takes_it_away)
{
    module_case made = {0};
    tb_module_error error = {TB_MODULE_REFUSED, "untouched"};
    const size_t engine = 6;

    open_case(&made);
    TB_TEST_EXPECT_UINT(tb_module_registry_count(made.modules), ==, 0);
    TB_TEST_EXPECT_UINT(tb_module_registry_add(made.modules, tb_module_fixture(), &error), ==,
                        TB_MODULE_OK);
    TB_TEST_EXPECT_UINT(error.result, ==, TB_MODULE_OK);
    TB_TEST_EXPECT_STRING(error.message, ==, "");
    TB_TEST_EXPECT_INT(made.loads, ==, 1);
    TB_TEST_EXPECT_UINT(tb_module_registry_count(made.modules), ==, 1);
    const tb_module *const module = tb_module_registry_at(made.modules, 0);
    TB_TEST_REQUIRE_POINTER(module, !=, NULL);
    TB_TEST_EXPECT_POINTER(module, ==, tb_module_fixture());
    TB_TEST_EXPECT_POINTER(tb_module_registry_find(made.modules, FIXTURE_NAME), ==, module);
    TB_TEST_EXPECT_POINTER(tb_module_registry_at(made.modules, 1), ==, NULL);
    TB_TEST_EXPECT_POINTER(tb_module_registry_find(made.modules, "weather"), ==, NULL);
    TB_TEST_EXPECT_UINT(module->abi, ==, TB_ABI_VERSION);
    TB_TEST_EXPECT_STRING(module->name, ==, FIXTURE_NAME);
    TB_TEST_EXPECT_STRING(module->version, ==, "1.2.0");
    TB_TEST_EXPECT(!tb_module_registry_is_dynamic(made.modules, FIXTURE_NAME));
    TB_TEST_EXPECT(!tb_module_registry_is_dynamic(made.modules, "weather"));
    /* The profile it brings is found by its name, after the engine's. */
    const tb_app_profile *const kiosk = tb_app_profiles_find(made.profiles, FIXTURE_PROFILE);
    TB_TEST_REQUIRE_POINTER(kiosk, !=, NULL);
    TB_TEST_EXPECT_UINT(kiosk->version, ==, 3);
    TB_TEST_EXPECT_UINT(tb_app_profiles_count(made.profiles), ==, engine + 1);

    TB_TEST_EXPECT_UINT(tb_module_registry_unload(made.modules, FIXTURE_NAME), ==, TB_MODULE_OK);
    TB_TEST_EXPECT_INT(made.loads, ==, 0);
    TB_TEST_EXPECT_UINT(tb_module_registry_count(made.modules), ==, 0);
    TB_TEST_EXPECT_POINTER(tb_app_profiles_find(made.profiles, FIXTURE_PROFILE), ==, NULL);
    TB_TEST_EXPECT_UINT(tb_module_registry_unload(made.modules, FIXTURE_NAME), ==,
                        TB_MODULE_NOT_FOUND);
    /* And it is taken again. */
    TB_TEST_EXPECT_UINT(tb_module_registry_add(made.modules, tb_module_fixture(), NULL), ==,
                        TB_MODULE_OK);
    TB_TEST_EXPECT_POINTER(tb_app_profiles_find(made.profiles, FIXTURE_PROFILE), !=, NULL);
    close_case(&made);
}

/* A name is in a registry once: the second of it is refused before its load
 * is called. */
TB_TEST(module_registry, a_name_is_taken_once)
{
    module_case made = {0};
    tb_module_error error = TB_MODULE_ERROR_INIT;

    open_case(&made);
    TB_TEST_REQUIRE_UINT(tb_module_registry_add(made.modules, tb_module_fixture(), NULL), ==,
                         TB_MODULE_OK);
    TB_TEST_EXPECT_UINT(tb_module_registry_add(made.modules, tb_module_fixture(), &error), ==,
                        TB_MODULE_DUPLICATE);
    TB_TEST_EXPECT_UINT(error.result, ==, TB_MODULE_DUPLICATE);
    TB_TEST_EXPECT(mentions(error.message, FIXTURE_NAME));
    TB_TEST_EXPECT(mentions(error.message, "already"));
    TB_TEST_EXPECT_INT(made.loads, ==, 1);
    TB_TEST_EXPECT_UINT(tb_module_registry_count(made.modules), ==, 1);
    close_case(&made);
}

/* A module that refuses to load says why, and is not kept: here, one that
 * needs a registry its host did not lend, and one whose profile's name is
 * taken. */
TB_TEST(module_registry, a_module_that_refuses_to_load_says_why_and_is_not_kept)
{
    module_case made = {0};
    tb_module_error error = TB_MODULE_ERROR_INIT;
    tb_module_registry *const bare = tb_module_registry_create(NULL);
    tb_app_profile taken = *tb_app_profile_desktop();

    TB_TEST_EXPECT_UINT(tb_module_registry_add(bare, tb_module_fixture(), &error), ==,
                        TB_MODULE_REFUSED);
    TB_TEST_EXPECT(mentions(error.message, FIXTURE_NAME));
    TB_TEST_EXPECT(mentions(error.message, "lent no registry"));
    TB_TEST_EXPECT_UINT(tb_module_registry_count(bare), ==, 0);
    tb_module_registry_destroy(bare);
    tb_module_registry_destroy(NULL);

    open_case(&made);
    taken.name = FIXTURE_PROFILE;
    TB_TEST_REQUIRE(tb_app_profiles_add(made.profiles, &taken));
    TB_TEST_EXPECT_UINT(tb_module_registry_add(made.modules, tb_module_fixture(), &error), ==,
                        TB_MODULE_REFUSED);
    TB_TEST_EXPECT(mentions(error.message, "registered already"));
    TB_TEST_EXPECT_UINT(tb_module_registry_count(made.modules), ==, 0);
    TB_TEST_EXPECT_INT(made.loads, ==, 0);
    /* The profile that was there is the one still there. */
    TB_TEST_EXPECT_POINTER(tb_app_profiles_find(made.profiles, FIXTURE_PROFILE), ==, &taken);
    close_case(&made);
}

/* Descriptors written by hand, each wrong in one way. */
static const void *test_runtime(void)
{
    return tb_module_runtime();
}

static const void *other_runtime(void)
{
    static const char elsewhere = 0;
    return &elsewhere;
}

static bool load_silently_refused(tb_module_host *host, char *error, size_t capacity)
{
    (void)host;
    (void)error;
    (void)capacity;
    return false;
}

static bool load_accepted(tb_module_host *host, char *error, size_t capacity)
{
    (void)host;
    (void)error;
    (void)capacity;
    return true;
}

/* A registry refuses a descriptor that is not one, a module of another
 * ABI, and one built against another copy of the runtime, each with a
 * message that names the module and says what to do. */
TB_TEST(module_registry, a_registry_refuses_what_it_cannot_take_soundly)
{
    module_case made = {0};
    tb_module_error error = TB_MODULE_ERROR_INIT;
    const tb_module sound = {TB_ABI_VERSION, "sound", "0.1.0", test_runtime, load_accepted, NULL};
    tb_module wrong = sound;

    open_case(&made);
    TB_TEST_EXPECT_UINT(tb_module_registry_add(made.modules, NULL, &error), ==, TB_MODULE_INVALID);
    TB_TEST_EXPECT(mentions(error.message, "no name"));

    wrong.name = "";
    TB_TEST_EXPECT_UINT(tb_module_registry_add(made.modules, &wrong, &error), ==,
                        TB_MODULE_INVALID);
    wrong = sound;
    wrong.abi = TB_ABI_VERSION + 1;
    TB_TEST_EXPECT_UINT(tb_module_registry_add(made.modules, &wrong, &error), ==,
                        TB_MODULE_ABI_MISMATCH);
    TB_TEST_EXPECT_UINT(error.result, ==, TB_MODULE_ABI_MISMATCH);
    TB_TEST_EXPECT(mentions(error.message, "sound: built for module ABI 2"));
    TB_TEST_EXPECT(mentions(error.message, "this runtime's is 1"));

    wrong = sound;
    wrong.version = "v1";
    TB_TEST_EXPECT_UINT(tb_module_registry_add(made.modules, &wrong, &error), ==,
                        TB_MODULE_INVALID);
    TB_TEST_EXPECT(mentions(error.message, "semantic version"));
    wrong.version = NULL;
    TB_TEST_EXPECT_UINT(tb_module_registry_add(made.modules, &wrong, NULL), ==, TB_MODULE_INVALID);

    wrong = sound;
    wrong.load = NULL;
    TB_TEST_EXPECT_UINT(tb_module_registry_add(made.modules, &wrong, &error), ==,
                        TB_MODULE_INVALID);
    wrong = sound;
    wrong.runtime = NULL;
    TB_TEST_EXPECT_UINT(tb_module_registry_add(made.modules, &wrong, &error), ==,
                        TB_MODULE_INVALID);
    TB_TEST_EXPECT(mentions(error.message, "no runtime or no load"));

    wrong = sound;
    wrong.runtime = other_runtime;
    TB_TEST_EXPECT_UINT(tb_module_registry_add(made.modules, &wrong, &error), ==,
                        TB_MODULE_RUNTIME_MISMATCH);
    TB_TEST_EXPECT(mentions(error.message, "another copy of the runtime"));

    wrong = sound;
    wrong.load = load_silently_refused;
    TB_TEST_EXPECT_UINT(tb_module_registry_add(made.modules, &wrong, &error), ==,
                        TB_MODULE_REFUSED);
    TB_TEST_EXPECT(mentions(error.message, "did not say why"));
    TB_TEST_EXPECT_UINT(tb_module_registry_count(made.modules), ==, 0);

    /* The sound one is taken, and one without an unload is unloaded. */
    TB_TEST_EXPECT_UINT(tb_module_registry_add(made.modules, &sound, &error), ==, TB_MODULE_OK);
    TB_TEST_EXPECT_UINT(tb_module_registry_unload(made.modules, "sound"), ==, TB_MODULE_OK);
    close_case(&made);
}

/* Every result has a name for a message. */
TB_TEST(module_registry, every_result_has_a_name)
{
    static const tb_module_result results[] = {
        TB_MODULE_OK,        TB_MODULE_INVALID, TB_MODULE_ABI_MISMATCH, TB_MODULE_RUNTIME_MISMATCH,
        TB_MODULE_DUPLICATE, TB_MODULE_REFUSED, TB_MODULE_UNAVAILABLE,  TB_MODULE_ENTRY_MISSING,
        TB_MODULE_NOT_FOUND};

    for (size_t index = 0; index < TB_TEST_COUNT_OF(results); index++)
    {
        TB_TEST_EXPECT(!tb_str_equal(tb_module_result_name(results[index]), "unknown result"));
    }
    TB_TEST_EXPECT_STRING(tb_module_result_name(TB_MODULE_ABI_MISMATCH), ==,
                          "built for another ABI");
    TB_TEST_EXPECT_STRING(tb_module_result_name((tb_module_result)99), ==, "unknown result");
}
