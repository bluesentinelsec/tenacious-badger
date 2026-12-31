#include "greeting/greeting.h"

#include "badger/fmt.h"

void greeting_write(const char *name, char *buffer, size_t capacity)
{
    (void)tb_fmt_buffer(buffer, capacity, "Hello, %s!", name);
}
