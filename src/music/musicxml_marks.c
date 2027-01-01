/* Marks: repeats, endings and jumps, tempo and swing, and what is drawn over a
 * staff. They come from four elements: `direction`, `sound`, `barline`, and the
 * `measure-style` of `attributes`. Each is walked twice by the same code, once
 * to count its marks and once to read them. */
#include "musicxml_internal.h"

#include "badger/assert.h"

/* In the order of tb_musicxml_mark_kind. */
static const char *const tb_mx_mark_names[] = {
    "repeat start",
    "repeat end",
    "ending start",
    "ending end",
    "segno",
    "coda",
    "to coda",
    "da capo",
    "dal segno",
    "fine",
    "tempo",
    "swing",
    "metronome",
    "rehearsal mark",
    "words",
    "fermata",
    "multiple rest",
    "measure repeat start",
    "measure repeat end",
    "beat repeat start",
    "beat repeat end",
    "slashes start",
    "slashes end",
    "loudness",
    "dynamics",
    "wedge",
    "pedal",
    "octave shift",
    "dashes",
    "bracket",
    "other",
};

#define TB_MX_MARK_KINDS (sizeof(tb_mx_mark_names) / sizeof(tb_mx_mark_names[0]))

/* How often a repeated section is played when the file does not say. */
#define TB_MX_USUAL_TIMES 2

/* The size of an octave shift when the file does not say. */
#define TB_MX_USUAL_SHIFT 8

/* What the marks of an element are read with. */
typedef struct tb_mx_marker
{
    const tb_mx_cursor *cursor;
    tb_mx_changes *marks;
    size_t measure;
    bool is_counting; /* The marks are counted, and there is no room for them yet. */
} tb_mx_marker;

/* An attribute of `sound` that is a mark. */
typedef struct tb_mx_sound_row
{
    const char *name;
    tb_musicxml_mark_kind kind;
    bool is_named; /* Its value is the name that pairs it with another. */
} tb_mx_sound_row;

/* Signs, which are arrived at, before jumps, which leave. */
static const tb_mx_sound_row tb_mx_sound_rows[] = {
    {"tempo", TB_MUSICXML_MARK_TEMPO, false},
    {"dynamics", TB_MUSICXML_MARK_LOUDNESS, false},
    {"segno", TB_MUSICXML_MARK_SEGNO, true},
    {"coda", TB_MUSICXML_MARK_CODA, true},
    {"forward-repeat", TB_MUSICXML_MARK_REPEAT_START, false},
    {"fine", TB_MUSICXML_MARK_FINE, false},
    {"tocoda", TB_MUSICXML_MARK_TO_CODA, true},
    {"dalsegno", TB_MUSICXML_MARK_DAL_SEGNO, true},
    {"dacapo", TB_MUSICXML_MARK_DA_CAPO, false},
};

/* -------------------------------------------------------------------------
 * Parts of a mark.
 * ------------------------------------------------------------------------- */

static bool tb_mx_says(const tb_xml_document *document, tb_xml_node node, tb_text name,
                       tb_text value)
{
    return tb_text_equal(tb_mx_attribute_of(document, node, name), value);
}

/* Add a mark. NULL when they are only counted. */
static tb_musicxml_mark *tb_mx_add_mark(const tb_mx_marker *marker, tb_musicxml_mark_kind kind,
                                        tb_xml_node node, tb_fraction onset, uint32_t staff)
{
    const tb_fraction zero = TB_FRACTION_ZERO;
    tb_musicxml_mark *mark = NULL;
    marker->marks->count++;
    if (marker->is_counting)
    {
        return NULL;
    }
    mark = (tb_musicxml_mark *)marker->marks->items + marker->marks->count - 1;
    mark->kind = kind;
    mark->name = tb_xml_name(marker->cursor->document, node);
    mark->place.node = node;
    mark->place.onset = onset;
    mark->place.measure = marker->measure;
    mark->place.staff = staff;
    mark->tempo = zero;
    mark->loudness = zero;
    return mark;
}

/* Say that the number in an attribute is beyond what can be held. */
static tb_musicxml_result tb_mx_fail_attribute(const tb_mx_cursor *cursor, tb_xml_node node,
                                               tb_text name, tb_text value)
{
    tb_mx_copy(cursor->error->attribute, sizeof(cursor->error->attribute), name);
    return tb_mx_fail_range(cursor, node, value);
}

