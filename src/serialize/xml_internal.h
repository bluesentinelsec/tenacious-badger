/* What the parts of the XML module share. */
#ifndef TB_XML_INTERNAL_H
#define TB_XML_INTERNAL_H

#include "badger/xml.h"

/* Bytes of a UTF-8 byte order mark at the start of a text: 3 or 0. */
size_t tb_xml_mark_length(tb_text text);

/* Fill an error in, with the line and the column found in the text. */
void tb_xml_describe(tb_xml_error *error, tb_xml_result result, tb_text text, size_t offset,
                     const char *reason, tb_text name);

/* Read the next event as tb_xml_reader_next() does, in place: on failure the token is not as it
 * was. */
tb_xml_result tb_xml_read_event(tb_xml_reader *reader, tb_xml_token *token);

/* Move past the spaces at a place, eight at a time: most of a file that is indented is these. */
size_t tb_xml_pass_spaces(tb_text text, size_t at);

/* Whether a text is only white space as XML has it, the empty text included. */
bool tb_xml_is_blank(tb_text text);

/* Whether the character at a place of valid UTF-8 is one XML refuses. */
bool tb_xml_is_forbidden_at(tb_text text, size_t at);

/* Whether a public identifier may have a character. */
bool tb_xml_is_public_character(char character);

#endif
