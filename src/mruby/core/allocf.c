/*
** allocf.c - default memory allocation function
**
** See Copyright Notice in mruby.h
*/
#include <mruby.h>

#include <badger/memory.h>

/* This function serves as the default memory allocation function and accepts four arguments:
 *
 * - `mrb`: An instance of `mrb_state`. It's important to note that for the initial allocation (used
 * to allocate the `mrb_state` itself), `mrb` is set to NULL.
 * - `p`: The previous pointer to the memory region. For memory allocation, this parameter is NULL.
 * - `size`: The new size of the memory region to be returned.
 * - `ud`: User data, represented as a `void*`, which is passed to the `mrb_state`.
 *
 * It draws on the engine allocator. A size of 0 frees `p` and returns NULL. On exhaustion it
 * returns NULL and leaves `p` untouched, so mruby can raise NoMemoryError.
 */

void *mrb_default_allocf(mrb_state *mrb, void *p, size_t size, void *ud)
{
    (void)mrb;
    (void)ud;
    if (size == 0)
    {
        tb_free(p);
        return NULL;
    }
    else
    {
        return tb_try_realloc(p, size);
    }
}
