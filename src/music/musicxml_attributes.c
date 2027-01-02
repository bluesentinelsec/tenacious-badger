/* What holds in a part from a time on: its divisions, keys, time signatures,
 * clefs and transpositions. Divisions count from where they are in the file,
 * which durations are written by. All else holds in the order of time, as the
 * format says, so it is looked up once the part is read. */
#include "musicxml_internal.h"

#include "badger/assert.h"
#include "badger/sort.h"

#define TB_MX_LETTERS 7
#define TB_MX_OCTAVE ((int64_t)12)
#define TB_MX_MOST_INTEGER ((int64_t)INT32_MAX)

/* Semitones of each letter above C. */
static const int8_t tb_mx_semitones[TB_MX_LETTERS] = {0, 2, 4, 5, 7, 9, 11};

static const char tb_mx_letters[] = "CDEFGAB";

/* The letter's place above C, for a letter that the schema allowed. */
static size_t tb_mx_letter(char step)
{
    return ((size_t)(unsigned char)step - 'A' + 5) % TB_MX_LETTERS;
}

/* Divide, rounding down below zero too. */
static int64_t tb_mx_floor_divide(int64_t number, int64_t positive)
{
    const int64_t quotient = number / positive;
    return number % positive < 0 ? quotient - 1 : quotient;
}

/* -------------------------------------------------------------------------
 * Lists of changes.
 * ------------------------------------------------------------------------- */

bool tb_mx_make_changes(tb_mx_changes *changes, size_t count, size_t size, size_t alignment,
                        tb_arena *arena)
{
    if (count == 0)
    {
        return true;
    }
    changes->items = tb_arena_try_calloc(arena, count, size, alignment);
    return changes->items != NULL;
}

static size_t tb_mx_count_in(const tb_xml_document *document, tb_xml_node node, tb_text name)
{
    size_t count = 0;
    for (tb_xml_node child = tb_xml_child(document, node, name); child != TB_XML_NO_NODE;
         child = tb_xml_next_named(document, child, name))
    {
        count++;
    }
    return count;
}

bool tb_mx_make_attributes(const tb_musicxml_score *score, tb_mx_part *part, tb_arena *arena)
{
    const tb_xml_document *const document = score->document;
    const tb_text name = TB_TEXT("attributes");
    size_t keys = 0;
    size_t times = 0;
    size_t clefs = 0;
    size_t transpositions = 0;
    for (size_t index = 0; index < score->measure_count; index++)
    {
        for (tb_xml_node node = tb_xml_child(document, part->measures[index], name);
             node != TB_XML_NO_NODE; node = tb_xml_next_named(document, node, name))
        {
            keys += tb_mx_count_in(document, node, TB_TEXT("key"));
            times += tb_mx_count_in(document, node, TB_TEXT("time"));
            clefs += tb_mx_count_in(document, node, TB_TEXT("clef"));
            transpositions += tb_mx_count_in(document, node, TB_TEXT("transpose"));
        }
    }
    return tb_mx_make_changes(&part->keys, keys, sizeof(tb_musicxml_key),
                              TB_ALIGN_OF(tb_musicxml_key), arena) &&
           tb_mx_make_changes(&part->times, times, sizeof(tb_musicxml_time),
                              TB_ALIGN_OF(tb_musicxml_time), arena) &&
           tb_mx_make_changes(&part->clefs, clefs, sizeof(tb_musicxml_clef),
                              TB_ALIGN_OF(tb_musicxml_clef), arena) &&
           tb_mx_make_changes(&part->transpositions, transpositions,
                              sizeof(tb_musicxml_transposition),
                              TB_ALIGN_OF(tb_musicxml_transposition), arena);
}

static const tb_musicxml_place *tb_mx_change_at(const tb_mx_changes *changes, size_t size,
                                                size_t index)
{
    return (const tb_musicxml_place *)(const void *)((const unsigned char *)changes->items +
                                                     index * size);
}

static int tb_mx_compare_changes(const void *left, const void *right, void *context)
{
    const tb_musicxml_place *const one = (const tb_musicxml_place *)left;
    const tb_musicxml_place *const other = (const tb_musicxml_place *)right;
    const int order = tb_fraction_compare(one->onset, other->onset);
    (void)context;
    if (order != 0)
    {
        return order;
    }
    /* Nodes are in the order of the file. */
    return one->node < other->node ? -1 : 1;
}

