#include <mruby.h>

#include <badger/assert.h>
#include <badger/decimal.h>

#include <stddef.h>

/* Reads the number at the start of str, after any space, as mruby's grammar
 * of a Float has it: a sign, digits, a fraction, and an exponent, which is
 * left unread when no digit follows its e. The text so found is read to the
 * nearest double by the engine's reader, which counts every digit, so that
 * the value is the one CRuby and C's strtod give; summing the digits in a
 * double and scaling by a power of ten would round at each step. */
MRB_API mrb_bool mrb_read_float(const char *str, const char **endp, double *fp)
{
    const char *p = str;
    const char *number = NULL;
    const char *end = NULL;
    int digits = 0;
    double value = 0.0;

    while (ISSPACE((unsigned char)*p))
    {
        p++;
    }
    number = p;
    if (*p == '-' || *p == '+')
    {
        p++;
    }
    while (ISDIGIT(*p))
    {
        digits++;
        p++;
    }
    end = p;
    if (*p == '.')
    {
        p++;
        while (ISDIGIT(*p))
        {
            digits++;
            p++;
        }
        end = p;
    }
    if (digits == 0)
    {
        if (endp)
        {
            *endp = str;
        }
        *fp = 0.0;
        return FALSE;
    }
    if ((*p | 32) == 'e')
    {
        const char *exponent = p + 1;
        if (*exponent == '-' || *exponent == '+')
        {
            exponent++;
        }
        if (ISDIGIT(*exponent))
        {
            while (ISDIGIT(*exponent))
            {
                exponent++;
            }
            end = exponent;
        }
    }
    /* The text has the form the reader takes, so it is never refused: a
     * value too large is infinity and one too small is zero. */
    tb_decimal_result result = tb_decimal_parse(number, (size_t)(end - number), &value);
    TB_ASSERT(result == TB_DECIMAL_OK);
    (void)result;
    if (endp)
    {
        *endp = end;
    }
    *fp = value;
    return TRUE;
}
