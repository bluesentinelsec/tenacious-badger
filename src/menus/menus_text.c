/* Text made from a pattern with named places, for the menus' strings that
 * name a player, a button or a backend. */
#include "menus_text.h"

#include "badger/assert.h"
#include "badger/str.h"

#include <string.h>

/* The place of a pattern that begins at a byte, or NULL. */
static const tb_menus_place *tb_menus_place_at(const char *pattern, size_t at,
                                               const tb_menus_place *places, size_t place_count)
{
    for (size_t index = 0; index < place_count; index++)
    {
        if (tb_str_matches_at(pattern, at, places[index].name))
        {
            return &places[index];
        }
    }
    return NULL;
}

/* Add a text's bytes while they fit, leaving room for the terminator. */
static size_t tb_menus_append(char *buffer, size_t capacity, size_t used, const char *text,
                              size_t length)
{
    const size_t room = capacity - 1u - used;
    const size_t taken = length < room ? length : room;

    memcpy(buffer + used, text, taken);
    return used + taken;
}

size_t tb_menus_fill(char *buffer, size_t capacity, const char *pattern,
                     const tb_menus_place *places, size_t place_count)
{
    const size_t length = tb_str_length(pattern);
    size_t used = 0;
    size_t at = 0;

    TB_ASSERT(buffer != NULL && capacity > 0);
    while (at < length)
    {
        const tb_menus_place *const place =
            pattern[at] == '{' ? tb_menus_place_at(pattern, at, places, place_count) : NULL;
        if (place == NULL)
        {
            used = tb_menus_append(buffer, capacity, used, pattern + at, 1);
            at++;
            continue;
        }
        used = tb_menus_append(buffer, capacity, used, place->value, tb_str_length(place->value));
        at += tb_str_length(place->name);
    }
    buffer[used] = '\0';
    return used;
}
