/* The notes of a score in time. Each measure is walked once with a cursor, as
 * the format has it: a note moves it on, `backup` and `forward` move it alone,
 * and a chord's other notes stay where its first began. */
#include "musicxml_internal.h"

#include "badger/assert.h"
#include "badger/sort.h"

/* Numbers that only count things: dots, staves, notes of a tuplet. */
#define TB_MX_MOST ((int64_t)UINT32_MAX)
/* Dots beyond these make a length that 64 bits cannot hold. */
#define TB_MX_MOST_DOTS ((uint32_t)53)

tb_musicxml_result tb_mx_fail_value(const tb_mx_cursor *cursor, tb_musicxml_result result,
                                    tb_musicxml_fault fault, tb_xml_node node, tb_text value,
                                    const char *reason)
{
    tb_mx_copy(cursor->error->value, sizeof(cursor->error->value), value);
    return tb_mx_fail_at(cursor->error, cursor->document, result, fault, node, reason);
}

tb_musicxml_result tb_mx_fail_range(const tb_mx_cursor *cursor, tb_xml_node node, tb_text value)
{
    return tb_mx_fail_value(cursor, TB_MUSICXML_TOO_LARGE, TB_MUSICXML_FAULT_RANGE, node, value,
                            "the number is beyond what can be held");
}

/* Read the number in an element, which the schema found to be one. */
tb_musicxml_result tb_mx_read_exact(const tb_mx_cursor *cursor, tb_xml_node node,
                                    tb_fraction *number)
{
    const tb_text text = tb_mx_trim(tb_xml_text(cursor->document, node));
    return tb_fraction_from_text(text, number) ? TB_MUSICXML_OK
                                               : tb_mx_fail_range(cursor, node, text);
}

tb_musicxml_result tb_mx_read_count(const tb_mx_cursor *cursor, tb_xml_node node, uint32_t *count)
{
    tb_fraction number = TB_FRACTION_ZERO;
    const tb_musicxml_result result = tb_mx_read_exact(cursor, node, &number);
    if (result != TB_MUSICXML_OK)
    {
        return result;
    }
    if (number.numerator > TB_MX_MOST)
    {
        return tb_mx_fail_range(cursor, node, tb_mx_trim(tb_xml_text(cursor->document, node)));
    }
    *count = (uint32_t)number.numerator;
    return TB_MUSICXML_OK;
}

/* Read a `duration`, in quarter notes. */
static tb_musicxml_result tb_mx_read_duration(const tb_mx_cursor *cursor, tb_xml_node node,
                                              tb_fraction *duration)
{
    const tb_musicxml_result result = tb_mx_read_exact(cursor, node, duration);
    if (result != TB_MUSICXML_OK)
    {
        return result;
    }
    return tb_fraction_multiply(*duration, cursor->quarter, duration)
               ? TB_MUSICXML_OK
               : tb_mx_fail_range(cursor, node, tb_mx_trim(tb_xml_text(cursor->document, node)));
}

/* Take the cursor to a time, and remember how far the measure goes. */
static bool tb_mx_reach(tb_mx_cursor *cursor, tb_fraction from, tb_fraction duration,
                        tb_fraction *end)
{
    if (!tb_fraction_add(from, duration, end))
    {
        return false;
    }
    if (tb_fraction_compare(*end, cursor->reached) > 0)
    {
        cursor->reached = *end;
    }
    return true;
}

/* -------------------------------------------------------------------------
 * A note.
 * ------------------------------------------------------------------------- */

/* The elements of a note that are read here. */
typedef enum tb_mx_field
{
    TB_MX_FIELD_GRACE,
    TB_MX_FIELD_CUE,
    TB_MX_FIELD_CHORD,
    TB_MX_FIELD_PITCH,
    TB_MX_FIELD_UNPITCHED,
    TB_MX_FIELD_REST,
    TB_MX_FIELD_DURATION,
    TB_MX_FIELD_TIE,
    TB_MX_FIELD_VOICE,
    TB_MX_FIELD_TYPE,
    TB_MX_FIELD_DOT,
    TB_MX_FIELD_ACCIDENTAL,
    TB_MX_FIELD_TIME_MODIFICATION,
    TB_MX_FIELD_NOTEHEAD,
    TB_MX_FIELD_STAFF,
    TB_MX_FIELD_NOTATIONS,
    TB_MX_FIELD_COUNT
} tb_mx_field;

