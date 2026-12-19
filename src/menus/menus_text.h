/* What the menus' sources share: the layout files that travel in the
 * library, written as C sources when CMake configures, and text made from
 * a pattern with named places. */
#ifndef TB_MENUS_TEXT_H
#define TB_MENUS_TEXT_H

#include <stddef.h>

/* The embedded layout files, each NUL-terminated, and their lengths without
 * the NUL. */
extern const char tb_menus_layout_main[];
extern const size_t tb_menus_layout_main_length;
extern const char tb_menus_layout_pause[];
extern const size_t tb_menus_layout_pause_length;
extern const char tb_menus_layout_options[];
extern const size_t tb_menus_layout_options_length;
extern const char tb_menus_layout_slots[];
extern const size_t tb_menus_layout_slots_length;
extern const char tb_menus_layout_reconnect[];
extern const size_t tb_menus_layout_reconnect_length;

/* A named place of a pattern and what goes in it: "{player}" and "2". */
typedef struct tb_menus_place
{
    const char *name;  /* With its braces. */
    const char *value; /* Terminated. */
} tb_menus_place;

/* Write a pattern with each of its places replaced by its value, cut short
 * to fit, always terminated. A text in braces that names no place is
 * written as it is. `capacity` is at least 1. Returns the bytes written,
 * without the terminator. */
size_t tb_menus_fill(char *buffer, size_t capacity, const char *pattern,
                     const tb_menus_place *places, size_t place_count);

#endif
