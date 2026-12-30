/* The engine's tests of mruby's C API where no Ruby method reaches it: data
 * objects, C pointers, C procs with environments, raising from C, the
 * variable and constant functions, and a state that runs out of memory while
 * it opens. mruby's own suites test the language through Ruby; these cases
 * hold the C entry points that embedders call to the same account. */
#include "badger/test.h"

#include "badger/memory.h"
#include "badger/platform.h"
#include "badger/str.h"
#include "badger/thread.h"

#include <mruby.h>
#include <mruby/class.h>
#include <mruby/compile.h>
#include <mruby/data.h>
#include <mruby/error.h>
#include <mruby/internal.h>
#include <mruby/proc.h>
#include <mruby/string.h>
#include <mruby/variable.h>

#include <stdbool.h>
#include <stddef.h>

/* Runs body under mrb_protect_error; the exception it raised, or nil. */
static mrb_value tb_api_rescue(mrb_state *mrb, mrb_protect_error_func *body, void *data)
{
    mrb_bool raised = FALSE;
    mrb_value result = mrb_protect_error(mrb, body, data, &raised);
    if (raised)
    {
        return result;
    }
    return mrb_nil_value();
}

/* Whether exception is an instance of exactly expected_class whose message
 * is expected_message; a NULL message accepts any. */
static bool tb_api_raised(mrb_state *mrb, mrb_value exception, struct RClass *expected_class,
                          const char *expected_message)
{
    if (mrb_nil_p(exception))
    {
        return false;
    }
    if (mrb_obj_class(mrb, exception) != expected_class)
    {
        return false;
    }
    if (expected_message == NULL)
    {
        return true;
    }
    mrb_value message = mrb_funcall(mrb, exception, "message", 0);
    return tb_str_equal(RSTRING_CSTR(mrb, message), expected_message);
}

/* --- Data objects ------------------------------------------------------- */

static const mrb_data_type tb_api_point_type = {"Point", NULL};
static const mrb_data_type tb_api_other_type = {"Other", NULL};

typedef struct tb_api_data_check
{
    mrb_value object;
    const mrb_data_type *type;
} tb_api_data_check;

static mrb_value tb_api_check_data(mrb_state *mrb, void *data)
{
    const tb_api_data_check *check = (const tb_api_data_check *)data;
    mrb_data_check_type(mrb, check->object, check->type);
    return mrb_nil_value();
}

/* A data object holds its pointer for its type, and refuses to give it up for
 * another type or to an object that is no data object. */
TB_TEST(mruby_api, data_objects_check_their_type)
{
    mrb_state *mrb = mrb_open();
    TB_TEST_REQUIRE(mrb != NULL);
    int point = 7;
    struct RClass *point_class = mrb_define_class(mrb, "ApiPoint", mrb->object_class);
    MRB_SET_INSTANCE_TT(point_class, MRB_TT_CDATA);
    mrb_value object =
        mrb_obj_value(mrb_data_object_alloc(mrb, point_class, &point, &tb_api_point_type));

    TB_TEST_EXPECT_POINTER(mrb_data_get_ptr(mrb, object, &tb_api_point_type), ==, &point);
    TB_TEST_EXPECT_POINTER(mrb_data_check_get_ptr(mrb, object, &tb_api_point_type), ==, &point);
    TB_TEST_EXPECT_POINTER(mrb_data_check_get_ptr(mrb, object, &tb_api_other_type), ==, NULL);
    TB_TEST_EXPECT_POINTER(mrb_data_check_get_ptr(mrb, mrb_fixnum_value(1), &tb_api_point_type), ==,
                           NULL);

    tb_api_data_check wrong_type = {object, &tb_api_other_type};
    TB_TEST_EXPECT(tb_api_raised(mrb, tb_api_rescue(mrb, tb_api_check_data, &wrong_type),
                                 E_TYPE_ERROR, "wrong argument type Point (expected Other)"));

    mrb_value untyped = mrb_obj_value(mrb_data_object_alloc(mrb, point_class, NULL, NULL));
    tb_api_data_check uninitialized = {untyped, &tb_api_point_type};
    TB_TEST_EXPECT(tb_api_raised(mrb, tb_api_rescue(mrb, tb_api_check_data, &uninitialized),
                                 E_TYPE_ERROR, "uninitialized ApiPoint (expected Point)"));

    tb_api_data_check not_data = {mrb_str_new_lit(mrb, "text"), &tb_api_point_type};
    TB_TEST_EXPECT(
        tb_api_raised(mrb, tb_api_rescue(mrb, tb_api_check_data, &not_data), E_TYPE_ERROR, NULL));
    mrb_close(mrb);
}

/* --- Symbols, ids and C pointers --------------------------------------- */

static mrb_value tb_api_to_sym(mrb_state *mrb, void *data)
{
    const mrb_value *name = (const mrb_value *)data;
    return mrb_symbol_value(mrb_obj_to_sym(mrb, *name));
}

