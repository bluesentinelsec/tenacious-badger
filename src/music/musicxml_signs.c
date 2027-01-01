/* What is written at notes: signs, as staccato, a trill and a fingering, and
 * lyrics. Both are counted while the notes are read, and read once the notes
 * are in the order of time, so that they are in that order too. */
#include "musicxml_internal.h"

#include "badger/assert.h"

/* -------------------------------------------------------------------------
 * Counting.
 * ------------------------------------------------------------------------- */

/* Which family an element of `notations` holds signs of, one in each of its children. */
static bool tb_mx_holds_signs(uint16_t element, tb_musicxml_sign_family *family)
{
    switch (element)
    {
    case TB_MX_E_ARTICULATIONS:
        *family = TB_MUSICXML_SIGN_ARTICULATION;
        return true;
    case TB_MX_E_ORNAMENTS:
        *family = TB_MUSICXML_SIGN_ORNAMENT;
        return true;
    case TB_MX_E_TECHNICAL:
        *family = TB_MUSICXML_SIGN_TECHNIQUE;
        return true;
    case TB_MX_E_DYNAMICS:
        *family = TB_MUSICXML_SIGN_DYNAMICS;
        return true;
    default:
        return false;
    }
}

/* Which family an element of `notations` is a sign of by itself. */
static bool tb_mx_is_sign(uint16_t element, tb_musicxml_sign_family *family)
{
    switch (element)
    {
    case TB_MX_E_ARPEGGIATE:
    case TB_MX_E_NON_ARPEGGIATE:
        *family = TB_MUSICXML_SIGN_ARPEGGIO;
        return true;
    case TB_MX_E_GLISSANDO:
    case TB_MX_E_SLIDE:
        *family = TB_MUSICXML_SIGN_GLIDE;
        return true;
    case TB_MX_E_FERMATA:
        *family = TB_MUSICXML_SIGN_FERMATA;
        return true;
    case TB_MX_E_ACCIDENTAL_MARK:
        *family = TB_MUSICXML_SIGN_ACCIDENTAL;
        return true;
    case TB_MX_E_OTHER_NOTATION:
        *family = TB_MUSICXML_SIGN_OTHER;
        return true;
    default:
        return false;
    }
}

size_t tb_mx_count_signs(const tb_mx_cursor *cursor, tb_xml_node node)
{
    tb_musicxml_sign_family family = TB_MUSICXML_SIGN_OTHER;
    size_t count = 0;
    if (tb_mx_is_sign(cursor->elements[node], &family))
    {
        return 1;
    }
    if (!tb_mx_holds_signs(cursor->elements[node], &family))
    {
        return 0;
    }
    for (tb_xml_node child = tb_xml_child(cursor->document, node, TB_TEXT(""));
         child != TB_XML_NO_NODE; child = tb_xml_next_named(cursor->document, child, TB_TEXT("")))
    {
        count++;
    }
    return count;
}

/* Whether an element of `lyric` is sung, and so is a lyric: a line by itself is one too. */
static bool tb_mx_is_sung(uint16_t element, bool has_text)
{
    return element == TB_MX_E_TEXT || element == TB_MX_E_LAUGHING || element == TB_MX_E_HUMMING ||
           (element == TB_MX_E_EXTEND && !has_text);
}

size_t tb_mx_count_lyrics(const tb_mx_cursor *cursor, tb_xml_node node)
{
    size_t count = 0;
    for (tb_xml_node child = tb_xml_child(cursor->document, node, TB_TEXT(""));
         child != TB_XML_NO_NODE; child = tb_xml_next_named(cursor->document, child, TB_TEXT("")))
    {
        count += tb_mx_is_sung(cursor->elements[child], count > 0) ? 1 : 0;
    }
    return count;
}

/* -------------------------------------------------------------------------
 * Reading.
 * ------------------------------------------------------------------------- */

/* The names that a type may have for what is neither end, of a line or of a pedal. */
static bool tb_mx_goes_on(tb_text type)
{
    return tb_text_equal(type, TB_TEXT("continue")) || tb_text_equal(type, TB_TEXT("change")) ||
           tb_text_equal(type, TB_TEXT("discontinue")) || tb_text_equal(type, TB_TEXT("resume"));
}

