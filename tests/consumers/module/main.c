/* A program that ships as one executable, with a native module linked in:
 * it links the static runtime, and a module that badger_add_module() built
 * STATIC against it from the source the tests' shared fixture is built
 * from. It takes the module by its descriptor, and finds what it added. */
#include "badger/app.h"
#include "badger/language.h"
#include "badger/module.h"

#include <stdlib.h>

TB_MODULE_DECLARE(fixture);

int main(void)
{
    tb_app_profiles *const profiles = tb_app_profiles_create();
    tb_module_registry *const modules =
        tb_module_registry_create(TB_TEMPORARY(tb_module_host, .profiles = profiles));
    tb_module_error error = TB_MODULE_ERROR_INIT;
    int status = EXIT_FAILURE;

    if (tb_module_registry_add(modules, tb_module_fixture(), &error) == TB_MODULE_OK &&
        tb_module_registry_count(modules) == 1 &&
        !tb_module_registry_is_dynamic(modules, "badger.test/fixture") &&
        tb_app_profiles_find(profiles, "fixture_kiosk") != NULL)
    {
        status = EXIT_SUCCESS;
    }
    if (tb_module_registry_destroy(modules) != 0 ||
        tb_app_profiles_find(profiles, "fixture_kiosk") != NULL)
    {
        status = EXIT_FAILURE;
    }
    tb_app_profiles_destroy(profiles);
    return status;
}
