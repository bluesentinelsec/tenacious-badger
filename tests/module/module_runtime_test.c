/* A module loaded by a program that carries its own copy of the runtime:
 * this test program is built from the engine's sources, in place of
 * linking the shared library that the fixture module links. The module's
 * runtime is then not the program's, and the registry refuses it, as it
 * refuses a dynamic module in a program on the static library.
 *
 * The build names the fixture's shared library in TB_MODULE_FIXTURE_FILE. */
#include "badger/app.h"
#include "badger/module.h"
#include "badger/str.h"

#include "badger/test.h"

#ifndef TB_MODULE_FIXTURE_FILE
#error "The build names the fixture module's file in TB_MODULE_FIXTURE_FILE"
#endif

TB_TEST(module_runtime, a_module_of_another_copy_of_the_runtime_is_refused)
{
    tb_app_profiles *const profiles = tb_app_profiles_create();
    int loads = 0;
    tb_module_registry *const modules = tb_module_registry_create(
        TB_TEMPORARY(tb_module_host, .user = &loads, .profiles = profiles));
    tb_module_error error = TB_MODULE_ERROR_INIT;

    TB_TEST_EXPECT_UINT(tb_module_registry_load(modules, TB_MODULE_FIXTURE_FILE,
                                                TB_LIBRARY_SEARCH_APPLICATION, &error),
                        ==, TB_MODULE_RUNTIME_MISMATCH);
    TB_TEST_CONTEXT("%s", error.message);
    TB_TEST_EXPECT(tb_str_find(error.message, 0, TB_STR_END, "another copy of the runtime") !=
                   TB_STR_NOT_FOUND);
    /* Its load was never called, and nothing of it is kept. */
    TB_TEST_EXPECT_INT(loads, ==, 0);
    TB_TEST_EXPECT_UINT(tb_module_registry_count(modules), ==, 0);
    TB_TEST_EXPECT_POINTER(tb_app_profiles_find(profiles, "fixture_kiosk"), ==, NULL);
    tb_module_registry_destroy(modules);
    tb_app_profiles_destroy(profiles);
}
