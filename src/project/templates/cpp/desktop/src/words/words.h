// Words: how many a text has. It knows of no window, so its rules are tested alone.
#ifndef WORDS_WORDS_H
#define WORDS_WORDS_H

#include <cstddef>
#include <string_view>

// The words in a text: what spaces, tabs and line breaks part.
std::size_t count_words(std::string_view text);

#endif
