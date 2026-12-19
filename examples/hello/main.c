/* The smallest program that consumes the library: it says which version of
 * the library it is running with, and which it was built with. They are
 * asked of two places: the library itself answers the first
 * (badger/runtime.h), and the headers the program was compiled with answer
 * the second (badger/version.h). A program that finds another library
 * than the one it was built for says so, and stops.
 *
 * It is here to show what an example is: a program of its own, with the
 * public headers and nothing else. */
#include "badger/fmt.h"
#include "badger/runtime.h"
#include "badger/version.h"

#include <stdlib.h>

int main(void)
{
    const tb_runtime_version built = TB_RUNTIME_VERSION_BUILT;
    char why[TB_RUNTIME_MESSAGE_CAPACITY] = {0};

    if (tb_runtime_check(&built, why, sizeof(why)) != TB_RUNTIME_OK)
    {
        (void)tb_fmt_print_error("hello: %s\n", why);
        return EXIT_FAILURE;
    }
    (void)tb_fmt_print("Tenacious Badger %s (built with %s, ABI %u)\n", tb_runtime_version_string(),
                       TB_VERSION_STRING, (unsigned)tb_runtime_abi());
    return EXIT_SUCCESS;
}