static tb_musicxml_result tb_mx_read_count_attribute(const tb_mx_cursor *cursor, tb_xml_node node,
                                                     tb_text name, uint32_t *count)
{
    const tb_text value = tb_mx_attribute_of(cursor->document, node, name);
    tb_fraction number = TB_FRACTION_ZERO;
    if (value.length == 0)
    {
        return TB_MUSICXML_OK;
    }
    if (!tb_fraction_from_text(value, &number) || number.numerator > (int64_t)UINT32_MAX)
    {
        return tb_mx_fail_attribute(cursor, node, name, value);
    }
    *count = (uint32_t)number.numerator;
    return TB_MUSICXML_OK;
}

/* Find when what an `offset` moves is, if the node has one. */
static tb_musicxml_result tb_mx_read_offset(const tb_mx_marker *marker, tb_xml_node offset,
                                            tb_fraction *onset)
{
    const tb_mx_cursor *const cursor = marker->cursor;
    tb_fraction moved = TB_FRACTION_ZERO;
    tb_musicxml_result result = TB_MUSICXML_OK;
    if (offset == TB_XML_NO_NODE || marker->is_counting)
    {
        return TB_MUSICXML_OK;
    }
    result = tb_mx_read_exact(cursor, offset, &moved);
    if (result == TB_MUSICXML_OK && (!tb_fraction_multiply(moved, cursor->quarter, &moved) ||
                                     !tb_fraction_add(cursor->now, moved, onset)))
    {
        return tb_mx_fail_range(cursor, offset, tb_mx_trim(tb_xml_text(cursor->document, offset)));
    }
    return result;
}

/* -------------------------------------------------------------------------
 * What is played.
 * ------------------------------------------------------------------------- */

static tb_musicxml_result tb_mx_read_swing(const tb_mx_marker *marker, tb_xml_node node,
                                           tb_fraction onset, uint32_t staff)
{
    const tb_mx_cursor *const cursor = marker->cursor;
    const tb_xml_document *const document = cursor->document;
    const tb_xml_node first = tb_xml_child(document, node, TB_TEXT("first"));
    tb_musicxml_mark *const mark =
        tb_mx_add_mark(marker, TB_MUSICXML_MARK_SWING, node, onset, staff);
    tb_musicxml_result result = TB_MUSICXML_OK;
    if (mark == NULL)
    {
        return TB_MUSICXML_OK;
    }
    mark->text = tb_mx_child_text(document, node, TB_TEXT("swing-style"));
    mark->beat = tb_mx_type_of(tb_mx_child_text(document, node, TB_TEXT("swing-type")));
    mark->beat = mark->beat == TB_MUSICXML_TYPE_NONE ? TB_MUSICXML_TYPE_EIGHTH : mark->beat;
    mark->swing_first = 1;
    mark->swing_second = 1;
    if (first != TB_XML_NO_NODE)
    {
        result = tb_mx_read_count(cursor, first, &mark->swing_first);
    }
    if (first != TB_XML_NO_NODE && result == TB_MUSICXML_OK)
    {
        result = tb_mx_read_count(cursor, tb_xml_child(document, node, TB_TEXT("second")),
                                  &mark->swing_second);
    }
    return result;
}

/* Whether an attribute of `sound` is a mark: "no" is none, where "yes" would be one. */
static bool tb_mx_is_mark(const tb_mx_sound_row *row, tb_text value)
{
    return value.length > 0 && (row->is_named || !tb_text_equal(value, TB_TEXT("no")));
}

static tb_musicxml_result tb_mx_read_sound(const tb_mx_marker *marker, tb_xml_node node,
                                           tb_fraction onset, uint32_t staff)
{
    const tb_mx_cursor *const cursor = marker->cursor;
    const tb_xml_document *const document = cursor->document;
    const tb_xml_node swing = tb_xml_child(document, node, TB_TEXT("swing"));
    tb_musicxml_result result =
        tb_mx_read_offset(marker, tb_xml_child(document, node, TB_TEXT("offset")), &onset);
    for (size_t index = 0;
         result == TB_MUSICXML_OK && index < sizeof(tb_mx_sound_rows) / sizeof(tb_mx_sound_rows[0]);
         index++)
    {
        const tb_mx_sound_row *const row = &tb_mx_sound_rows[index];
        const tb_text name = tb_text_from_cstr(row->name);
        const tb_text value = tb_mx_attribute_of(document, node, name);
        tb_musicxml_mark *const mark = tb_mx_is_mark(row, value)
                                           ? tb_mx_add_mark(marker, row->kind, node, onset, staff)
                                           : NULL;
        if (mark == NULL)
        {
            continue;
        }
        mark->times = tb_mx_attribute_of(document, node, TB_TEXT("time-only"));
        mark->text = row->is_named ? value : mark->text;
        if ((row->kind == TB_MUSICXML_MARK_TEMPO && !tb_fraction_from_text(value, &mark->tempo)) ||
            (row->kind == TB_MUSICXML_MARK_LOUDNESS &&
             !tb_fraction_from_text(value, &mark->loudness)))
        {
            result = tb_mx_fail_attribute(cursor, node, name, value);
        }
    }
    return result != TB_MUSICXML_OK || swing == TB_XML_NO_NODE
               ? result
               : tb_mx_read_swing(marker, swing, onset, staff);
}