tb_musicxml_end tb_mx_end_of(tb_text type)
{
    if (tb_text_equal(type, TB_TEXT("start")))
    {
        return TB_MUSICXML_END_START;
    }
    if (tb_text_equal(type, TB_TEXT("stop")))
    {
        return TB_MUSICXML_END_STOP;
    }
    return tb_mx_goes_on(type) ? TB_MUSICXML_END_CONTINUE : TB_MUSICXML_END_NONE;
}

static tb_musicxml_end tb_mx_read_end(const tb_xml_document *document, tb_xml_node node)
{
    return tb_mx_end_of(tb_mx_attribute_of(document, node, TB_TEXT("type")));
}

static void tb_mx_add_sign(const tb_musicxml_score *score, tb_mx_part *part, size_t note,
                           tb_musicxml_sign_family family, tb_xml_node node)
{
    const tb_xml_document *const document = score->document;
    tb_musicxml_sign *const sign = &part->signs[part->sign_count];
    tb_fraction number = {1, 1};
    /* The schema has it from 1 to 16. */
    (void)tb_fraction_from_text(tb_mx_attribute_of(document, node, TB_TEXT("number")), &number);
    sign->note = note;
    sign->family =
        score->elements[node] == TB_MX_E_ACCIDENTAL_MARK ? TB_MUSICXML_SIGN_ACCIDENTAL : family;
    sign->name = tb_xml_name(document, node);
    sign->text = tb_mx_trim(tb_xml_text(document, node));
    sign->end = tb_mx_read_end(document, node);
    sign->number = (uint32_t)number.numerator;
    sign->node = node;
    part->sign_count++;
}

/* Read the signs of a `notations` element. */
static void tb_mx_read_signs_of(const tb_musicxml_score *score, tb_mx_part *part, size_t note,
                                tb_xml_node notations)
{
    const tb_xml_document *const document = score->document;
    for (tb_xml_node node = tb_xml_child(document, notations, TB_TEXT("")); node != TB_XML_NO_NODE;
         node = tb_xml_next_named(document, node, TB_TEXT("")))
    {
        tb_musicxml_sign_family family = TB_MUSICXML_SIGN_OTHER;
        if (tb_mx_is_sign(score->elements[node], &family))
        {
            tb_mx_add_sign(score, part, note, family, node);
            continue;
        }
        if (!tb_mx_holds_signs(score->elements[node], &family))
        {
            continue;
        }
        for (tb_xml_node child = tb_xml_child(document, node, TB_TEXT("")); child != TB_XML_NO_NODE;
             child = tb_xml_next_named(document, child, TB_TEXT("")))
        {
            tb_mx_add_sign(score, part, note, family, child);
        }
    }
}

static tb_musicxml_syllable tb_mx_syllable_of(tb_text name)
{
    if (tb_text_equal(name, TB_TEXT("begin")))
    {
        return TB_MUSICXML_SYLLABLE_BEGIN;
    }
    if (tb_text_equal(name, TB_TEXT("middle")))
    {
        return TB_MUSICXML_SYLLABLE_MIDDLE;
    }
    return tb_text_equal(name, TB_TEXT("end")) ? TB_MUSICXML_SYLLABLE_END
                                               : TB_MUSICXML_SYLLABLE_SINGLE;
}

static tb_musicxml_lyric_kind tb_mx_lyric_kind_of(uint16_t element)
{
    switch (element)
    {
    case TB_MX_E_LAUGHING:
        return TB_MUSICXML_LYRIC_LAUGHING;
    case TB_MX_E_HUMMING:
        return TB_MUSICXML_LYRIC_HUMMING;
    case TB_MX_E_EXTEND:
        return TB_MUSICXML_LYRIC_LINE;
    default:
        return TB_MUSICXML_LYRIC_TEXT;
    }
}

