/* The operations on four lanes, with the kernel in portable C, whichever this
 * processor has: a new platform begins with it. */
#include "rhi/software/lanes/portable/soft_lanes_kernel.h"

#include "soft_lanes_cases.h"

TB_TEST(soft_lanes_portable, integers_are_those_of_words)
{
    check_integers_are_those_of_words();
}

TB_TEST(soft_lanes_portable, bits_are_found_and_counted)
{
    check_bits_are_found_and_counted();
}

TB_TEST(soft_lanes_portable, floats_are_exact_where_the_standard_says)
{
    check_floats_are_exact_where_the_standard_says();
}

TB_TEST(soft_lanes_portable, functions_are_close_to_the_c_library)
{
    check_functions_are_close_to_the_c_library();
}

TB_TEST(soft_lanes_portable, the_ends_of_functions_are_what_hlsl_gives)
{
    check_the_ends_of_functions_are_what_hlsl_gives();
}

TB_TEST(soft_lanes_portable, numbers_become_integers_and_back)
{
    check_numbers_become_integers_and_back();
}

TB_TEST(soft_lanes_portable, lanes_are_chosen_moved_and_compared_apart)
{
    check_lanes_are_chosen_moved_and_compared_apart();
}
