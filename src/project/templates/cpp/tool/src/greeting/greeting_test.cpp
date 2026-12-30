// A file named _test.cpp holds tests: it is found, and never ships.
#include "greeting/greeting.h"

#include "badger/test.h"

TB_TEST(greeting, greets_a_name)
{
    TB_TEST_EXPECT_STRING(greeting("Seattle").c_str(), ==, "Hello, Seattle!");
}

TB_TEST(greeting, greets_nobody)
{
    TB_TEST_EXPECT_STRING(greeting("").c_str(), ==, "Hello, !");
}
