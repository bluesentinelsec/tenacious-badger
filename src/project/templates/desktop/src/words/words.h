/* Words: how many a text has. It knows of no window, so its rules are tested alone. */
#ifndef WORDS_WORDS_H
#define WORDS_WORDS_H

#include <stddef.h>

/* The words in `length` bytes of text: what spaces, tabs and line breaks part. */
size_t words_count(const char *text, size_t length);

#endif
