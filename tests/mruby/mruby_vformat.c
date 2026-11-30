/* TestVFormat, the module through which the core suite's vformat.rb calls
 * mrb_format() with each kind of argument: from upstream's test gem,
 * mrbgems/mruby-test/vformat.c (MIT, as mruby is). */
#include "mruby_suite.h"

#include <mruby.h>
#include <mruby/class.h>
#include <mruby/string.h>

#include <stddef.h>

/* z(format): no argument. */
static mrb_value tb_vformat_none(mrb_state *mrb, mrb_value klass)
{
    (void)klass;
    mrb_value format = mrb_nil_value();
    mrb_get_args(mrb, "S", &format);
    return mrb_format(mrb, RSTRING_CSTR(mrb, format));
}

/* c(format, string): a char, the string's first. */
static mrb_value tb_vformat_c(mrb_state *mrb, mrb_value klass)
{
    (void)klass;
    mrb_value format = mrb_nil_value();
    mrb_value argument = mrb_nil_value();
    mrb_get_args(mrb, "SS", &format, &argument);
    char character = RSTRING_CSTR(mrb, argument)[0];
    return mrb_format(mrb, RSTRING_CSTR(mrb, format), character);
}

/* d(format, integer): an int. */
static mrb_value tb_vformat_d(mrb_state *mrb, mrb_value klass)
{
    (void)klass;
    mrb_value format = mrb_nil_value();
    mrb_int integer = 0;
    mrb_get_args(mrb, "Si", &format, &integer);
    return mrb_format(mrb, RSTRING_CSTR(mrb, format), (int)integer);
}

/* f(format, float): an mrb_float. */
static mrb_value tb_vformat_f(mrb_state *mrb, mrb_value klass)
{
    (void)klass;
    mrb_value format = mrb_nil_value();
    mrb_float number = 0.0;
    mrb_get_args(mrb, "Sf", &format, &number);
    return mrb_format(mrb, RSTRING_CSTR(mrb, format), number);
}

/* i(format, integer): an mrb_int. */
static mrb_value tb_vformat_i(mrb_state *mrb, mrb_value klass)
{
    (void)klass;
    mrb_value format = mrb_nil_value();
    mrb_int integer = 0;
    mrb_get_args(mrb, "Si", &format, &integer);
    return mrb_format(mrb, RSTRING_CSTR(mrb, format), integer);
}

/* l(format, string, length): bytes and their length. */
static mrb_value tb_vformat_l(mrb_state *mrb, mrb_value klass)
{
    (void)klass;
    mrb_value format = mrb_nil_value();
    mrb_value argument = mrb_nil_value();
    mrb_int requested = 0;
    mrb_get_args(mrb, "SSi", &format, &argument, &requested);
    size_t length = (size_t)RSTRING_LEN(argument);
    if (requested >= 0 && (size_t)requested < length)
    {
        length = (size_t)requested;
    }
    return mrb_format(mrb, RSTRING_CSTR(mrb, format), RSTRING_PTR(argument), length);
}

/* n(format, symbol): an mrb_sym. */
static mrb_value tb_vformat_n(mrb_state *mrb, mrb_value klass)
{
    (void)klass;
    mrb_value format = mrb_nil_value();
    mrb_sym symbol = 0;
    mrb_get_args(mrb, "Sn", &format, &symbol);
    return mrb_format(mrb, RSTRING_CSTR(mrb, format), symbol);
}

/* s(format, string): a C string. */
static mrb_value tb_vformat_s(mrb_state *mrb, mrb_value klass)
{
    (void)klass;
    mrb_value format = mrb_nil_value();
    mrb_value argument = mrb_nil_value();
    mrb_get_args(mrb, "SS", &format, &argument);
    return mrb_format(mrb, RSTRING_CSTR(mrb, format), RSTRING_CSTR(mrb, argument));
}

/* C(format, class): a struct RClass pointer. */
static mrb_value tb_vformat_class(mrb_state *mrb, mrb_value klass)
{
    (void)klass;
    mrb_value format = mrb_nil_value();
    mrb_value argument = mrb_nil_value();
    mrb_get_args(mrb, "SC", &format, &argument);
    return mrb_format(mrb, RSTRING_CSTR(mrb, format), mrb_class_ptr(argument));
}

/* v(format, object): an mrb_value. */
static mrb_value tb_vformat_v(mrb_state *mrb, mrb_value klass)
{
    (void)klass;
    mrb_value format = mrb_nil_value();
    mrb_value argument = mrb_nil_value();
    mrb_get_args(mrb, "So", &format, &argument);
    return mrb_format(mrb, RSTRING_CSTR(mrb, format), argument);
}

void tb_mruby_test_define_vformat(mrb_state *mrb)
{
    struct RClass *module = mrb_define_module(mrb, "TestVFormat");
    mrb_define_class_method(mrb, module, "z", tb_vformat_none, MRB_ARGS_REQ(1));
    mrb_define_class_method(mrb, module, "c", tb_vformat_c, MRB_ARGS_REQ(2));
    mrb_define_class_method(mrb, module, "d", tb_vformat_d, MRB_ARGS_REQ(2));
    mrb_define_class_method(mrb, module, "f", tb_vformat_f, MRB_ARGS_REQ(2));
    mrb_define_class_method(mrb, module, "i", tb_vformat_i, MRB_ARGS_REQ(2));
    mrb_define_class_method(mrb, module, "l", tb_vformat_l, MRB_ARGS_REQ(3));
    mrb_define_class_method(mrb, module, "n", tb_vformat_n, MRB_ARGS_REQ(2));
    mrb_define_class_method(mrb, module, "s", tb_vformat_s, MRB_ARGS_REQ(2));
    mrb_define_class_method(mrb, module, "C", tb_vformat_class, MRB_ARGS_REQ(2));
    mrb_define_class_method(mrb, module, "v", tb_vformat_v, MRB_ARGS_REQ(2));
}