/* mrb_obj_to_sym takes a symbol or a string, and nothing else. */
TB_TEST(mruby_api, obj_to_sym_takes_symbols_and_strings)
{
    mrb_state *mrb = mrb_open();
    TB_TEST_REQUIRE(mrb != NULL);
    mrb_sym expected = mrb_intern_lit(mrb, "name");
    TB_TEST_EXPECT(mrb_obj_to_sym(mrb, mrb_symbol_value(expected)) == expected);
    TB_TEST_EXPECT(mrb_obj_to_sym(mrb, mrb_str_new_lit(mrb, "name")) == expected);
    mrb_value number = mrb_fixnum_value(3);
    TB_TEST_EXPECT(tb_api_raised(mrb, tb_api_rescue(mrb, tb_api_to_sym, &number), E_TYPE_ERROR,
                                 "3 is not a symbol nor a string"));
    mrb_close(mrb);
}

/* A C pointer boxed into a value gives the same pointer back. */
TB_TEST(mruby_api, cptr_values_hold_their_pointer)
{
    mrb_state *mrb = mrb_open();
    TB_TEST_REQUIRE(mrb != NULL);
    int target = 0;
    mrb_value boxed = mrb_cptr_value(mrb, &target);
    TB_TEST_EXPECT(mrb_cptr_p(boxed));
    TB_TEST_EXPECT_POINTER(mrb_cptr(boxed), ==, &target);
    mrb_close(mrb);
}

/* --- C procs ------------------------------------------------------------ */

static mrb_value tb_api_env_first(mrb_state *mrb, mrb_value self)
{
    (void)self;
    return mrb_proc_cfunc_env_get(mrb, 0);
}

static mrb_value tb_api_env_beyond(mrb_state *mrb, mrb_value self)
{
    (void)self;
    return mrb_proc_cfunc_env_get(mrb, 5);
}

/* A C proc's body: its first argument, or nil when it has none. */
static mrb_value tb_api_yield_arg(mrb_state *mrb, mrb_value self)
{
    (void)self;
    const mrb_value *args = NULL;
    mrb_int count = 0;
    mrb_get_args(mrb, "*!", &args, &count);
    if (count == 0)
    {
        return mrb_nil_value();
    }
    return args[0];
}

static mrb_value tb_api_env_get_outside_a_proc(mrb_state *mrb, void *data)
{
    (void)data;
    return mrb_proc_cfunc_env_get(mrb, 0);
}

/* Calls proc from Ruby code, as Ruby calls a proc it was given: what
 * proc.call returned, or nil with the exception it raised in *exception. */
static mrb_value tb_api_call_from_ruby(mrb_state *mrb, mrb_value proc, mrb_value *exception)
{
    mrb_gv_set(mrb, mrb_intern_lit(mrb, "$tb_api_proc"), proc);
    mrb_value result = mrb_load_string(mrb, "$tb_api_proc.call");
    *exception = mrb_nil_value();
    if (mrb->exc != NULL)
    {
        *exception = mrb_obj_value(mrb->exc);
        mrb->exc = NULL;
        result = mrb_nil_value();
    }
    return result;
}

/* A C proc made with room for locals starts with them nil, and refuses an
 * index outside them; a C proc without an environment has no locals. */
TB_TEST(mruby_api, c_procs_read_their_environment)
{
    mrb_state *mrb = mrb_open();
    TB_TEST_REQUIRE(mrb != NULL);
    mrb_value exception = mrb_nil_value();
    mrb_value with_locals = mrb_obj_value(mrb_closure_new_cfunc(mrb, tb_api_env_first, 2));
    TB_TEST_EXPECT(mrb_nil_p(tb_api_call_from_ruby(mrb, with_locals, &exception)));
    TB_TEST_EXPECT(mrb_nil_p(exception));

    mrb_value kept[1] = {mrb_fixnum_value(42)};
    mrb_value with_value =
        mrb_obj_value(mrb_proc_new_cfunc_with_env(mrb, tb_api_env_first, 1, kept));
    TB_TEST_EXPECT(mrb_obj_eq(mrb, tb_api_call_from_ruby(mrb, with_value, &exception), kept[0]));

    mrb_value beyond = mrb_obj_value(mrb_closure_new_cfunc(mrb, tb_api_env_beyond, 2));
    tb_api_call_from_ruby(mrb, beyond, &exception);
    TB_TEST_EXPECT(tb_api_raised(mrb, exception, E_INDEX_ERROR,
                                 "Env index out of range: 5 (expected: 0 <= index < 2)"));

    mrb_value without_env = mrb_obj_value(mrb_proc_new_cfunc(mrb, tb_api_env_first));
    tb_api_call_from_ruby(mrb, without_env, &exception);
    TB_TEST_EXPECT(tb_api_raised(mrb, exception, E_TYPE_ERROR,
                                 "Can't get cfunc env from cfunc Proc without REnv"));

    TB_TEST_EXPECT(tb_api_raised(mrb, tb_api_rescue(mrb, tb_api_env_get_outside_a_proc, NULL),
                                 E_TYPE_ERROR, "Can't get cfunc env from non-cfunc proc"));
    mrb_close(mrb);
}