/* Read a `lyric` element: a lyric for each of its texts, or one for what it has instead. */
static void tb_mx_read_lyric(const tb_musicxml_score *score, tb_mx_part *part, size_t note,
                             tb_xml_node node)
{
    const tb_xml_document *const document = score->document;
    const tb_text verse = tb_mx_attribute_of(document, node, TB_TEXT("number"));
    tb_musicxml_syllable syllable = TB_MUSICXML_SYLLABLE_SINGLE;
    tb_musicxml_lyric *before = NULL;
    bool is_elided = false;
    for (tb_xml_node child = tb_xml_child(document, node, TB_TEXT("")); child != TB_XML_NO_NODE;
         child = tb_xml_next_named(document, child, TB_TEXT("")))
    {
        const uint16_t element = score->elements[child];
        tb_musicxml_lyric *lyric = NULL;
        if (element == TB_MX_E_SYLLABIC)
        {
            syllable = tb_mx_syllable_of(tb_mx_trim(tb_xml_text(document, child)));
        }
        else if (element == TB_MX_E_ELISION)
        {
            is_elided = true;
            syllable = TB_MUSICXML_SYLLABLE_SINGLE;
        }
        else if (element == TB_MX_E_EXTEND && before != NULL)
        {
            before->has_line = true;
        }
        if (!tb_mx_is_sung(element, before != NULL))
        {
            continue;
        }
        lyric = &part->lyrics[part->lyric_count];
        lyric->note = note;
        lyric->kind = tb_mx_lyric_kind_of(element);
        lyric->verse = verse.length > 0 ? verse : TB_TEXT("1");
        lyric->name = tb_mx_attribute_of(document, node, TB_TEXT("name"));
        lyric->times = tb_mx_attribute_of(document, node, TB_TEXT("time-only"));
        /* White space in a syllable is its writer's, and is kept. */
        lyric->text = element == TB_MX_E_TEXT ? tb_xml_text(document, child) : TB_TEXT("");
        lyric->syllable = syllable;
        lyric->is_elided = is_elided;
        lyric->is_same_syllable = before != NULL && !is_elided;
        lyric->has_line = element == TB_MX_E_EXTEND;
        lyric->line_end =
            element == TB_MX_E_EXTEND ? tb_mx_read_end(document, child) : TB_MUSICXML_END_NONE;
        lyric->node = node;
        part->lyric_count++;
        before = lyric;
        is_elided = false;
    }
}

/* Make room for what was counted, and count again while it is read. */
static bool tb_mx_make_signs(tb_mx_part *part, tb_arena *arena)
{
    const size_t signs = part->sign_count;
    const size_t lyrics = part->lyric_count;
    part->sign_count = 0;
    part->lyric_count = 0;
    if (signs > 0)
    {
        part->signs = (tb_musicxml_sign *)tb_arena_try_calloc(
            arena, signs, sizeof(tb_musicxml_sign), TB_ALIGN_OF(tb_musicxml_sign));
    }
    if (lyrics > 0)
    {
        part->lyrics = (tb_musicxml_lyric *)tb_arena_try_calloc(
            arena, lyrics, sizeof(tb_musicxml_lyric), TB_ALIGN_OF(tb_musicxml_lyric));
    }
    return (signs == 0 || part->signs != NULL) && (lyrics == 0 || part->lyrics != NULL);
}

bool tb_mx_read_signs(const tb_musicxml_score *score, tb_mx_part *part, tb_arena *arena)
{
    const tb_xml_document *const document = score->document;
    if (part->sign_count + part->lyric_count == 0)
    {
        return true;
    }
    if (!tb_mx_make_signs(part, arena))
    {
        return false;
    }
    for (size_t index = 0; index < part->note_count; index++)
    {
        for (tb_xml_node node = tb_xml_child(document, part->notes[index].node, TB_TEXT(""));
             node != TB_XML_NO_NODE; node = tb_xml_next_named(document, node, TB_TEXT("")))
        {
            if (score->elements[node] == TB_MX_E_NOTATIONS)
            {
                tb_mx_read_signs_of(score, part, index, node);
            }
            else if (score->elements[node] == TB_MX_E_LYRIC)
            {
                tb_mx_read_lyric(score, part, index, node);
            }
        }
    }
    return true;
}

/* -------------------------------------------------------------------------
 * Accessors.
 * ------------------------------------------------------------------------- */

const tb_musicxml_sign *tb_musicxml_signs(const tb_musicxml_score *score, size_t part,
                                          size_t *count)
{
    TB_ASSERT(score != NULL && count != NULL && part < score->part_count);
    *count = score->parts[part].sign_count;
    return score->parts[part].signs;
}

const tb_musicxml_lyric *tb_musicxml_lyrics(const tb_musicxml_score *score, size_t part,
                                            size_t *count)
{
    TB_ASSERT(score != NULL && count != NULL && part < score->part_count);
    *count = score->parts[part].lyric_count;
    return score->parts[part].lyrics;
}
