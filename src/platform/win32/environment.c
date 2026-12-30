/* The environment on Windows: UTF-16 in the system, UTF-8 to the caller.
 * A variable is changed through the C runtime, which changes the system's
 * copy too, so that the runtime's getenv and the system agree. The runtime
 * cannot hold a variable set to nothing: that one is the system's alone. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "badger/environment.h"

#include "badger/assert.h"

#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>

/* The UTF-16 of UTF-8 text, terminated, from malloc. INVALID when the text
 * is not UTF-8, NO_MEMORY when memory runs out; `wide` is then NULL. */
static tb_environment_result tb_win32_environment_widen(const char *text, WCHAR **wide)
{
    *wide = NULL;
    const int needed = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, NULL, 0);
    if (needed <= 0)
    {
        return TB_ENVIRONMENT_INVALID;
    }
    WCHAR *const made = (WCHAR *)malloc((size_t)needed * sizeof(WCHAR));
    if (made == NULL)
    {
        /* coverage-off: allocation fails only when the system is out of memory */
        return TB_ENVIRONMENT_NO_MEMORY;
        /* coverage-on */
    }
    (void)MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, made, needed);
    *wide = made;
    return TB_ENVIRONMENT_OK;
}

/* A name as UTF-16: not empty, and with no '='. */
static tb_environment_result tb_win32_environment_name(const char *name, WCHAR **wide)
{
    *wide = NULL;
    if (name[0] == '\0')
    {
        return TB_ENVIRONMENT_INVALID;
    }
    for (size_t index = 0; name[index] != '\0'; index++)
    {
        if (name[index] == '=')
        {
            return TB_ENVIRONMENT_INVALID;
        }
    }
    return tb_win32_environment_widen(name, wide);
}

/* A variable's value as UTF-16, terminated, from malloc, with its length in
 * units. NOT_SET when there is none. */
static tb_environment_result tb_win32_environment_read(const WCHAR *name, WCHAR **value,
                                                       DWORD *units)
{
    DWORD capacity = 0;
    WCHAR *made = NULL;

    *value = NULL;
    *units = 0;
    for (;;)
    {
        SetLastError(ERROR_SUCCESS);
        const DWORD needed = GetEnvironmentVariableW(name, made, capacity);
        if (needed == 0 && GetLastError() == ERROR_ENVVAR_NOT_FOUND)
        {
            free(made);
            return TB_ENVIRONMENT_NOT_SET;
        }
        if (made != NULL && needed < capacity)
        {
            *value = made;
            *units = needed;
            return TB_ENVIRONMENT_OK;
        }
        /* Too small, or not asked yet: `needed` counts the terminator. A
         * value set to nothing needs one unit, which the system may give as
         * zero. Another thread may have set a longer value since. */
        capacity = needed > capacity ? needed : capacity + 1;
        free(made);
        made = (WCHAR *)malloc((size_t)capacity * sizeof(WCHAR));
        if (made == NULL)
        {
            /* coverage-off: allocation fails only when the system is out of memory */
            return TB_ENVIRONMENT_NO_MEMORY;
            /* coverage-on */
        }
    }
}

/* The bytes of UTF-8 that `units` units of UTF-16 make; a lone surrogate
 * becomes U+FFFD. */
static size_t tb_win32_environment_narrow_size(const WCHAR *wide, size_t units)
{
    if (units == 0)
    {
        return 0;
    }
    const int bytes = WideCharToMultiByte(CP_UTF8, 0, wide, (int)units, NULL, 0, NULL, NULL);
    return bytes > 0 ? (size_t)bytes : 0;
}

/* Write `units` units as UTF-8 and terminate them; `capacity` holds them. */
static void tb_win32_environment_narrow(const WCHAR *wide, size_t units, char *buffer,
                                        size_t capacity)
{
    int written = 0;
    if (units > 0)
    {
        written = WideCharToMultiByte(CP_UTF8, 0, wide, (int)units, buffer,
                                      (int)(capacity > INT_MAX ? INT_MAX : capacity), NULL, NULL);
    }
    buffer[written > 0 ? written : 0] = '\0';
}

tb_environment_result tb_environment_get(const char *name, char *buffer, size_t capacity,
                                         size_t *length)
{
    WCHAR *wide_name = NULL;
    WCHAR *wide_value = NULL;
    DWORD units = 0;
    size_t bytes = 0;
    tb_environment_result result = TB_ENVIRONMENT_OK;

    TB_ASSERT(name != NULL && length != NULL);
    TB_ASSERT(buffer != NULL || capacity == 0);
    *length = 0;
    result = tb_win32_environment_name(name, &wide_name);
    if (result != TB_ENVIRONMENT_OK)
    {
        goto cleanup;
    }
    result = tb_win32_environment_read(wide_name, &wide_value, &units);
    if (result != TB_ENVIRONMENT_OK)
    {
        goto cleanup;
    }
    bytes = tb_win32_environment_narrow_size(wide_value, units);
    *length = bytes;
    if (bytes >= capacity)
    {
        result = TB_ENVIRONMENT_BUFFER_TOO_SMALL;
        goto cleanup;
    }
    tb_win32_environment_narrow(wide_value, units, buffer, capacity);
cleanup:
    free(wide_value);
    free(wide_name);
    return result;
}

