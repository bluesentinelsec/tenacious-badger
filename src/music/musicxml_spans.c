/* What joins notes: ties, slurs and tuplets. A file writes one voice after
 * another, so that the end of a slur may come before its beginning. They are
 * joined once the notes are in the order of time. */
#include "musicxml_internal.h"

#include "badger/assert.h"

/* Numbers a file may give to slurs, and to tuplets. */
#define TB_MX_NUMBERS 16
/* Spans of one number that may be open at once, each in a voice of its own. */
#define TB_MX_OPEN 8
/* How many notes that begin together a tie looks among. */
#define TB_MX_TIE_REACH ((size_t)1024)

/* The spans of one kind while they are found. */
typedef struct tb_mx_joiner
{
    const tb_musicxml_note *notes;
    tb_musicxml_span *spans;
    size_t count;
    size_t open[TB_MX_NUMBERS][TB_MX_OPEN]; /* Of each number, the spans not ended, oldest first. */
    size_t open_count[TB_MX_NUMBERS];
} tb_mx_joiner;

/* -------------------------------------------------------------------------
 * Reading.
 * ------------------------------------------------------------------------- */

void tb_mx_read_tie(const tb_xml_document *document, tb_xml_node node, tb_musicxml_note *note)
{
    const tb_text type = tb_mx_attribute_of(document, node, TB_TEXT("type"));
    const tb_text times = tb_mx_attribute_of(document, node, TB_TEXT("time-only"));
    if (tb_text_equal(type, TB_TEXT("start")))
    {
        note->begins_tie = true;
        note->begin_tie_times = times.length > 0 ? times : note->begin_tie_times;
    }
    else if (tb_text_equal(type, TB_TEXT("stop")))
    {
        note->ends_tie = true;
        note->end_tie_times = times.length > 0 ? times : note->end_tie_times;
    }
}

/* Read the tremolo among the ornaments of a note. */
static void tb_mx_read_tremolo(const tb_xml_document *document, tb_xml_node ornaments,
                               tb_musicxml_note *note)
{
    const tb_xml_node node = tb_xml_child(document, ornaments, TB_TEXT("tremolo"));
    tb_fraction marks = TB_FRACTION_ZERO;
    tb_text type = TB_TEXT("");
    if (node == TB_XML_NO_NODE)
    {
        return;
    }
    type = tb_mx_attribute_of(document, node, TB_TEXT("type"));
    note->tremolo = TB_MUSICXML_TREMOLO_SINGLE;
    if (tb_text_equal(type, TB_TEXT("start")))
    {
        note->tremolo = TB_MUSICXML_TREMOLO_START;
    }
    else if (tb_text_equal(type, TB_TEXT("stop")))
    {
        note->tremolo = TB_MUSICXML_TREMOLO_STOP;
    }
    else if (tb_text_equal(type, TB_TEXT("unmeasured")))
    {
        note->tremolo = TB_MUSICXML_TREMOLO_UNMEASURED;
    }
    /* The schema has it from 0 to 8. */
    (void)tb_fraction_from_text(tb_mx_trim(tb_xml_text(document, node)), &marks);
    note->tremolo_marks = (uint32_t)marks.numerator;
}

void tb_mx_read_notations(const tb_mx_cursor *cursor, tb_mx_part *part, tb_xml_node node,
                          tb_musicxml_note *note)
{
    const tb_xml_document *const document = cursor->document;
    for (tb_xml_node child = tb_xml_child(document, node, TB_TEXT("")); child != TB_XML_NO_NODE;
         child = tb_xml_next_named(document, child, TB_TEXT("")))
    {
        switch (cursor->elements[child])
        {
        case TB_MX_E_TIED:
            tb_mx_read_tie(document, child, note);
            break;
        case TB_MX_E_SLUR:
            part->slur_count++;
            break;
        case TB_MX_E_TUPLET:
            part->tuplet_count++;
            break;
        case TB_MX_E_FERMATA:
            note->has_fermata = true;
            break;
        case TB_MX_E_ORNAMENTS:
            if (note->tremolo == TB_MUSICXML_TREMOLO_NONE)
            {
                tb_mx_read_tremolo(document, child, note);
            }
            break;
        default:
            break;
        }
        part->sign_count += tb_mx_count_signs(cursor, child);
    }
}

/* -------------------------------------------------------------------------
 * Ties.
 * ------------------------------------------------------------------------- */

/* How well a note suits as the other end of a tie or a span: in the same voice of the same staff,
 * in the same voice, or elsewhere. */
static int tb_mx_nearness(const tb_musicxml_note *one, const tb_musicxml_note *other)
{
    if (!tb_text_equal(one->voice, other->voice))
    {
        return 1;
    }
    return one->staff == other->staff ? 3 : 2;
}

/* Whether a tie from one note may end at another. */
static bool tb_mx_may_tie(const tb_musicxml_note *from, const tb_musicxml_note *to)
{
    return to->kind == TB_MUSICXML_PITCHED && to->ends_tie &&
           to->tied_from == TB_MUSICXML_NO_NOTE &&
           tb_fraction_compare(to->sounding, from->sounding) == 0;
}

