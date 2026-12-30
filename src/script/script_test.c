/* Badger::Test (badger/script.h, docs/tools.md): the small test library
 * `badger test` runs, written in C as decision 0007 has the Ruby API. A test
 * is a subclass of Badger::Test whose public methods begin with test_; its
 * assertions raise Badger::Test::Failure, whose backtrace's first frame is
 * the line of the assertion; and run_main runs a tool's main(args) with the
 * console captured. A state defines it only when its configuration asks. */
#include "badger/script.h"

#include "script_internal.h"

#include "badger/assert.h"
#include "badger/memory.h"
#include "badger/str.h"

#include <mruby.h>
#include <mruby/array.h>
#include <mruby/class.h>
#include <mruby/error.h>
#include <mruby/internal.h>
#include <mruby/proc.h>
#include <mruby/string.h>
#include <mruby/variable.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* What a test method's name begins with. */
#define TB_SCRIPT_TEST_PREFIX "test_"
/* The entry point run_main requires and calls: a tool's (decision 0011). */
#define TB_SCRIPT_TEST_ENTRY "main"

/* The classes defined under Badger::Test, in the order they were defined,
 * kept on Badger::Test under a name no script can write (it has no "@"). */
#define TB_SCRIPT_TEST_CLASSES "__tb_test_classes__"
/* The tests the last count collected, [class, method] pairs, kept there too. */
#define TB_SCRIPT_TEST_LIST "__tb_test_list__"

static struct RClass *tb_script_test_class(mrb_state *mrb)
{
    return mrb_class_get_under(mrb, mrb_module_get(mrb, "Badger"), "Test");
}

static struct RClass *tb_script_test_failure(mrb_state *mrb)
{
    return mrb_class_get_under(mrb, tb_script_test_class(mrb), "Failure");
}

/* Raises Badger::Test::Failure with `message`. */
static mrb_noreturn void tb_script_test_fail(mrb_state *mrb, mrb_value message)
{
    mrb_exc_raise(mrb, mrb_exc_new_str(mrb, tb_script_test_failure(mrb), message));
}

/* ---------------------------------------------------------------------------
 * The assertions.
 * ------------------------------------------------------------------------- */

/* assert_equal(expected, actual): actual == expected. */
static mrb_value tb_script_test_assert_equal(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_value expected = mrb_nil_value();
    mrb_value actual = mrb_nil_value();
    mrb_get_args(mrb, "oo", &expected, &actual);
    if (mrb_equal(mrb, actual, expected))
    {
        return mrb_true_value();
    }
    mrb_value message = mrb_str_new_lit(mrb, "expected ");
    mrb_str_cat_str(mrb, message, mrb_inspect(mrb, expected));
    mrb_str_cat_lit(mrb, message, ", got ");
    mrb_str_cat_str(mrb, message, mrb_inspect(mrb, actual));
    tb_script_test_fail(mrb, message);
}

/* assert_true(value) and assert_false(value): the value is exactly true, or
 * exactly false; nil and other objects are neither. */
static mrb_value tb_script_test_assert_is(mrb_state *mrb, bool wanted)
{
    mrb_value value = mrb_nil_value();
    mrb_get_args(mrb, "o", &value);
    if ((wanted && mrb_true_p(value)) || (!wanted && mrb_false_p(value)))
    {
        return mrb_true_value();
    }
    mrb_value message =
        mrb_str_new_cstr(mrb, wanted ? "expected true, got " : "expected false, got ");
    mrb_str_cat_str(mrb, message, mrb_inspect(mrb, value));
    tb_script_test_fail(mrb, message);
}

static mrb_value tb_script_test_assert_true(mrb_state *mrb, mrb_value self)
{
    (void)self;
    return tb_script_test_assert_is(mrb, true);
}

static mrb_value tb_script_test_assert_false(mrb_state *mrb, mrb_value self)
{
    (void)self;
    return tb_script_test_assert_is(mrb, false);
}

