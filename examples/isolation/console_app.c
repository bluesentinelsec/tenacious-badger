/* A console program on the application runner: the `console` profile and
 * tb_app_run(), which calls the program's `main` with its arguments and
 * returns what it returns. A console program needs no window, and this one
 * names none: the runner and a profile are all it uses of the library. */
#include "badger/app.h"
#include "badger/fmt.h"
#include "badger/str.h"

#include <stdlib.h>

/* The program: it says the arguments it was given, and leaves with how
 * many there were, so that a test sees both came through the runner. */
static int console_main(tb_app *app, int count, char **values, void *user)
{
    (void)user;
    (void)tb_fmt_print("%s: a %s program with %d arguments:", tb_app_name(app),
                       tb_app_profile_of(app)->name, count - 1);
    for (int index = 1; index < count; index++)
    {
        (void)tb_fmt_print(" %s", values[index]);
    }
    (void)tb_fmt_print("\n");
    return count - 1;
}

int main(int count, char **values)
{
    const int status = tb_app_run(&(tb_app_desc){.name = "isolation_console_app",
                                                 .profile = tb_app_profile_console(),
                                                 .callbacks = {.main = console_main},
                                                 .argument_count = count,
                                                 .arguments = values},
                                  NULL);

    /* Two arguments were given by the test: the runner returned `main`'s. */
    return status == 2 ? EXIT_SUCCESS : EXIT_FAILURE;
}