/* A C proc yields like a block, reports an arity of -1, and equals only a C
 * proc of the same function. */
TB_TEST(mruby_api, c_procs_yield_and_compare)
{
    mrb_state *mrb = mrb_open();
    TB_TEST_REQUIRE(mrb != NULL);
    mrb_value echo = mrb_obj_value(mrb_proc_new_cfunc(mrb, tb_api_yield_arg));
    mrb_value same = mrb_obj_value(mrb_proc_new_cfunc(mrb, tb_api_yield_arg));
    mrb_value other = mrb_obj_value(mrb_proc_new_cfunc(mrb, tb_api_env_first));
    mrb_value ruby_proc = mrb_load_string(mrb, "proc { |x| x }");
    TB_TEST_REQUIRE(mrb->exc == NULL);
    mrb_gc_register(mrb, ruby_proc);

    TB_TEST_EXPECT(mrb_obj_eq(mrb, mrb_yield(mrb, echo, mrb_fixnum_value(9)), mrb_fixnum_value(9)));
    mrb_value args[2] = {mrb_fixnum_value(4), mrb_fixnum_value(5)};
    TB_TEST_EXPECT(mrb_obj_eq(mrb, mrb_yield_argv(mrb, echo, 2, args), mrb_fixnum_value(4)));

    TB_TEST_EXPECT(mrb_obj_eq(mrb, mrb_funcall(mrb, echo, "arity", 0), mrb_fixnum_value(-1)));
    TB_TEST_EXPECT(mrb_test(mrb_funcall(mrb, echo, "==", 1, same)));
    TB_TEST_EXPECT(!mrb_test(mrb_funcall(mrb, echo, "==", 1, other)));
    TB_TEST_EXPECT(!mrb_test(mrb_funcall(mrb, ruby_proc, "==", 1, echo)));
    TB_TEST_EXPECT(!mrb_test(mrb_funcall(mrb, echo, "==", 1, ruby_proc)));
    mrb_close(mrb);
}

/* Calls a C proc with Proc#call straight from C, as the engine calls a
 * signal's handlers. */
static mrb_value tb_api_call_env_beyond(mrb_state *mrb, void *data)
{
    (void)data;
    mrb_value beyond = mrb_obj_value(mrb_closure_new_cfunc(mrb, tb_api_env_beyond, 2));
    return mrb_funcall(mrb, beyond, "call", 0);
}

/* A C proc called with Proc#call from C returns to C, with its value or
 * its exception, and leaves the state's calls as they were: the next call
 * from C and the next script run as if it had not been made. Before the
 * fix, the call ran on into the bytecode of the frame below it, and never
 * returned. */
TB_TEST(mruby_api, c_procs_called_from_c_return_to_c)
{
    mrb_state *mrb = mrb_open();
    TB_TEST_REQUIRE(mrb != NULL);
    mrb_value echo = mrb_obj_value(mrb_proc_new_cfunc(mrb, tb_api_yield_arg));
    mrb_gc_register(mrb, echo);
    TB_TEST_EXPECT(mrb_obj_eq(mrb, mrb_funcall(mrb, echo, "call", 1, mrb_fixnum_value(7)),
                              mrb_fixnum_value(7)));
    TB_TEST_EXPECT(mrb_nil_p(mrb_funcall(mrb, echo, "call", 0)));
    TB_TEST_REQUIRE(mrb->exc == NULL);

    TB_TEST_EXPECT(tb_api_raised(mrb, tb_api_rescue(mrb, tb_api_call_env_beyond, NULL),
                                 E_INDEX_ERROR,
                                 "Env index out of range: 5 (expected: 0 <= index < 2)"));

    mrb_gv_set(mrb, mrb_intern_lit(mrb, "$tb_api_echo"), echo);
    mrb_value from_ruby = mrb_load_string(mrb, "[$tb_api_echo.call(1), $tb_api_echo.(2), 3]");
    TB_TEST_REQUIRE(mrb->exc == NULL);
    mrb_value expected = mrb_load_string(mrb, "[1, 2, 3]");
    TB_TEST_EXPECT(mrb_equal(mrb, from_ruby, expected));
    TB_TEST_EXPECT(mrb_obj_eq(mrb, mrb_funcall(mrb, echo, "call", 1, mrb_fixnum_value(8)),
                              mrb_fixnum_value(8)));
    mrb_close(mrb);
}

/* --- Raising from C ----------------------------------------------------- */

static mrb_value tb_api_raise_value(mrb_state *mrb, void *data)
{
    const mrb_value *value = (const mrb_value *)data;
    mrb_exc_raise(mrb, *value);
}

typedef struct tb_api_sys_fail_call
{
    const char *message;
} tb_api_sys_fail_call;

static mrb_value tb_api_sys_fail(mrb_state *mrb, void *data)
{
    const tb_api_sys_fail_call *call = (const tb_api_sys_fail_call *)data;
    mrb_sys_fail(mrb, call->message);
}