/* assert_includes(collection, item): collection.include?(item). */
static mrb_value tb_script_test_assert_includes(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_value collection = mrb_nil_value();
    mrb_value item = mrb_nil_value();
    mrb_get_args(mrb, "oo", &collection, &item);
    mrb_value included =
        mrb_funcall_argv(mrb, collection, mrb_intern_lit(mrb, "include?"), 1, &item);
    if (mrb_test(included))
    {
        return mrb_true_value();
    }
    mrb_value message = mrb_str_new_lit(mrb, "expected ");
    mrb_str_cat_str(mrb, message, mrb_inspect(mrb, collection));
    mrb_str_cat_lit(mrb, message, " to include ");
    mrb_str_cat_str(mrb, message, mrb_inspect(mrb, item));
    tb_script_test_fail(mrb, message);
}

static mrb_value tb_script_test_yield(mrb_state *mrb, void *userdata)
{
    const mrb_value *block = (const mrb_value *)userdata;
    return mrb_yield_argv(mrb, *block, 0, NULL);
}

/* assert_raises(error_class) do ... end: the block raises an error_class,
 * which is returned. A Failure of an assertion in the block goes on up,
 * unless it is what was asked for. */
static mrb_value tb_script_test_assert_raises(mrb_state *mrb, mrb_value self)
{
    (void)self;
    struct RClass *wanted = NULL;
    mrb_value block = mrb_nil_value();
    mrb_get_args(mrb, "c&!", &wanted, &block);
    mrb_bool raised = FALSE;
    mrb_value exception = mrb_protect_error(mrb, tb_script_test_yield, &block, &raised);
    if (raised && mrb_obj_is_kind_of(mrb, exception, wanted))
    {
        return exception;
    }
    if (raised && mrb_obj_is_kind_of(mrb, exception, tb_script_test_failure(mrb)))
    {
        mrb_exc_raise(mrb, exception);
    }
    mrb_value message = mrb_str_new_lit(mrb, "expected ");
    mrb_str_cat_cstr(mrb, message, mrb_class_name(mrb, wanted));
    if (!raised)
    {
        mrb_str_cat_lit(mrb, message, " to be raised, but nothing was");
        tb_script_test_fail(mrb, message);
    }
    mrb_str_cat_lit(mrb, message, " to be raised, got ");
    mrb_str_cat_cstr(mrb, message, mrb_obj_classname(mrb, exception));
    mrb_str_cat_lit(mrb, message, ": ");
    mrb_str_cat_str(
        mrb, message,
        mrb_obj_as_string(
            mrb, mrb_funcall_argv(mrb, exception, mrb_intern_lit(mrb, "message"), 0, NULL)));
    tb_script_test_fail(mrb, message);
}

/* ---------------------------------------------------------------------------
 * run_main.
 * ------------------------------------------------------------------------- */

/* What main writes, while run_main runs it: each stream's bytes. */
typedef struct tb_script_test_capture
{
    char *bytes[2];
    size_t length[2];
    size_t capacity[2];
} tb_script_test_capture;

static bool tb_script_test_capture_write(void *context, tb_script_stream stream, const char *bytes,
                                         size_t length)
{
    tb_script_test_capture *capture = (tb_script_test_capture *)context;
    size_t which = stream == TB_SCRIPT_ERROR ? 1 : 0;
    size_t needed = capture->length[which] + length;
    if (needed < length)
    {
        return false;
    }
    if (needed > capture->capacity[which])
    {
        size_t capacity = capture->capacity[which] == 0 ? 256 : capture->capacity[which];
        while (capacity < needed)
        {
            capacity = capacity * 2;
        }
        capture->bytes[which] = (char *)tb_realloc(capture->bytes[which], capacity);
        capture->capacity[which] = capacity;
    }
    if (length > 0)
    {
        memcpy(capture->bytes[which] + capture->length[which], bytes, length);
    }
    capture->length[which] = needed;
    return true;
}

/* main's standard input is empty: run_main gives it nothing to read. */
static bool tb_script_test_capture_read(void *context, char *bytes, size_t capacity, size_t *length)
{
    (void)context;
    (void)bytes;
    (void)capacity;
    *length = 0;
    return true;
}