/* -------------------------------------------------------------------------
 * What is drawn.
 * ------------------------------------------------------------------------- */

/* Read a metronome mark: a note and a number, or else only that there is one. */
static void tb_mx_read_metronome(const tb_mx_marker *marker, tb_xml_node node,
                                 tb_musicxml_mark *mark)
{
    const tb_xml_document *const document = marker->cursor->document;
    tb_fraction number = TB_FRACTION_ZERO;
    tb_fraction beat = TB_FRACTION_ZERO;
    bool is_tied = false;
    mark->text = tb_mx_child_text(document, node, TB_TEXT("per-minute"));
    if (mark->text.length == 0)
    {
        return;
    }
    for (tb_xml_node child = tb_xml_child(document, node, TB_TEXT("")); child != TB_XML_NO_NODE;
         child = tb_xml_next_named(document, child, TB_TEXT("")))
    {
        const tb_text name = tb_xml_name(document, child);
        if (tb_text_equal(name, TB_TEXT("beat-unit")))
        {
            mark->beat = tb_mx_type_of(tb_mx_trim(tb_xml_text(document, child)));
        }
        else if (tb_text_equal(name, TB_TEXT("beat-unit-dot")))
        {
            mark->beat_dots++;
        }
        else if (tb_text_equal(name, TB_TEXT("beat-unit-tied")))
        {
            is_tied = true;
        }
    }
    /* `ca. 120` is no number, and is there to be read by a person. */
    if (is_tied || !tb_fraction_from_text(mark->text, &number) || number.numerator <= 0 ||
        !tb_musicxml_written_length(mark->beat, mark->beat_dots, &beat) ||
        !tb_fraction_multiply(number, beat, &number))
    {
        return;
    }
    mark->tempo = number;
}

/* Which mark an element of `direction-type` is. */
static tb_musicxml_mark_kind tb_mx_drawn_kind(uint16_t element)
{
    switch (element)
    {
    case TB_MX_E_WORDS:
        return TB_MUSICXML_MARK_WORDS;
    case TB_MX_E_REHEARSAL:
        return TB_MUSICXML_MARK_REHEARSAL;
    case TB_MX_E_METRONOME:
        return TB_MUSICXML_MARK_METRONOME;
    case TB_MX_E_SEGNO:
        return TB_MUSICXML_MARK_SEGNO;
    case TB_MX_E_CODA:
        return TB_MUSICXML_MARK_CODA;
    case TB_MX_E_WEDGE:
        return TB_MUSICXML_MARK_WEDGE;
    case TB_MX_E_PEDAL:
        return TB_MUSICXML_MARK_PEDAL;
    case TB_MX_E_OCTAVE_SHIFT:
        return TB_MUSICXML_MARK_OCTAVE_SHIFT;
    case TB_MX_E_DASHES:
        return TB_MUSICXML_MARK_DASHES;
    case TB_MX_E_BRACKET:
        return TB_MUSICXML_MARK_BRACKET;
    default:
        return TB_MUSICXML_MARK_OTHER;
    }
}