/* In the order the schema holds them to, by which each is sought only after the last. */
static const char *const tb_mx_field_names[TB_MX_FIELD_COUNT] = {"grace",
                                                                 "cue",
                                                                 "chord",
                                                                 "pitch",
                                                                 "unpitched",
                                                                 "rest",
                                                                 "duration",
                                                                 "tie",
                                                                 "voice",
                                                                 "type",
                                                                 "dot",
                                                                 "accidental",
                                                                 "time-modification",
                                                                 "notehead",
                                                                 "staff",
                                                                 "notations"};

static const char *const tb_mx_type_names[] = {"1024th", "512th", "256th",  "128th",   "64th",
                                               "32nd",   "16th",  "eighth", "quarter", "half",
                                               "whole",  "breve", "long",   "maxima"};

static tb_mx_field tb_mx_field_of(tb_text name, tb_mx_field from)
{
    for (size_t field = (size_t)from; field < TB_MX_FIELD_COUNT; field++)
    {
        if (tb_text_equal(name, tb_text_from_cstr(tb_mx_field_names[field])))
        {
            return (tb_mx_field)field;
        }
    }
    return TB_MX_FIELD_COUNT;
}

tb_musicxml_note_type tb_mx_type_of(tb_text name)
{
    for (size_t type = 0; type < sizeof(tb_mx_type_names) / sizeof(tb_mx_type_names[0]); type++)
    {
        if (tb_text_equal(name, tb_text_from_cstr(tb_mx_type_names[type])))
        {
            return (tb_musicxml_note_type)(type + 1);
        }
    }
    return TB_MUSICXML_TYPE_NONE;
}

/* Read the letter, the alteration and the octave, which for a rest have names of their own. */
static tb_musicxml_result tb_mx_read_pitch(const tb_mx_cursor *cursor, tb_xml_node node,
                                           tb_musicxml_note *note)
{
    const tb_xml_document *const document = cursor->document;
    for (tb_xml_node child = tb_xml_child(document, node, TB_TEXT("")); child != TB_XML_NO_NODE;
         child = tb_xml_next_named(document, child, TB_TEXT("")))
    {
        const tb_text name = tb_xml_name(document, child);
        if (tb_text_ends_with(name, TB_TEXT("step")))
        {
            note->step = tb_mx_trim(tb_xml_text(document, child)).bytes[0];
        }
        else if (tb_text_ends_with(name, TB_TEXT("octave")))
        {
            /* One digit, after zeros and a sign that change nothing. */
            const tb_text octave = tb_mx_trim(tb_xml_text(document, child));
            note->octave = octave.bytes[octave.length - 1] - '0';
        }
        else
        {
            const tb_musicxml_result result = tb_mx_read_exact(cursor, child, &note->alter);
            if (result != TB_MUSICXML_OK)
            {
                return result;
            }
        }
    }
    return TB_MUSICXML_OK;
}

static tb_musicxml_result tb_mx_read_ratio(const tb_mx_cursor *cursor, tb_xml_node node,
                                           tb_musicxml_note *note)
{
    const tb_xml_node actual = tb_xml_child(cursor->document, node, TB_TEXT("actual-notes"));
    const tb_xml_node normal = tb_xml_child(cursor->document, node, TB_TEXT("normal-notes"));
    tb_musicxml_result result = tb_mx_read_count(cursor, actual, &note->actual_notes);
    if (result == TB_MUSICXML_OK)
    {
        result = tb_mx_read_count(cursor, normal, &note->normal_notes);
    }
    if (result == TB_MUSICXML_OK && (note->actual_notes == 0 || note->normal_notes == 0))
    {
        tb_mx_copy(cursor->error->expected, sizeof(cursor->error->expected),
                   TB_TEXT("a whole number from 1"));
        return tb_mx_fail_value(cursor, TB_MUSICXML_INVALID, TB_MUSICXML_FAULT_VALUE,
                                note->actual_notes == 0 ? actual : normal, TB_TEXT("0"),
                                "a tuplet cannot have no notes");
    }
    return result;
}

tb_musicxml_result tb_mx_read_staff(const tb_mx_cursor *cursor, tb_xml_node node, uint32_t *staff)
{
    const tb_musicxml_result result = tb_mx_read_count(cursor, node, staff);
    if (result == TB_MUSICXML_OK && *staff > TB_MUSICXML_MOST_STAVES)
    {
        return tb_mx_fail_range(cursor, node, tb_mx_trim(tb_xml_text(cursor->document, node)));
    }
    return result;
}

