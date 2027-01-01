/* Chord symbols: what each is made of, told apart, and the tones it comes to.
 * Each `harmony` element is one chord or a stack of them. */
#include "musicxml_internal.h"

#include "badger/assert.h"

/* The most tones that a kind has before its degrees change it. */
#define TB_MX_KIND_TONES 7

/* A kind of chord by the semitones of its tones above the root. */
typedef struct tb_mx_chord_row
{
    const char *name;
    uint8_t count;
    uint8_t degrees[TB_MX_KIND_TONES];
    uint8_t semitones[TB_MX_KIND_TONES];
} tb_mx_chord_row;

/* In the order of tb_musicxml_chord_kind. */
static const tb_mx_chord_row tb_mx_chord_rows[] = {
    {"major", 3, {1, 3, 5}, {0, 4, 7}},
    {"minor", 3, {1, 3, 5}, {0, 3, 7}},
    {"augmented", 3, {1, 3, 5}, {0, 4, 8}},
    {"diminished", 3, {1, 3, 5}, {0, 3, 6}},
    {"dominant", 4, {1, 3, 5, 7}, {0, 4, 7, 10}},
    {"major-seventh", 4, {1, 3, 5, 7}, {0, 4, 7, 11}},
    {"minor-seventh", 4, {1, 3, 5, 7}, {0, 3, 7, 10}},
    {"diminished-seventh", 4, {1, 3, 5, 7}, {0, 3, 6, 9}},
    {"augmented-seventh", 4, {1, 3, 5, 7}, {0, 4, 8, 10}},
    {"half-diminished", 4, {1, 3, 5, 7}, {0, 3, 6, 10}},
    {"major-minor", 4, {1, 3, 5, 7}, {0, 3, 7, 11}},
    {"major-sixth", 4, {1, 3, 5, 6}, {0, 4, 7, 9}},
    {"minor-sixth", 4, {1, 3, 5, 6}, {0, 3, 7, 9}},
    {"dominant-ninth", 5, {1, 3, 5, 7, 9}, {0, 4, 7, 10, 14}},
    {"major-ninth", 5, {1, 3, 5, 7, 9}, {0, 4, 7, 11, 14}},
    {"minor-ninth", 5, {1, 3, 5, 7, 9}, {0, 3, 7, 10, 14}},
    {"dominant-11th", 6, {1, 3, 5, 7, 9, 11}, {0, 4, 7, 10, 14, 17}},
    {"major-11th", 6, {1, 3, 5, 7, 9, 11}, {0, 4, 7, 11, 14, 17}},
    {"minor-11th", 6, {1, 3, 5, 7, 9, 11}, {0, 3, 7, 10, 14, 17}},
    {"dominant-13th", 7, {1, 3, 5, 7, 9, 11, 13}, {0, 4, 7, 10, 14, 17, 21}},
    {"major-13th", 7, {1, 3, 5, 7, 9, 11, 13}, {0, 4, 7, 11, 14, 17, 21}},
    {"minor-13th", 7, {1, 3, 5, 7, 9, 11, 13}, {0, 3, 7, 10, 14, 17, 21}},
    {"suspended-second", 3, {1, 2, 5}, {0, 2, 7}},
    {"suspended-fourth", 3, {1, 4, 5}, {0, 5, 7}},
    {"Neapolitan", 0, {0}, {0}},
    {"Italian", 0, {0}, {0}},
    {"French", 0, {0}, {0}},
    {"German", 0, {0}, {0}},
    {"pedal", 0, {0}, {0}},
    {"power", 2, {1, 5}, {0, 7}},
    {"Tristan", 0, {0}, {0}},
    {"other", 1, {1}, {0}},
    {"none", 0, {0}, {0}},
};

#define TB_MX_CHORD_KINDS (sizeof(tb_mx_chord_rows) / sizeof(tb_mx_chord_rows[0]))

static tb_musicxml_chord_kind tb_mx_chord_kind_of(tb_text name)
{
    for (size_t kind = 0; kind < TB_MX_CHORD_KINDS; kind++)
    {
        if (tb_text_equal(name, tb_text_from_cstr(tb_mx_chord_rows[kind].name)))
        {
            return (tb_musicxml_chord_kind)kind;
        }
    }
    return TB_MUSICXML_CHORD_OTHER;
}

/* -------------------------------------------------------------------------
 * Room.
 * ------------------------------------------------------------------------- */

