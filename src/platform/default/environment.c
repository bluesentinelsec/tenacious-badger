#include "badger/environment.h"

#include "not_implemented.h"

/* Standard C has getenv, and says nothing of the encoding of what it
 * returns, of setting a variable, or of listing them: each system's own. */

tb_environment_result tb_environment_get(const char *name, char *buffer, size_t capacity,
                                         size_t *length)
{
    (void)name;
    (void)buffer;
    (void)capacity;
    (void)length;
    tb_default_not_implemented("platform.environment", "tb_environment_get");
}

tb_environment_result tb_environment_set(const char *name, const char *value)
{
    (void)name;
    (void)value;
    tb_default_not_implemented("platform.environment", "tb_environment_set");
}

tb_environment_result tb_environment_unset(const char *name)
{
    (void)name;
    tb_default_not_implemented("platform.environment", "tb_environment_unset");
}

tb_environment_result tb_environment_visit(tb_environment_visitor *visit, void *context)
{
    (void)visit;
    (void)context;
    tb_default_not_implemented("platform.environment", "tb_environment_visit");
}