static bool tb_script_test_capture_flush(void *context)
{
    (void)context;
    return true;
}

/* What run_main sets aside while main runs, and puts back after. */
typedef struct tb_script_test_saved
{
    const tb_script_console *console;
    char *input;
    size_t input_length;
    size_t input_capacity;
    bool input_ended;
    mrb_value argv;
} tb_script_test_saved;

static mrb_value tb_script_test_call_main(mrb_state *mrb, void *userdata)
{
    const mrb_value *args = (const mrb_value *)userdata;
    return mrb_funcall_argv(mrb, mrb_top_self(mrb), mrb_intern_lit(mrb, TB_SCRIPT_TEST_ENTRY), 1,
                            args);
}

/* Writes what main raised and did not rescue to the captured standard
 * error, as a tool's run writes it: where, the message and the class, then
 * each frame it came through. */
static void tb_script_test_write_raised(mrb_state *mrb, tb_script_test_capture *capture,
                                        mrb_value exception)
{
    mrb_value text = mrb_str_new(mrb, NULL, 0);
    mrb_value backtrace = mrb_exc_backtrace(mrb, exception);
    mrb_int frames = mrb_array_p(backtrace) ? RARRAY_LEN(backtrace) : 0;
    if (frames > 0 && mrb_string_p(RARRAY_PTR(backtrace)[0]))
    {
        mrb_str_cat_str(mrb, text, RARRAY_PTR(backtrace)[0]);
        mrb_str_cat_lit(mrb, text, ": ");
    }
    mrb_str_cat_str(
        mrb, text,
        mrb_obj_as_string(
            mrb, mrb_funcall_argv(mrb, exception, mrb_intern_lit(mrb, "message"), 0, NULL)));
    mrb_str_cat_lit(mrb, text, " (");
    mrb_str_cat_cstr(mrb, text, mrb_obj_classname(mrb, exception));
    mrb_str_cat_lit(mrb, text, ")\n");
    for (mrb_int index = 1; index < frames; index++)
    {
        mrb_value frame = RARRAY_PTR(backtrace)[index];
        if (mrb_string_p(frame))
        {
            mrb_str_cat_lit(mrb, text, "\tfrom ");
            mrb_str_cat_str(mrb, text, frame);
            mrb_str_cat_lit(mrb, text, "\n");
        }
    }
    (void)tb_script_test_capture_write(capture, TB_SCRIPT_ERROR, RSTRING_PTR(text),
                                       (size_t)RSTRING_LEN(text));
}

/* The exit code of what main raised: a SystemExit's status, or 1. */
static mrb_int tb_script_test_exit_code(mrb_state *mrb, mrb_value exception)
{
    if (!tb_str_equal(mrb_obj_classname(mrb, exception), "SystemExit"))
    {
        return 1;
    }
    mrb_value status = mrb_iv_get(mrb, exception, mrb_intern_lit(mrb, "@status"));
    return mrb_integer_p(status) ? mrb_integer(status) : 0;
}

/* Sets the console and the input aside for a capture, and ARGV to `args`. */
static void tb_script_test_set_aside(mrb_state *mrb, tb_script_test_saved *saved,
                                     const tb_script_console *capture, mrb_value args)
{
    tb_script *script = (tb_script *)mrb->ud;
    saved->console = script->console;
    saved->input = script->input;
    saved->input_length = script->input_length;
    saved->input_capacity = script->input_capacity;
    saved->input_ended = script->input_ended;
    script->console = capture;
    script->input = NULL;
    script->input_length = 0;
    script->input_capacity = 0;
    script->input_ended = false;
    saved->argv = mrb_nil_value();
    mrb_sym argv = mrb_intern_lit(mrb, "ARGV");
    if (mrb_const_defined(mrb, mrb_obj_value(mrb->object_class), argv))
    {
        mrb_value current = mrb_const_get(mrb, mrb_obj_value(mrb->object_class), argv);
        if (mrb_array_p(current))
        {
            saved->argv = mrb_ary_new_from_values(mrb, RARRAY_LEN(current), RARRAY_PTR(current));
            mrb_ary_replace(mrb, current, args);
        }
    }
}