/* Whether an element begins a chord of a stack. */
static bool tb_mx_begins_chord(uint16_t element)
{
    return element == TB_MX_E_ROOT || element == TB_MX_E_NUMERAL || element == TB_MX_E_FUNCTION;
}

/* How many notes a `frame` has. */
static size_t tb_mx_count_diagram_notes(const tb_musicxml_score *score, tb_xml_node frame)
{
    const tb_text name = TB_TEXT("frame-note");
    size_t count = 0;
    for (tb_xml_node node = tb_xml_child(score->document, frame, name); node != TB_XML_NO_NODE;
         node = tb_xml_next_named(score->document, node, name))
    {
        count++;
    }
    return count;
}

/* Make room for the diagrams of a part that are counted. */
static bool tb_mx_make_diagrams(const tb_mx_counts *counts, tb_mx_part *part, tb_arena *arena)
{
    if (counts->diagrams == 0)
    {
        return true;
    }
    part->diagrams = (tb_musicxml_diagram *)tb_arena_try_calloc(
        arena, counts->diagrams, sizeof(tb_musicxml_diagram), TB_ALIGN_OF(tb_musicxml_diagram));
    part->diagram_notes = (tb_musicxml_diagram_note *)tb_arena_try_calloc(
        arena, counts->diagram_notes, sizeof(tb_musicxml_diagram_note),
        TB_ALIGN_OF(tb_musicxml_diagram_note));
    return part->diagrams != NULL && part->diagram_notes != NULL;
}

void tb_mx_count_harmony(const tb_musicxml_score *score, tb_xml_node node, tb_mx_counts *counts)
{
    for (tb_xml_node child = tb_xml_child(score->document, node, TB_TEXT(""));
         child != TB_XML_NO_NODE; child = tb_xml_next_named(score->document, child, TB_TEXT("")))
    {
        counts->chords += tb_mx_begins_chord(score->elements[child]) ? 1 : 0;
        counts->degrees += score->elements[child] == TB_MX_E_DEGREE ? 1 : 0;
        if (score->elements[child] == TB_MX_E_FRAME)
        {
            counts->diagrams++;
            counts->diagram_notes += tb_mx_count_diagram_notes(score, child);
        }
    }
}

bool tb_mx_make_chords(const tb_mx_counts *counts, tb_mx_part *part, tb_arena *arena)
{
    const size_t chords = counts->chords;
    const size_t degrees = counts->degrees;
    if (chords == 0)
    {
        return true;
    }
    if (degrees > 0)
    {
        part->degrees = (tb_musicxml_degree *)tb_arena_try_calloc(
            arena, degrees, sizeof(tb_musicxml_degree), TB_ALIGN_OF(tb_musicxml_degree));
    }
    part->tones = (tb_musicxml_tone *)tb_arena_try_calloc(
        arena, chords * TB_MX_KIND_TONES + degrees, sizeof(tb_musicxml_tone),
        TB_ALIGN_OF(tb_musicxml_tone));
    return tb_mx_make_changes(&part->chords, chords, sizeof(tb_musicxml_chord),
                              TB_ALIGN_OF(tb_musicxml_chord), arena) &&
           part->tones != NULL && (degrees == 0 || part->degrees != NULL) &&
           tb_mx_make_diagrams(counts, part, arena);
}

/* -------------------------------------------------------------------------
 * Tones.
 * ------------------------------------------------------------------------- */

/* Semitones of a degree that is added: as in a dominant chord, whose seventh alone is minor. */
static int64_t tb_mx_added_semitones(uint32_t degree)
{
    static const int8_t semitones[] = {0, 2, 4, 5, 7, 9, 10};
    const uint32_t above = degree - 1;
    return (int64_t)(above / 7) * 12 + semitones[above % 7];
}

/* Where a degree is among tones in the order of degrees, or would be. */
static size_t tb_mx_find_tone(const tb_musicxml_tone *tones, size_t count, uint32_t degree)
{
    size_t at = 0;
    while (at < count && tones[at].degree < degree)
    {
        at++;
    }
    return at;
}

/* Semitones that a degree is altered from: those of the kind, or of a dominant chord. */
static int64_t tb_mx_altered_semitones(const tb_mx_chord_row *row, uint32_t degree)
{
    for (size_t index = 0; index < row->count; index++)
    {
        if (row->degrees[index] == degree)
        {
            return row->semitones[index];
        }
    }
    return tb_mx_added_semitones(degree);
}

