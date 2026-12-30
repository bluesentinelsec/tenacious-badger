/* A file named _test.c holds tests: it is found, and never ships. */
#include "greeting/greeting.h"

#include "badger/test.h"

TB_TEST(greeting, greets_a_name)
{
    char text[GREETING_CAPACITY] = {0};

    greeting_write("Seattle", text, sizeof(text));
    TB_TEST_EXPECT_STRING(text, ==, "Hello, Seattle!");
}

TB_TEST(greeting, cuts_a_name_that_does_not_fit)
{
    char text[8] = {0};

    greeting_write("Seattle", text, sizeof(text));
    TB_TEST_EXPECT_STRING(text, ==, "Hello, ");
}