static void tb_script_test_put_back(mrb_state *mrb, const tb_script_test_saved *saved)
{
    tb_script *script = (tb_script *)mrb->ud;
    tb_free(script->input);
    script->console = saved->console;
    script->input = saved->input;
    script->input_length = saved->input_length;
    script->input_capacity = saved->input_capacity;
    script->input_ended = saved->input_ended;
    if (mrb_array_p(saved->argv))
    {
        mrb_value current =
            mrb_const_get(mrb, mrb_obj_value(mrb->object_class), mrb_intern_lit(mrb, "ARGV"));
        mrb_ary_replace(mrb, current, saved->argv);
    }
}

/* run_main(args): requires main.rb, calls main(args) with the console
 * captured and no input, and returns a Badger::Test::Result of its exit
 * code, standard output and standard error, as `badger run` would have
 * ended and written. */
static mrb_value tb_script_test_run_main(mrb_state *mrb, mrb_value self)
{
    mrb_value args = mrb_nil_value();
    mrb_get_args(mrb, "A", &args);
    mrb_value entry = mrb_str_new_lit(mrb, TB_SCRIPT_TEST_ENTRY);
    (void)mrb_funcall_argv(mrb, self, mrb_intern_lit(mrb, "require"), 1, &entry);
    if (!mrb_obj_respond_to(mrb, mrb->object_class, mrb_intern_lit(mrb, TB_SCRIPT_TEST_ENTRY)))
    {
        mrb_raise(mrb, mrb_class_get_under(mrb, mrb_module_get(mrb, "Badger"), "Error"),
                  "run_main calls main(args), which main.rb does not define");
    }
    tb_script_test_capture capture = TB_ZERO;
    const tb_script_console console = {tb_script_test_capture_write, tb_script_test_capture_read,
                                       tb_script_test_capture_flush, &capture};
    tb_script_test_saved saved = {0};
    tb_script_test_set_aside(mrb, &saved, &console, args);
    mrb_bool raised = FALSE;
    mrb_value exception = mrb_protect_error(mrb, tb_script_test_call_main, &args, &raised);
    mrb_int code = 0;
    if (raised)
    {
        code = tb_script_test_exit_code(mrb, exception);
        if (!tb_str_equal(mrb_obj_classname(mrb, exception), "SystemExit"))
        {
            tb_script_test_write_raised(mrb, &capture, exception);
        }
    }
    tb_script_test_put_back(mrb, &saved);
    mrb_value result = mrb_obj_value(mrb_obj_alloc(
        mrb, MRB_TT_OBJECT, mrb_class_get_under(mrb, tb_script_test_class(mrb), "Result")));
    mrb_iv_set(mrb, result, mrb_intern_lit(mrb, "@exit_code"), mrb_int_value(mrb, code));
    mrb_iv_set(mrb, result, mrb_intern_lit(mrb, "@stdout"),
               mrb_str_new(mrb, capture.bytes[0], (mrb_int)capture.length[0]));
    mrb_iv_set(mrb, result, mrb_intern_lit(mrb, "@stderr"),
               mrb_str_new(mrb, capture.bytes[1], (mrb_int)capture.length[1]));
    tb_free(capture.bytes[0]);
    tb_free(capture.bytes[1]);
    return result;
}

static mrb_value tb_script_test_result_exit_code(mrb_state *mrb, mrb_value self)
{
    return mrb_iv_get(mrb, self, mrb_intern_lit(mrb, "@exit_code"));
}

static mrb_value tb_script_test_result_stdout(mrb_state *mrb, mrb_value self)
{
    return mrb_iv_get(mrb, self, mrb_intern_lit(mrb, "@stdout"));
}

static mrb_value tb_script_test_result_stderr(mrb_state *mrb, mrb_value self)
{
    return mrb_iv_get(mrb, self, mrb_intern_lit(mrb, "@stderr"));
}

/* ---------------------------------------------------------------------------
 * The classes defined, and the definition.
 * ------------------------------------------------------------------------- */

