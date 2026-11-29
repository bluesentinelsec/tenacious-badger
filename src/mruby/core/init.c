/*
** init.c - initialize mruby core
**
** See Copyright Notice in mruby.h
*/

#include <mruby.h>
#include <mruby/internal.h>

#include "gems.h"

#define DONE mrb_gc_arena_restore(mrb, 0);
void mrb_init_core(mrb_state *mrb)
{
    mrb_init_symtbl(mrb);
    DONE;

    mrb_init_class(mrb);
    DONE;
    mrb_init_object(mrb);
    DONE;
    mrb_init_kernel(mrb);
    DONE;
    mrb_init_enumerable(mrb);
    DONE;

    mrb_init_symbol(mrb);
    DONE;
    mrb_init_string(mrb);
    DONE;
    mrb_init_exception(mrb);
    DONE;
    mrb_init_proc(mrb);
    DONE;
    mrb_init_array(mrb);
    DONE;
    mrb_init_hash(mrb);
    DONE;
    mrb_init_numeric(mrb);
    DONE;
    mrb_init_range(mrb);
    DONE;
    mrb_init_gc(mrb);
    DONE;
    mrb_init_version(mrb);
    DONE;
    mrb_init_mrblib(mrb);
    DONE;
}
