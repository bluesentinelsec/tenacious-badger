/* mruby's conversion of a Float to text for Float#to_s, %e, %f and %g.
 *
 * mruby formatted floats with a routine of its own that scaled the value by
 * powers of ten in floating point. Each multiplication rounds, so large and
 * tiny exponents came out wrong ("%e" % 1e100 was "0.0,6.05e+99"), rounding
 * into a new leading digit kept a digit too many, and a precision of zero
 * kept the point. The engine's formatter converts exactly, as C's printf
 * does, so this is that formatter with mruby's arguments. */
#include <mruby.h>
#include <mruby/numeric.h>

#include <badger/fmt.h>

#include <limits.h>

/* The longest conversion this writes: % # + . * and the conversion letter. */
#define FMT_FP_SPEC_SIZE 8
/* The precision C's printf uses when none is given. */
#define FMT_FP_DEFAULT_PRECISION 6

/*
 * mrb_format_float(mrb_float f, char *buf, size_t buf_size, int format, int prec, char sign)
 *
 * format: one of 'e', 'E', 'f', 'F', 'g', or 'G', or'ed with 0x80 for '#'.
 * prec: is the precision (as specified in printf); negative for the default
 * sign: should be '\0', '+', or ' '  ('\0' is the normal one - only print
 *       a sign if ```f``` is negative. Anything else is printed as the
 *       sign character for positive numbers.
 *
 * Writes at most buf_size bytes, the terminator included, cutting what does
 * not fit, as snprintf does; buf_size 0 writes nothing. Returns the length of
 * the whole conversion, not counting the terminator: it fit when this is less
 * than buf_size. (mruby's own routine instead shortened the precision or
 * switched to an exponent to fit, and wrote "?" in a buffer of 7 bytes or
 * less; every caller gives a buffer that holds the whole conversion.)
 */
int mrb_format_float(mrb_float f, char *buf, size_t buf_size, int format, int prec, char sign)
{
    char spec[FMT_FP_SPEC_SIZE] = {0};
    size_t length = 0;

    spec[length++] = '%';
    if ((format & 0x80) != 0)
    {
        spec[length++] = '#';
    }
    if (sign == '+' || sign == ' ')
    {
        spec[length++] = sign;
    }
    spec[length++] = '.';
    spec[length++] = '*';
    spec[length++] = (char)(format & 0x7f);
    if (prec < 0)
    {
        prec = FMT_FP_DEFAULT_PRECISION;
    }

    size_t whole = tb_fmt_buffer(buf, buf_size, spec, prec, (double)f);
    if (whole > (size_t)INT_MAX)
    {
        return INT_MAX;
    }
    return (int)whole;
}