/* Badger::Test.inherited(subclass): each class of tests, kept in order. */
static mrb_value tb_script_test_inherited(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_value subclass = mrb_nil_value();
    mrb_get_args(mrb, "o", &subclass);
    mrb_value classes = mrb_iv_get(mrb, mrb_obj_value(tb_script_test_class(mrb)),
                                   mrb_intern_lit(mrb, TB_SCRIPT_TEST_CLASSES));
    if (mrb_array_p(classes))
    {
        mrb_ary_push(mrb, classes, subclass);
    }
    return mrb_nil_value();
}

static mrb_value tb_script_test_define_body(mrb_state *mrb, void *userdata)
{
    (void)userdata;
    struct RClass *badger = mrb_module_get(mrb, "Badger");
    struct RClass *error = mrb_class_get_under(mrb, badger, "Error");
    struct RClass *test = mrb_define_class_under(mrb, badger, "Test", mrb->object_class);
    mrb_iv_set(mrb, mrb_obj_value(test), mrb_intern_lit(mrb, TB_SCRIPT_TEST_CLASSES),
               mrb_ary_new(mrb));
    mrb_iv_set(mrb, mrb_obj_value(test), mrb_intern_lit(mrb, TB_SCRIPT_TEST_LIST),
               mrb_ary_new(mrb));
    mrb_define_class_method(mrb, test, "inherited", tb_script_test_inherited, MRB_ARGS_REQ(1));
    mrb_define_class_under(mrb, test, "Failure", error);
    struct RClass *result = mrb_define_class_under(mrb, test, "Result", mrb->object_class);
    mrb_define_method(mrb, result, "exit_code", tb_script_test_result_exit_code, MRB_ARGS_NONE());
    mrb_define_method(mrb, result, "stdout", tb_script_test_result_stdout, MRB_ARGS_NONE());
    mrb_define_method(mrb, result, "stderr", tb_script_test_result_stderr, MRB_ARGS_NONE());
    mrb_define_method(mrb, test, "assert_equal", tb_script_test_assert_equal, MRB_ARGS_REQ(2));
    mrb_define_method(mrb, test, "assert_true", tb_script_test_assert_true, MRB_ARGS_REQ(1));
    mrb_define_method(mrb, test, "assert_false", tb_script_test_assert_false, MRB_ARGS_REQ(1));
    mrb_define_method(mrb, test, "assert_includes", tb_script_test_assert_includes,
                      MRB_ARGS_REQ(2));
    mrb_define_method(mrb, test, "assert_raises", tb_script_test_assert_raises,
                      MRB_ARGS_REQ(1) | MRB_ARGS_BLOCK());
    mrb_define_method(mrb, test, "run_main", tb_script_test_run_main, MRB_ARGS_REQ(1));
    return mrb_nil_value();
}

tb_script_result tb_script_test_define(tb_script *script)
{
    mrb_state *mrb = script->mrb;
    mrb_bool raised = FALSE;
    mrb_value exception = mrb_protect_error(mrb, tb_script_test_define_body, NULL, &raised);
    if (raised)
    {
        mrb->exc = mrb_obj_ptr(exception);
        return tb_script_fail_raised(script);
    }
    script->test_defined = true;
    return TB_SCRIPT_OK;
}

/* ---------------------------------------------------------------------------
 * Listing and running tests.
 * ------------------------------------------------------------------------- */

void tb_script_test_release(tb_script *script)
{
    for (size_t index = 0; index < script->test_count; index++)
    {
        tb_script_release_text(&script->test_names[index]);
    }
    tb_free(script->test_names);
    script->test_names = NULL;
    script->test_count = 0;
}

/* The test methods of one class, collected while the method tables are walked. */
typedef struct tb_script_test_methods
{
    mrb_value names; /* An Array of Symbols. */
} tb_script_test_methods;

static int tb_script_test_collect_method(mrb_state *mrb, mrb_sym name, mrb_method_t method,
                                         void *userdata)
{
    (void)method;
    tb_script_test_methods *methods = (tb_script_test_methods *)userdata;
    const char *text = mrb_sym_name(mrb, name);
    if (text != NULL && tb_str_starts_with(text, TB_SCRIPT_TEST_PREFIX))
    {
        mrb_ary_push(mrb, methods->names, mrb_symbol_value(name));
    }
    return 0;
}