/* Find the note that a tie goes to, beginning as the first ends: of several, the nearest. */
static size_t tb_mx_find_adjoining(const tb_mx_part *part, size_t position, size_t first,
                                   tb_fraction end)
{
    const tb_musicxml_note *const from = &part->notes[position];
    size_t found = TB_MUSICXML_NO_NOTE;
    int nearest = 0;
    for (size_t at = first; at < part->note_count && at - first < TB_MX_TIE_REACH; at++)
    {
        const tb_musicxml_note *const note = &part->notes[at];
        const int nearness = tb_mx_nearness(from, note);
        if (tb_fraction_compare(note->onset, end) != 0)
        {
            break;
        }
        if (nearness > nearest && tb_mx_may_tie(from, note))
        {
            found = at;
            nearest = nearness;
        }
    }
    return found;
}

/* Find the note that a tie goes to past others, as the notes of a broken chord are each held into
 * the whole one: the next of the same sound, in this measure or the next, if a tie ends there and
 * its voice does not rest before. */
static size_t tb_mx_find_held(const tb_mx_part *part, size_t position, size_t first)
{
    const tb_musicxml_note *const from = &part->notes[position];
    for (size_t at = first; at < part->note_count && at - first < TB_MX_TIE_REACH; at++)
    {
        const tb_musicxml_note *const note = &part->notes[at];
        if (note->measure > from->measure + 1 ||
            (note->kind == TB_MUSICXML_REST && tb_text_equal(note->voice, from->voice)))
        {
            break;
        }
        if (note->kind == TB_MUSICXML_PITCHED &&
            tb_fraction_compare(note->sounding, from->sounding) == 0)
        {
            return tb_mx_may_tie(from, note) ? at : TB_MUSICXML_NO_NOTE;
        }
    }
    return TB_MUSICXML_NO_NOTE;
}

static size_t tb_mx_find_tied(const tb_musicxml_score *score, const tb_mx_part *part,
                              size_t position)
{
    const tb_musicxml_note *const from = &part->notes[position];
    tb_fraction end = TB_FRACTION_ZERO;
    size_t found = TB_MUSICXML_NO_NOTE;
    size_t first = 0;
    if (!tb_fraction_add(from->onset, from->duration, &end))
    {
        return TB_MUSICXML_NO_NOTE;
    }
    first = tb_musicxml_find_note(score, (size_t)(part - score->parts), end);
    /* A grace note ends where it begins, and is tied to a note after it. */
    first = first > position ? first : position + 1;
    found = tb_mx_find_adjoining(part, position, first, end);
    return found != TB_MUSICXML_NO_NOTE ? found : tb_mx_find_held(part, position, first);
}

static void tb_mx_join_ties(const tb_musicxml_score *score, tb_mx_part *part)
{
    for (size_t index = 0; index < part->note_count; index++)
    {
        tb_musicxml_note *const note = &part->notes[index];
        if (note->begins_tie && note->kind == TB_MUSICXML_PITCHED)
        {
            note->tied_to = tb_mx_find_tied(score, part, index);
        }
        if (note->tied_to != TB_MUSICXML_NO_NOTE)
        {
            part->notes[note->tied_to].tied_from = index;
        }
    }
}

bool tb_musicxml_tied_length(const tb_musicxml_score *score, size_t part, size_t note,
                             tb_fraction *length)
{
    const tb_musicxml_note *notes = NULL;
    size_t last = note;
    tb_fraction gap = TB_FRACTION_ZERO;
    TB_ASSERT(score != NULL && length != NULL && part < score->part_count);
    TB_ASSERT(note < score->parts[part].note_count);
    notes = score->parts[part].notes;
    /* A tie goes only to a later note, so this ends. */
    while (notes[last].tied_to != TB_MUSICXML_NO_NOTE)
    {
        last = notes[last].tied_to;
    }
    return tb_fraction_subtract(notes[last].onset, notes[note].onset, &gap) &&
           tb_fraction_add(gap, notes[last].duration, length);
}

/* -------------------------------------------------------------------------
 * Slurs and tuplets.
 * ------------------------------------------------------------------------- */

static size_t tb_mx_add_span(tb_mx_joiner *joiner, size_t first, size_t last, size_t number,
                             tb_xml_node node)
{
    tb_musicxml_span *const span = &joiner->spans[joiner->count];
    span->first_note = first;
    span->last_note = last;
    span->number = (uint32_t)number + 1;
    span->node = node;
    joiner->count++;
    return joiner->count - 1;
}

/* Stop waiting for the end of an open span. */
static void tb_mx_close(tb_mx_joiner *joiner, size_t number, size_t at)
{
    for (size_t index = at; index + 1 < joiner->open_count[number]; index++)
    {
        joiner->open[number][index] = joiner->open[number][index + 1];
    }
    joiner->open_count[number]--;
}

