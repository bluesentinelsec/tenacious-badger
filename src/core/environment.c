/* What the environment interface needs nothing more of the platform for:
 * a variable read into a string it allocates, and the names of its results.
 * The interface itself is each platform adapter's. */
#include "badger/environment.h"

#include "badger/assert.h"
#include "badger/memory.h"
#include "badger/str.h"

tb_environment_result tb_environment_get_string(const tb_allocator *allocator, const char *name,
                                                char **value)
{
    tb_environment_result result = TB_ENVIRONMENT_OK;
    size_t length = 0;

    TB_ASSERT(name != NULL && value != NULL);
    *value = NULL;
    result = tb_environment_get(name, NULL, 0, &length);
    /* Measured, then read: again if another thread made it longer between. */
    while (result == TB_ENVIRONMENT_BUFFER_TOO_SMALL)
    {
        const size_t capacity = length + 1;
        char *const read = (char *)tb_malloc(capacity);
        result = tb_environment_get(name, read, capacity, &length);
        if (result == TB_ENVIRONMENT_OK)
        {
            *value = tb_str_dup(allocator, read);
        }
        tb_free(read);
    }
    return result;
}

const char *tb_environment_result_name(tb_environment_result result)
{
    switch (result)
    {
    case TB_ENVIRONMENT_OK:
        return "ok";
    case TB_ENVIRONMENT_INVALID:
        return "invalid argument";
    case TB_ENVIRONMENT_NOT_SET:
        return "not set";
    case TB_ENVIRONMENT_BUFFER_TOO_SMALL:
        return "buffer too small";
    case TB_ENVIRONMENT_NO_MEMORY:
        return "out of memory";
    case TB_ENVIRONMENT_OS_ERROR:
        return "operating system error";
    }
    return "unknown result";
}