static mrb_value tb_api_check_frozen(mrb_state *mrb, void *data)
{
    const mrb_value *value = (const mrb_value *)data;
    mrb_check_frozen_value(mrb, *value);
    return mrb_nil_value();
}

/* An exception made from C carries its message, and raising something that
 * is no exception is a TypeError. */
TB_TEST(mruby_api, exceptions_raised_from_c)
{
    mrb_state *mrb = mrb_open();
    TB_TEST_REQUIRE(mrb != NULL);
    mrb_value made = mrb_exc_new(mrb, E_ARGUMENT_ERROR, "made in C", 9);
    TB_TEST_EXPECT(tb_api_raised(mrb, tb_api_rescue(mrb, tb_api_raise_value, &made),
                                 E_ARGUMENT_ERROR, "made in C"));

    mrb_value number = mrb_fixnum_value(1);
    TB_TEST_EXPECT(tb_api_raised(mrb, tb_api_rescue(mrb, tb_api_raise_value, &number), E_TYPE_ERROR,
                                 "exception object expected"));

    mrb_warn(mrb, "the engine's runtime prints no warnings: %d", 1);
    mrb_print_error(mrb);
    mrb_close(mrb);
}

/* mrb_sys_fail raises a RuntimeError where there is no SystemCallError, and
 * lets SystemCallError._sys_fail raise where there is. */
TB_TEST(mruby_api, sys_fail_raises_through_system_call_error)
{
    mrb_state *mrb = mrb_open();
    TB_TEST_REQUIRE(mrb != NULL);
    tb_api_sys_fail_call no_such_call = {"no such call"};
    TB_TEST_EXPECT(tb_api_raised(mrb, tb_api_rescue(mrb, tb_api_sys_fail, &no_such_call),
                                 E_RUNTIME_ERROR, "no such call"));

    mrb_load_string(mrb, "class SystemCallError < StandardError\n"
                         "  def self._sys_fail(errno, message = 'none')\n"
                         "    raise self, message\n"
                         "  end\n"
                         "end\n");
    TB_TEST_REQUIRE(mrb->exc == NULL);
    struct RClass *system_call_error = mrb_class_get(mrb, "SystemCallError");
    tb_api_sys_fail_call from_errno = {"from errno"};
    TB_TEST_EXPECT(tb_api_raised(mrb, tb_api_rescue(mrb, tb_api_sys_fail, &from_errno),
                                 system_call_error, "from errno"));
    tb_api_sys_fail_call without_message = {NULL};
    TB_TEST_EXPECT(tb_api_raised(mrb, tb_api_rescue(mrb, tb_api_sys_fail, &without_message),
                                 system_call_error, "none"));
    mrb_close(mrb);
}

/* An immediate value counts as frozen, as a frozen object does; an object
 * that is not frozen passes. */
TB_TEST(mruby_api, check_frozen_value_refuses_frozen_values)
{
    mrb_state *mrb = mrb_open();
    TB_TEST_REQUIRE(mrb != NULL);
    mrb_value immediate = mrb_fixnum_value(5);
    TB_TEST_EXPECT(tb_api_raised(mrb, tb_api_rescue(mrb, tb_api_check_frozen, &immediate),
                                 E_FROZEN_ERROR, "can't modify frozen Integer"));
    mrb_value thawed = mrb_str_new_lit(mrb, "thawed");
    TB_TEST_EXPECT(mrb_nil_p(tb_api_rescue(mrb, tb_api_check_frozen, &thawed)));
    mrb_value frozen = mrb_obj_freeze(mrb, mrb_str_new_lit(mrb, "frozen"));
    TB_TEST_EXPECT(tb_api_raised(mrb, tb_api_rescue(mrb, tb_api_check_frozen, &frozen),
                                 E_FROZEN_ERROR, "can't modify frozen String"));
    mrb_close(mrb);
}

/* mrb_check_error reports an error left in the state once, and clears it. */
TB_TEST(mruby_api, check_error_reports_and_clears)
{
    mrb_state *mrb = mrb_open();
    TB_TEST_REQUIRE(mrb != NULL);
    TB_TEST_EXPECT(!mrb_check_error(mrb));
    mrb_load_string(mrb, "raise 'left behind'");
    TB_TEST_EXPECT(mrb->exc != NULL);
    TB_TEST_EXPECT(mrb_check_error(mrb));
    TB_TEST_EXPECT(mrb->exc == NULL);
    TB_TEST_EXPECT(!mrb_check_error(mrb));
    mrb_close(mrb);
}

/* --- Instance variables, class variables, constants and globals --------- */

typedef struct tb_api_iv_count
{
    int seen;
    int stop_after;
} tb_api_iv_count;

static int tb_api_count_iv(mrb_state *mrb, mrb_sym name, mrb_value value, void *data)
{
    (void)mrb;
    (void)name;
    (void)value;
    tb_api_iv_count *count = (tb_api_iv_count *)data;
    count->seen++;
    return count->seen == count->stop_after ? 1 : 0;
}

