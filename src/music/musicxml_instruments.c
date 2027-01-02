/* The instruments of a part: what its notes sound as, and the MIDI the file
 * suggests for each. */
#include "musicxml_internal.h"

#include "badger/assert.h"

static const tb_fraction tb_mx_full_volume = {100, 1};

/* Find the instrument of an ID in a part; its count of them when it has none. */
static size_t tb_mx_find_instrument(const tb_mx_part *part, tb_text id)
{
    size_t index = 0;
    while (index < part->instrument_count && !tb_text_equal(part->instruments[index].id, id))
    {
        index++;
    }
    return index;
}

/* Read a `midi-instrument`. One that is of no instrument of the part stays in the document. */
static tb_musicxml_result tb_mx_read_midi(const tb_mx_cursor *cursor, tb_mx_part *part,
                                          tb_xml_node node)
{
    const size_t index =
        tb_mx_find_instrument(part, tb_mx_attribute_of(cursor->document, node, TB_TEXT("id")));
    tb_musicxml_result result = TB_MUSICXML_OK;
    tb_musicxml_instrument *instrument = NULL;
    if (index == part->instrument_count)
    {
        return TB_MUSICXML_OK;
    }
    instrument = &part->instruments[index];
    for (tb_xml_node child = tb_xml_child(cursor->document, node, TB_TEXT(""));
         result == TB_MUSICXML_OK && child != TB_XML_NO_NODE;
         child = tb_xml_next_named(cursor->document, child, TB_TEXT("")))
    {
        const tb_text name = tb_xml_name(cursor->document, child);
        if (tb_text_equal(name, TB_TEXT("midi-channel")))
        {
            result = tb_mx_read_count(cursor, child, &instrument->midi_channel);
        }
        else if (tb_text_equal(name, TB_TEXT("midi-bank")))
        {
            result = tb_mx_read_count(cursor, child, &instrument->midi_bank);
        }
        else if (tb_text_equal(name, TB_TEXT("midi-program")))
        {
            result = tb_mx_read_count(cursor, child, &instrument->midi_program);
        }
        else if (tb_text_equal(name, TB_TEXT("midi-unpitched")))
        {
            result = tb_mx_read_count(cursor, child, &instrument->midi_unpitched);
        }
        else if (tb_text_equal(name, TB_TEXT("volume")))
        {
            result = tb_mx_read_exact(cursor, child, &instrument->volume);
        }
        else if (tb_text_equal(name, TB_TEXT("pan")))
        {
            result = tb_mx_read_exact(cursor, child, &instrument->pan);
        }
    }
    return result;
}

tb_musicxml_result tb_mx_read_instruments(const tb_xml_document *document, tb_mx_part *part,
                                          tb_arena *arena, tb_musicxml_error *error)
{
    const tb_text name = TB_TEXT("score-instrument");
    const tb_text midi = TB_TEXT("midi-instrument");
    const tb_fraction zero = TB_FRACTION_ZERO;
    tb_mx_cursor cursor = TB_ZERO;
    tb_musicxml_result result = TB_MUSICXML_OK;
    size_t count = 0;
    cursor.document = document;
    cursor.error = error;
    for (tb_xml_node node = tb_xml_child(document, part->shown.node, name); node != TB_XML_NO_NODE;
         node = tb_xml_next_named(document, node, name))
    {
        count++;
    }
    if (count == 0)
    {
        return TB_MUSICXML_OK;
    }
    part->instruments = (tb_musicxml_instrument *)tb_arena_try_calloc(
        arena, count, sizeof(tb_musicxml_instrument), TB_ALIGN_OF(tb_musicxml_instrument));
    if (part->instruments == NULL)
    {
        return tb_mx_fail_memory_of(error);
    }
    for (tb_xml_node node = tb_xml_child(document, part->shown.node, name); node != TB_XML_NO_NODE;
         node = tb_xml_next_named(document, node, name))
    {
        tb_musicxml_instrument *const instrument = &part->instruments[part->instrument_count];
        instrument->node = node;
        instrument->id = tb_mx_attribute_of(document, node, TB_TEXT("id"));
        instrument->name = tb_mx_child_text(document, node, TB_TEXT("instrument-name"));
        instrument->sound = tb_mx_child_text(document, node, TB_TEXT("instrument-sound"));
        instrument->volume = tb_mx_full_volume;
        instrument->pan = zero;
        part->instrument_count++;
    }
    for (tb_xml_node node = tb_xml_child(document, part->shown.node, midi);
         result == TB_MUSICXML_OK && node != TB_XML_NO_NODE;
         node = tb_xml_next_named(document, node, midi))
    {
        result = tb_mx_read_midi(&cursor, part, node);
    }
    return result;
}

tb_musicxml_result tb_mx_read_instrument_of(const tb_mx_cursor *cursor, const tb_mx_part *part,
                                            tb_xml_node node, tb_musicxml_note *note)
{
    const tb_text id = tb_mx_attribute_of(cursor->document, node, TB_TEXT("id"));
    const size_t index = tb_mx_find_instrument(part, id);
    if (index == part->instrument_count)
    {
        tb_mx_copy(cursor->error->attribute, sizeof(cursor->error->attribute), TB_TEXT("id"));
        tb_mx_copy(cursor->error->expected, sizeof(cursor->error->expected),
                   TB_TEXT("the id of a `score-instrument` of the part"));
        return tb_mx_fail_value(cursor, TB_MUSICXML_INVALID, TB_MUSICXML_FAULT_INSTRUMENT_REFERENCE,
                                node, id, "the id is not that of an instrument of the part");
    }
    /* Of several that sound together, the first. */
    if (note->instrument == TB_MUSICXML_NO_INSTRUMENT)
    {
        note->instrument = index;
    }
    return TB_MUSICXML_OK;
}

const tb_musicxml_instrument *tb_musicxml_instruments(const tb_musicxml_score *score, size_t part,
                                                      size_t *count)
{
    TB_ASSERT(score != NULL && count != NULL && part < score->part_count);
    *count = score->parts[part].instrument_count;
    return score->parts[part].instruments;
}