/* Move changes from the time of their measures to the score's, and sort them. */
bool tb_mx_place_changes(const tb_musicxml_score *score, tb_mx_changes *changes, size_t size,
                         tb_sort_compare_function *compare)
{
    for (size_t index = 0; index < changes->count; index++)
    {
        tb_musicxml_place *const place =
            (tb_musicxml_place *)(void *)((unsigned char *)changes->items + index * size);
        if (!tb_fraction_add(score->times[place->measure].start, place->onset, &place->onset))
        {
            return false;
        }
    }
    if (changes->count > 1)
    {
        tb_sort(changes->items, changes->count, size,
                compare != NULL ? compare : tb_mx_compare_changes, NULL);
    }
    return true;
}

bool tb_mx_place_attributes(const tb_musicxml_score *score, tb_mx_part *part)
{
    return tb_mx_place_changes(score, &part->keys, sizeof(tb_musicxml_key), NULL) &&
           tb_mx_place_changes(score, &part->times, sizeof(tb_musicxml_time), NULL) &&
           tb_mx_place_changes(score, &part->clefs, sizeof(tb_musicxml_clef), NULL) &&
           tb_mx_place_changes(score, &part->transpositions, sizeof(tb_musicxml_transposition),
                               NULL);
}

/* The last change for a staff at a time or before it, or NULL. */
static const void *tb_mx_in_force(const tb_mx_changes *changes, size_t size, uint32_t staff,
                                  tb_fraction time)
{
    size_t low = 0;
    size_t high = changes->count;
    while (low < high)
    {
        const size_t middle = low + (high - low) / 2;
        if (tb_fraction_compare(tb_mx_change_at(changes, size, middle)->onset, time) <= 0)
        {
            low = middle + 1;
        }
        else
        {
            high = middle;
        }
    }
    for (; low > 0; low--)
    {
        const tb_musicxml_place *const place = tb_mx_change_at(changes, size, low - 1);
        if (place->staff == 0 || place->staff == staff)
        {
            return place;
        }
    }
    return NULL;
}

/* -------------------------------------------------------------------------
 * Values.
 * ------------------------------------------------------------------------- */

tb_musicxml_result tb_mx_read_integer(const tb_mx_cursor *cursor, tb_xml_node node,
                                      int32_t *integer)
{
    tb_fraction number = TB_FRACTION_ZERO;
    tb_musicxml_result result = TB_MUSICXML_OK;
    if (node == TB_XML_NO_NODE)
    {
        return TB_MUSICXML_OK;
    }
    result = tb_mx_read_exact(cursor, node, &number);
    if (result != TB_MUSICXML_OK)
    {
        return result;
    }
    if (number.numerator > TB_MX_MOST_INTEGER || number.numerator < -TB_MX_MOST_INTEGER)
    {
        return tb_mx_fail_range(cursor, node, tb_mx_trim(tb_xml_text(cursor->document, node)));
    }
    *integer = (int32_t)number.numerator;
    return TB_MUSICXML_OK;
}

static tb_musicxml_result tb_mx_read_place(const tb_mx_cursor *cursor, tb_xml_node node,
                                           size_t measure, uint32_t staff, tb_musicxml_place *place)
{
    const tb_text text = tb_mx_attribute_of(cursor->document, node, TB_TEXT("number"));
    place->node = node;
    place->measure = measure;
    place->onset = cursor->now;
    place->staff = staff;
    if (text.length > 0)
    {
        tb_fraction number = TB_FRACTION_ZERO;
        if (!tb_fraction_from_text(text, &number) ||
            number.numerator > (int64_t)TB_MUSICXML_MOST_STAVES)
        {
            tb_mx_copy(cursor->error->attribute, sizeof(cursor->error->attribute),
                       TB_TEXT("number"));
            return tb_mx_fail_range(cursor, node, text);
        }
        place->staff = (uint32_t)number.numerator;
    }
    return TB_MUSICXML_OK;
}

static tb_musicxml_result tb_mx_read_divisions(tb_mx_cursor *cursor, tb_xml_node attributes)
{
    const tb_fraction one = {1, 1};
    const tb_xml_node node = tb_xml_child(cursor->document, attributes, TB_TEXT("divisions"));
    tb_fraction divisions = TB_FRACTION_ZERO;
    tb_musicxml_result result = TB_MUSICXML_OK;
    if (node == TB_XML_NO_NODE)
    {
        return TB_MUSICXML_OK;
    }
    result = tb_mx_read_exact(cursor, node, &divisions);
    if (result == TB_MUSICXML_OK)
    {
        /* The schema has them above zero. */
        (void)tb_fraction_divide(one, divisions, &cursor->quarter);
    }
    return result;
}