static void tb_mx_begin_span(tb_mx_joiner *joiner, size_t note, size_t number, tb_xml_node node)
{
    size_t count = joiner->open_count[number];
    if (count >= TB_MX_OPEN)
    {
        /* The oldest stays without its end. */
        tb_mx_close(joiner, number, 0);
        count = TB_MX_OPEN - 1;
    }
    joiner->open[number][count] = tb_mx_add_span(joiner, note, TB_MUSICXML_NO_NOTE, number, node);
    joiner->open_count[number] = count + 1;
}

/* End the open span of the number that suits best: of another note than this, which may end one and
 * begin the next; then in the same voice; then the latest. */
static void tb_mx_end_span(tb_mx_joiner *joiner, size_t note, size_t number, tb_xml_node node)
{
    size_t found = TB_MX_OPEN;
    int best = 0;
    for (size_t at = 0; at < joiner->open_count[number]; at++)
    {
        const size_t first = joiner->spans[joiner->open[number][at]].first_note;
        const int suits =
            tb_mx_nearness(&joiner->notes[first], &joiner->notes[note]) + (first != note ? 4 : 0);
        if (suits >= best)
        {
            best = suits;
            found = at;
        }
    }
    if (found == TB_MX_OPEN)
    {
        (void)tb_mx_add_span(joiner, TB_MUSICXML_NO_NOTE, note, number, node);
        return;
    }
    joiner->spans[joiner->open[number][found]].last_note = note;
    tb_mx_close(joiner, number, found);
}

/* Take one end of a slur or a tuplet. */
static void tb_mx_take_end(const tb_xml_document *document, tb_mx_joiner *joiner, size_t note,
                           tb_xml_node node)
{
    const tb_text type = tb_mx_attribute_of(document, node, TB_TEXT("type"));
    const tb_text text = tb_mx_attribute_of(document, node, TB_TEXT("number"));
    tb_fraction number = {1, 1};
    /* The schema has it from 1 to 16, and a slur without one is the first. */
    (void)tb_fraction_from_text(text, &number);
    if (tb_text_equal(type, TB_TEXT("start")))
    {
        tb_mx_begin_span(joiner, note, (size_t)number.numerator - 1, node);
    }
    else if (tb_text_equal(type, TB_TEXT("stop")))
    {
        tb_mx_end_span(joiner, note, (size_t)number.numerator - 1, node);
    }
}

static bool tb_mx_make_spans(tb_arena *arena, size_t count, tb_musicxml_span **spans)
{
    if (count == 0)
    {
        return true;
    }
    *spans = (tb_musicxml_span *)tb_arena_try_calloc(arena, count, sizeof(tb_musicxml_span),
                                                     TB_ALIGN_OF(tb_musicxml_span));
    return *spans != NULL;
}

bool tb_mx_join_notes(const tb_musicxml_score *score, tb_mx_part *part, tb_arena *arena)
{
    const tb_xml_document *const document = score->document;
    const tb_text notations = TB_TEXT("notations");
    tb_mx_joiner slurs = TB_ZERO;
    tb_mx_joiner tuplets = TB_ZERO;
    tb_mx_join_ties(score, part);
    if (part->slur_count + part->tuplet_count == 0)
    {
        return true;
    }
    if (!tb_mx_make_spans(arena, part->slur_count, &part->slurs) ||
        !tb_mx_make_spans(arena, part->tuplet_count, &part->tuplets))
    {
        return false;
    }
    slurs.notes = part->notes;
    slurs.spans = part->slurs;
    tuplets.notes = part->notes;
    tuplets.spans = part->tuplets;
    for (size_t index = 0; index < part->note_count; index++)
    {
        for (tb_xml_node node = tb_xml_child(document, part->notes[index].node, notations);
             node != TB_XML_NO_NODE; node = tb_xml_next_named(document, node, notations))
        {
            for (tb_xml_node child = tb_xml_child(document, node, TB_TEXT("slur"));
                 child != TB_XML_NO_NODE;
                 child = tb_xml_next_named(document, child, TB_TEXT("slur")))
            {
                tb_mx_take_end(document, &slurs, index, child);
            }
            for (tb_xml_node child = tb_xml_child(document, node, TB_TEXT("tuplet"));
                 child != TB_XML_NO_NODE;
                 child = tb_xml_next_named(document, child, TB_TEXT("tuplet")))
            {
                tb_mx_take_end(document, &tuplets, index, child);
            }
        }
    }
    part->slur_count = slurs.count;
    part->tuplet_count = tuplets.count;
    return true;
}

const tb_musicxml_span *tb_musicxml_slurs(const tb_musicxml_score *score, size_t part,
                                          size_t *count)
{
    TB_ASSERT(score != NULL && count != NULL && part < score->part_count);
    *count = score->parts[part].slur_count;
    return *count == 0 ? NULL : score->parts[part].slurs;
}

const tb_musicxml_span *tb_musicxml_tuplets(const tb_musicxml_score *score, size_t part,
                                            size_t *count)
{
    TB_ASSERT(score != NULL && count != NULL && part < score->part_count);
    *count = score->parts[part].tuplet_count;
    return *count == 0 ? NULL : score->parts[part].tuplets;
}
