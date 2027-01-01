/* The math functions that src/platform/linux/math_versions.c binds to glibc's first
 * versions: each gives what it is known to, so that none calls another's. What they are
 * bound to is checked in the built programs, by tools/check_glibc.py. */
#include "badger/test.h"

#include <math.h>

#define TOLERANCE 1e-5f

/* Read where it is used, so that the compiler calls the function in place of working out
 * what it gives. */
static volatile float half = 0.5f;
static volatile float two = 2.0f;
static volatile float three = 3.0f;
static volatile float eight = 8.0f;

TB_TEST(math_versions, inverse_functions_give_their_known_values)
{
    TB_TEST_EXPECT_FLOAT_NEAR(acosf(half), 1.0471976f, TOLERANCE);
    TB_TEST_EXPECT_FLOAT_NEAR(asinf(half), 0.5235988f, TOLERANCE);
    TB_TEST_EXPECT_FLOAT_NEAR(atan2f(two, -two), 2.3561945f, TOLERANCE);
    TB_TEST_EXPECT_FLOAT_NEAR(acoshf(two), 1.3169579f, TOLERANCE);
    TB_TEST_EXPECT_FLOAT_NEAR(atanhf(half), 0.5493061f, TOLERANCE);
}

TB_TEST(math_versions, hyperbolic_and_gamma_functions_give_their_known_values)
{
    TB_TEST_EXPECT_FLOAT_NEAR(coshf(two), 3.7621957f, TOLERANCE);
    TB_TEST_EXPECT_FLOAT_NEAR(sinhf(two), 3.6268604f, TOLERANCE);
    TB_TEST_EXPECT_FLOAT_NEAR(tgammaf(three), 2.0f, TOLERANCE);
    TB_TEST_EXPECT_FLOAT_NEAR(lgammaf(three), 0.6931472f, TOLERANCE);
}

TB_TEST(math_versions, roots_and_remainders_give_their_known_values)
{
    TB_TEST_EXPECT_FLOAT_NEAR(sqrtf(two), 1.4142136f, TOLERANCE);
    TB_TEST_EXPECT(isnan(sqrtf(-two)));
    TB_TEST_EXPECT_FLOAT_NEAR(log10f(two), 0.3010300f, TOLERANCE);
    TB_TEST_EXPECT_FLOAT_NEAR(hypotf(two, three), 3.6055513f, TOLERANCE);
    TB_TEST_EXPECT_FLOAT_NEAR((float)hypot((double)three, (double)two), 3.6055513f, TOLERANCE);
    /* 8 is 2 more than twice 3, and 1 less than three times it. */
    TB_TEST_EXPECT_FLOAT_NEAR(fmodf(eight, three), 2.0f, TOLERANCE);
    TB_TEST_EXPECT_FLOAT_NEAR((float)fmod((double)eight, (double)three), 2.0f, TOLERANCE);
    TB_TEST_EXPECT_FLOAT_NEAR(remainderf(eight, three), -1.0f, TOLERANCE);
    TB_TEST_EXPECT_FLOAT_NEAR((float)remainder((double)eight, (double)three), -1.0f, TOLERANCE);
}