static tb_environment_result tb_win32_environment_failure(errno_t error)
{
    if (error == ENOMEM)
    {
        return TB_ENVIRONMENT_NO_MEMORY;
    }
    if (error == EINVAL)
    {
        return TB_ENVIRONMENT_INVALID;
    }
    /* coverage-off: the runtime reports no other failure */
    return TB_ENVIRONMENT_OS_ERROR;
    /* coverage-on */
}

tb_environment_result tb_environment_set(const char *name, const char *value)
{
    WCHAR *wide_name = NULL;
    WCHAR *wide_value = NULL;
    errno_t error = 0;
    tb_environment_result result = TB_ENVIRONMENT_OK;

    TB_ASSERT(name != NULL && value != NULL);
    result = tb_win32_environment_name(name, &wide_name);
    if (result != TB_ENVIRONMENT_OK)
    {
        goto cleanup;
    }
    result = tb_win32_environment_widen(value, &wide_value);
    if (result != TB_ENVIRONMENT_OK)
    {
        goto cleanup;
    }
    /* With an empty value this removes the variable from the runtime and
     * the system, which is how the runtime spells removal. */
    error = _wputenv_s(wide_name, wide_value);
    if (error != 0)
    {
        /* coverage-off: with a valid name, only when memory runs out */
        result = tb_win32_environment_failure(error);
        goto cleanup;
        /* coverage-on */
    }
    if (wide_value[0] == L'\0' && !SetEnvironmentVariableW(wide_name, L""))
    {
        /* coverage-off: setting a variable fails only when memory runs out */
        result = TB_ENVIRONMENT_OS_ERROR;
        /* coverage-on */
    }
cleanup:
    free(wide_value);
    free(wide_name);
    return result;
}

tb_environment_result tb_environment_unset(const char *name)
{
    WCHAR *wide_name = NULL;
    tb_environment_result result = TB_ENVIRONMENT_OK;

    TB_ASSERT(name != NULL);
    result = tb_win32_environment_name(name, &wide_name);
    if (result != TB_ENVIRONMENT_OK)
    {
        return result;
    }
    const errno_t error = _wputenv_s(wide_name, L"");
    if (error != 0)
    {
        /* coverage-off: with a valid name, removing does not fail */
        result = tb_win32_environment_failure(error);
        /* coverage-on */
    }
    /* One set to nothing is the system's alone, and unknown to the runtime. */
    else if (!SetEnvironmentVariableW(wide_name, NULL) && GetLastError() != ERROR_ENVVAR_NOT_FOUND)
    {
        /* coverage-off: removing a variable fails in no other way */
        result = TB_ENVIRONMENT_OS_ERROR;
        /* coverage-on */
    }
    free(wide_name);
    return result;
}

/* Make `buffer` hold `needed` bytes, keeping nothing of what it held. */
static bool tb_win32_environment_reserve(char **buffer, size_t *capacity, size_t needed)
{
    if (needed <= *capacity)
    {
        return true;
    }
    free(*buffer);
    *buffer = (char *)malloc(needed);
    *capacity = *buffer != NULL ? needed : 0;
    return *buffer != NULL;
}

tb_environment_result tb_environment_visit(tb_environment_visitor *visit, void *context)
{
    tb_environment_result result = TB_ENVIRONMENT_OK;
    char *name = NULL;
    char *value = NULL;
    size_t name_capacity = 0;
    size_t value_capacity = 0;

    TB_ASSERT(visit != NULL);
    WCHAR *const block = GetEnvironmentStringsW();
    if (block == NULL)
    {
        /* coverage-off: the block is refused only when memory runs out */
        return TB_ENVIRONMENT_NO_MEMORY;
        /* coverage-on */
    }
    /* Each entry is "NAME=VALUE", terminated; an empty one ends the block. */
    for (const WCHAR *entry = block; *entry != L'\0'; entry += wcslen(entry) + 1)
    {
        /* What the system keeps for itself, as "=C:=C:\\path", begins with
         * '='; no other name holds one. */
        const WCHAR *const equals = wcschr(entry + 1, L'=');
        if (entry[0] == L'=' || equals == NULL)
        {
            continue;
        }
        const size_t name_units = (size_t)(equals - entry);
        const size_t value_units = wcslen(equals + 1);
        const size_t name_bytes = tb_win32_environment_narrow_size(entry, name_units);
        const size_t value_bytes = tb_win32_environment_narrow_size(equals + 1, value_units);
        if (!tb_win32_environment_reserve(&name, &name_capacity, name_bytes + 1) ||
            !tb_win32_environment_reserve(&value, &value_capacity, value_bytes + 1))
        {
            /* coverage-off: allocation fails only when the system is out of memory */
            result = TB_ENVIRONMENT_NO_MEMORY;
            break;
            /* coverage-on */
        }
        tb_win32_environment_narrow(entry, name_units, name, name_capacity);
        tb_win32_environment_narrow(equals + 1, value_units, value, value_capacity);
        if (!visit(name, value, context))
        {
            break;
        }
    }
    (void)FreeEnvironmentStringsW(block);
    free(value);
    free(name);
    return result;
}
