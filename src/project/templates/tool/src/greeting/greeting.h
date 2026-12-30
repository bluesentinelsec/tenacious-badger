/* Greets a name. Replace it with the tool's own work. */
#ifndef GREETING_GREETING_H
#define GREETING_GREETING_H

#include <stddef.h>

/* Bytes enough for the greeting of most names; a longer one is cut short. */
#define GREETING_CAPACITY 256

/* Writes the greeting for `name` to `buffer`, always terminated. */
void greeting_write(const char *name, char *buffer, size_t capacity);

#endif