/* Whether a degree of the chord before this one has added or altered the same. */
static bool tb_mx_is_changed_before(const tb_musicxml_chord *chord, size_t position)
{
    for (size_t index = 0; index < position; index++)
    {
        if (chord->degrees[index].value == chord->degrees[position].value &&
            chord->degrees[index].change != TB_MUSICXML_DEGREE_SUBTRACT)
        {
            return true;
        }
    }
    return false;
}

static void tb_mx_remove_tone(tb_musicxml_tone *tones, size_t *count, uint32_t degree)
{
    size_t at = tb_mx_find_tone(tones, *count, degree);
    if (at == *count || tones[at].degree != degree)
    {
        return;
    }
    for (; at + 1 < *count; at++)
    {
        tones[at] = tones[at + 1];
    }
    (*count)--;
}

/* Change the tones of a chord by one of its degrees. false on overflow.
 *
 * One that is altered takes the place of the kind's own. One that the kind lacks is added, as
 * programs write the b9 of a G7; and so is a second alteration of the same degree, as the b5 and
 * the #5 of a C7 that has both. */
static bool tb_mx_apply_degree(tb_musicxml_tone *tones, size_t *count, const tb_mx_chord_row *row,
                               const tb_musicxml_chord *chord, size_t position)
{
    const tb_musicxml_degree *const degree = &chord->degrees[position];
    const bool is_altered = degree->change == TB_MUSICXML_DEGREE_ALTER;
    tb_musicxml_tone tone = TB_ZERO;
    size_t at = 0;
    if (degree->change == TB_MUSICXML_DEGREE_SUBTRACT ||
        (is_altered && !tb_mx_is_changed_before(chord, position)))
    {
        tb_mx_remove_tone(tones, count, degree->value);
    }
    if (degree->change == TB_MUSICXML_DEGREE_SUBTRACT)
    {
        return true;
    }
    tone.degree = degree->value;
    tone.semitones.numerator = is_altered ? tb_mx_altered_semitones(row, degree->value)
                                          : tb_mx_added_semitones(degree->value);
    tone.semitones.denominator = 1;
    if (!tb_fraction_add(tone.semitones, degree->alter, &tone.semitones))
    {
        return false;
    }
    at = tb_mx_find_tone(tones, *count, degree->value + 1);
    for (size_t index = *count; index > at; index--)
    {
        tones[index] = tones[index - 1];
    }
    tones[at] = tone;
    (*count)++;
    return true;
}

static bool tb_mx_find_tones(tb_mx_part *part, tb_musicxml_chord *chord)
{
    const tb_mx_chord_row *const row = &tb_mx_chord_rows[chord->kind];
    tb_musicxml_tone *const tones = part->tones + part->tone_count;
    size_t count = row->count;
    for (size_t index = 0; index < count; index++)
    {
        tones[index].degree = row->degrees[index];
        tones[index].semitones.numerator = row->semitones[index];
        tones[index].semitones.denominator = 1;
    }
    for (size_t index = 0; row->count > 0 && index < chord->degree_count; index++)
    {
        if (!tb_mx_apply_degree(tones, &count, row, chord, index))
        {
            return false;
        }
    }
    chord->tones = count > 0 ? tones : NULL;
    chord->tone_count = count;
    part->tone_count += count;
    return true;
}

/* -------------------------------------------------------------------------
 * Reading.
 * ------------------------------------------------------------------------- */

/* Read a letter and its alteration, as `root-step` and `root-alter` are. */
static tb_musicxml_result tb_mx_read_letter(const tb_mx_cursor *cursor, tb_xml_node node,
                                            tb_text step, tb_text alter, char *letter,
                                            tb_fraction *altered)
{
    const tb_xml_node child = tb_xml_child(cursor->document, node, alter);
    const tb_text text = tb_mx_child_text(cursor->document, node, step);
    *letter = text.length > 0 ? text.bytes[0] : '\0';
    return child == TB_XML_NO_NODE ? TB_MUSICXML_OK : tb_mx_read_exact(cursor, child, altered);
}