static tb_musicxml_result tb_mx_read_field(const tb_mx_cursor *cursor, tb_mx_part *part,
                                           tb_mx_field field, tb_xml_node node,
                                           tb_musicxml_note *note)
{
    const tb_xml_document *const document = cursor->document;
    switch (field)
    {
    case TB_MX_FIELD_GRACE:
        note->is_grace = true;
        break;
    case TB_MX_FIELD_CUE:
        note->is_cue = true;
        break;
    case TB_MX_FIELD_CHORD:
        note->is_chord = true;
        break;
    case TB_MX_FIELD_PITCH:
        return tb_mx_read_pitch(cursor, node, note);
    case TB_MX_FIELD_UNPITCHED:
        note->kind = TB_MUSICXML_UNPITCHED;
        return tb_mx_read_pitch(cursor, node, note);
    case TB_MX_FIELD_REST:
        note->kind = TB_MUSICXML_REST;
        note->is_measure_rest =
            tb_text_equal(tb_mx_attribute_of(document, node, TB_TEXT("measure")), TB_TEXT("yes"));
        return tb_mx_read_pitch(cursor, node, note);
    case TB_MX_FIELD_DURATION:
        return tb_mx_read_duration(cursor, node, &note->duration);
    case TB_MX_FIELD_TIE:
        tb_mx_read_tie(document, node, note);
        break;
    case TB_MX_FIELD_VOICE:
        note->voice = tb_mx_trim(tb_xml_text(document, node));
        break;
    case TB_MX_FIELD_TYPE:
        note->type = tb_mx_type_of(tb_mx_trim(tb_xml_text(document, node)));
        break;
    case TB_MX_FIELD_DOT:
        note->dots++;
        break;
    case TB_MX_FIELD_ACCIDENTAL:
        note->accidental = tb_mx_trim(tb_xml_text(document, node));
        break;
    case TB_MX_FIELD_TIME_MODIFICATION:
        return tb_mx_read_ratio(cursor, node, note);
    case TB_MX_FIELD_NOTEHEAD:
        note->notehead = tb_mx_trim(tb_xml_text(document, node));
        if (tb_text_equal(note->notehead, TB_TEXT("normal")))
        {
            note->notehead = TB_TEXT("");
        }
        break;
    case TB_MX_FIELD_STAFF:
        return tb_mx_read_staff(cursor, node, &note->staff);
    case TB_MX_FIELD_NOTATIONS:
        tb_mx_read_notations(document, part, node, note);
        break;
    case TB_MX_FIELD_COUNT:
        break;
    }
    return TB_MUSICXML_OK;
}

/* Put a note whose elements are read in its place, and move the cursor past it. */
static tb_musicxml_result tb_mx_place_note(tb_mx_cursor *cursor, tb_musicxml_note *note)
{
    tb_fraction end = TB_FRACTION_ZERO;
    if (note->is_chord)
    {
        const tb_musicxml_note *const before = cursor->before;
        if (before == NULL || before->kind == TB_MUSICXML_REST || note->kind == TB_MUSICXML_REST ||
            before->is_grace != note->is_grace)
        {
            return tb_mx_fail_at(cursor->error, cursor->document, TB_MUSICXML_INVALID,
                                 TB_MUSICXML_FAULT_CHORD, note->node,
                                 "the note joins a chord, and no note it could join is before it");
        }
        note->offset = before->offset;
    }
    else
    {
        note->offset = cursor->now;
    }
    if (!tb_mx_reach(cursor, note->offset, note->duration, &end))
    {
        return tb_mx_fail_range(cursor, note->node, TB_TEXT(""));
    }
    if (!note->is_chord)
    {
        cursor->now = end;
    }
    cursor->before = note;
    return TB_MUSICXML_OK;
}