/* Read which end of a line a mark is, which line, and what its type says past that. */
static tb_musicxml_result tb_mx_read_line(const tb_mx_marker *marker, tb_xml_node node,
                                          tb_musicxml_mark *mark)
{
    const tb_mx_cursor *const cursor = marker->cursor;
    const tb_text type = tb_mx_attribute_of(cursor->document, node, TB_TEXT("type"));
    tb_musicxml_result result = TB_MUSICXML_OK;
    mark->number = 1;
    mark->end = tb_mx_end_of(type);
    if (mark->kind == TB_MUSICXML_MARK_WEDGE || mark->kind == TB_MUSICXML_MARK_PEDAL ||
        mark->kind == TB_MUSICXML_MARK_OCTAVE_SHIFT)
    {
        mark->text = type;
        /* Any type but these begins something: a crescendo, a sostenuto, an 8va. */
        mark->end = mark->end != TB_MUSICXML_END_NONE ? mark->end : TB_MUSICXML_END_START;
    }
    if (mark->kind == TB_MUSICXML_MARK_OCTAVE_SHIFT)
    {
        mark->count = TB_MX_USUAL_SHIFT;
        result = tb_mx_read_count_attribute(cursor, node, TB_TEXT("size"), &mark->count);
    }
    return result == TB_MUSICXML_OK
               ? tb_mx_read_count_attribute(cursor, node, TB_TEXT("number"), &mark->number)
               : result;
}

/* Read `dynamics`: a mark for each that it has, named as it is printed. */
static void tb_mx_read_dynamics(const tb_mx_marker *marker, tb_xml_node node, tb_fraction onset,
                                uint32_t staff)
{
    const tb_xml_document *const document = marker->cursor->document;
    for (tb_xml_node child = tb_xml_child(document, node, TB_TEXT("")); child != TB_XML_NO_NODE;
         child = tb_xml_next_named(document, child, TB_TEXT("")))
    {
        tb_musicxml_mark *const mark =
            tb_mx_add_mark(marker, TB_MUSICXML_MARK_DYNAMICS, child, onset, staff);
        if (mark != NULL)
        {
            mark->text = marker->cursor->elements[child] == TB_MX_E_OTHER_DYNAMICS
                             ? tb_mx_trim(tb_xml_text(document, child))
                             : mark->name;
        }
    }
}

/* Read what a `direction-type` has. */
static tb_musicxml_result tb_mx_read_drawn(const tb_mx_marker *marker, tb_xml_node node,
                                           tb_xml_node sound, tb_fraction onset, uint32_t staff)
{
    const tb_xml_document *const document = marker->cursor->document;
    tb_musicxml_result result = TB_MUSICXML_OK;
    for (tb_xml_node child = tb_xml_child(document, node, TB_TEXT(""));
         result == TB_MUSICXML_OK && child != TB_XML_NO_NODE;
         child = tb_xml_next_named(document, child, TB_TEXT("")))
    {
        const uint16_t element = marker->cursor->elements[child];
        const tb_musicxml_mark_kind kind = tb_mx_drawn_kind(element);
        const bool is_sign = kind == TB_MUSICXML_MARK_SEGNO || kind == TB_MUSICXML_MARK_CODA;
        tb_musicxml_mark *mark = NULL;
        if (element == TB_MX_E_DYNAMICS)
        {
            tb_mx_read_dynamics(marker, child, onset, staff);
            continue;
        }
        if (is_sign && sound != TB_XML_NO_NODE &&
            tb_mx_attribute_of(document, sound, tb_xml_name(document, child)).length > 0)
        {
            /* One that is played as well is a mark once, by the name it is played by. */
            continue;
        }
        mark = tb_mx_add_mark(marker, kind, child, onset, staff);
        if (mark == NULL || is_sign)
        {
            continue;
        }
        if (kind == TB_MUSICXML_MARK_METRONOME)
        {
            tb_mx_read_metronome(marker, child, mark);
            continue;
        }
        mark->text = tb_mx_trim(tb_xml_text(document, child));
        if (kind != TB_MUSICXML_MARK_WORDS && kind != TB_MUSICXML_MARK_REHEARSAL)
        {
            result = tb_mx_read_line(marker, child, mark);
        }
    }
    return result;
}