/* Whether a class answers a method publicly. */
static bool tb_script_test_public(mrb_state *mrb, struct RClass *klass, mrb_sym name)
{
    mrb_method_t method = mrb_method_search(mrb, klass, name);
    if (MRB_METHOD_UNDEF_P(method))
    {
        return false;
    }
    uint32_t visibility = MRB_METHOD_VISIBILITY(method);
    return visibility == MRB_METHOD_PUBLIC_FL || visibility == MRB_METHOD_VDEFAULT_FL;
}

static bool tb_script_test_listed(mrb_state *mrb, mrb_value names, mrb_sym name)
{
    for (mrb_int index = 0; index < RARRAY_LEN(names); index++)
    {
        if (mrb_symbol(RARRAY_PTR(names)[index]) == name)
        {
            return true;
        }
    }
    (void)mrb;
    return false;
}

/* The test methods a class answers, its own and those of the classes
 * between it and Badger::Test, each once, in the order of their names. */
static mrb_value tb_script_test_methods_of(mrb_state *mrb, struct RClass *klass)
{
    struct RClass *test = tb_script_test_class(mrb);
    tb_script_test_methods found = {mrb_ary_new(mrb)};
    for (struct RClass *walked = klass; walked != NULL && walked != test; walked = walked->super)
    {
        if (walked->tt == MRB_TT_ICLASS)
        {
            continue;
        }
        mrb_mt_foreach(mrb, walked, tb_script_test_collect_method, &found);
    }
    mrb_value names = mrb_ary_new(mrb);
    for (mrb_int index = 0; index < RARRAY_LEN(found.names); index++)
    {
        mrb_sym name = mrb_symbol(RARRAY_PTR(found.names)[index]);
        if (tb_script_test_public(mrb, klass, name) && !tb_script_test_listed(mrb, names, name))
        {
            mrb_ary_push(mrb, names, mrb_symbol_value(name));
        }
    }
    /* An insertion sort: a class holds a few tests. */
    for (mrb_int index = 1; index < RARRAY_LEN(names); index++)
    {
        mrb_value moved = RARRAY_PTR(names)[index];
        const char *moved_name = mrb_sym_name(mrb, mrb_symbol(moved));
        mrb_int place = index;
        while (place > 0 &&
               tb_str_compare(mrb_sym_name(mrb, mrb_symbol(RARRAY_PTR(names)[place - 1])),
                              moved_name) > 0)
        {
            mrb_ary_set(mrb, names, place, RARRAY_PTR(names)[place - 1]);
            place = place - 1;
        }
        mrb_ary_set(mrb, names, place, moved);
    }
    return names;
}

typedef struct tb_script_test_collection
{
    tb_script *script;
} tb_script_test_collection;

/* Builds the list of [class, method] pairs, and their names, "Class#test_x". */
static mrb_value tb_script_test_collect_body(mrb_state *mrb, void *userdata)
{
    tb_script_test_collection *collection = (tb_script_test_collection *)userdata;
    tb_script *script = collection->script;
    mrb_value test = mrb_obj_value(tb_script_test_class(mrb));
    mrb_value classes = mrb_iv_get(mrb, test, mrb_intern_lit(mrb, TB_SCRIPT_TEST_CLASSES));
    mrb_value list = mrb_ary_new(mrb);
    for (mrb_int index = 0; mrb_array_p(classes) && index < RARRAY_LEN(classes); index++)
    {
        mrb_value klass = RARRAY_PTR(classes)[index];
        mrb_value methods = tb_script_test_methods_of(mrb, mrb_class_ptr(klass));
        for (mrb_int method = 0; method < RARRAY_LEN(methods); method++)
        {
            mrb_value pair[2] = {klass, RARRAY_PTR(methods)[method]};
            mrb_ary_push(mrb, list, mrb_ary_new_from_values(mrb, 2, pair));
        }
    }
    mrb_iv_set(mrb, test, mrb_intern_lit(mrb, TB_SCRIPT_TEST_LIST), list);
    size_t count = (size_t)RARRAY_LEN(list);
    script->test_names = (char **)tb_calloc(count == 0 ? 1 : count, sizeof(char *));
    for (size_t index = 0; index < count; index++)
    {
        mrb_value pair = RARRAY_PTR(list)[index];
        mrb_value name =
            mrb_str_new_cstr(mrb, mrb_class_name(mrb, mrb_class_ptr(RARRAY_PTR(pair)[0])));
        mrb_str_cat_lit(mrb, name, "#");
        mrb_str_cat_cstr(mrb, name, mrb_sym_name(mrb, mrb_symbol(RARRAY_PTR(pair)[1])));
        script->test_names[index] = tb_script_copy(RSTRING_PTR(name), (size_t)RSTRING_LEN(name));
        script->test_count = index + 1;
    }
    return mrb_nil_value();
}