static tb_musicxml_result tb_mx_read_note(tb_mx_cursor *cursor, tb_mx_part *part, tb_xml_node node,
                                          tb_musicxml_note *note)
{
    const tb_fraction zero = TB_FRACTION_ZERO;
    tb_mx_field from = TB_MX_FIELD_GRACE;
    note->node = node;
    note->alter = zero;
    note->sounding = zero;
    note->onset = zero;
    note->offset = zero;
    note->duration = zero;
    note->voice = TB_TEXT("1");
    note->staff = 1;
    note->actual_notes = 1;
    note->tied_to = TB_MUSICXML_NO_NOTE;
    note->tied_from = TB_MUSICXML_NO_NOTE;
    note->normal_notes = 1;
    for (tb_xml_node child = tb_xml_child(cursor->document, node, TB_TEXT(""));
         child != TB_XML_NO_NODE; child = tb_xml_next_named(cursor->document, child, TB_TEXT("")))
    {
        const tb_mx_field field = tb_mx_field_of(tb_xml_name(cursor->document, child), from);
        const tb_musicxml_result result = tb_mx_read_field(cursor, part, field, child, note);
        if (result != TB_MUSICXML_OK)
        {
            return result;
        }
        from = field == TB_MX_FIELD_COUNT ? from : field;
    }
    return tb_mx_place_note(cursor, note);
}

/* -------------------------------------------------------------------------
 * A measure.
 * ------------------------------------------------------------------------- */

/* Move the cursor as `backup` and `forward` do. */
static tb_musicxml_result tb_mx_move_cursor(tb_mx_cursor *cursor, tb_xml_node node, bool is_back)
{
    const tb_xml_node child = tb_xml_child(cursor->document, node, TB_TEXT("duration"));
    const tb_text text = tb_mx_trim(tb_xml_text(cursor->document, child));
    tb_fraction duration = TB_FRACTION_ZERO;
    const tb_musicxml_result result = tb_mx_read_duration(cursor, child, &duration);
    cursor->before = NULL;
    if (result != TB_MUSICXML_OK)
    {
        return result;
    }
    if (!is_back)
    {
        return tb_mx_reach(cursor, cursor->now, duration, &cursor->now)
                   ? TB_MUSICXML_OK
                   : tb_mx_fail_range(cursor, child, text);
    }
    if (tb_fraction_compare(duration, cursor->now) > 0)
    {
        return tb_mx_fail_value(cursor, TB_MUSICXML_INVALID, TB_MUSICXML_FAULT_POSITION, child,
                                text, "it goes back to before the measure began");
    }
    return tb_fraction_subtract(cursor->now, duration, &cursor->now)
               ? TB_MUSICXML_OK
               : tb_mx_fail_range(cursor, child, text);
}

static int tb_mx_compare_notes(const void *left, const void *right, void *context)
{
    const tb_musicxml_note *const one = (const tb_musicxml_note *)left;
    const tb_musicxml_note *const other = (const tb_musicxml_note *)right;
    const int order = tb_fraction_compare(one->offset, other->offset);
    (void)context;
    if (order != 0)
    {
        return order;
    }
    /* Nodes are in the order of the file. */
    return one->node < other->node ? -1 : 1;
}

/* Read the notes of a measure, in the order of time. */
static tb_musicxml_result tb_mx_read_measure(tb_mx_cursor *cursor, tb_mx_part *part, size_t index,
                                             tb_musicxml_note *notes, size_t *count)
{
    const tb_xml_document *const document = cursor->document;
    const tb_fraction zero = TB_FRACTION_ZERO;
    bool is_sorted = true;
    size_t read = 0;
    cursor->now = zero;
    cursor->reached = zero;
    cursor->before = NULL;
    for (tb_xml_node node = tb_xml_child(document, part->measures[index], TB_TEXT(""));
         node != TB_XML_NO_NODE; node = tb_xml_next_named(document, node, TB_TEXT("")))
    {
        const tb_text name = tb_xml_name(document, node);
        tb_musicxml_result result = TB_MUSICXML_OK;
        if (tb_text_equal(name, TB_TEXT("note")))
        {
            tb_musicxml_note *const note = &notes[read];
            /* Room was made for as many as there are. */
            TB_ASSERT(notes != NULL);
            result = tb_mx_read_note(cursor, part, node, note);
            note->measure = index;
            is_sorted = is_sorted && (read == 0 || tb_fraction_compare(notes[read - 1].offset,
                                                                       note->offset) <= 0);
            read++;
        }
        else if (tb_text_equal(name, TB_TEXT("backup")))
        {
            result = tb_mx_move_cursor(cursor, node, true);
        }
        else if (tb_text_equal(name, TB_TEXT("forward")))
        {
            result = tb_mx_move_cursor(cursor, node, false);
        }
        else if (tb_text_equal(name, TB_TEXT("attributes")))
        {
            result = tb_mx_read_attributes(cursor, part, node, index);
            if (result == TB_MUSICXML_OK)
            {
                result = tb_mx_read_marks(cursor, part, node, index);
            }
        }
        else if (tb_text_equal(name, TB_TEXT("harmony")))
        {
            result = tb_mx_read_harmony(cursor, part, node, index);
        }
        else
        {
            result = tb_mx_read_marks(cursor, part, node, index);
        }
        if (result != TB_MUSICXML_OK)
        {
            return result;
        }
    }
    if (!is_sorted)
    {
        tb_sort(notes, read, sizeof(*notes), tb_mx_compare_notes, NULL);
    }
    *count = read;
    return TB_MUSICXML_OK;
}

