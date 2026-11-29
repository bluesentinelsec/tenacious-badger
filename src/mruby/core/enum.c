/*
** enum.c - Enumerable module
**
** See Copyright Notice in mruby.h
*/

#include <mruby.h>
#include <mruby/internal.h>
#include <mruby/presym.h>
#include <mruby/proc.h>

/* internal method `__update_hash(oldhash, index, itemhash)` */
static mrb_value enum_update_hash(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_int hash;
    mrb_int index;
    mrb_int hv;

    mrb_get_args(mrb, "iii", &hash, &index, &hv);
    /* The low 32 bits of the element's hash, rotated into place by its index. */
    uint32_t shifted = (uint32_t)hv << ((uint32_t)index % 16u);
    hash ^= (mrb_int)shifted;

    return mrb_int_value(mrb, hash);
}

void mrb_init_enumerable(mrb_state *mrb)
{
    struct RClass *enumerable = mrb_define_module_id(mrb, MRB_SYM(Enumerable)); /* 15.3.2 */
    mrb_define_module_function_id(mrb, enumerable, MRB_SYM(__update_hash), enum_update_hash,
                                  MRB_ARGS_REQ(3));
}
