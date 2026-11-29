/* The C helpers through which the fiber gem's suite resumes and yields fibers
 * from C: from upstream's mrbgems/mruby-fiber/test/fibertest.c (MIT, as mruby
 * is). Upstream ends the process when a test leaves $fiber_test_activity set;
 * mruby_suite_test.c checks it after each file instead. */
#include "mruby_suite.h"

#include <mruby.h>
#include <mruby/class.h>
#include <mruby/proc.h>
#include <mruby/variable.h>

#include <stddef.h>

static mrb_value tb_fiber_yield_by_c_func(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_value argument = mrb_get_arg1(mrb);
    return mrb_fiber_yield(mrb, 1, &argument);
}

static mrb_value tb_fiber_yield_by_c_method(mrb_state *mrb, mrb_value self)
{
    mrb_value argument = mrb_get_arg1(mrb);
    return mrb_funcall_argv(mrb, self, mrb_intern_lit(mrb, "yield"), 1, &argument);
}

/* Fails when resuming from C leaves the caller's call frame elsewhere. */
static void tb_fiber_check_frame(mrb_state *mrb, ptrdiff_t expected)
{
    ptrdiff_t actual = mrb->c->ci - mrb->c->cibase;
    if (actual != expected)
    {
        mrb_raisef(mrb, E_EXCEPTION, "[BUG] INVALID CI POSITION (expected %d, but actual %d) [BUG]",
                   (int)expected, (int)actual);
    }
}

static mrb_value tb_fiber_resume_by_c_func(mrb_state *mrb, mrb_value self)
{
    ptrdiff_t frame = mrb->c->ci - mrb->c->cibase;
    mrb_value result = mrb_fiber_resume(mrb, self, 0, NULL);
    tb_fiber_check_frame(mrb, frame);
    return result;
}

static mrb_value tb_fiber_resume_by_c_method(mrb_state *mrb, mrb_value self)
{
    ptrdiff_t frame = mrb->c->ci - mrb->c->cibase;
    mrb_value result = mrb_funcall_argv(mrb, self, mrb_intern_lit(mrb, "resume"), 0, NULL);
    tb_fiber_check_frame(mrb, frame);
    return result;
}

static mrb_value tb_fiber_transfer_by_c(mrb_state *mrb, mrb_value self)
{
    return mrb_funcall_argv(mrb, self, mrb_intern_lit(mrb, "transfer"), 0, NULL);
}

static mrb_value tb_proc_c_tunnel(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_value block = mrb_nil_value();
    mrb_get_args(mrb, "&!", &block);
    return mrb_yield_argv(mrb, block, 0, NULL);
}

void tb_mruby_test_define_fiber(mrb_state *mrb)
{
    struct RClass *fiber = mrb_class_get(mrb, "Fiber");
    mrb_define_class_method(mrb, fiber, "yield_by_c_func", tb_fiber_yield_by_c_func,
                            MRB_ARGS_ANY());
    mrb_define_class_method(mrb, fiber, "yield_by_c_method", tb_fiber_yield_by_c_method,
                            MRB_ARGS_ANY());
    mrb_define_method(mrb, fiber, "resume_by_c_func", tb_fiber_resume_by_c_func, MRB_ARGS_NONE());
    mrb_define_method(mrb, fiber, "resume_by_c_method", tb_fiber_resume_by_c_method,
                      MRB_ARGS_NONE());
    mrb_define_method(mrb, fiber, "transfer_by_c", tb_fiber_transfer_by_c, MRB_ARGS_NONE());
    mrb_define_class_method(mrb, mrb->proc_class, "c_tunnel", tb_proc_c_tunnel,
                            MRB_ARGS_NONE() | MRB_ARGS_BLOCK());
    mrb_gv_set(mrb, mrb_intern_lit(mrb, "$fiber_test_activity"), mrb_nil_value());
}
