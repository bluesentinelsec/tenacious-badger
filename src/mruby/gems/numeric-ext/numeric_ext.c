#include "gems.h"

#include <mruby.h>
#include <mruby/array.h>
#include <mruby/internal.h>
#include <mruby/numeric.h>
#include <mruby/presym.h>

#include <stdint.h>

static mrb_value flo_remainder(mrb_state *mrb, mrb_value self);

/*
 *  call-seq:
 *     num.remainder(numeric)  ->  real
 *
 *  <code>x.remainder(y)</code> means <code>x-y*(x/y).truncate</code>.
 *
 *  See Numeric#divmod.
 */
static mrb_value int_remainder(mrb_state *mrb, mrb_value x)
{
    mrb_value y = mrb_get_arg1(mrb);
    mrb_int a, b;

    a = mrb_integer(x);
    if (mrb_integer_p(y))
    {
        b = mrb_integer(y);
        if (b == 0)
        {
            mrb_int_zerodiv(mrb);
        }
        if (a == MRB_INT_MIN && b == -1)
        {
            return mrb_fixnum_value(0);
        }
        return mrb_int_value(mrb, a % b);
    }
    return flo_remainder(mrb, mrb_float_value(mrb, mrb_as_float(mrb, x)));
}

/* (a * b) % mod for 0 <= a, b < mod, with no intermediate past mod * 2. A
 * product of two values below 2**63 needs up to 126 bits, so it is formed by
 * doubling and adding, each step reduced: unsigned, since mod * 2 may pass
 * MRB_INT_MAX but never UINT64_MAX. */
static mrb_int int_mul_mod(mrb_int a, mrb_int b, mrb_int mod)
{
    uint64_t modulus = (uint64_t)mod;
    uint64_t addend = (uint64_t)a;
    uint64_t multiplier = (uint64_t)b;
    uint64_t product = 0;

    while (multiplier != 0)
    {
        if ((multiplier & 1u) != 0)
        {
            product += addend;
            if (product >= modulus)
            {
                product -= modulus;
            }
        }
        addend += addend;
        if (addend >= modulus)
        {
            addend -= modulus;
        }
        multiplier >>= 1;
    }
    return (mrb_int)product;
}

/*
 * call-seq:
 *    integer.pow(numeric)           ->  numeric
 *    integer.pow(integer, integer)  ->  integer
 *
 * Returns (modular) exponentiation as:
 *
 *   a.pow(b)     #=> same as a**b
 *   a.pow(b, m)  #=> same as (a**b) % m, but avoids huge temporary values
 */
static mrb_value int_powm(mrb_state *mrb, mrb_value x)
{
    mrb_value m, e;
    mrb_int exp, mod, result = 1;

    if (mrb_get_argc(mrb) == 1)
    {
        return mrb_int_pow(mrb, x, mrb_get_arg1(mrb));
    }
    mrb_get_args(mrb, "oo", &e, &m);
    if (!mrb_integer_p(e))
    {
        mrb_raise(mrb, E_TYPE_ERROR,
                  "int.pow(n,m): 2nd argument not allowed unless 1st argument is an integer");
    }
    exp = mrb_integer(e);
    if (exp < 0)
    {
        mrb_raise(mrb, E_ARGUMENT_ERROR, "int.pow(n,m): n must be positive");
    }
    if (!mrb_integer_p(m))
    {
        mrb_raise(mrb, E_TYPE_ERROR, "int.pow(n,m): m must be integer");
    }
    mod = mrb_integer(m);
    if (mod < 0)
    {
        mrb_raise(mrb, E_ARGUMENT_ERROR,
                  "int.pow(n,m): m must be positive when 2nd argument specified");
    }
    if (mod == 0)
    {
        mrb_int_zerodiv(mrb);
    }
    if (mod == 1)
    {
        return mrb_fixnum_value(0);
    }
    /* The base is brought into [0, mod), so every product is of two values
     * below mod, which int_mul_mod() forms without overflow. The result is
     * then in [0, mod) too, the sign of the positive modulus, as Ruby's is. */
    mrb_int base = mrb_integer(x) % mod;
    if (base < 0)
    {
        base += mod;
    }
    for (;;)
    {
        if (exp & 1)
        {
            result = int_mul_mod(result, base, mod);
        }
        exp >>= 1;
        if (exp == 0)
        {
            break;
        }
        base = int_mul_mod(base, base, mod);
    }
    return mrb_int_value(mrb, result);
}

/*
 *  call-seq:
 *    digits(base = 10) -> array_of_integers
 *
 *  Returns an array of integers representing the +base+-radix
 *  digits of +self+;
 *  the first element of the array represents the least significant digit:
 *
 *    12345.digits      # => [5, 4, 3, 2, 1]
 *    12345.digits(7)   # => [4, 6, 6, 0, 5]
 *    12345.digits(100) # => [45, 23, 1]
 *
 *  Raises an exception if +self+ is negative or +base+ is less than 2.
 *
 */

