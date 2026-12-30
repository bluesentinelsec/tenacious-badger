#define _POSIX_C_SOURCE 200809L
/* The environment on Linux and macOS: the C library's, which is the
 * process's. Names and values are bytes, passed on as they are. */
#include "badger/environment.h"

#include "badger/assert.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

extern char **environ;

/* Bytes a name's copy starts with, when the variables are visited. */
#define TB_POSIX_ENVIRONMENT_NAME_CAPACITY 128

static size_t tb_posix_environment_length(const char *text)
{
    size_t length = 0;
    while (text[length] != '\0')
    {
        length++;
    }
    return length;
}

/* A name is not empty and holds no '='. */
static bool tb_posix_environment_name_is_valid(const char *name)
{
    if (name[0] == '\0')
    {
        return false;
    }
    for (size_t index = 0; name[index] != '\0'; index++)
    {
        if (name[index] == '=')
        {
            return false;
        }
    }
    return true;
}

tb_environment_result tb_environment_get(const char *name, char *buffer, size_t capacity,
                                         size_t *length)
{
    TB_ASSERT(name != NULL && length != NULL);
    TB_ASSERT(buffer != NULL || capacity == 0);
    *length = 0;
    if (!tb_posix_environment_name_is_valid(name))
    {
        return TB_ENVIRONMENT_INVALID;
    }
    const char *value = getenv(name);
    if (value == NULL)
    {
        return TB_ENVIRONMENT_NOT_SET;
    }
    const size_t value_length = tb_posix_environment_length(value);
    *length = value_length;
    if (value_length >= capacity)
    {
        return TB_ENVIRONMENT_BUFFER_TOO_SMALL;
    }
    memcpy(buffer, value, value_length + 1);
    return TB_ENVIRONMENT_OK;
}

static tb_environment_result tb_posix_environment_failure(int error)
{
    if (error == ENOMEM)
    {
        return TB_ENVIRONMENT_NO_MEMORY;
    }
    if (error == EINVAL)
    {
        return TB_ENVIRONMENT_INVALID;
    }
    /* coverage-off: setenv and unsetenv fail in no other way */
    return TB_ENVIRONMENT_OS_ERROR;
    /* coverage-on */
}

tb_environment_result tb_environment_set(const char *name, const char *value)
{
    TB_ASSERT(name != NULL && value != NULL);
    if (!tb_posix_environment_name_is_valid(name))
    {
        return TB_ENVIRONMENT_INVALID;
    }
    if (setenv(name, value, 1) != 0)
    {
        /* coverage-off: with a valid name, only when memory runs out */
        return tb_posix_environment_failure(errno);
        /* coverage-on */
    }
    return TB_ENVIRONMENT_OK;
}

tb_environment_result tb_environment_unset(const char *name)
{
    TB_ASSERT(name != NULL);
    if (!tb_posix_environment_name_is_valid(name))
    {
        return TB_ENVIRONMENT_INVALID;
    }
    if (unsetenv(name) != 0)
    {
        /* coverage-off: with a valid name, unsetenv does not fail */
        return tb_posix_environment_failure(errno);
        /* coverage-on */
    }
    return TB_ENVIRONMENT_OK;
}

tb_environment_result tb_environment_visit(tb_environment_visitor *visit, void *context)
{
    tb_environment_result result = TB_ENVIRONMENT_OK;
    size_t capacity = TB_POSIX_ENVIRONMENT_NAME_CAPACITY;
    char *name = NULL;

    TB_ASSERT(visit != NULL);
    name = (char *)malloc(capacity);
    if (name == NULL)
    {
        /* coverage-off: allocation fails only when the system is out of memory */
        return TB_ENVIRONMENT_NO_MEMORY;
        /* coverage-on */
    }
    for (char **entry = environ; entry != NULL && *entry != NULL; entry++)
    {
        const char *const text = *entry;
        size_t name_length = 0;
        while (text[name_length] != '\0' && text[name_length] != '=')
        {
            name_length++;
        }
        /* An entry without '=' is no variable; the C library skips it too. */
        if (text[name_length] != '=' || name_length == 0)
        {
            continue;
        }
        if (name_length >= capacity)
        {
            char *const larger = (char *)realloc(name, name_length + 1);
            if (larger == NULL)
            {
                /* coverage-off: as above */
                result = TB_ENVIRONMENT_NO_MEMORY;
                break;
                /* coverage-on */
            }
            name = larger;
            capacity = name_length + 1;
        }
        memcpy(name, text, name_length);
        name[name_length] = '\0';
        if (!visit(name, text + name_length + 1, context))
        {
            break;
        }
    }
    free(name);
    return result;
}