/* -------------------------------------------------------------------------
 * Keys.
 * ------------------------------------------------------------------------- */

static void tb_mx_alter_by_fifths(tb_musicxml_key *key)
{
    /* Sharps come in this order, and flats in the reverse of it. */
    static const char order[] = "FCGDAEB";
    for (size_t index = 0; index < TB_MX_LETTERS; index++)
    {
        key->alters[tb_mx_letter(order[index])].numerator = tb_mx_floor_divide(
            (int64_t)key->fifths + TB_MX_LETTERS - 1 - (int64_t)index, TB_MX_LETTERS);
    }
}

static tb_musicxml_result tb_mx_read_key(const tb_mx_cursor *cursor, tb_xml_node node,
                                         size_t measure, tb_musicxml_key *key)
{
    const tb_fraction zero = TB_FRACTION_ZERO;
    const tb_xml_document *const document = cursor->document;
    const tb_xml_node fifths = tb_xml_child(document, node, TB_TEXT("fifths"));
    tb_musicxml_result result = tb_mx_read_place(cursor, node, measure, 0, &key->place);
    for (size_t index = 0; index < TB_MX_LETTERS; index++)
    {
        key->alters[index] = zero;
    }
    if (result == TB_MUSICXML_OK)
    {
        result = tb_mx_read_integer(cursor, fifths, &key->fifths);
    }
    if (result != TB_MUSICXML_OK)
    {
        return result;
    }
    if (fifths != TB_XML_NO_NODE)
    {
        key->is_traditional = true;
        key->mode = tb_mx_child_text(document, node, TB_TEXT("mode"));
        tb_mx_alter_by_fifths(key);
        return TB_MUSICXML_OK;
    }
    for (tb_xml_node step = tb_xml_child(document, node, TB_TEXT("key-step"));
         step != TB_XML_NO_NODE; step = tb_xml_next_named(document, step, TB_TEXT("key-step")))
    {
        const char letter = tb_mx_trim(tb_xml_text(document, step)).bytes[0];
        result = tb_mx_read_exact(cursor, tb_xml_next_named(document, step, TB_TEXT("key-alter")),
                                  &key->alters[tb_mx_letter(letter)]);
        if (result != TB_MUSICXML_OK)
        {
            return result;
        }
    }
    return TB_MUSICXML_OK;
}

/* -------------------------------------------------------------------------
 * Time signatures.
 * ------------------------------------------------------------------------- */

static tb_musicxml_result tb_mx_fail_beats(const tb_mx_cursor *cursor, tb_xml_node node,
                                           tb_text text)
{
    tb_mx_copy(cursor->error->expected, sizeof(cursor->error->expected),
               TB_TEXT("whole numbers from 1, as `3` or `3+2`"));
    return tb_mx_fail_value(cursor, TB_MUSICXML_UNSUPPORTED, TB_MUSICXML_FAULT_VALUE, node, text,
                            "a time signature that does not count in whole numbers is not "
                            "supported");
}

/* Read the sum that the schema leaves as any text: `4`, or `3+2+2`. */
static tb_musicxml_result tb_mx_read_sum(const tb_mx_cursor *cursor, tb_xml_node node, bool may_add,
                                         uint32_t *sum)
{
    const tb_text text = tb_mx_trim(tb_xml_text(cursor->document, node));
    uint64_t total = 0;
    uint64_t number = 0;
    for (size_t at = 0; at < text.length; at++)
    {
        const char byte = text.bytes[at];
        if (byte >= '0' && byte <= '9')
        {
            number = number * 10 + (uint64_t)(byte - '0');
        }
        else if (byte == '+' && may_add && number > 0)
        {
            total += number;
            number = 0;
        }
        else if (byte != ' ')
        {
            return tb_mx_fail_beats(cursor, node, text);
        }
        if (total + number > UINT32_MAX)
        {
            return tb_mx_fail_range(cursor, node, text);
        }
    }
    if (number == 0)
    {
        return tb_mx_fail_beats(cursor, node, text);
    }
    *sum = (uint32_t)(total + number);
    return TB_MUSICXML_OK;
}

