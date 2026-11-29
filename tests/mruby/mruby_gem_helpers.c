/* The C helpers through which the error, object-ext and proc-ext gems'
 * suites call their gems' C functions: from upstream's
 * mrbgems/mruby-error/test/exception.c, mruby-object-ext/test/object-ext.c
 * and mruby-proc-ext/test/proc.c (MIT, as mruby is). */
#include "mruby_suite.h"

#include <mruby.h>
#include <mruby/array.h>
#include <mruby/class.h>
#include <mruby/error.h>
#include <mruby/proc.h>

#include <stddef.h>

/* ExceptionTest: mrb_protect, mrb_ensure, mrb_rescue and mrb_rescue_exceptions. */

static mrb_value tb_error_yield(mrb_state *mrb, mrb_value block)
{
    return mrb_yield_argv(mrb, block, 0, NULL);
}

static mrb_value tb_error_protect(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_value block = mrb_nil_value();
    mrb_bool raised = FALSE;
    mrb_get_args(mrb, "&", &block);
    mrb_value result[2] = {mrb_protect(mrb, tb_error_yield, block, &raised), mrb_nil_value()};
    result[1] = mrb_bool_value(raised);
    return mrb_ary_new_from_values(mrb, 2, result);
}

static mrb_value tb_error_ensure(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_value body = mrb_nil_value();
    mrb_value ensure = mrb_nil_value();
    mrb_get_args(mrb, "oo", &body, &ensure);
    return mrb_ensure(mrb, tb_error_yield, body, tb_error_yield, ensure);
}

static mrb_value tb_error_rescue(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_value body = mrb_nil_value();
    mrb_value rescue = mrb_nil_value();
    mrb_get_args(mrb, "oo", &body, &rescue);
    return mrb_rescue(mrb, tb_error_yield, body, tb_error_yield, rescue);
}

static mrb_value tb_error_rescue_exceptions(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_value body = mrb_nil_value();
    mrb_value rescue = mrb_nil_value();
    struct RClass *classes[1] = {E_TYPE_ERROR};
    mrb_get_args(mrb, "oo", &body, &rescue);
    return mrb_rescue_exceptions(mrb, tb_error_yield, body, tb_error_yield, rescue, 1, classes);
}

/* Kernel#instance_exec_from_c, for object-ext. */
static mrb_value tb_object_instance_exec_from_c(mrb_state *mrb, mrb_value self)
{
    mrb_int count = 0;
    const mrb_value *values = NULL;
    mrb_value block = mrb_nil_value();
    mrb_get_args(mrb, "*&!", &values, &count, &block);
    return mrb_funcall_with_block(mrb, self, mrb_intern_lit(mrb, "instance_exec"), count, values,
                                  block);
}

/* ProcExtTest: C functions with an environment, for proc-ext. */

static mrb_value tb_proc_return_func_name(mrb_state *mrb, mrb_value self)
{
    (void)self;
    return mrb_cfunc_env_get(mrb, 0);
}

static mrb_value tb_proc_new_cfunc_with_env(mrb_state *mrb, mrb_value self)
{
    mrb_sym name = 0;
    mrb_method_t method = {0};
    mrb_get_args(mrb, "n", &name);
    mrb_value name_value = mrb_symbol_value(name);
    struct RProc *proc = mrb_proc_new_cfunc_with_env(mrb, tb_proc_return_func_name, 1, &name_value);
    MRB_METHOD_FROM_PROC(method, proc);
    mrb_define_method_raw(mrb, mrb_class_ptr(self), name, method);
    return self;
}

static mrb_value tb_proc_return_env(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_int index = 0;
    mrb_get_args(mrb, "i", &index);
    return mrb_cfunc_env_get(mrb, index);
}

static mrb_value tb_proc_cfunc_env_get(mrb_state *mrb, mrb_value self)
{
    mrb_sym name = 0;
    const mrb_value *values = NULL;
    mrb_int count = 0;
    mrb_method_t method = {0};
    mrb_get_args(mrb, "na", &name, &values, &count);
    struct RProc *proc = mrb_proc_new_cfunc_with_env(mrb, tb_proc_return_env, count, values);
    MRB_METHOD_FROM_PROC(method, proc);
    mrb_define_method_raw(mrb, mrb_class_ptr(self), name, method);
    return self;
}

static mrb_value tb_proc_cfunc_without_env(mrb_state *mrb, mrb_value self)
{
    (void)self;
    return mrb_cfunc_env_get(mrb, 0);
}

void tb_mruby_test_define_gem_helpers(mrb_state *mrb)
{
    struct RClass *exception_test = mrb_define_class(mrb, "ExceptionTest", mrb->object_class);
    mrb_define_module_function(mrb, exception_test, "mrb_protect", tb_error_protect,
                               MRB_ARGS_NONE() | MRB_ARGS_BLOCK());
    mrb_define_module_function(mrb, exception_test, "mrb_ensure", tb_error_ensure, MRB_ARGS_REQ(2));
    mrb_define_module_function(mrb, exception_test, "mrb_rescue", tb_error_rescue, MRB_ARGS_REQ(2));
    mrb_define_module_function(mrb, exception_test, "mrb_rescue_exceptions",
                               tb_error_rescue_exceptions, MRB_ARGS_REQ(2));

    mrb_define_method(mrb, mrb->kernel_module, "instance_exec_from_c",
                      tb_object_instance_exec_from_c, MRB_ARGS_ANY());

    struct RClass *proc_test = mrb_define_class(mrb, "ProcExtTest", mrb->object_class);
    mrb_define_class_method(mrb, proc_test, "mrb_proc_new_cfunc_with_env",
                            tb_proc_new_cfunc_with_env, MRB_ARGS_REQ(1));
    mrb_define_class_method(mrb, proc_test, "mrb_cfunc_env_get", tb_proc_cfunc_env_get,
                            MRB_ARGS_REQ(2));
    mrb_define_method(mrb, proc_test, "cfunc_without_env", tb_proc_cfunc_without_env,
                      MRB_ARGS_NONE());
}