/* The instance variable functions treat values that hold none as empty, and
 * stop iterating when the callback asks. */
TB_TEST(mruby_api, instance_variables_from_c)
{
    mrb_state *mrb = mrb_open();
    TB_TEST_REQUIRE(mrb != NULL);
    mrb_sym a = mrb_intern_lit(mrb, "@a");
    mrb_sym b = mrb_intern_lit(mrb, "@b");
    mrb_value object = mrb_obj_new(mrb, mrb->object_class, 0, NULL);
    mrb_iv_set(mrb, object, a, mrb_fixnum_value(1));
    mrb_iv_set(mrb, object, b, mrb_fixnum_value(2));

    TB_TEST_EXPECT(mrb_iv_defined(mrb, object, a));
    TB_TEST_EXPECT(!mrb_iv_defined(mrb, object, mrb_intern_lit(mrb, "@c")));
    TB_TEST_EXPECT(!mrb_iv_defined(mrb, mrb_fixnum_value(1), a));
    TB_TEST_EXPECT(mrb_nil_p(mrb_iv_get(mrb, mrb_fixnum_value(1), a)));
    TB_TEST_EXPECT(mrb_obj_eq(mrb, mrb_attr_get(mrb, object, b), mrb_fixnum_value(2)));

    tb_api_iv_count every = {0, 0};
    mrb_iv_foreach(mrb, object, tb_api_count_iv, &every);
    TB_TEST_EXPECT_INT(every.seen, ==, 2);
    tb_api_iv_count first = {0, 1};
    mrb_iv_foreach(mrb, object, tb_api_count_iv, &first);
    TB_TEST_EXPECT_INT(first.seen, ==, 1);
    tb_api_iv_count none = {0, 0};
    mrb_iv_foreach(mrb, mrb_fixnum_value(1), tb_api_count_iv, &none);
    TB_TEST_EXPECT_INT(none.seen, ==, 0);

    TB_TEST_EXPECT(mrb_iv_name_sym_p(mrb, a));
    TB_TEST_EXPECT(!mrb_iv_name_sym_p(mrb, mrb_intern_lit(mrb, "@")));
    TB_TEST_EXPECT(!mrb_iv_name_sym_p(mrb, mrb_intern_lit(mrb, "a")));
    TB_TEST_EXPECT(!mrb_iv_name_sym_p(mrb, mrb_intern_lit(mrb, "@1")));
    mrb_close(mrb);
}

typedef struct tb_api_cv_lookup
{
    mrb_value module;
    mrb_sym name;
} tb_api_cv_lookup;

static mrb_value tb_api_cv_get(mrb_state *mrb, void *data)
{
    const tb_api_cv_lookup *lookup = (const tb_api_cv_lookup *)data;
    return mrb_cv_get(mrb, lookup->module, lookup->name);
}

/* A class variable read or written through a singleton class is the attached
 * class's, through an included module's proxy the module's, and a class
 * that never had a variable gets its first one. */
TB_TEST(mruby_api, class_variables_from_c)
{
    mrb_state *mrb = mrb_open();
    TB_TEST_REQUIRE(mrb != NULL);
    mrb_sym shared = mrb_intern_lit(mrb, "@@shared");
    mrb_sym mixed = mrb_intern_lit(mrb, "@@mixed");
    struct RClass *base = mrb_define_class(mrb, "ApiBase", mrb->object_class);
    struct RClass *mixin = mrb_define_module(mrb, "ApiMixin");
    struct RClass *derived = mrb_define_class(mrb, "ApiDerived", base);
    mrb_include_module(mrb, derived, mixin);
    mrb_value base_value = mrb_obj_value(base);
    mrb_value derived_value = mrb_obj_value(derived);

    mrb_cv_set(mrb, base_value, shared, mrb_fixnum_value(1));
    TB_TEST_EXPECT(mrb_cv_defined(mrb, derived_value, shared));
    TB_TEST_EXPECT(!mrb_cv_defined(mrb, derived_value, mixed));
    TB_TEST_EXPECT(mrb_obj_eq(mrb, mrb_cv_get(mrb, derived_value, shared), mrb_fixnum_value(1)));

    mrb_value singleton = mrb_singleton_class(mrb, derived_value);
    TB_TEST_EXPECT(mrb_obj_eq(mrb, mrb_cv_get(mrb, singleton, shared), mrb_fixnum_value(1)));
    mrb_cv_set(mrb, singleton, mrb_intern_lit(mrb, "@@fresh"), mrb_fixnum_value(3));
    TB_TEST_EXPECT(mrb_cv_defined(mrb, derived_value, mrb_intern_lit(mrb, "@@fresh")));

    mrb_value object = mrb_obj_new(mrb, mrb->object_class, 0, NULL);
    mrb_value object_singleton = mrb_singleton_class(mrb, object);
    mrb_cv_set(mrb, object_singleton, mrb_intern_lit(mrb, "@@own"), mrb_fixnum_value(4));
    TB_TEST_EXPECT(mrb_cv_defined(mrb, object_singleton, mrb_intern_lit(mrb, "@@own")));

    mrb_value proxy = mrb_obj_value(derived->super);
    mrb_cv_set(mrb, proxy, mixed, mrb_fixnum_value(5));
    TB_TEST_EXPECT(mrb_cv_defined(mrb, mrb_obj_value(mixin), mixed));

    mrb_value anonymous = mrb_obj_value(mrb_class_new(mrb, mrb->object_class));
    mrb_cv_set(mrb, anonymous, mrb_intern_lit(mrb, "@@first"), mrb_fixnum_value(6));
    TB_TEST_EXPECT(mrb_cv_defined(mrb, anonymous, mrb_intern_lit(mrb, "@@first")));

    tb_api_cv_lookup missing = {singleton, mrb_intern_lit(mrb, "@@missing")};
    TB_TEST_EXPECT(
        tb_api_raised(mrb, tb_api_rescue(mrb, tb_api_cv_get, &missing), E_NAME_ERROR, NULL));
    mrb_close(mrb);
}

