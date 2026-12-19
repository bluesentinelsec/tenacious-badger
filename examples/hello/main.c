/* The smallest program that consumes the library: it says which version of
 * it this program was built with. It is here to show what an example is: a
 * program of its own, with the public headers and nothing else. */
#include "badger/fmt.h"
#include "badger/version.h"

#include <stdlib.h>

int main(void)
{
    (void)tb_fmt_print("Tenacious Badger %s\n", TB_VERSION_STRING);
    return EXIT_SUCCESS;
}