static tb_musicxml_result tb_mx_read_time(const tb_mx_cursor *cursor, tb_xml_node node,
                                          size_t measure, tb_musicxml_time *time)
{
    const tb_fraction zero = TB_FRACTION_ZERO;
    const tb_xml_document *const document = cursor->document;
    tb_musicxml_result result = tb_mx_read_place(cursor, node, measure, 0, &time->place);
    time->length = zero;
    time->is_senza_misura = tb_xml_child(document, node, TB_TEXT("senza-misura")) != TB_XML_NO_NODE;
    for (tb_xml_node above = tb_xml_child(document, node, TB_TEXT("beats"));
         result == TB_MUSICXML_OK && above != TB_XML_NO_NODE;
         above = tb_xml_next_named(document, above, TB_TEXT("beats")))
    {
        const tb_xml_node below = tb_xml_next_named(document, above, TB_TEXT("beat-type"));
        uint32_t beats = 0;
        uint32_t beat_type = 0;
        tb_fraction length = TB_FRACTION_ZERO;
        result = tb_mx_read_sum(cursor, above, true, &beats);
        if (result == TB_MUSICXML_OK)
        {
            result = tb_mx_read_sum(cursor, below, false, &beat_type);
        }
        if (result != TB_MUSICXML_OK)
        {
            return result;
        }
        if (!tb_fraction_make((int64_t)beats * 4, (int64_t)beat_type, &length) ||
            !tb_fraction_add(time->length, length, &time->length))
        {
            return tb_mx_fail_range(cursor, below, tb_mx_trim(tb_xml_text(document, below)));
        }
        if (time->fraction_count == 0)
        {
            time->beats = beats;
            time->beat_type = beat_type;
        }
        time->fraction_count++;
    }
    return result;
}

void tb_mx_fill_empty_measures(tb_musicxml_score *score)
{
    const tb_mx_part *part = NULL;
    size_t next = 0;
    tb_fraction length = TB_FRACTION_ZERO;
    for (size_t index = 0; part == NULL && index < score->part_count; index++)
    {
        part = score->parts[index].times.count > 0 ? &score->parts[index] : NULL;
    }
    if (part == NULL)
    {
        return;
    }
    for (size_t index = 0; index < score->measure_count; index++)
    {
        const tb_musicxml_time *const times = (const tb_musicxml_time *)part->times.items;
        while (next < part->times.count && times[next].place.measure <= index)
        {
            length = times[next].length;
            next++;
        }
        if (score->times[index].length.numerator == 0)
        {
            score->times[index].length = length;
        }
    }
}

/* -------------------------------------------------------------------------
 * Clefs and transpositions.
 * ------------------------------------------------------------------------- */

/* The line a clef is on when the file does not say. */
static int32_t tb_mx_usual_line(tb_text sign)
{
    if (tb_text_equal(sign, TB_TEXT("G")))
    {
        return 2;
    }
    if (tb_text_equal(sign, TB_TEXT("C")))
    {
        return 3;
    }
    return tb_text_equal(sign, TB_TEXT("F")) ? 4 : 0;
}

static tb_musicxml_result tb_mx_read_clef(const tb_mx_cursor *cursor, tb_xml_node node,
                                          size_t measure, tb_musicxml_clef *clef)
{
    const tb_xml_document *const document = cursor->document;
    tb_musicxml_result result = tb_mx_read_place(cursor, node, measure, 1, &clef->place);
    clef->sign = tb_mx_child_text(document, node, TB_TEXT("sign"));
    clef->line = tb_mx_usual_line(clef->sign);
    if (result == TB_MUSICXML_OK)
    {
        result =
            tb_mx_read_integer(cursor, tb_xml_child(document, node, TB_TEXT("line")), &clef->line);
    }
    if (result == TB_MUSICXML_OK)
    {
        result =
            tb_mx_read_integer(cursor, tb_xml_child(document, node, TB_TEXT("clef-octave-change")),
                               &clef->octave_change);
    }
    return result;
}

