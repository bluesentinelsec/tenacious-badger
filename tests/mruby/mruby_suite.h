/* The C helpers of upstream's test drivers that mruby's suites call, which
 * mruby_suite_test.c defines in each state before a file runs. */
#ifndef TB_MRUBY_SUITE_H
#define TB_MRUBY_SUITE_H

#include <mruby.h>

/* TestVFormat, for the core suite's vformat.rb (mruby_vformat.c). */
void tb_mruby_test_define_vformat(mrb_state *mrb);

/* Fiber's C entry points, for the fiber gem's suite (mruby_fiber.c). */
void tb_mruby_test_define_fiber(mrb_state *mrb);

/* ExceptionTest, ProcExtTest and Kernel#instance_exec_from_c, for the error,
 * proc-ext and object-ext gems' suites (mruby_gem_helpers.c). */
void tb_mruby_test_define_gem_helpers(mrb_state *mrb);

#endif
