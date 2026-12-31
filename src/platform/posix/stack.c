/* backtrace and dladdr are not part of POSIX; request them from the strict
 * C17 headers of each system. */
#if !defined(_GNU_SOURCE)
#define _GNU_SOURCE
#endif
#define _DARWIN_C_SOURCE

#include "badger/stack.h"

#include "badger/assert.h"

#include <dlfcn.h>
#include <execinfo.h>
#include <string.h>

/* The most frames that one capture asks the system for. */
#define TB_POSIX_STACK_FRAMES_MAX ((size_t)128)

/* Not joined into its caller, so that the address it returns to is a frame
 * of the stack that backtrace() gives. */
__attribute__((noinline)) size_t tb_stack_capture(void **frames, size_t capacity, size_t skip)
{
    void *all[TB_POSIX_STACK_FRAMES_MAX + 2] = {0};
    void *const caller = __builtin_return_address(0);
    size_t first = 1;
    size_t wanted = capacity;
    size_t count = 0;
    int captured = 0;

    TB_ASSERT(frames != NULL || capacity == 0);
    if (wanted > TB_POSIX_STACK_FRAMES_MAX)
    {
        wanted = TB_POSIX_STACK_FRAMES_MAX;
    }
    if (wanted == 0 || skip >= TB_POSIX_STACK_FRAMES_MAX)
    {
        return 0;
    }
    captured = backtrace(all, (int)(TB_POSIX_STACK_FRAMES_MAX + 2));
    /* The first frame of the caller is the address that this function returns
     * to. What comes before it is this function, and whatever stands between
     * it and the system: a sanitizer, for one, puts a function of its own in
     * front of backtrace(). Where the address is not found, only this
     * function is left out. */
    for (size_t index = 0; index < (size_t)captured; index++)
    {
        if (all[index] == caller)
        {
            first = index;
            break;
        }
    }
    for (size_t index = first + skip; index < (size_t)captured && count < wanted; index++)
    {
        frames[count] = all[index];
        count++;
    }
    return count;
}

/* Copies text, cut off at a whole character of UTF-8 when it does not fit. */
static void tb_posix_copy_text(char *destination, size_t capacity, const char *text)
{
    size_t length = strlen(text);

    if (length > capacity - 1)
    {
        length = capacity - 1;
        /* A byte that continues a character is not where one may be cut. */
        while (length > 0 && ((unsigned char)text[length] & 0xC0) == 0x80)
        {
            length--;
        }
    }
    memcpy(destination, text, length);
    destination[length] = '\0';
}

void tb_stack_describe(const void *address, tb_stack_location *location)
{
    Dl_info info = {0};
    const char *name = NULL;

    TB_ASSERT(location != NULL);
    memset(location, 0, sizeof(*location));
    location->address = address;
    if (address == NULL || dladdr(address, &info) == 0)
    {
        return;
    }
    if (info.dli_fname != NULL)
    {
        name = info.dli_fname;
        for (const char *character = info.dli_fname; *character != '\0'; character++)
        {
            if (*character == '/')
            {
                name = character + 1;
            }
        }
        tb_posix_copy_text(location->module, sizeof(location->module), name);
        location->module_offset = (size_t)((uintptr_t)address - (uintptr_t)info.dli_fbase);
    }
    if (info.dli_sname != NULL)
    {
        tb_posix_copy_text(location->function, sizeof(location->function), info.dli_sname);
        location->function_offset = (size_t)((uintptr_t)address - (uintptr_t)info.dli_saddr);
    }
}