/* The letters that semitones mostly are, as a major second is for 2. */
static int32_t tb_mx_usual_letters(tb_fraction chromatic)
{
    static const int8_t letters[] = {0, 1, 1, 2, 2, 3, 3, 4, 5, 5, 6, 6};
    const bool is_below = chromatic.numerator < 0;
    const int64_t whole = chromatic.numerator / chromatic.denominator;
    const int64_t size = is_below ? -whole : whole;
    const int64_t count = size / TB_MX_OCTAVE * TB_MX_LETTERS + letters[size % TB_MX_OCTAVE];
    const int64_t kept = count > TB_MX_MOST_INTEGER ? 0 : count;
    return (int32_t)(is_below ? -kept : kept);
}

static tb_musicxml_result tb_mx_read_transposition(const tb_mx_cursor *cursor, tb_xml_node node,
                                                   size_t measure,
                                                   tb_musicxml_transposition *transposition)
{
    const tb_fraction zero = TB_FRACTION_ZERO;
    const tb_xml_document *const document = cursor->document;
    const tb_xml_node doubled = tb_xml_child(document, node, TB_TEXT("double"));
    tb_musicxml_result result = tb_mx_read_place(cursor, node, measure, 0, &transposition->place);
    transposition->chromatic = zero;
    if (result == TB_MUSICXML_OK)
    {
        result = tb_mx_read_exact(cursor, tb_xml_child(document, node, TB_TEXT("chromatic")),
                                  &transposition->chromatic);
    }
    if (result == TB_MUSICXML_OK)
    {
        transposition->diatonic = tb_mx_usual_letters(transposition->chromatic);
        result = tb_mx_read_integer(cursor, tb_xml_child(document, node, TB_TEXT("diatonic")),
                                    &transposition->diatonic);
    }
    if (result == TB_MUSICXML_OK)
    {
        result = tb_mx_read_integer(cursor, tb_xml_child(document, node, TB_TEXT("octave-change")),
                                    &transposition->octave_change);
    }
    if (doubled != TB_XML_NO_NODE)
    {
        transposition->doubling =
            tb_text_equal(tb_mx_attribute_of(document, doubled, TB_TEXT("above")), TB_TEXT("yes"))
                ? 1
                : -1;
    }
    return result;
}

/* -------------------------------------------------------------------------
 * The element.
 * ------------------------------------------------------------------------- */

static tb_musicxml_result tb_mx_read_change(const tb_mx_cursor *cursor, tb_mx_part *part,
                                            tb_xml_node node, size_t measure)
{
    const tb_text name = tb_xml_name(cursor->document, node);
    if (tb_text_equal(name, TB_TEXT("key")))
    {
        tb_musicxml_key *const keys = (tb_musicxml_key *)part->keys.items;
        return tb_mx_read_key(cursor, node, measure, &keys[part->keys.count++]);
    }
    if (tb_text_equal(name, TB_TEXT("time")))
    {
        tb_musicxml_time *const times = (tb_musicxml_time *)part->times.items;
        return tb_mx_read_time(cursor, node, measure, &times[part->times.count++]);
    }
    if (tb_text_equal(name, TB_TEXT("clef")) &&
        !tb_text_equal(tb_mx_attribute_of(cursor->document, node, TB_TEXT("additional")),
                       TB_TEXT("yes")))
    {
        tb_musicxml_clef *const clefs = (tb_musicxml_clef *)part->clefs.items;
        return tb_mx_read_clef(cursor, node, measure, &clefs[part->clefs.count++]);
    }
    if (tb_text_equal(name, TB_TEXT("transpose")))
    {
        tb_musicxml_transposition *const transpositions =
            (tb_musicxml_transposition *)part->transpositions.items;
        return tb_mx_read_transposition(cursor, node, measure,
                                        &transpositions[part->transpositions.count++]);
    }
    return TB_MUSICXML_OK;
}

tb_musicxml_result tb_mx_read_attributes(tb_mx_cursor *cursor, tb_mx_part *part, tb_xml_node node,
                                         size_t measure)
{
    tb_musicxml_result result = tb_mx_read_divisions(cursor, node);
    for (tb_xml_node child = tb_xml_child(cursor->document, node, TB_TEXT(""));
         result == TB_MUSICXML_OK && child != TB_XML_NO_NODE;
         child = tb_xml_next_named(cursor->document, child, TB_TEXT("")))
    {
        result = tb_mx_read_change(cursor, part, child, measure);
    }
    return result;
}

/* -------------------------------------------------------------------------
 * What sounds.
 * ------------------------------------------------------------------------- */

