#include "words/words.h"

#include <stdbool.h>

size_t words_count(const char *text, size_t length)
{
    size_t count = 0;
    bool in_word = false;

    for (size_t index = 0; index < length; index++)
    {
        const char byte = text[index];
        const bool is_space = byte == ' ' || byte == '\t' || byte == '\n' || byte == '\r';

        if (!is_space && !in_word)
        {
            count++;
        }
        in_word = !is_space;
    }
    return count;
}
