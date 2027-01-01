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

/* What is wrong with the score, at a node of it: everything of an error but what was expected,
 * which is left as it is. */
tb_musicxml_result tb_mx_fail_at(tb_musicxml_error *error, const tb_xml_document *document,
                                 tb_musicxml_result result, tb_musicxml_fault fault,
                                 tb_xml_node node, const char *reason);

/* What is wrong with a file before there is a score in it. */
tb_musicxml_result tb_mx_fail_file(tb_musicxml_error *error, tb_musicxml_result result,
                                   tb_musicxml_fault fault, const char *reason);

/* Read XML, and say what is wrong with it as an error of a score. */
tb_musicxml_result tb_mx_parse(const void *bytes, size_t length, size_t max_length, tb_arena *arena,
                               const tb_xml_document **document, tb_musicxml_error *error);

/* Whether a file begins as an archive does. */
bool tb_mx_is_archive(const void *bytes, size_t length);

/* Take the score's file out of an `.mxl`. Its bytes are the allocator's, `*length` of them. */
tb_musicxml_result tb_mx_unpack(const void *archive, size_t archive_length, size_t max_length,
                                const tb_allocator *allocator, unsigned char **bytes,
                                size_t *length, tb_musicxml_error *error);

#endif