static bool tb_mx_sound(const tb_musicxml_note *note,
                        const tb_musicxml_transposition *transposition, tb_fraction *sounding)
{
    tb_fraction whole = TB_FRACTION_ZERO;
    whole.numerator =
        TB_MX_OCTAVE * ((int64_t)note->octave + 1) + tb_mx_semitones[tb_mx_letter(note->step)];
    if (transposition != NULL)
    {
        whole.numerator += TB_MX_OCTAVE * transposition->octave_change;
        if (!tb_fraction_add(whole, transposition->chromatic, &whole))
        {
            return false;
        }
    }
    return tb_fraction_add(whole, note->alter, sounding);
}

tb_musicxml_result tb_mx_sound_notes(const tb_musicxml_score *score, tb_mx_part *part,
                                     tb_musicxml_error *error)
{
    const tb_musicxml_transposition *held[TB_MUSICXML_MOST_STAVES + 1] = {NULL};
    const tb_musicxml_transposition *const changes =
        (const tb_musicxml_transposition *)part->transpositions.items;
    size_t next = 0;
    for (size_t index = 0; index < part->note_count; index++)
    {
        tb_musicxml_note *const note = &part->notes[index];
        for (; next < part->transpositions.count &&
               tb_fraction_compare(changes[next].place.onset, note->onset) <= 0;
             next++)
        {
            const uint32_t staff = changes[next].place.staff;
            for (uint32_t each = staff == 0 ? 1 : staff;
                 each <= (staff == 0 ? TB_MUSICXML_MOST_STAVES : staff); each++)
            {
                held[each] = &changes[next];
            }
        }
        if (note->kind == TB_MUSICXML_PITCHED &&
            !tb_mx_sound(note, held[note->staff], &note->sounding))
        {
            return tb_mx_fail_at(error, score->document, TB_MUSICXML_TOO_LARGE,
                                 TB_MUSICXML_FAULT_RANGE, note->node,
                                 "what the note sounds as is beyond what can be held");
        }
    }
    return TB_MUSICXML_OK;
}

bool tb_musicxml_concert_pitch(const tb_musicxml_note *note,
                               const tb_musicxml_transposition *transposition,
                               tb_musicxml_pitch *pitch)
{
    tb_fraction sounding = TB_FRACTION_ZERO;
    tb_fraction plain = TB_FRACTION_ZERO;
    int64_t place = 0;
    int64_t octave = 0;
    size_t letter = 0;
    TB_ASSERT(note != NULL && pitch != NULL);
    TB_ASSERT(note->kind == TB_MUSICXML_PITCHED);
    place = TB_MX_LETTERS * (int64_t)note->octave + (int64_t)tb_mx_letter(note->step);
    if (transposition != NULL)
    {
        place += TB_MX_LETTERS * (int64_t)transposition->octave_change + transposition->diatonic;
    }
    octave = tb_mx_floor_divide(place, TB_MX_LETTERS);
    letter = (size_t)(place - octave * TB_MX_LETTERS);
    plain.numerator = TB_MX_OCTAVE * (octave + 1) + tb_mx_semitones[letter];
    if (!tb_mx_sound(note, transposition, &sounding) ||
        !tb_fraction_subtract(sounding, plain, &plain))
    {
        return false;
    }
    pitch->step = tb_mx_letters[letter];
    pitch->octave = octave;
    pitch->alter = plain;
    return true;
}

bool tb_musicxml_concert_letter(char step, tb_fraction alter,
                                const tb_musicxml_transposition *transposition,
                                tb_musicxml_pitch *pitch)
{
    tb_musicxml_note note = TB_ZERO;
    TB_ASSERT(step >= 'A' && step <= 'G');
    note.kind = TB_MUSICXML_PITCHED;
    note.step = step;
    note.octave = 4;
    note.alter = alter;
    return tb_musicxml_concert_pitch(&note, transposition, pitch);
}

/* -------------------------------------------------------------------------
 * Accessors.
 * ------------------------------------------------------------------------- */

const tb_musicxml_key *tb_musicxml_keys(const tb_musicxml_score *score, size_t part, size_t *count)
{
    TB_ASSERT(score != NULL && count != NULL && part < score->part_count);
    *count = score->parts[part].keys.count;
    return (const tb_musicxml_key *)score->parts[part].keys.items;
}