size_t tb_script_test_count(tb_script *script)
{
    TB_ASSERT(script != NULL);
    tb_script_test_release(script);
    if (!script->test_defined)
    {
        return 0;
    }
    mrb_state *mrb = script->mrb;
    int arena = mrb_gc_arena_save(mrb);
    tb_script_test_collection collection = {script};
    mrb_bool raised = FALSE;
    (void)mrb_protect_error(mrb, tb_script_test_collect_body, &collection, &raised);
    mrb->exc = NULL;
    mrb_gc_arena_restore(mrb, arena);
    if (raised)
    {
        tb_script_test_release(script);
    }
    return script->test_count;
}

const char *tb_script_test_name(const tb_script *script, size_t index)
{
    TB_ASSERT(script != NULL && index < script->test_count);
    return script->test_names[index];
}

static mrb_value tb_script_test_run_body(mrb_state *mrb, void *userdata)
{
    const size_t *index = (const size_t *)userdata;
    mrb_value list = mrb_iv_get(mrb, mrb_obj_value(tb_script_test_class(mrb)),
                                mrb_intern_lit(mrb, TB_SCRIPT_TEST_LIST));
    mrb_value pair = mrb_ary_ref(mrb, list, (mrb_int)*index);
    mrb_value instance = mrb_obj_new(mrb, mrb_class_ptr(mrb_ary_ref(mrb, pair, 0)), 0, NULL);
    return mrb_funcall_argv(mrb, instance, mrb_symbol(mrb_ary_ref(mrb, pair, 1)), 0, NULL);
}

tb_script_result tb_script_test_run(tb_script *script, size_t index, tb_script_test_status *status)
{
    TB_ASSERT(script != NULL && status != NULL);
    *status = TB_SCRIPT_TEST_PASSED;
    tb_script_clear_error(script);
    if (index >= script->test_count)
    {
        return TB_SCRIPT_INVALID;
    }
    mrb_state *mrb = script->mrb;
    int arena = mrb_gc_arena_save(mrb);
    mrb_bool raised = FALSE;
    mrb_value exception = mrb_protect_error(mrb, tb_script_test_run_body, &index, &raised);
    tb_script_result result = TB_SCRIPT_OK;
    if (raised)
    {
        bool failed = mrb_obj_is_kind_of(mrb, exception, tb_script_test_failure(mrb));
        mrb->exc = mrb_obj_ptr(exception);
        result = tb_script_fail_raised(script);
        *status = failed ? TB_SCRIPT_TEST_FAILED : TB_SCRIPT_TEST_ERRORED;
        result = result == TB_SCRIPT_NO_MEMORY ? TB_SCRIPT_NO_MEMORY : TB_SCRIPT_OK;
    }
    mrb_gc_arena_restore(mrb, arena);
    return result;
}

const char *tb_script_test_status_name(tb_script_test_status status)
{
    switch (status)
    {
    case TB_SCRIPT_TEST_PASSED:
        return "pass";
    case TB_SCRIPT_TEST_FAILED:
        return "fail";
    case TB_SCRIPT_TEST_ERRORED:
        return "error";
    }
    return "unknown";
}