static mrb_value int_digits(mrb_state *mrb, mrb_value self)
{
    mrb_int base = 10;

    mrb_get_args(mrb, "|i", &base);
    if (base < 0)
    {
        mrb_raise(mrb, E_ARGUMENT_ERROR, "negative radix");
    }
    else if (base < 2)
    {
        mrb_raisef(mrb, E_ARGUMENT_ERROR, "invalid radix %i", base);
    }
    mrb_int n = mrb_integer(self);
    if (n < 0)
    {
        mrb_raise(mrb, E_ARGUMENT_ERROR, "number should be positive");
    }

    mrb_value digits = mrb_ary_new(mrb);

    if (n == 0)
    {
        mrb_ary_push(mrb, digits, mrb_fixnum_value(0));
        return digits;
    }

    while (n > 0)
    {
        mrb_int q = n % base;
        mrb_ary_push(mrb, digits, mrb_int_value(mrb, q));
        n /= base;
    }
    return digits;
}

/*
 *  call-seq:
 *     int.size -> int
 *
 * Returns the number of bytes in the machine representation of int
 * (machine dependent).
 *
 *   1.size               #=> 8
 *   -1.size              #=> 8
 *   2147483647.size      #=> 8
 *   (256**10 - 1).size   #=> 12
 *   (256**20 - 1).size   #=> 20
 *   (256**40 - 1).size   #=> 40
 */

static mrb_value int_size(mrb_state *mrb, mrb_value self)
{
    (void)mrb;
    (void)self;
    size_t size = sizeof(mrb_int);
    return mrb_fixnum_value((mrb_int)size);
}

static mrb_value int_even(mrb_state *mrb, mrb_value self)
{
    (void)mrb;
    return mrb_bool_value(mrb_integer(self) % 2 == 0);
}

static mrb_value int_odd(mrb_state *mrb, mrb_value self)
{
    mrb_value even = int_even(mrb, self);
    mrb_bool odd = !mrb_test(even);
    return mrb_bool_value(odd);
}

static mrb_value flo_remainder(mrb_state *mrb, mrb_value self)
{
    mrb_float a, b;

    a = mrb_float(self);
    mrb_get_args(mrb, "f", &b);
    if (b == 0)
    {
        mrb_int_zerodiv(mrb);
    }
    if (isinf(b))
    {
        return mrb_float_value(mrb, a);
    }
    return mrb_float_value(mrb, a - b * trunc(a / b));
}

void mrb_mruby_numeric_ext_gem_init(mrb_state *mrb)
{
    struct RClass *ic = mrb->integer_class;

    mrb_define_alias_id(mrb, ic, MRB_SYM(modulo), MRB_OPSYM(mod));
    mrb_define_method_id(mrb, ic, MRB_SYM(remainder), int_remainder, MRB_ARGS_REQ(1));

    mrb_define_method_id(mrb, ic, MRB_SYM(pow), int_powm, MRB_ARGS_ARG(1, 1));
    mrb_define_method_id(mrb, ic, MRB_SYM(digits), int_digits, MRB_ARGS_OPT(1));
    mrb_define_method_id(mrb, ic, MRB_SYM(size), int_size, MRB_ARGS_NONE());
    mrb_define_method_id(mrb, ic, MRB_SYM_Q(odd), int_odd, MRB_ARGS_NONE());
    mrb_define_method_id(mrb, ic, MRB_SYM_Q(even), int_even, MRB_ARGS_NONE());

    struct RClass *fc = mrb->float_class;

    mrb_define_alias_id(mrb, fc, MRB_SYM(modulo), MRB_OPSYM(mod));
    mrb_define_method_id(mrb, fc, MRB_SYM(remainder), flo_remainder, MRB_ARGS_REQ(1));

    mrb_define_const_id(mrb, fc, MRB_SYM(RADIX), mrb_fixnum_value(MRB_FLT_RADIX));
    mrb_define_const_id(mrb, fc, MRB_SYM(MANT_DIG), mrb_fixnum_value(MRB_FLT_MANT_DIG));
    mrb_define_const_id(mrb, fc, MRB_SYM(EPSILON), mrb_float_value(mrb, MRB_FLT_EPSILON));
    mrb_define_const_id(mrb, fc, MRB_SYM(DIG), mrb_fixnum_value(MRB_FLT_DIG));
    mrb_define_const_id(mrb, fc, MRB_SYM(MIN_EXP), mrb_fixnum_value(MRB_FLT_MIN_EXP));
    mrb_define_const_id(mrb, fc, MRB_SYM(MIN), mrb_float_value(mrb, MRB_FLT_MIN));
    mrb_define_const_id(mrb, fc, MRB_SYM(MIN_10_EXP), mrb_fixnum_value(MRB_FLT_MIN_10_EXP));
    mrb_define_const_id(mrb, fc, MRB_SYM(MAX_EXP), mrb_fixnum_value(MRB_FLT_MAX_EXP));
    mrb_define_const_id(mrb, fc, MRB_SYM(MAX), mrb_float_value(mrb, MRB_FLT_MAX));
    mrb_define_const_id(mrb, fc, MRB_SYM(MAX_10_EXP), mrb_fixnum_value(MRB_FLT_MAX_10_EXP));
}

void mrb_mruby_numeric_ext_gem_final(mrb_state *mrb)
{
    (void)mrb;
}
