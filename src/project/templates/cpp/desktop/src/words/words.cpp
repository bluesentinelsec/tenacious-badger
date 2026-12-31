#include "words/words.h"

std::size_t count_words(std::string_view text)
{
    std::size_t count = 0;
    bool in_word = false;

    for (const char byte : text)
    {
        const bool is_space = byte == ' ' || byte == '\t' || byte == '\n' || byte == '\r';

        if (!is_space && !in_word)
        {
            count++;
        }
        in_word = !is_space;
    }
    return count;
}