static tb_musicxml_result tb_mx_read_root(const tb_mx_cursor *cursor, tb_xml_node node,
                                          tb_musicxml_chord *chord)
{
    const tb_text name = tb_xml_name(cursor->document, node);
    if (tb_text_equal(name, TB_TEXT("root")))
    {
        return tb_mx_read_letter(cursor, node, TB_TEXT("root-step"), TB_TEXT("root-alter"),
                                 &chord->root_step, &chord->root_alter);
    }
    if (tb_text_equal(name, TB_TEXT("numeral")))
    {
        const tb_xml_node alter = tb_xml_child(cursor->document, node, TB_TEXT("numeral-alter"));
        const tb_musicxml_result result = tb_mx_read_count(
            cursor, tb_xml_child(cursor->document, node, TB_TEXT("numeral-root")), &chord->numeral);
        return result != TB_MUSICXML_OK || alter == TB_XML_NO_NODE
                   ? result
                   : tb_mx_read_exact(cursor, alter, &chord->root_alter);
    }
    chord->function = tb_mx_trim(tb_xml_text(cursor->document, node));
    return TB_MUSICXML_OK;
}

static tb_musicxml_result tb_mx_read_degree(const tb_mx_cursor *cursor, tb_mx_part *part,
                                            tb_xml_node node, tb_musicxml_chord *chord)
{
    const tb_xml_document *const document = cursor->document;
    const tb_text type = tb_mx_child_text(document, node, TB_TEXT("degree-type"));
    const tb_xml_node value = tb_xml_child(document, node, TB_TEXT("degree-value"));
    tb_musicxml_degree *const degree = &part->degrees[part->degree_count];
    tb_musicxml_result result = tb_mx_read_count(cursor, value, &degree->value);
    if (result == TB_MUSICXML_OK &&
        (degree->value == UINT32_MAX || chord->degree_count == TB_MUSICXML_MOST_DEGREES))
    {
        result = tb_mx_fail_range(cursor, value, tb_mx_trim(tb_xml_text(document, value)));
    }
    if (result != TB_MUSICXML_OK)
    {
        return result;
    }
    if (tb_text_equal(type, TB_TEXT("alter")))
    {
        degree->change = TB_MUSICXML_DEGREE_ALTER;
    }
    else if (tb_text_equal(type, TB_TEXT("subtract")))
    {
        degree->change = TB_MUSICXML_DEGREE_SUBTRACT;
    }
    if (chord->degree_count == 0)
    {
        chord->degrees = degree;
    }
    chord->degree_count++;
    part->degree_count++;
    return tb_mx_read_exact(cursor, tb_xml_child(document, node, TB_TEXT("degree-alter")),
                            &degree->alter);
}

/* Read a chord from the element of its root on, to the next of its stack. */
static tb_musicxml_result tb_mx_read_chord(const tb_mx_cursor *cursor, tb_mx_part *part,
                                           tb_xml_node node, tb_musicxml_chord *chord)
{
    const tb_fraction zero = TB_FRACTION_ZERO;
    const tb_xml_document *const document = cursor->document;
    tb_musicxml_result result = TB_MUSICXML_OK;
    chord->root_alter = zero;
    chord->bass_alter = zero;
    chord->length = zero;
    chord->inversion = -1;
    result = tb_mx_read_root(cursor, node, chord);
    for (tb_xml_node child = tb_xml_next_named(document, node, TB_TEXT(""));
         result == TB_MUSICXML_OK && child != TB_XML_NO_NODE &&
         !tb_mx_begins_chord(cursor->elements[child]);
         child = tb_xml_next_named(document, child, TB_TEXT("")))
    {
        const tb_text name = tb_xml_name(document, child);
        if (tb_text_equal(name, TB_TEXT("kind")))
        {
            chord->kind = tb_mx_chord_kind_of(tb_mx_trim(tb_xml_text(document, child)));
            chord->kind_text = tb_mx_attribute_of(document, child, TB_TEXT("text"));
        }
        else if (tb_text_equal(name, TB_TEXT("inversion")))
        {
            result = tb_mx_read_integer(cursor, child, &chord->inversion);
        }
        else if (tb_text_equal(name, TB_TEXT("bass")))
        {
            result = tb_mx_read_letter(cursor, child, TB_TEXT("bass-step"), TB_TEXT("bass-alter"),
                                       &chord->bass_step, &chord->bass_alter);
        }
        else if (tb_text_equal(name, TB_TEXT("degree")))
        {
            result = tb_mx_read_degree(cursor, part, child, chord);
        }
    }
    if (result == TB_MUSICXML_OK && !tb_mx_find_tones(part, chord))
    {
        return tb_mx_fail_range(cursor, node, TB_TEXT(""));
    }
    return result;
}