/* A class variable written through a singleton class is the one its
 * attached class inherits, as a read through the singleton class finds: the
 * write must not give the subclass a second variable of the same name. */
TB_TEST(mruby_api, class_variables_set_through_a_singleton_class_reach_the_superclass)
{
    mrb_state *mrb = mrb_open();
    TB_TEST_REQUIRE(mrb != NULL);
    mrb_sym shared = mrb_intern_lit(mrb, "@@shared");
    struct RClass *base = mrb_define_class(mrb, "ApiSingletonBase", mrb->object_class);
    struct RClass *derived = mrb_define_class(mrb, "ApiSingletonDerived", base);
    mrb_value base_value = mrb_obj_value(base);
    mrb_value derived_value = mrb_obj_value(derived);
    mrb_cv_set(mrb, base_value, shared, mrb_fixnum_value(1));

    mrb_value singleton = mrb_singleton_class(mrb, derived_value);
    mrb_cv_set(mrb, singleton, shared, mrb_fixnum_value(2));

    TB_TEST_EXPECT(mrb_obj_eq(mrb, mrb_cv_get(mrb, base_value, shared), mrb_fixnum_value(2)));
    TB_TEST_EXPECT(mrb_obj_eq(mrb, mrb_cv_get(mrb, derived_value, shared), mrb_fixnum_value(2)));
    /* A class keeps its own class variables with its instance variables. */
    TB_TEST_EXPECT(!mrb_iv_defined(mrb, derived_value, shared));
    TB_TEST_EXPECT(mrb_iv_defined(mrb, base_value, shared));
    mrb_close(mrb);
}

static mrb_value tb_api_const_remove_from_integer(mrb_state *mrb, void *data)
{
    (void)data;
    mrb_const_remove(mrb, mrb_fixnum_value(1), mrb_intern_lit(mrb, "Anything"));
    return mrb_nil_value();
}

/* A constant removed from C is gone; constants live only in classes and
 * modules. A global removed from C reads as nil. */
TB_TEST(mruby_api, constants_and_globals_from_c)
{
    mrb_state *mrb = mrb_open();
    TB_TEST_REQUIRE(mrb != NULL);
    mrb_sym name = mrb_intern_lit(mrb, "ApiConstant");
    mrb_value object_class = mrb_obj_value(mrb->object_class);
    mrb_const_set(mrb, object_class, name, mrb_fixnum_value(1));
    TB_TEST_EXPECT(mrb_const_defined(mrb, object_class, name));
    mrb_const_remove(mrb, object_class, name);
    TB_TEST_EXPECT(!mrb_const_defined(mrb, object_class, name));
    TB_TEST_EXPECT(tb_api_raised(mrb, tb_api_rescue(mrb, tb_api_const_remove_from_integer, NULL),
                                 E_TYPE_ERROR, "constant look-up for non class/module"));

    mrb_sym global = mrb_intern_lit(mrb, "$api_global");
    mrb_gv_set(mrb, global, mrb_fixnum_value(2));
    TB_TEST_EXPECT(mrb_obj_eq(mrb, mrb_gv_get(mrb, global), mrb_fixnum_value(2)));
    mrb_gv_remove(mrb, global);
    TB_TEST_EXPECT(mrb_nil_p(mrb_gv_get(mrb, global)));
    mrb_close(mrb);
}

/* --- Several states ----------------------------------------------------- */

/* The symbols that the bytecode of state's Class#new sends, by its own
 * symbol table. */
static const mrb_sym *tb_api_class_new_symbols(mrb_state *mrb)
{
    mrb_method_t method = mrb_method_search(mrb, mrb->class_class, mrb_intern_lit(mrb, "new"));
    if (MRB_METHOD_UNDEF_P(method) || !MRB_METHOD_PROC_P(method))
    {
        return NULL;
    }
    const struct RProc *proc = MRB_METHOD_PROC(method);
    if (MRB_PROC_CFUNC_P(proc) || proc->body.irep == NULL || proc->body.irep->slen != 2)
    {
        return NULL;
    }
    return proc->body.irep->syms;
}

