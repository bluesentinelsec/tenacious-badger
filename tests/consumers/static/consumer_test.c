/* A project outside this tree tests its code with the framework the SDK
 * carries: its cases are found, built and run with nothing listed by hand. */
#include "badger/core.h"
#include "badger/test.h"

#include <stdint.h>

TB_TEST(static_consumer, calls_the_library)
{
    int32_t result = {0};

    TB_TEST_REQUIRE(tb_sum_i32(2, 3, &result));
    TB_TEST_EXPECT_INT(result, ==, 5);
}