static tb_musicxml_result tb_mx_read_direction(const tb_mx_marker *marker, tb_xml_node node)
{
    const tb_mx_cursor *const cursor = marker->cursor;
    const tb_xml_document *const document = cursor->document;
    const tb_text type = TB_TEXT("direction-type");
    const tb_xml_node offset = tb_xml_child(document, node, TB_TEXT("offset"));
    const tb_xml_node sound = tb_xml_child(document, node, TB_TEXT("sound"));
    const tb_xml_node on_staff = tb_xml_child(document, node, TB_TEXT("staff"));
    tb_fraction drawn = cursor->now;
    uint32_t staff = 0;
    tb_musicxml_result result = tb_mx_read_offset(marker, offset, &drawn);
    if (result == TB_MUSICXML_OK && on_staff != TB_XML_NO_NODE && !marker->is_counting)
    {
        result = tb_mx_read_staff(cursor, on_staff, &staff);
    }
    if (result != TB_MUSICXML_OK)
    {
        return result;
    }
    for (tb_xml_node child = tb_xml_child(document, node, type);
         result == TB_MUSICXML_OK && child != TB_XML_NO_NODE;
         child = tb_xml_next_named(document, child, type))
    {
        result = tb_mx_read_drawn(marker, child, sound, drawn, staff);
    }
    if (result != TB_MUSICXML_OK || sound == TB_XML_NO_NODE)
    {
        return result;
    }
    /* An offset moves what is drawn, and the sound only where it says so. */
    return tb_mx_read_sound(marker, sound,
                            offset != TB_XML_NO_NODE &&
                                    tb_mx_says(document, offset, TB_TEXT("sound"), TB_TEXT("yes"))
                                ? drawn
                                : cursor->now,
                            staff);
}

/* -------------------------------------------------------------------------
 * Barlines, and styles of measures.
 * ------------------------------------------------------------------------- */

static tb_musicxml_result tb_mx_read_repeat(const tb_mx_marker *marker, tb_xml_node node,
                                            tb_fraction onset)
{
    const tb_xml_document *const document = marker->cursor->document;
    const bool is_end = tb_mx_says(document, node, TB_TEXT("direction"), TB_TEXT("backward"));
    tb_musicxml_mark *const mark =
        tb_mx_add_mark(marker, is_end ? TB_MUSICXML_MARK_REPEAT_END : TB_MUSICXML_MARK_REPEAT_START,
                       node, onset, 0);
    if (mark == NULL || !is_end)
    {
        return TB_MUSICXML_OK;
    }
    mark->count = TB_MX_USUAL_TIMES;
    mark->after_jump = tb_mx_says(document, node, TB_TEXT("after-jump"), TB_TEXT("yes"));
    return tb_mx_read_count_attribute(marker->cursor, node, TB_TEXT("times"), &mark->count);
}

static void tb_mx_read_ending(const tb_mx_marker *marker, tb_xml_node node, tb_fraction onset)
{
    const tb_xml_document *const document = marker->cursor->document;
    tb_musicxml_mark *const mark =
        tb_mx_add_mark(marker,
                       tb_mx_says(document, node, TB_TEXT("type"), TB_TEXT("start"))
                           ? TB_MUSICXML_MARK_ENDING_START
                           : TB_MUSICXML_MARK_ENDING_END,
                       node, onset, 0);
    if (mark != NULL)
    {
        mark->text = tb_mx_trim(tb_xml_text(document, node));
        mark->times = tb_mx_attribute_of(document, node, TB_TEXT("number"));
    }
}

static tb_musicxml_result tb_mx_read_barline(const tb_mx_marker *marker, tb_xml_node node)
{
    const tb_fraction zero = TB_FRACTION_ZERO;
    const tb_xml_document *const document = marker->cursor->document;
    const tb_fraction onset = tb_mx_says(document, node, TB_TEXT("location"), TB_TEXT("left"))
                                  ? zero
                                  : marker->cursor->now;
    tb_musicxml_result result = TB_MUSICXML_OK;
    for (tb_xml_node child = tb_xml_child(document, node, TB_TEXT(""));
         result == TB_MUSICXML_OK && child != TB_XML_NO_NODE;
         child = tb_xml_next_named(document, child, TB_TEXT("")))
    {
        const tb_text name = tb_xml_name(document, child);
        const bool is_segno = tb_text_equal(name, TB_TEXT("segno"));
        if (is_segno || tb_text_equal(name, TB_TEXT("coda")))
        {
            tb_musicxml_mark *const mark = tb_mx_add_mark(
                marker, is_segno ? TB_MUSICXML_MARK_SEGNO : TB_MUSICXML_MARK_CODA, child, onset, 0);
            if (mark != NULL)
            {
                mark->text = tb_mx_attribute_of(document, node, name);
            }
        }
        else if (tb_text_equal(name, TB_TEXT("fermata")))
        {
            (void)tb_mx_add_mark(marker, TB_MUSICXML_MARK_FERMATA, child, onset, 0);
        }
        else if (tb_text_equal(name, TB_TEXT("ending")))
        {
            tb_mx_read_ending(marker, child, onset);
        }
        else if (tb_text_equal(name, TB_TEXT("repeat")))
        {
            result = tb_mx_read_repeat(marker, child, onset);
        }
    }
    return result;
}

