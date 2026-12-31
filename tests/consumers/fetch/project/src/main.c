#include "badger/fmt.h"
#include "badger_project.h"
#include "greeting/greeting.h"

#include <stdlib.h>

int main(void)
{
    char greeting[GREETING_CAPACITY] = {0};

    greeting_write(PROJECT_NAME " " PROJECT_VERSION, greeting, sizeof(greeting));
    (void)tb_fmt_print("%s\n", greeting);
    return tb_fmt_flush() ? EXIT_SUCCESS : EXIT_FAILURE;
}