/* -------------------------------------------------------------------------
 * A part, and the score.
 * ------------------------------------------------------------------------- */

static bool tb_mx_make_notes(const tb_musicxml_score *score, tb_mx_part *part, tb_arena *arena)
{
    const tb_text name = TB_TEXT("note");
    size_t count = 0;
    for (size_t index = 0; index < score->measure_count; index++)
    {
        for (tb_xml_node node = tb_xml_child(score->document, part->measures[index], name);
             node != TB_XML_NO_NODE; node = tb_xml_next_named(score->document, node, name))
        {
            count++;
        }
    }
    part->first_notes = (size_t *)tb_arena_try_calloc(arena, score->measure_count + 1,
                                                      sizeof(size_t), TB_ALIGN_OF(size_t));
    if (count > 0)
    {
        part->notes = (tb_musicxml_note *)tb_arena_try_calloc(
            arena, count, sizeof(tb_musicxml_note), TB_ALIGN_OF(tb_musicxml_note));
    }
    part->note_count = count;
    return part->first_notes != NULL && (count == 0 || part->notes != NULL) &&
           tb_mx_make_attributes(score, part, arena) && tb_mx_make_chords(score, part, arena) &&
           tb_mx_make_marks(score, part, arena);
}

static tb_musicxml_result tb_mx_read_part(tb_musicxml_score *score, tb_mx_part *part,
                                          tb_arena *arena, tb_musicxml_error *error)
{
    tb_mx_cursor cursor = TB_ZERO;
    size_t first = 0;
    /* One division to a quarter note, until the part says otherwise. */
    cursor.quarter.numerator = 1;
    cursor.quarter.denominator = 1;
    cursor.document = score->document;
    cursor.error = error;
    if (!tb_mx_make_notes(score, part, arena))
    {
        return tb_mx_fail_memory_of(error);
    }
    for (size_t index = 0; index < score->measure_count; index++)
    {
        size_t count = 0;
        const tb_musicxml_result result = tb_mx_read_measure(
            &cursor, part, index, part->notes == NULL ? NULL : part->notes + first, &count);
        if (result != TB_MUSICXML_OK)
        {
            return result;
        }
        first += count;
        part->first_notes[index + 1] = first;
        if (tb_fraction_compare(cursor.reached, score->times[index].length) > 0)
        {
            score->times[index].length = cursor.reached;
        }
    }
    return TB_MUSICXML_OK;
}

/* Put each measure after the one before it. false when the score is too long to hold. */
static bool tb_mx_place_measures(tb_musicxml_score *score)
{
    tb_fraction now = TB_FRACTION_ZERO;
    for (size_t index = 0; index < score->measure_count; index++)
    {
        score->times[index].start = now;
        if (!tb_fraction_add(now, score->times[index].length, &now))
        {
            return false;
        }
    }
    for (size_t part = 0; part < score->part_count; part++)
    {
        for (size_t index = 0; index < score->parts[part].note_count; index++)
        {
            tb_musicxml_note *const note = &score->parts[part].notes[index];
            if (!tb_fraction_add(score->times[note->measure].start, note->offset, &note->onset))
            {
                return false;
            }
        }
        if (!tb_mx_place_attributes(score, &score->parts[part]) ||
            !tb_mx_place_chords(score, &score->parts[part]) ||
            !tb_mx_place_marks(score, &score->parts[part]))
        {
            return false;
        }
    }
    return true;
}