/* Which mark a style of measures is, by its name and whether it stops. */
static tb_musicxml_mark_kind tb_mx_style_kind(tb_text name, bool is_end)
{
    if (tb_text_equal(name, TB_TEXT("multiple-rest")))
    {
        return TB_MUSICXML_MARK_MULTIPLE_REST;
    }
    if (tb_text_equal(name, TB_TEXT("measure-repeat")))
    {
        return is_end ? TB_MUSICXML_MARK_MEASURE_REPEAT_END : TB_MUSICXML_MARK_MEASURE_REPEAT_START;
    }
    if (tb_text_equal(name, TB_TEXT("beat-repeat")))
    {
        return is_end ? TB_MUSICXML_MARK_BEAT_REPEAT_END : TB_MUSICXML_MARK_BEAT_REPEAT_START;
    }
    return is_end ? TB_MUSICXML_MARK_SLASHES_END : TB_MUSICXML_MARK_SLASHES_START;
}

static tb_musicxml_result tb_mx_read_style(const tb_mx_marker *marker, tb_xml_node node)
{
    const tb_mx_cursor *const cursor = marker->cursor;
    const tb_xml_document *const document = cursor->document;
    const tb_xml_node child = tb_xml_child(document, node, TB_TEXT(""));
    const tb_musicxml_mark_kind kind =
        tb_mx_style_kind(tb_xml_name(document, child),
                         tb_mx_says(document, child, TB_TEXT("type"), TB_TEXT("stop")));
    tb_musicxml_mark *const mark = tb_mx_add_mark(marker, kind, child, cursor->now, 0);
    tb_musicxml_result result = TB_MUSICXML_OK;
    if (mark == NULL)
    {
        return TB_MUSICXML_OK;
    }
    mark->has_stems = tb_mx_says(document, child, TB_TEXT("use-stems"), TB_TEXT("yes"));
    result = tb_mx_read_count_attribute(cursor, node, TB_TEXT("number"), &mark->place.staff);
    if (result == TB_MUSICXML_OK && mark->place.staff > TB_MUSICXML_MOST_STAVES)
    {
        result = tb_mx_fail_attribute(cursor, node, TB_TEXT("number"),
                                      tb_mx_attribute_of(document, node, TB_TEXT("number")));
    }
    if (result == TB_MUSICXML_OK &&
        (kind == TB_MUSICXML_MARK_MULTIPLE_REST || kind == TB_MUSICXML_MARK_MEASURE_REPEAT_START))
    {
        /* The schema lets a repeat of measures be empty: it is of one. */
        mark->count = 1;
        result = tb_mx_trim(tb_xml_text(document, child)).length == 0
                     ? TB_MUSICXML_OK
                     : tb_mx_read_count(cursor, child, &mark->count);
    }
    return result;
}

/* -------------------------------------------------------------------------
 * All of them.
 * ------------------------------------------------------------------------- */

static tb_musicxml_result tb_mx_walk_marks(const tb_mx_marker *marker, tb_xml_node node)
{
    const tb_xml_document *const document = marker->cursor->document;
    const tb_text style = TB_TEXT("measure-style");
    tb_musicxml_result result = TB_MUSICXML_OK;
    switch (marker->cursor->elements[node])
    {
    case TB_MX_E_DIRECTION:
        return tb_mx_read_direction(marker, node);
    case TB_MX_E_BARLINE:
        return tb_mx_read_barline(marker, node);
    case TB_MX_E_SOUND:
        return tb_mx_read_sound(marker, node, marker->cursor->now, 0);
    case TB_MX_E_ATTRIBUTES:
        break;
    default:
        return TB_MUSICXML_OK;
    }
    for (tb_xml_node child = tb_xml_child(document, node, style);
         result == TB_MUSICXML_OK && child != TB_XML_NO_NODE;
         child = tb_xml_next_named(document, child, style))
    {
        result = tb_mx_read_style(marker, child);
    }
    return result;
}