const tb_musicxml_time *tb_musicxml_times(const tb_musicxml_score *score, size_t part,
                                          size_t *count)
{
    TB_ASSERT(score != NULL && count != NULL && part < score->part_count);
    *count = score->parts[part].times.count;
    return (const tb_musicxml_time *)score->parts[part].times.items;
}

const tb_musicxml_clef *tb_musicxml_clefs(const tb_musicxml_score *score, size_t part,
                                          size_t *count)
{
    TB_ASSERT(score != NULL && count != NULL && part < score->part_count);
    *count = score->parts[part].clefs.count;
    return *count == 0 ? NULL : (const tb_musicxml_clef *)score->parts[part].clefs.items;
}

const tb_musicxml_transposition *tb_musicxml_transpositions(const tb_musicxml_score *score,
                                                            size_t part, size_t *count)
{
    TB_ASSERT(score != NULL && count != NULL && part < score->part_count);
    *count = score->parts[part].transpositions.count;
    return (const tb_musicxml_transposition *)score->parts[part].transpositions.items;
}

const tb_musicxml_key *tb_musicxml_key_at(const tb_musicxml_score *score, size_t part,
                                          uint32_t staff, tb_fraction time)
{
    TB_ASSERT(score != NULL && part < score->part_count);
    return (const tb_musicxml_key *)tb_mx_in_force(&score->parts[part].keys,
                                                   sizeof(tb_musicxml_key), staff, time);
}

/* Whether a note is the end of a tie from the measure before, by itself or with others between: its
 * accidental is that of the note it is tied to, and holds for no other. */
static bool tb_mx_is_carried_over(const tb_musicxml_note *notes, const tb_musicxml_note *note)
{
    const size_t measure = note->measure;
    while (note->tied_from != TB_MUSICXML_NO_NOTE && notes[note->tied_from].measure == measure)
    {
        note = &notes[note->tied_from];
    }
    return note->tied_from != TB_MUSICXML_NO_NOTE;
}

tb_fraction tb_musicxml_alter_in_force(const tb_musicxml_score *score, size_t part, size_t note)
{
    const tb_fraction zero = TB_FRACTION_ZERO;
    const tb_musicxml_note *notes = NULL;
    const tb_musicxml_note *read = NULL;
    const tb_musicxml_key *key = NULL;
    TB_ASSERT(score != NULL && part < score->part_count && note < score->parts[part].note_count);
    notes = score->parts[part].notes;
    read = &notes[note];
    if (read->kind != TB_MUSICXML_PITCHED)
    {
        return zero;
    }
    key = tb_musicxml_key_at(score, part, read->staff, read->onset);
    for (size_t index = note; index > 0 && notes[index - 1].measure == read->measure; index--)
    {
        const tb_musicxml_note *const before = &notes[index - 1];
        if (key != NULL && tb_fraction_compare(before->onset, key->place.onset) < 0)
        {
            /* The key changed since. */
            break;
        }
        if (before->kind == TB_MUSICXML_PITCHED && before->step == read->step &&
            before->octave == read->octave && before->staff == read->staff &&
            !tb_mx_is_carried_over(notes, before))
        {
            return before->alter;
        }
    }
    return key != NULL ? key->alters[tb_mx_letter(read->step)] : zero;
}

const tb_musicxml_time *tb_musicxml_time_at(const tb_musicxml_score *score, size_t part,
                                            uint32_t staff, tb_fraction time)
{
    TB_ASSERT(score != NULL && part < score->part_count);
    return (const tb_musicxml_time *)tb_mx_in_force(&score->parts[part].times,
                                                    sizeof(tb_musicxml_time), staff, time);
}

const tb_musicxml_clef *tb_musicxml_clef_at(const tb_musicxml_score *score, size_t part,
                                            uint32_t staff, tb_fraction time)
{
    TB_ASSERT(score != NULL && part < score->part_count);
    return (const tb_musicxml_clef *)tb_mx_in_force(&score->parts[part].clefs,
                                                    sizeof(tb_musicxml_clef), staff, time);
}

const tb_musicxml_transposition *tb_musicxml_transposition_at(const tb_musicxml_score *score,
                                                              size_t part, uint32_t staff,
                                                              tb_fraction time)
{
    TB_ASSERT(score != NULL && part < score->part_count);
    return (const tb_musicxml_transposition *)tb_mx_in_force(
        &score->parts[part].transpositions, sizeof(tb_musicxml_transposition), staff, time);
}