/* Each state's Class#new sends `allocate` and `initialize` by numbers of its
 * own symbol table, held by that state: a table shared by every state is
 * written by each that opens, so two states opened at once race on it, and
 * one whose symbols were numbered otherwise would send the other's. */
TB_TEST(mruby_api, each_state_holds_the_symbols_of_its_own_class_new)
{
    mrb_state *first = mrb_open();
    TB_TEST_REQUIRE(first != NULL);
    mrb_state *second = mrb_open();
    TB_TEST_REQUIRE(second != NULL);

    const mrb_sym *first_symbols = tb_api_class_new_symbols(first);
    const mrb_sym *second_symbols = tb_api_class_new_symbols(second);
    TB_TEST_REQUIRE(first_symbols != NULL);
    TB_TEST_REQUIRE(second_symbols != NULL);
    TB_TEST_EXPECT_POINTER(first_symbols, !=, second_symbols);
    TB_TEST_EXPECT(first_symbols[0] == mrb_intern_lit(first, "allocate"));
    TB_TEST_EXPECT(first_symbols[1] == mrb_intern_lit(first, "initialize"));
    TB_TEST_EXPECT(second_symbols[0] == mrb_intern_lit(second, "allocate"));
    TB_TEST_EXPECT(second_symbols[1] == mrb_intern_lit(second, "initialize"));

    mrb_value made = mrb_load_string(second, "Object.new.class == Object");
    TB_TEST_EXPECT(second->exc == NULL);
    TB_TEST_EXPECT(mrb_true_p(made));
    mrb_close(second);

    /* The first state still makes objects once the second is gone. */
    made = mrb_load_string(first, "Object.new.class == Object");
    TB_TEST_EXPECT(first->exc == NULL);
    TB_TEST_EXPECT(mrb_true_p(made));
    mrb_close(first);
}

/* How many states each thread opens, uses and closes in turn. */
#define TB_API_STATES_PER_THREAD 4

/* Two threads that open states at the same moment. */
typedef struct tb_api_opening_race
{
    tb_platform_atomic_size arrived; /* Threads that have reached the start. */
    tb_platform_atomic_size made;    /* Objects that the states made. */
} tb_api_opening_race;

/* Waits until both threads have arrived, then opens states one after
 * another and makes an object in each through Class#new. */
static void tb_api_open_states(void *argument)
{
    tb_api_opening_race *race = (tb_api_opening_race *)argument;
    (void)tb_platform_atomic_size_add(&race->arrived, 1);
    while (tb_platform_atomic_size_load(&race->arrived) < 2)
    {
        tb_thread_relax();
    }
    for (size_t round = 0; round < TB_API_STATES_PER_THREAD; round++)
    {
        mrb_state *mrb = mrb_open();
        if (mrb == NULL)
        {
            continue;
        }
        mrb_value made = mrb_load_string(mrb, "Object.new.class == Object");
        if (mrb->exc == NULL && mrb_true_p(made))
        {
            (void)tb_platform_atomic_size_add(&race->made, 1);
        }
        mrb_close(mrb);
    }
}

/* States opened on two threads at once share no data that opening writes:
 * ThreadSanitizer reports a race on any, and each state makes its objects. */
TB_TEST(mruby_api, states_open_on_two_threads_at_once)
{
    tb_api_opening_race race = TB_ZERO;
    tb_thread first = {0};
    tb_thread second = {0};
    tb_thread_create(&first, tb_api_open_states, &race);
    tb_thread_create(&second, tb_api_open_states, &race);
    tb_thread_join(&first);
    tb_thread_join(&second);
    TB_TEST_EXPECT_UINT(tb_platform_atomic_size_load(&race.made), ==, 2 * TB_API_STATES_PER_THREAD);
}

/* --- Exits and running out of memory ------------------------------------ */

static void tb_api_raise_at_exit(mrb_state *mrb)
{
    mrb_raise(mrb, E_RUNTIME_ERROR, "raised while closing");
}

static int tb_api_exits_run = 0;

static void tb_api_count_exit(mrb_state *mrb)
{
    (void)mrb;
    tb_api_exits_run++;
}

/* A function run when the state closes may raise; the rest still run, and
 * the state still closes. */
TB_TEST(mruby_api, atexit_functions_that_raise_are_ignored)
{
    mrb_state *mrb = mrb_open();
    TB_TEST_REQUIRE(mrb != NULL);
    tb_api_exits_run = 0;
    mrb_state_atexit(mrb, tb_api_count_exit);
    mrb_state_atexit(mrb, tb_api_raise_at_exit);
    mrb_close(mrb);
    TB_TEST_EXPECT_INT(tb_api_exits_run, ==, 1);
}

/* The allocator of a state that runs out of memory at the allocation
 * numbered fail_at: that one, and the retry mruby makes after collecting
 * garbage, fail; the rest succeed. */
