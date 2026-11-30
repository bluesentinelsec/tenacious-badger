/* The engine's tests of mruby's number, symbol and fiber C functions where no
 * Ruby method reaches them: the float formatter with buffers too small for
 * what was asked and with infinities (Ruby formats those itself), Integer
 * conversion into a short buffer, mrb_cmp, the symbol lookups that never
 * intern, and creating and resuming a fiber from C. */
#include "tb_test.h"

#include "badger/str.h"

#include <mruby.h>
#include <mruby/compile.h>
#include <mruby/error.h>
#include <mruby/numeric.h>
#include <mruby/proc.h>
#include <mruby/string.h>
#include <mruby/variable.h>

#include <math.h>
#include <stdbool.h>
#include <stddef.h>

/* Room for any number the formatter writes when the buffer is not the limit. */
#define TB_NUMBERS_WIDE_BUFFER 64

/* Formats value into a buffer of exactly size bytes; returns whether the
 * result is text and its length is the formatter's return value. */
static bool tb_numbers_format(char *buffer, size_t size, mrb_float value, int format, int precision)
{
    int length = mrb_format_float(value, buffer, size, format, precision, '\0');
    return length >= 0 && tb_str_length(buffer) == (size_t)length;
}

/* A buffer too small for the shortest exponent form gets a lone '?', or an
 * empty string if even that does not fit, and a length that says so. */
TB_TEST(mruby_numbers, a_tiny_buffer_gets_a_question_mark)
{
    char buffer[TB_NUMBERS_WIDE_BUFFER] = {0};
    TB_TEST_EXPECT_INT(mrb_format_float(1.5, buffer, 7, 'g', 6, '\0'), ==, 1);
    TB_TEST_EXPECT_STRING(buffer, ==, "?");
    TB_TEST_EXPECT_INT(mrb_format_float(1.5, buffer, 1, 'g', 6, '\0'), ==, 0);
    TB_TEST_EXPECT_STRING(buffer, ==, "");
}

/* Infinities and NaN are written in the case of the conversion, after their
 * sign. Ruby's callers write these themselves, so only C reaches this. */
TB_TEST(mruby_numbers, infinities_and_nan_follow_the_case_of_the_format)
{
    char buffer[TB_NUMBERS_WIDE_BUFFER] = {0};
    TB_TEST_EXPECT(tb_numbers_format(buffer, sizeof(buffer), (mrb_float)INFINITY, 'f', 6));
    TB_TEST_EXPECT_STRING(buffer, ==, "inf");
    TB_TEST_EXPECT(tb_numbers_format(buffer, sizeof(buffer), -(mrb_float)INFINITY, 'E', 6));
    TB_TEST_EXPECT_STRING(buffer, ==, "-INF");
    TB_TEST_EXPECT(tb_numbers_format(buffer, sizeof(buffer), (mrb_float)NAN, 'g', 6));
    TB_TEST_EXPECT_STRING(buffer, ==, "nan");
    TB_TEST_EXPECT(tb_numbers_format(buffer, sizeof(buffer), (mrb_float)NAN, 'G', 6));
    TB_TEST_EXPECT_STRING(buffer, ==, "NAN");
}

/* A precision that would overflow the buffer is cut to what fits, for a value
 * below one in fixed and exponent form. */
TB_TEST(mruby_numbers, a_fraction_is_cut_to_the_buffer)
{
    char buffer[TB_NUMBERS_WIDE_BUFFER] = {0};
    TB_TEST_EXPECT(tb_numbers_format(buffer, 10, 0.5, 'f', 20));
    TB_TEST_EXPECT_STRING(buffer, ==, "0.5000000");
    TB_TEST_EXPECT(tb_numbers_format(buffer, 12, 0.5, 'e', 10));
    TB_TEST_EXPECT_STRING(buffer, ==, "5.0000e-01");
    TB_TEST_EXPECT(tb_numbers_format(buffer, 12, 1.5e-10, 'g', 10));
    TB_TEST_EXPECT_STRING(buffer, ==, "1.5e-10");
}

/* A value of one or more that does not fit in fixed form with its precision
 * loses fraction digits, and one whose integer part does not fit at all is
 * written in exponent form instead. */
TB_TEST(mruby_numbers, a_large_value_is_cut_or_switched_to_an_exponent)
{
    char buffer[TB_NUMBERS_WIDE_BUFFER] = {0};
    TB_TEST_EXPECT(tb_numbers_format(buffer, 10, 12345.0, 'f', 6));
    TB_TEST_EXPECT_STRING(buffer, ==, "12345.000");
    TB_TEST_EXPECT(tb_numbers_format(buffer, 9, 12345678.0, 'f', 6));
    TB_TEST_EXPECT_STRING(buffer, ==, "12345678");
    TB_TEST_EXPECT(tb_numbers_format(buffer, 12, 1e20, 'f', 6));
    TB_TEST_EXPECT_STRING(buffer, ==, "1.00000e+20");
}

/* mrb_int_to_cstr refuses a base outside 2..36 and a buffer too short for
 * the digits, the sign or the terminator, and fills one that fits. */
