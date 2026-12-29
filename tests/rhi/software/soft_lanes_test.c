/* The operations on four lanes, with this processor's kernel. */
#include "soft_lanes_cases.h"

TB_TEST(soft_lanes, integers_are_those_of_words)
{
    check_integers_are_those_of_words();
}

TB_TEST(soft_lanes, bits_are_found_and_counted)
{
    check_bits_are_found_and_counted();
}

TB_TEST(soft_lanes, floats_are_exact_where_the_standard_says)
{
    check_floats_are_exact_where_the_standard_says();
}

TB_TEST(soft_lanes, functions_are_close_to_the_c_library)
{
    check_functions_are_close_to_the_c_library();
}

TB_TEST(soft_lanes, the_ends_of_functions_are_what_hlsl_gives)
{
    check_the_ends_of_functions_are_what_hlsl_gives();
}

TB_TEST(soft_lanes, numbers_become_integers_and_back)
{
    check_numbers_become_integers_and_back();
}

TB_TEST(soft_lanes, lanes_are_chosen_moved_and_compared_apart)
{
    check_lanes_are_chosen_moved_and_compared_apart();
}
