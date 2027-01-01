/* What the parts of the MusicXML module share. */
#ifndef TB_MUSICXML_INTERNAL_H
#define TB_MUSICXML_INTERNAL_H

#include "musicxml_tables.h"

#include "badger/musicxml.h"

/* A text without the white space around it, as the schema reads every value but a string. */
tb_text tb_mx_trim(tb_text text);

/* Whether a text is a value of a kind, an index of tb_mx_values. */
bool tb_mx_is_value(tb_text text, size_t kind);

/* Write what a kind of value may be, as "a whole number from 1 to 16" or "`up`, `down`". */
void tb_mx_describe_value(size_t kind, char *output, size_t size);

/* Put a text in a buffer with a terminator, cut at a whole character when it is too long. */
void tb_mx_copy(char *output, size_t size, tb_text text);

/* Add a name to a list of them. false, with "..." added, when there is no more room. */
bool tb_mx_add_name(char *output, size_t size, tb_text name);

#endif