TB_TEST(mruby_numbers, int_to_cstr_needs_a_base_and_room)
{
    char buffer[TB_NUMBERS_WIDE_BUFFER] = {0};
    TB_TEST_EXPECT_POINTER(mrb_int_to_cstr(buffer, sizeof(buffer), 5, 1), ==, NULL);
    TB_TEST_EXPECT_POINTER(mrb_int_to_cstr(buffer, sizeof(buffer), 5, 37), ==, NULL);
    TB_TEST_EXPECT_POINTER(mrb_int_to_cstr(buffer, 1, 5, 10), ==, NULL);
    TB_TEST_EXPECT_POINTER(mrb_int_to_cstr(buffer, 3, 123, 10), ==, NULL);
    TB_TEST_EXPECT_POINTER(mrb_int_to_cstr(buffer, 3, -123, 10), ==, NULL);
    TB_TEST_EXPECT_POINTER(mrb_int_to_cstr(buffer, 3, -12, 10), ==, NULL);
    TB_TEST_EXPECT_STRING(mrb_int_to_cstr(buffer, 4, -12, 10), ==, "-12");
    TB_TEST_EXPECT_STRING(mrb_int_to_cstr(buffer, 3, 0, 10), ==, "0");
    TB_TEST_EXPECT_STRING(mrb_int_to_cstr(buffer, sizeof(buffer), 255, 16), ==, "ff");
}

/* mrb_cmp orders numbers (including Integers too wide to be immediate) and
 * strings, and answers -2 for what does not compare. */
TB_TEST(mruby_numbers, cmp_orders_numbers_and_strings)
{
    mrb_state *mrb = mrb_open();
    TB_TEST_REQUIRE(mrb != NULL);
    mrb_value wide = mrb_int_value(mrb, MRB_INT_MAX);
    mrb_value small = mrb_fixnum_value(1);
    TB_TEST_EXPECT_INT(mrb_cmp(mrb, wide, small), ==, 1);
    TB_TEST_EXPECT_INT(mrb_cmp(mrb, small, wide), ==, -1);
    TB_TEST_EXPECT_INT(mrb_cmp(mrb, wide, mrb_float_value(mrb, 0.5)), ==, 1);
    TB_TEST_EXPECT_INT(mrb_cmp(mrb, wide, mrb_nil_value()), ==, -2);
    mrb_value a = mrb_str_new_lit(mrb, "a");
    mrb_value b = mrb_str_new_lit(mrb, "b");
    TB_TEST_EXPECT_INT(mrb_cmp(mrb, a, b), ==, -1);
    TB_TEST_EXPECT_INT(mrb_cmp(mrb, a, small), ==, -2);
    mrb_value object = mrb_obj_new(mrb, mrb->object_class, 0, NULL);
    TB_TEST_EXPECT_INT(mrb_cmp(mrb, object, object), ==, 0);
    TB_TEST_EXPECT_INT(mrb_cmp(mrb, object, small), ==, -2);
    mrb_close(mrb);
}

/* The check family finds a symbol only if it was interned, and never interns
 * one; they answer 0 or nil for a name no symbol has. */
TB_TEST(mruby_numbers, check_intern_finds_only_existing_symbols)
{
    mrb_state *mrb = mrb_open();
    TB_TEST_REQUIRE(mrb != NULL);
    const char *unknown = "tb_numbers_never_interned_name";
    mrb_sym known = mrb_intern_lit(mrb, "tb_numbers_known_name");

    TB_TEST_EXPECT(mrb_intern_check_cstr(mrb, "tb_numbers_known_name") == known);
    TB_TEST_EXPECT(mrb_intern_check_cstr(mrb, unknown) == 0);
    TB_TEST_EXPECT(mrb_symbol(mrb_check_intern_cstr(mrb, "tb_numbers_known_name")) == known);
    TB_TEST_EXPECT(mrb_nil_p(mrb_check_intern_cstr(mrb, unknown)));
    const char *known_name = "tb_numbers_known_name";
    TB_TEST_EXPECT(mrb_symbol(mrb_check_intern(mrb, known_name, tb_str_length(known_name))) ==
                   known);
    TB_TEST_EXPECT(mrb_nil_p(mrb_check_intern(mrb, unknown, tb_str_length(unknown))));

    mrb_value known_string = mrb_str_new_lit(mrb, "tb_numbers_known_name");
    mrb_value unknown_string = mrb_str_new_cstr(mrb, unknown);
    TB_TEST_EXPECT(mrb_intern_check_str(mrb, known_string) == known);
    TB_TEST_EXPECT(mrb_intern_check_str(mrb, unknown_string) == 0);
    TB_TEST_EXPECT(mrb_symbol(mrb_check_intern_str(mrb, known_string)) == known);
    TB_TEST_EXPECT(mrb_nil_p(mrb_check_intern_str(mrb, unknown_string)));

    /* None of the lookups interned the name. */
    TB_TEST_EXPECT(mrb_intern_check_cstr(mrb, unknown) == 0);
    mrb_close(mrb);
}

/* mrb_sym_dump writes a name as Symbol#inspect would without the colon,
 * quoting one no literal could spell; a symbol out of the table has no name. */