/* Read when a `harmony` begins, and for which staff. */
static tb_musicxml_result tb_mx_read_harmony_place(const tb_mx_cursor *cursor, tb_xml_node node,
                                                   size_t measure, tb_musicxml_place *place)
{
    const tb_xml_document *const document = cursor->document;
    const tb_xml_node offset = tb_xml_child(document, node, TB_TEXT("offset"));
    const tb_xml_node staff = tb_xml_child(document, node, TB_TEXT("staff"));
    tb_fraction moved = TB_FRACTION_ZERO;
    tb_musicxml_result result = TB_MUSICXML_OK;
    place->node = node;
    place->measure = measure;
    if (staff != TB_XML_NO_NODE)
    {
        result = tb_mx_read_staff(cursor, staff, &place->staff);
    }
    if (result == TB_MUSICXML_OK && offset != TB_XML_NO_NODE)
    {
        result = tb_mx_read_exact(cursor, offset, &moved);
    }
    if (result == TB_MUSICXML_OK && (!tb_fraction_multiply(moved, cursor->quarter, &moved) ||
                                     !tb_fraction_add(cursor->now, moved, &place->onset)))
    {
        return tb_mx_fail_range(cursor, offset, tb_mx_trim(tb_xml_text(document, offset)));
    }
    return result;
}

static tb_musicxml_result tb_mx_read_diagram_note(const tb_mx_cursor *cursor, tb_xml_node node,
                                                  tb_musicxml_diagram_note *note)
{
    const tb_xml_document *const document = cursor->document;
    const tb_xml_node barre = tb_xml_child(document, node, TB_TEXT("barre"));
    const tb_musicxml_result result =
        tb_mx_read_count(cursor, tb_xml_child(document, node, TB_TEXT("string")), &note->string);
    note->finger = tb_mx_child_text(document, node, TB_TEXT("fingering"));
    if (barre != TB_XML_NO_NODE)
    {
        note->barre = tb_mx_end_of(tb_mx_attribute_of(document, barre, TB_TEXT("type")));
    }
    return result == TB_MUSICXML_OK
               ? tb_mx_read_count(cursor, tb_xml_child(document, node, TB_TEXT("fret")),
                                  &note->fret)
               : result;
}

/* Read a `frame`. */
static tb_musicxml_result tb_mx_read_diagram(const tb_mx_cursor *cursor, tb_mx_part *part,
                                             tb_xml_node node, tb_musicxml_diagram *diagram)
{
    const tb_xml_document *const document = cursor->document;
    const tb_text name = TB_TEXT("frame-note");
    const tb_xml_node first = tb_xml_child(document, node, TB_TEXT("first-fret"));
    tb_musicxml_result result = tb_mx_read_count(
        cursor, tb_xml_child(document, node, TB_TEXT("frame-strings")), &diagram->strings);
    diagram->node = node;
    diagram->first_fret = 1;
    diagram->unplayed = tb_mx_attribute_of(document, node, TB_TEXT("unplayed"));
    diagram->notes = part->diagram_notes + part->diagram_note_count;
    if (result == TB_MUSICXML_OK)
    {
        result = tb_mx_read_count(cursor, tb_xml_child(document, node, TB_TEXT("frame-frets")),
                                  &diagram->frets);
    }
    if (result == TB_MUSICXML_OK && first != TB_XML_NO_NODE)
    {
        result = tb_mx_read_count(cursor, first, &diagram->first_fret);
    }
    for (tb_xml_node child = tb_xml_child(document, node, name);
         result == TB_MUSICXML_OK && child != TB_XML_NO_NODE;
         child = tb_xml_next_named(document, child, name))
    {
        result =
            tb_mx_read_diagram_note(cursor, child, &part->diagram_notes[part->diagram_note_count]);
        part->diagram_note_count++;
        diagram->note_count++;
    }
    return result;
}

