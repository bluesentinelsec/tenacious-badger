/* What the parts of the XML module share. */
#ifndef TB_XML_INTERNAL_H
#define TB_XML_INTERNAL_H

#include "badger/xml.h"

/* Bytes of a UTF-8 byte order mark at the start of a text: 3 or 0. */
size_t tb_xml_mark_length(tb_text text);

/* Fill an error in, with the line and the column found in the text. */
void tb_xml_describe(tb_xml_error *error, tb_xml_result result, tb_text text, size_t offset,
                     const char *reason, tb_text name);

/* Whether a text is only white space as XML has it, the empty text included. */
bool tb_xml_is_blank(tb_text text);

#endif