tb_musicxml_result tb_mx_read_notes(tb_musicxml_score *score, tb_arena *arena,
                                    tb_musicxml_error *error)
{
    const tb_mx_measure_time empty = {TB_FRACTION_ZERO, TB_FRACTION_ZERO};
    score->times = (tb_mx_measure_time *)tb_arena_try_calloc(
        arena, score->measure_count, sizeof(tb_mx_measure_time), TB_ALIGN_OF(tb_mx_measure_time));
    if (score->times == NULL)
    {
        return tb_mx_fail_memory_of(error);
    }
    for (size_t index = 0; index < score->measure_count; index++)
    {
        score->times[index] = empty;
    }
    for (size_t part = 0; part < score->part_count; part++)
    {
        tb_musicxml_result result = TB_MUSICXML_OK;
        if (score->parts[part].measures != NULL)
        {
            result = tb_mx_read_part(score, &score->parts[part], arena, error);
        }
        if (result != TB_MUSICXML_OK)
        {
            return result;
        }
    }
    tb_mx_fill_empty_measures(score);
    if (!tb_mx_place_measures(score))
    {
        return tb_mx_fail_at(error, score->document, TB_MUSICXML_TOO_LARGE, TB_MUSICXML_FAULT_RANGE,
                             tb_xml_root(score->document),
                             "the score's time is beyond what can be held");
    }
    for (size_t part = 0; part < score->part_count; part++)
    {
        const tb_musicxml_result result = tb_mx_sound_notes(score, &score->parts[part], error);
        if (result != TB_MUSICXML_OK)
        {
            return result;
        }
        if (!tb_mx_join_notes(score, &score->parts[part], arena))
        {
            return tb_mx_fail_memory_of(error);
        }
    }
    return TB_MUSICXML_OK;
}

/* -------------------------------------------------------------------------
 * Accessors.
 * ------------------------------------------------------------------------- */

const tb_musicxml_note *tb_musicxml_notes(const tb_musicxml_score *score, size_t part,
                                          size_t *count)
{
    TB_ASSERT(score != NULL && count != NULL && part < score->part_count);
    *count = score->parts[part].note_count;
    return score->parts[part].notes;
}

size_t tb_musicxml_find_note(const tb_musicxml_score *score, size_t part, tb_fraction time)
{
    size_t low = 0;
    size_t high = 0;
    TB_ASSERT(score != NULL && part < score->part_count);
    high = score->parts[part].note_count;
    while (low < high)
    {
        const size_t middle = low + (high - low) / 2;
        if (tb_fraction_compare(score->parts[part].notes[middle].onset, time) < 0)
        {
            low = middle + 1;
        }
        else
        {
            high = middle;
        }
    }
    return low;
}

bool tb_musicxml_find_measure(const tb_musicxml_score *score, tb_fraction time, size_t *index)
{
    size_t low = 0;
    size_t high = 0;
    tb_fraction end = TB_FRACTION_ZERO;
    TB_ASSERT(score != NULL && index != NULL);
    /* The last measure that begins at the time or before: of some at one place, all but the last
     * are empty. */
    high = score->measure_count;
    while (low < high)
    {
        const size_t middle = low + (high - low) / 2;
        if (tb_fraction_compare(score->times[middle].start, time) <= 0)
        {
            low = middle + 1;
        }
        else
        {
            high = middle;
        }
    }
    if (low == 0 ||
        !tb_fraction_add(score->times[low - 1].start, score->times[low - 1].length, &end) ||
        tb_fraction_compare(time, end) >= 0)
    {
        return false;
    }
    *index = low - 1;
    return true;
}

bool tb_musicxml_written_length(tb_musicxml_note_type type, uint32_t dots, tb_fraction *length)
{
    TB_ASSERT(length != NULL);
    if (type < TB_MUSICXML_TYPE_1024TH || type > TB_MUSICXML_TYPE_MAXIMA || dots > TB_MX_MOST_DOTS)
    {
        return false;
    }
    /* Each dot adds half of what the last one did: (2^(dots + 1) - 1) / 2^dots of the note, which
     * is 2^(type - 1) of the 256 that a quarter has. */
    {
        const tb_fraction note = {(int64_t)((UINT64_C(1) << (dots + 1)) - 1),
                                  (int64_t)(UINT64_C(1) << dots)};
        tb_fraction plain = TB_FRACTION_ZERO;
        return tb_fraction_make((int64_t)(UINT64_C(1) << (type - TB_MUSICXML_TYPE_1024TH)), 256,
                                &plain) &&
               tb_fraction_multiply(note, plain, length);
    }
}
