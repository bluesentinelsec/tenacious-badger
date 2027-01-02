/* All that is read of a score, as text: two scores that say the same give the same. */
#ifndef TB_MUSICXML_DESCRIBE_H
#define TB_MUSICXML_DESCRIBE_H

#include "badger/musicxml.h"
#include "badger/text_builder.h"

/* Write a line for everything of a score. `with_details` adds what only its elements say: beams,
 * stems, and what is in the element of a sign or of a drawn mark. */
void musicxml_describe(const tb_musicxml_score *score, bool with_details, tb_text_builder *text);

#endif