TB_TEST(mruby_numbers, sym_dump_quotes_names_that_need_it)
{
    mrb_state *mrb = mrb_open();
    TB_TEST_REQUIRE(mrb != NULL);
    TB_TEST_EXPECT_STRING(mrb_sym_dump(mrb, mrb_intern_lit(mrb, "plain_name")), ==, "plain_name");
    TB_TEST_EXPECT_STRING(mrb_sym_dump(mrb, mrb_intern_lit(mrb, "two words")), ==, "\"two words\"");
    TB_TEST_EXPECT_STRING(mrb_sym_name(mrb, mrb_intern_lit(mrb, "two words")), ==, "two words");

    /* Past the last symbol interned, and below the range of packed names. */
    mrb_sym beyond = (mrb_sym)(1u << 19);
    mrb_int length = -1;
    TB_TEST_EXPECT_POINTER(mrb_sym_name_len(mrb, beyond, &length), ==, NULL);
    TB_TEST_EXPECT_INT(length, ==, 0);
    TB_TEST_EXPECT_POINTER(mrb_sym_name(mrb, beyond), ==, NULL);
    TB_TEST_EXPECT_POINTER(mrb_sym_dump(mrb, beyond), ==, NULL);
    TB_TEST_EXPECT(mrb_undef_p(mrb_sym_str(mrb, beyond)));
    TB_TEST_EXPECT_POINTER(mrb_sym_name_len(mrb, 0, NULL), ==, NULL);
    mrb_close(mrb);
}

/* Compiles and runs source, which must evaluate to a Proc. */
static struct RProc *tb_numbers_proc(mrb_state *mrb, const char *source)
{
    mrb_value value = mrb_load_string(mrb, source);
    TB_TEST_REQUIRE(mrb->exc == NULL);
    TB_TEST_REQUIRE(mrb_proc_p(value));
    return mrb_proc_ptr(value);
}

static mrb_value tb_numbers_new_fiber(mrb_state *mrb, void *data)
{
    return mrb_fiber_new(mrb, (struct RProc *)data);
}

static mrb_value tb_numbers_c_body(mrb_state *mrb, mrb_value self)
{
    (void)mrb;
    return self;
}

/* A fiber made from C runs its Ruby block when C resumes it, and passes the
 * resume's arguments to the block. */
TB_TEST(mruby_numbers, a_fiber_made_in_c_runs_its_block)
{
    mrb_state *mrb = mrb_open();
    TB_TEST_REQUIRE(mrb != NULL);
    struct RProc *block = tb_numbers_proc(mrb, "proc { |x| Fiber.yield(x + 1); x * 10 }");
    mrb_value fiber = mrb_fiber_new(mrb, block);
    mrb_value argument = mrb_fixnum_value(4);
    mrb_value first = mrb_fiber_resume(mrb, fiber, 1, &argument);
    TB_TEST_EXPECT(mrb->exc == NULL);
    TB_TEST_EXPECT(mrb_integer_p(first) && mrb_integer(first) == 5);
    TB_TEST_EXPECT(mrb_test(mrb_fiber_alive_p(mrb, fiber)));
    mrb_value last = mrb_fiber_resume(mrb, fiber, 0, NULL);
    TB_TEST_EXPECT(mrb->exc == NULL);
    TB_TEST_EXPECT(mrb_integer_p(last) && mrb_integer(last) == 40);
    TB_TEST_EXPECT(!mrb_test(mrb_fiber_alive_p(mrb, fiber)));

    /* Resumed again from C with no rescue around it, the dead fiber reports
     * its FiberError through mrb->exc rather than by raising. */
    mrb_value error = mrb_fiber_resume(mrb, fiber, 0, NULL);
    TB_TEST_EXPECT(mrb->exc != NULL);
    TB_TEST_EXPECT(mrb_obj_class(mrb, error) == mrb_class_get(mrb, "FiberError"));
    mrb->exc = NULL;
    mrb_close(mrb);
}

/* A fiber needs a block written in Ruby, and the Fiber class it is made from
 * must still make fibers. */
TB_TEST(mruby_numbers, a_fiber_needs_a_ruby_block_and_the_fiber_class)
{
    mrb_state *mrb = mrb_open();
    TB_TEST_REQUIRE(mrb != NULL);
    struct RProc *c_body = mrb_proc_new_cfunc(mrb, tb_numbers_c_body);
    mrb_bool raised = FALSE;
    mrb_value error = mrb_protect_error(mrb, tb_numbers_new_fiber, c_body, &raised);
    TB_TEST_EXPECT(raised);
    TB_TEST_EXPECT(mrb_obj_class(mrb, error) == mrb_class_get(mrb, "FiberError"));

    struct RProc *block = tb_numbers_proc(mrb, "Fiber = Class.new\nproc { 1 }");
    raised = FALSE;
    error = mrb_protect_error(mrb, tb_numbers_new_fiber, block, &raised);
    TB_TEST_EXPECT(raised);
    TB_TEST_EXPECT(mrb_obj_class(mrb, error) == E_TYPE_ERROR);
    mrb_close(mrb);
}
