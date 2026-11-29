/*
** print.c - Kernel#p, Kernel#print
**
** See Copyright Notice in mruby.h
*/

#include <mruby.h>
#include <mruby/error.h>
#include <mruby/internal.h>
#include <mruby/presym.h>
#include <mruby/string.h>
#include <mruby/variable.h>

/* This configuration has no stdio (MRB_NO_STDIO), so these print nothing. */

void mrb_core_init_printabort(mrb_state *mrb)
{
    (void)mrb;
}

mrb_value mrb_print_m(mrb_state *mrb, mrb_value self)
{
    (void)mrb;
    (void)self;
    return mrb_nil_value();
}

MRB_API void mrb_p(mrb_state *mrb, mrb_value obj)
{
    (void)mrb;
    (void)obj;
}