tb_musicxml_result tb_mx_read_harmony(const tb_mx_cursor *cursor, tb_mx_part *part,
                                      tb_xml_node node, size_t measure)
{
    const tb_xml_document *const document = cursor->document;
    tb_musicxml_place place = TB_ZERO;
    const bool is_alternate =
        tb_text_equal(tb_mx_attribute_of(document, node, TB_TEXT("type")), TB_TEXT("alternate"));
    const tb_xml_node frame = tb_xml_child(document, node, TB_TEXT("frame"));
    tb_musicxml_diagram *diagram = NULL;
    uint32_t stack = 0;
    tb_musicxml_result result = tb_mx_read_harmony_place(cursor, node, measure, &place);
    if (result == TB_MUSICXML_OK && frame != TB_XML_NO_NODE)
    {
        diagram = &part->diagrams[part->diagram_count];
        part->diagram_count++;
        result = tb_mx_read_diagram(cursor, part, frame, diagram);
    }
    for (tb_xml_node child = tb_xml_child(document, node, TB_TEXT(""));
         result == TB_MUSICXML_OK && child != TB_XML_NO_NODE;
         child = tb_xml_next_named(document, child, TB_TEXT("")))
    {
        if (tb_mx_begins_chord(cursor->elements[child]))
        {
            tb_musicxml_chord *const chord =
                (tb_musicxml_chord *)part->chords.items + part->chords.count;
            part->chords.count++;
            chord->place = place;
            /* Until they are sorted: it tells the chords of a stack apart. */
            chord->place.node = child;
            chord->is_alternate = is_alternate;
            chord->diagram = diagram;
            chord->stack = stack;
            stack++;
            result = tb_mx_read_chord(cursor, part, child, chord);
        }
    }
    return result;
}

/* -------------------------------------------------------------------------
 * Time.
 * ------------------------------------------------------------------------- */

bool tb_mx_place_chords(const tb_musicxml_score *score, tb_mx_part *part)
{
    tb_musicxml_chord *const chords = (tb_musicxml_chord *)part->chords.items;
    tb_fraction next = TB_FRACTION_ZERO;  /* When what follows the chords at `onset` begins. */
    tb_fraction onset = TB_FRACTION_ZERO; /* Of the chord read last, which is the next one on. */
    if (part->chords.count == 0)
    {
        return true;
    }
    if (!tb_mx_place_changes(score, &part->chords, sizeof(tb_musicxml_chord), NULL) ||
        !tb_fraction_add(score->times[score->measure_count - 1].start,
                         score->times[score->measure_count - 1].length, &next))
    {
        return false;
    }
    onset = next;
    for (size_t index = part->chords.count; index > 0; index--)
    {
        tb_musicxml_chord *const chord = &chords[index - 1];
        chord->place.node = tb_xml_parent(score->document, chord->place.node);
        if (tb_fraction_compare(chord->place.onset, onset) < 0)
        {
            next = onset;
        }
        if (tb_fraction_compare(chord->place.onset, next) < 0 &&
            !tb_fraction_subtract(next, chord->place.onset, &chord->length))
        {
            return false;
        }
        onset = chord->place.onset;
    }
    return true;
}

/* -------------------------------------------------------------------------
 * Accessors.
 * ------------------------------------------------------------------------- */

const tb_musicxml_chord *tb_musicxml_chords(const tb_musicxml_score *score, size_t part,
                                            size_t *count)
{
    TB_ASSERT(score != NULL && count != NULL && part < score->part_count);
    *count = score->parts[part].chords.count;
    return (const tb_musicxml_chord *)score->parts[part].chords.items;
}

const tb_musicxml_chord *tb_musicxml_chord_at(const tb_musicxml_score *score, size_t part,
                                              tb_fraction time)
{
    const tb_musicxml_chord *chords = NULL;
    size_t low = 0;
    size_t high = 0;
    TB_ASSERT(score != NULL && part < score->part_count);
    chords = (const tb_musicxml_chord *)score->parts[part].chords.items;
    high = score->parts[part].chords.count;
    while (low < high)
    {
        const size_t middle = low + (high - low) / 2;
        if (tb_fraction_compare(chords[middle].place.onset, time) <= 0)
        {
            low = middle + 1;
        }
        else
        {
            high = middle;
        }
    }
    while (low > 0 && (chords[low - 1].is_alternate || chords[low - 1].stack > 0))
    {
        low--;
    }
    return low > 0 ? &chords[low - 1] : NULL;
}

const char *tb_musicxml_chord_kind_name(tb_musicxml_chord_kind kind)
{
    return (size_t)kind < TB_MX_CHORD_KINDS ? tb_mx_chord_rows[kind].name : "unknown kind";
}