typedef struct tb_api_exhaustion
{
    size_t allocations;
    size_t fail_at;
} tb_api_exhaustion;

/* How many allocations fail in a row: the first attempt and the retry. */
#define TB_API_FAILED_IN_A_ROW 2

static void *tb_api_exhausting_allocf(mrb_state *mrb, void *pointer, size_t size, void *data)
{
    (void)mrb;
    tb_api_exhaustion *exhaustion = (tb_api_exhaustion *)data;
    if (size == 0)
    {
        tb_free(pointer);
        return NULL;
    }
    size_t number = exhaustion->allocations;
    exhaustion->allocations++;
    if (number >= exhaustion->fail_at && number - exhaustion->fail_at < TB_API_FAILED_IN_A_ROW)
    {
        return NULL;
    }
    return tb_try_realloc(pointer, size);
}

/* How many of the first allocations of mrb_open each fail in turn, and how
 * many more points spread over the rest are tried. */
#define TB_API_EARLY_FAILURES 48
#define TB_API_LATER_FAILURES 48

/* A state that runs out of memory anywhere while it opens fails to open,
 * cleanly: no state, and nothing leaked. Early failures come before the
 * state has its NoMemoryError; later ones raise it. */
TB_TEST(mruby_api, opening_a_state_survives_running_out_of_memory)
{
    tb_api_exhaustion counting = {0, SIZE_MAX};
    mrb_state *opened = mrb_open_allocf(tb_api_exhausting_allocf, &counting);
    TB_TEST_REQUIRE(opened != NULL);
    mrb_close(opened);
    size_t total = counting.allocations;
    TB_TEST_REQUIRE_UINT(total, >, TB_API_EARLY_FAILURES);

    size_t step = total / TB_API_LATER_FAILURES;
    for (size_t index = 0; index < TB_API_EARLY_FAILURES + TB_API_LATER_FAILURES; index++)
    {
        size_t fail_at = index;
        if (index >= TB_API_EARLY_FAILURES)
        {
            fail_at = (index - TB_API_EARLY_FAILURES) * step + step / 2;
        }
        tb_api_exhaustion exhaustion = {0, fail_at};
        mrb_state *mrb = mrb_open_allocf(tb_api_exhausting_allocf, &exhaustion);
        TB_TEST_CONTEXT("allocation %zu of %zu fails", fail_at, total);
        if (mrb != NULL)
        {
            /* The failed allocation was one mruby could do without. */
            mrb_close(mrb);
        }
    }
}

/* Source of nested scopes: a class, methods, and blocks in blocks. */
static const char tb_api_nested_source[] =
    "class Nested\n"
    "  def outer(list)\n"
    "    list.map { |item| [1, 2].map { |x| \"#{item}-#{x}\" } }\n"
    "  end\n"
    "\n"
    "  def self.make(n) = Array.new(n) { |i| i * 2.5 }\n"
    "end\n";

/* Compiles the nested source without running it. */
static mrb_value tb_api_compile_nested(mrb_state *mrb, void *data)
{
    mrb_ccontext **context = (mrb_ccontext **)data;
    *context = mrb_ccontext_new(mrb);
    (*context)->no_exec = TRUE;
    (void)mrb_load_nstring_cxt(mrb, tb_api_nested_source, sizeof(tb_api_nested_source) - 1,
                               *context);
    return mrb_nil_value();
}

/* Compiling that runs out of memory at any allocation fails, cleanly: what
 * the parser and the code generator held, in every scope still open, is
 * released, which the test's leak check sees, and the state compiles again. */
TB_TEST(mruby_api, compiling_survives_running_out_of_memory)
{
    tb_api_exhaustion exhaustion = {0, SIZE_MAX};
    mrb_state *mrb = mrb_open_allocf(tb_api_exhausting_allocf, &exhaustion);
    TB_TEST_REQUIRE(mrb != NULL);
    mrb_ccontext *context = NULL;
    size_t before = exhaustion.allocations;
    mrb_bool raised = FALSE;
    (void)mrb_protect_error(mrb, tb_api_compile_nested, &context, &raised);
    TB_TEST_REQUIRE(!raised && mrb->exc == NULL);
    mrb_ccontext_free(mrb, context);
    size_t total = exhaustion.allocations - before;
    TB_TEST_REQUIRE_UINT(total, >, 50);

    for (size_t failure = 0; failure < total; failure++)
    {
        context = NULL;
        exhaustion.fail_at = exhaustion.allocations + failure;
        (void)mrb_protect_error(mrb, tb_api_compile_nested, &context, &raised);
        mrb->exc = NULL;
        exhaustion.fail_at = SIZE_MAX;
        if (context != NULL)
        {
            mrb_ccontext_free(mrb, context);
        }
    }
    exhaustion.fail_at = SIZE_MAX;
    context = NULL;
    (void)mrb_protect_error(mrb, tb_api_compile_nested, &context, &raised);
    TB_TEST_EXPECT(!raised && mrb->exc == NULL);
    mrb_ccontext_free(mrb, context);
    mrb_close(mrb);
}