void tb_mx_count_marks(const tb_musicxml_score *score, tb_mx_part *part, tb_xml_node node)
{
    tb_mx_cursor cursor = TB_ZERO;
    tb_mx_marker marker = TB_ZERO;
    cursor.document = score->document;
    cursor.elements = score->elements;
    marker.cursor = &cursor;
    marker.marks = &part->marks;
    marker.is_counting = true;
    /* Nothing that could be wrong is read while counting. */
    (void)tb_mx_walk_marks(&marker, node);
}

bool tb_mx_make_marks(tb_mx_part *part, tb_arena *arena)
{
    const size_t count = part->marks.count;
    part->marks.count = 0;
    return tb_mx_make_changes(&part->marks, count, sizeof(tb_musicxml_mark),
                              TB_ALIGN_OF(tb_musicxml_mark), arena);
}

tb_musicxml_result tb_mx_read_marks(const tb_mx_cursor *cursor, tb_mx_part *part, tb_xml_node node,
                                    size_t measure)
{
    tb_mx_marker marker = TB_ZERO;
    if (part->marks.items == NULL)
    {
        return TB_MUSICXML_OK;
    }
    marker.cursor = cursor;
    marker.marks = &part->marks;
    marker.measure = measure;
    return tb_mx_walk_marks(&marker, node);
}

/* Whether a mark is of a barline at the end of its measure, as one that does not say is. */
static bool tb_mx_is_at_end(const tb_xml_document *document, const tb_musicxml_mark *mark)
{
    const tb_xml_node parent = tb_xml_parent(document, mark->place.node);
    const tb_text location = tb_mx_attribute_of(document, parent, TB_TEXT("location"));
    return tb_text_equal(tb_xml_name(document, parent), TB_TEXT("barline")) &&
           (location.length == 0 || tb_text_equal(location, TB_TEXT("right")));
}

/* By time, then by the order of the file. Marks of one element differ in kind. */
static int tb_mx_compare_marks(const void *left, const void *right, void *context)
{
    const tb_musicxml_mark *const one = (const tb_musicxml_mark *)left;
    const tb_musicxml_mark *const other = (const tb_musicxml_mark *)right;
    const int order = tb_fraction_compare(one->place.onset, other->place.onset);
    (void)context;
    if (order != 0)
    {
        return order;
    }
    if (one->place.node != other->place.node)
    {
        return one->place.node < other->place.node ? -1 : 1;
    }
    return (int)(one->kind > other->kind) - (int)(one->kind < other->kind);
}

bool tb_mx_place_marks(const tb_musicxml_score *score, tb_mx_part *part)
{
    tb_musicxml_mark *const marks = (tb_musicxml_mark *)part->marks.items;
    for (size_t index = 0; index < part->marks.count; index++)
    {
        tb_musicxml_place *const place = &marks[index].place;
        if (tb_mx_is_at_end(score->document, &marks[index]))
        {
            /* The score's measure, which another part may fill where this one does not. */
            place->onset = score->times[place->measure].length;
        }
    }
    return tb_mx_place_changes(score, &part->marks, sizeof(tb_musicxml_mark), tb_mx_compare_marks);
}

/* -------------------------------------------------------------------------
 * Accessors.
 * ------------------------------------------------------------------------- */

const tb_musicxml_mark *tb_musicxml_marks(const tb_musicxml_score *score, size_t part,
                                          size_t *count)
{
    TB_ASSERT(score != NULL && count != NULL && part < score->part_count);
    *count = score->parts[part].marks.count;
    return (const tb_musicxml_mark *)score->parts[part].marks.items;
}

bool tb_musicxml_mark_is_for(const tb_musicxml_mark *mark, uint32_t time)
{
    uint64_t number = 0;
    TB_ASSERT(mark != NULL);
    if (mark->times.length == 0)
    {
        return true;
    }
    /* Whole numbers between commas, which the schema has seen to. */
    for (size_t index = 0; index <= mark->times.length; index++)
    {
        const char byte = index < mark->times.length ? mark->times.bytes[index] : ',';
        if (byte >= '0' && byte <= '9')
        {
            number = number > UINT32_MAX ? number : number * 10 + (uint64_t)(byte - '0');
        }
        else if (byte == ',')
        {
            if (number == time)
            {
                return true;
            }
            number = 0;
        }
    }
    return false;
}

const char *tb_musicxml_mark_kind_name(tb_musicxml_mark_kind kind)
{
    return (size_t)kind < TB_MX_MARK_KINDS ? tb_mx_mark_names[kind] : "unknown kind";
}
