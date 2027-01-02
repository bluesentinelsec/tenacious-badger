/* Writing scores to files: plain or in an archive, a document as it was read, and a draft, whose
 * measures are laid out here voice by voice. */
#include "musicxml_writer.h"

#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/language.h"
#include "badger/zip.h"

/* How hard an archive is compressed: the usual. */
#define LEVEL 6
/* Voices of one measure that are put in the order of their notes: more than a part has. */
#define MOST_VOICES 16
#define SCORE_NAME "score.musicxml"
/* A time that no field holds: entries are then written without one, as the oldest there is, so that
 * nothing is between the name of the first and its bytes, and equal scores are equal files. */
#define NO_TIME INT64_MIN

static const char container[] =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<container>\n  <rootfiles>\n"
    "    <rootfile full-path=\"" SCORE_NAME
    "\" media-type=\"application/vnd.recordare.musicxml+xml\"/>\n  </rootfiles>\n</container>\n";

/* ---------------------------------------------------------------------------
 * Files.
 * ------------------------------------------------------------------------- */

static void add_file(tb_zip_writer *archive, const char *name, tb_text bytes, tb_zip_method method)
{
    const tb_zip_entry entry = {.name = name,
                                .name_length = tb_text_from_cstr(name).length,
                                .type = TB_ZIP_FILE,
                                .method = (uint16_t)method,
                                .size = bytes.length,
                                .modified = NO_TIME};
    (void)tb_zip_write_entry(archive, &entry, LEVEL);
    (void)tb_zip_write_data(archive, bytes.bytes, bytes.length);
}

/* Pass the text of a score on, as the file it is to be. */
static tb_musicxml_result pass_on(tb_text text, tb_musicxml_file file, tb_stream *sink)
{
    bool is_written = false;
    if (file == TB_MUSICXML_FILE_COMPRESSED)
    {
        tb_zip_writer *const archive = tb_zip_writer_create(sink, NULL);
        /* First and not compressed, so that the file's kind is at a place of its bytes. */
        add_file(archive, "mimetype", TB_TEXT("application/vnd.recordare.musicxml"), TB_ZIP_STORED);
        add_file(archive, "META-INF/container.xml", TB_TEXT(container), TB_ZIP_DEFLATED);
        add_file(archive, SCORE_NAME, text, TB_ZIP_DEFLATED);
        is_written = tb_zip_writer_finish(archive) == TB_ZIP_OK;
        tb_zip_writer_destroy(archive);
    }
    else
    {
        is_written = tb_stream_write_all(sink, text.bytes, text.length) == TB_STREAM_OK;
    }
    return is_written ? TB_MUSICXML_OK : TB_MUSICXML_OUTPUT_FAILED;
}

static tb_text text_in(const tb_stream *buffer)
{
    size_t length = 0;
    const unsigned char *const bytes = tb_stream_buffer_bytes(buffer, &length);
    return tb_text_make((const char *)bytes, length);
}

tb_musicxml_result tb_musicxml_write(const tb_musicxml_score *score, tb_musicxml_file file,
                                     tb_stream *sink)
{
    tb_stream buffer = TB_ZERO;
    tb_xml_writer *xml = NULL;
    tb_musicxml_result result = TB_MUSICXML_NO_MEMORY;
    TB_ASSERT(score != NULL && sink != NULL);
    tb_stream_open_buffer(NULL, &buffer);
    if (tb_xml_writer_create(&buffer, TB_XML_INDENTED, NULL, &xml) == TB_XML_OK)
    {
        (void)tb_xml_write_document(xml, tb_musicxml_document(score));
        /* A document that was read has nothing that cannot be written. */
        result = tb_xml_writer_finish(xml) == TB_XML_OK ? pass_on(text_in(&buffer), file, sink)
                                                        : TB_MUSICXML_NO_MEMORY;
    }
    tb_xml_writer_destroy(xml);
    (void)tb_stream_close(&buffer);
    return result;
}

/* ---------------------------------------------------------------------------
 * What a measure has beside its notes.
 * ------------------------------------------------------------------------- */

/* In the order that they are written in at one time. */
typedef enum item_kind
{
    ITEM_LEFT,
    ITEM_KEY,
    ITEM_TIME,
    ITEM_CLEF,
    ITEM_TRANSPOSITION,
    ITEM_STYLE,
    ITEM_CHORD,
    ITEM_MARK,
    ITEM_MIDDLE,
    ITEM_RIGHT
} item_kind;

typedef struct score_item
{
    size_t measure;
    tb_fraction offset;
    item_kind kind;
    size_t index; /* Among the part's of its kind. */
} score_item;

/* The things of a part, and how far they are written. */
typedef struct item_list
{
    score_item *items;
    size_t count;
    size_t next;
} item_list;

static int compare_items(const void *left, const void *right, void *context)
{
    const score_item *const one = (const score_item *)left;
    const score_item *const other = (const score_item *)right;
    const int order = tb_fraction_compare(one->offset, other->offset);
    (void)context;
    if (one->measure != other->measure)
    {
        return one->measure < other->measure ? -1 : 1;
    }
    if ((one->kind == ITEM_RIGHT) != (other->kind == ITEM_RIGHT))
    {
        return one->kind == ITEM_RIGHT ? 1 : -1;
    }
    if (order != 0)
    {
        return order;
    }
    if (one->kind != other->kind)
    {
        return one->kind < other->kind ? -1 : 1;
    }
    return (int)(one->index > other->index) - (int)(one->index < other->index);
}

static void add_item(const tb_mx_writer *writer, item_list *list, item_kind kind, size_t index,
                     const tb_musicxml_place *place)
{
    score_item *const item = &list->items[list->count];
    item->measure = place->measure;
    item->kind = kind;
    item->index = index;
    item->offset = tb_mx_sane(place->onset);
    (void)tb_fraction_subtract(
        item->offset, tb_mx_sane(writer->draft->measures[place->measure].start), &item->offset);
    list->count++;
}

static item_kind kind_of_mark(const tb_mx_writer *writer, const tb_musicxml_mark *mark)
{
    const tb_musicxml_measure *const measure = &writer->draft->measures[mark->place.measure];
    tb_fraction offset = TB_FRACTION_ZERO;
    (void)tb_fraction_subtract(tb_mx_sane(mark->place.onset), tb_mx_sane(measure->start), &offset);
    switch (tb_mx_place_of_mark(mark, offset, tb_mx_sane(measure->length)))
    {
    case TB_MX_MARK_LEFT:
        return ITEM_LEFT;
    case TB_MX_MARK_ATTRIBUTES:
        return ITEM_STYLE;
    case TB_MX_MARK_MIDDLE:
        return ITEM_MIDDLE;
    case TB_MX_MARK_RIGHT:
        return ITEM_RIGHT;
    case TB_MX_MARK_BETWEEN:
        break;
    }
    return ITEM_MARK;
}

static item_list list_items(const tb_mx_writer *writer)
{
    const tb_musicxml_draft_part *const part = writer->part;
    item_list list = TB_ZERO;
    list.items = (score_item *)tb_arena_calloc(writer->arena,
                                               part->key_count + part->time_count +
                                                   part->clef_count + part->transposition_count +
                                                   part->chord_count + part->mark_count + 1,
                                               sizeof(score_item), TB_ALIGN_OF(score_item));
    for (size_t index = 0; index < part->key_count; index++)
    {
        add_item(writer, &list, ITEM_KEY, index, &part->keys[index].place);
    }
    for (size_t index = 0; index < part->time_count; index++)
    {
        add_item(writer, &list, ITEM_TIME, index, &part->times[index].place);
    }
    for (size_t index = 0; index < part->clef_count; index++)
    {
        add_item(writer, &list, ITEM_CLEF, index, &part->clefs[index].place);
    }
    for (size_t index = 0; index < part->transposition_count; index++)
    {
        add_item(writer, &list, ITEM_TRANSPOSITION, index, &part->transpositions[index].place);
    }
    for (size_t index = 0; index < part->chord_count; index++)
    {
        if (part->chords[index].stack == 0)
        {
            add_item(writer, &list, ITEM_CHORD, index, &part->chords[index].place);
        }
    }
    for (size_t index = 0; index < part->mark_count; index++)
    {
        add_item(writer, &list, kind_of_mark(writer, &part->marks[index]), index,
                 &part->marks[index].place);
    }
    tb_sort(list.items, list.count, sizeof(*list.items), compare_items, NULL);
    return list;
}

/* ---------------------------------------------------------------------------
 * Attributes.
 * ------------------------------------------------------------------------- */

/* Begin an element that is for one staff, or for all. */
static void begin_for_staff(tb_mx_writer *writer, const char *name, uint32_t staff)
{
    char number[TB_MX_NUMBER_SIZE] = {0};
    (void)tb_xml_write_begin(writer->xml, tb_text_from_cstr(name));
    if (staff > 0)
    {
        (void)tb_xml_write_attribute(writer->xml, TB_TEXT("number"), tb_mx_integer(staff, number));
    }
}

static void write_key(tb_mx_writer *writer, const tb_musicxml_key *key)
{
    static const char letters[] = "CDEFGAB";
    begin_for_staff(writer, "key", key->place.staff);
    if (key->is_traditional)
    {
        tb_mx_put_integer(writer, "fifths", key->fifths);
        tb_mx_put_text(writer, "mode", key->mode);
    }
    for (size_t letter = 0; letter < 7 && !key->is_traditional; letter++)
    {
        const tb_fraction alter = tb_mx_sane(key->alters[letter]);
        if (alter.numerator != 0)
        {
            tb_mx_put_text(writer, "key-step", tb_text_make(&letters[letter], 1));
            tb_mx_put_decimal(writer, "key-alter", alter);
        }
    }
    (void)tb_xml_write_end(writer->xml);
}

static void write_time(tb_mx_writer *writer, const tb_musicxml_time *time)
{
    const tb_xml_node node = tb_mx_source_node(writer, time->place.node, TB_TEXT("time"));
    if (time->fraction_count > 1 && node != TB_XML_NO_NODE)
    {
        (void)tb_xml_write_node(writer->xml, writer->source, node);
        return;
    }
    begin_for_staff(writer, "time", time->place.staff);
    if (time->is_senza_misura)
    {
        (void)tb_xml_write_element(writer->xml, TB_TEXT("senza-misura"), TB_TEXT(""));
    }
    else
    {
        tb_mx_put_integer(writer, "beats", time->beats);
        tb_mx_put_integer(writer, "beat-type", time->beat_type);
    }
    (void)tb_xml_write_end(writer->xml);
}

static void write_clef(tb_mx_writer *writer, const tb_musicxml_clef *clef)
{
    begin_for_staff(writer, "clef", clef->place.staff);
    tb_mx_put_text(writer, "sign", clef->sign);
    if (clef->line != 0)
    {
        tb_mx_put_integer(writer, "line", clef->line);
    }
    if (clef->octave_change != 0)
    {
        tb_mx_put_integer(writer, "clef-octave-change", clef->octave_change);
    }
    (void)tb_xml_write_end(writer->xml);
}

static void write_transposition(tb_mx_writer *writer, const tb_musicxml_transposition *of)
{
    begin_for_staff(writer, "transpose", of->place.staff);
    tb_mx_put_integer(writer, "diatonic", of->diatonic);
    tb_mx_put_decimal(writer, "chromatic", of->chromatic);
    if (of->octave_change != 0)
    {
        tb_mx_put_integer(writer, "octave-change", of->octave_change);
    }
    if (of->doubling != 0)
    {
        (void)tb_xml_write_begin(writer->xml, TB_TEXT("double"));
        if (of->doubling > 0)
        {
            (void)tb_xml_write_attribute(writer->xml, TB_TEXT("above"), TB_TEXT("yes"));
        }
        (void)tb_xml_write_end(writer->xml);
    }
    (void)tb_xml_write_end(writer->xml);
}

static void write_attribute(tb_mx_writer *writer, const score_item *item)
{
    const tb_musicxml_draft_part *const part = writer->part;
    switch (item->kind)
    {
    case ITEM_KEY:
        write_key(writer, &part->keys[item->index]);
        break;
    case ITEM_TIME:
        write_time(writer, &part->times[item->index]);
        break;
    case ITEM_CLEF:
        write_clef(writer, &part->clefs[item->index]);
        break;
    case ITEM_TRANSPOSITION:
        write_transposition(writer, &part->transpositions[item->index]);
        break;
    case ITEM_STYLE:
        tb_mx_write_style(writer, &part->marks[item->index]);
        break;
    case ITEM_LEFT:
    case ITEM_CHORD:
    case ITEM_MARK:
    case ITEM_MIDDLE:
    case ITEM_RIGHT:
        break;
    }
}

/* Write attributes of one time. With those that a part begins with go its divisions and its
 * staves. */
static void write_attributes(tb_mx_writer *writer, const score_item *items, size_t count,
                             bool is_first)
{
    bool are_staves_due = is_first && writer->staves > 1;
    if (count == 0 && !is_first)
    {
        return;
    }
    (void)tb_xml_write_begin(writer->xml, TB_TEXT("attributes"));
    if (is_first)
    {
        tb_mx_put_integer(writer, "divisions", writer->divisions.numerator);
    }
    for (size_t index = 0; index <= count; index++)
    {
        if (are_staves_due && (index == count || items[index].kind > ITEM_TIME))
        {
            tb_mx_put_integer(writer, "staves", writer->staves);
            are_staves_due = false;
        }
        if (index < count)
        {
            write_attribute(writer, &items[index]);
        }
    }
    (void)tb_xml_write_end(writer->xml);
}

/* ---------------------------------------------------------------------------
 * A measure.
 * ------------------------------------------------------------------------- */

/* Go to a time of the measure. */
static void move_to(tb_mx_writer *writer, tb_fraction offset)
{
    tb_fraction way = TB_FRACTION_ZERO;
    const int order = tb_fraction_compare(offset, writer->now);
    if (order == 0)
    {
        return;
    }
    (void)tb_fraction_subtract(order > 0 ? offset : writer->now, order > 0 ? writer->now : offset,
                               &way);
    (void)tb_xml_write_begin(writer->xml, order > 0 ? TB_TEXT("forward") : TB_TEXT("backup"));
    tb_mx_put_duration(writer, way);
    (void)tb_xml_write_end(writer->xml);
    writer->now = offset;
    writer->reached = tb_fraction_compare(offset, writer->reached) > 0 ? offset : writer->reached;
}

static bool is_attribute(item_kind kind)
{
    return kind >= ITEM_KEY && kind <= ITEM_STYLE;
}

/* How many of the things from the next on are written together: of one time, and one kind. */
static size_t count_together(const item_list *list)
{
    const score_item *const first = &list->items[list->next];
    size_t count = 1;
    while (list->next + count < list->count)
    {
        const score_item *const other = &first[count];
        const bool is_alike =
            other->kind == first->kind || (is_attribute(other->kind) && is_attribute(first->kind));
        if (!is_alike || other->measure != first->measure ||
            tb_fraction_compare(other->offset, first->offset) != 0)
        {
            break;
        }
        count++;
    }
    return first->kind == ITEM_CHORD ? 1 : count;
}

/* Write the next things of the measure, those that are written together. */
static void write_items(tb_mx_writer *writer, item_list *list)
{
    const score_item *const first = &list->items[list->next];
    const size_t count = count_together(list);
    size_t *const marks =
        (size_t *)tb_arena_calloc(writer->arena, count, sizeof(size_t), TB_ALIGN_OF(size_t));
    for (size_t index = 0; index < count; index++)
    {
        marks[index] = first[index].index;
    }
    list->next += count;
    switch (first->kind)
    {
    case ITEM_LEFT:
        tb_mx_write_barline(writer, marks, count, TB_MX_MARK_LEFT);
        break;
    case ITEM_MIDDLE:
        tb_mx_write_barline(writer, marks, count, TB_MX_MARK_MIDDLE);
        break;
    case ITEM_RIGHT:
        tb_mx_write_barline(writer, marks, count, TB_MX_MARK_RIGHT);
        break;
    case ITEM_CHORD:
        tb_mx_write_harmony(writer, first->index);
        break;
    case ITEM_MARK:
        tb_mx_write_directions(writer, marks, count);
        break;
    case ITEM_KEY:
    case ITEM_TIME:
    case ITEM_CLEF:
    case ITEM_TRANSPOSITION:
    case ITEM_STYLE:
        write_attributes(writer, first, count, false);
        break;
    }
}

/* Whether the next thing is of the measure and no later than a time in it. */
static bool is_due(const tb_mx_writer *writer, const item_list *list, const tb_fraction *until)
{
    const score_item *const next = &list->items[list->next];
    return list->next < list->count && next->measure == writer->measure &&
           next->kind != ITEM_RIGHT &&
           (until == NULL || tb_fraction_compare(next->offset, *until) <= 0);
}

static void write_items_until(tb_mx_writer *writer, item_list *list, const tb_fraction *until)
{
    while (is_due(writer, list, until))
    {
        move_to(writer, list->items[list->next].offset);
        write_items(writer, list);
    }
}

/* Begin the first measure of a part, which says what its times are counted in. */
static void begin_part(tb_mx_writer *writer, item_list *list)
{
    const tb_fraction zero = TB_FRACTION_ZERO;
    size_t count = 0;
    while (is_due(writer, list, &zero) && list->items[list->next].kind == ITEM_LEFT)
    {
        write_items(writer, list);
    }
    if (is_due(writer, list, &zero) && is_attribute(list->items[list->next].kind))
    {
        count = count_together(list);
    }
    write_attributes(writer, &list->items[list->next], count, true);
    list->next += count;
}

/* The notes of a part, and how far they and what is at them are written. */
typedef struct note_list
{
    const tb_mx_attached *attached;
    size_t attached_count;
    size_t *first_attached; /* For each note. */
    size_t next;
} note_list;

static tb_text voice_of(const tb_musicxml_note *note)
{
    return note->voice.length > 0 ? note->voice : TB_TEXT("1");
}

/* Whether a note of a measure is still to be written, and in which voice. */
static bool is_left(const tb_mx_writer *writer, const note_list *notes, const bool *is_written,
                    size_t index, tb_text voice, bool is_of_voice)
{
    return !is_written[index - notes->next] &&
           tb_text_equal(voice_of(&writer->part->notes[index]), voice) == is_of_voice;
}

/* A voice with a note that is before one of another voice at the same time, by its first note still
 * to be written; or `first` where there is none. */
static size_t find_earlier_voice(const tb_mx_writer *writer, const note_list *notes,
                                 const bool *is_written, size_t first, size_t end)
{
    const tb_musicxml_note *const all = writer->part->notes;
    const tb_text voice = voice_of(&all[first]);
    for (size_t index = first; index < end; index++)
    {
        for (size_t before = index;
             before > first && is_left(writer, notes, is_written, index, voice, true) &&
             tb_fraction_compare(tb_mx_sane(all[before - 1].onset), tb_mx_sane(all[index].onset)) ==
                 0;
             before--)
        {
            if (is_left(writer, notes, is_written, before - 1, voice, false))
            {
                return before - 1;
            }
        }
    }
    return first;
}

/* The voice to write next: the one that begins first, unless notes of another are before its own
 * at the same time. So a score that is read, written and read again has its notes in one order. */
static size_t choose_voice(const tb_mx_writer *writer, const note_list *notes,
                           const bool *is_written, size_t first, size_t end)
{
    size_t chosen = first;
    for (size_t turn = 0; turn < MOST_VOICES; turn++)
    {
        const size_t earlier = find_earlier_voice(writer, notes, is_written, chosen, end);
        if (earlier == chosen)
        {
            return chosen;
        }
        chosen = first;
        while (!is_left(writer, notes, is_written, chosen, voice_of(&writer->part->notes[earlier]),
                        true))
        {
            chosen++;
        }
    }
    /* They go round: no order has all of them. */
    return first;
}

static void write_voice(tb_mx_writer *writer, item_list *items, const note_list *notes,
                        size_t first, size_t end, bool *is_written)
{
    const tb_musicxml_note *const all = writer->part->notes;
    const tb_fraction start = tb_mx_sane(writer->draft->measures[writer->measure].start);
    for (size_t index = first; index < end; index++)
    {
        const tb_musicxml_note *const note = &all[index];
        tb_fraction offset = TB_FRACTION_ZERO;
        if (is_written[index - notes->next] ||
            !tb_text_equal(voice_of(note), voice_of(&all[first])))
        {
            continue;
        }
        (void)tb_fraction_subtract(tb_mx_sane(note->onset), start, &offset);
        if (!note->is_chord)
        {
            write_items_until(writer, items, &offset);
            move_to(writer, offset);
        }
        tb_mx_write_note(writer, index, notes->attached, notes->attached_count,
                         notes->first_attached[index]);
        is_written[index - notes->next] = true;
        if (!note->is_chord && !note->is_grace)
        {
            (void)tb_fraction_add(offset, tb_mx_sane(note->duration), &writer->now);
        }
        writer->reached =
            tb_fraction_compare(writer->now, writer->reached) > 0 ? writer->now : writer->reached;
    }
}

static void write_measure(tb_mx_writer *writer, item_list *items, note_list *notes)
{
    const tb_fraction zero = TB_FRACTION_ZERO;
    const tb_musicxml_draft_part *const part = writer->part;
    const tb_musicxml_measure *const measure = &writer->draft->measures[writer->measure];
    const tb_arena_mark mark = tb_arena_get_mark(writer->arena);
    const tb_fraction length = tb_mx_sane(measure->length);
    char number[TB_MX_NUMBER_SIZE] = {0};
    size_t end = notes->next;
    bool *is_written = NULL;
    while (end < part->note_count && part->notes[end].measure == writer->measure)
    {
        end++;
    }
    is_written = (bool *)tb_arena_calloc(writer->arena, end - notes->next + 1, sizeof(bool),
                                         TB_ALIGN_OF(bool));
    writer->now = zero;
    writer->reached = zero;
    (void)tb_xml_write_begin(writer->xml, TB_TEXT("measure"));
    (void)tb_xml_write_attribute(writer->xml, TB_TEXT("number"),
                                 measure->number.length > 0
                                     ? measure->number
                                     : tb_mx_integer((int64_t)writer->measure + 1, number));
    if (measure->is_implicit)
    {
        (void)tb_xml_write_attribute(writer->xml, TB_TEXT("implicit"), TB_TEXT("yes"));
    }
    if (writer->measure == 0)
    {
        begin_part(writer, items);
    }
    for (size_t index = notes->next; index < end; index++)
    {
        while (!is_written[index - notes->next])
        {
            /* Each voice from its beginning; what is not notes goes with the first. */
            write_voice(writer, items, notes, choose_voice(writer, notes, is_written, index, end),
                        end, is_written);
            write_items_until(writer, items, NULL);
        }
    }
    write_items_until(writer, items, NULL);
    if (tb_fraction_compare(writer->reached, length) < 0)
    {
        move_to(writer, length);
    }
    while (items->next < items->count && items->items[items->next].measure == writer->measure)
    {
        write_items(writer, items);
    }
    (void)tb_xml_write_end(writer->xml);
    notes->next = end;
    tb_arena_rewind(writer->arena, mark);
}

/* ---------------------------------------------------------------------------
 * A part.
 * ------------------------------------------------------------------------- */

static int64_t divisor_of(int64_t one, int64_t other)
{
    while (other != 0)
    {
        const int64_t rest = one % other;
        one = other;
        other = rest;
    }
    return one;
}

/* Divide a quarter note so that a time is a whole number of divisions. */
static bool divide_for(tb_mx_writer *writer, tb_fraction time)
{
    const int64_t denominator = tb_mx_sane(time).denominator;
    const int64_t now = writer->divisions.numerator;
    const int64_t more = denominator / divisor_of(now, denominator);
    if (now > INT64_MAX / more)
    {
        return false;
    }
    writer->divisions.numerator = now * more;
    return true;
}

static bool divide_for_items(tb_mx_writer *writer, const item_list *list)
{
    bool is_held = true;
    for (size_t index = 0; index < list->count && is_held; index++)
    {
        is_held = divide_for(writer, list->items[index].offset);
    }
    return is_held;
}

/* Find what a part's times are counted in, and how many staves it has. False where no number
 * holds all of its times. */
static bool measure_part(tb_mx_writer *writer, const item_list *list)
{
    const tb_musicxml_draft_part *const part = writer->part;
    bool is_held = divide_for_items(writer, list);
    for (size_t index = 0; index < part->note_count && is_held; index++)
    {
        const tb_musicxml_note *const note = &part->notes[index];
        const tb_fraction start = tb_mx_sane(writer->draft->measures[note->measure].start);
        tb_fraction offset = TB_FRACTION_ZERO;
        is_held = tb_fraction_subtract(tb_mx_sane(note->onset), start, &offset) &&
                  divide_for(writer, offset) && divide_for(writer, note->duration);
        writer->staves = note->staff > writer->staves ? note->staff : writer->staves;
    }
    for (size_t index = 0; index < part->clef_count; index++)
    {
        const uint32_t staff = part->clefs[index].place.staff;
        writer->staves = staff > writer->staves ? staff : writer->staves;
    }
    for (size_t index = 0; index < writer->draft->measure_count && is_held; index++)
    {
        is_held = divide_for(writer, writer->draft->measures[index].length);
    }
    return is_held;
}

static bool write_part(tb_mx_writer *writer, size_t index)
{
    const tb_arena_mark mark = tb_arena_get_mark(writer->arena);
    item_list items = TB_ZERO;
    note_list notes = TB_ZERO;
    size_t at = 0;
    writer->part = &writer->draft->parts[index];
    writer->divisions = tb_mx_sane(TB_LITERAL(tb_fraction){1, 1});
    writer->staves = 1;
    writer->measure = 0;
    items = list_items(writer);
    if (!measure_part(writer, &items))
    {
        return false;
    }
    notes.attached = tb_mx_attach(writer, &notes.attached_count);
    notes.first_attached = (size_t *)tb_arena_calloc(writer->arena, writer->part->note_count + 1,
                                                     sizeof(size_t), TB_ALIGN_OF(size_t));
    for (size_t note = 0; note < writer->part->note_count; note++)
    {
        at = tb_mx_find_attached(notes.attached, notes.attached_count, at, note);
        notes.first_attached[note] = at;
    }
    (void)tb_xml_write_begin(writer->xml, TB_TEXT("part"));
    (void)tb_xml_write_attribute(writer->xml, TB_TEXT("id"), tb_mx_part_id(writer, index));
    for (; writer->measure < writer->draft->measure_count; writer->measure++)
    {
        write_measure(writer, &items, &notes);
    }
    (void)tb_xml_write_end(writer->xml);
    tb_arena_rewind(writer->arena, mark);
    return true;
}

/* ---------------------------------------------------------------------------
 * A draft.
 * ------------------------------------------------------------------------- */

static bool refuse(tb_musicxml_error *error, tb_musicxml_result result, tb_text part,
                   const char *reason)
{
    *error = TB_LITERAL(tb_musicxml_error){
        .result = result, .fault = TB_MUSICXML_FAULT_POSITION, .reason = reason};
    tb_mx_copy(error->part, sizeof(error->part), part);
    return false;
}

static bool is_in_order(const tb_musicxml_draft *draft, const tb_musicxml_draft_part *part,
                        tb_musicxml_error *error)
{
    for (size_t index = 0; index < part->note_count; index++)
    {
        const tb_musicxml_note *const note = &part->notes[index];
        const bool is_before = index > 0 && note->measure < part->notes[index - 1].measure;
        if (note->measure >= draft->measure_count || is_before)
        {
            return refuse(error, TB_MUSICXML_INVALID, part->name,
                          "the notes are not in the order of the score's measures");
        }
        if (tb_fraction_compare(tb_mx_sane(note->onset),
                                tb_mx_sane(draft->measures[note->measure].start)) < 0)
        {
            return refuse(error, TB_MUSICXML_INVALID, part->name,
                          "a note begins before its measure does");
        }
    }
    return true;
}

/* Whether each thing of one kind has a measure, and begins in it. */
static bool are_placed(const tb_musicxml_draft *draft, const void *items, size_t count, size_t size)
{
    for (size_t index = 0; index < count; index++)
    {
        /* Each kind begins with its place. */
        const tb_musicxml_place *const place =
            (const tb_musicxml_place *)((const unsigned char *)items + index * size);
        if (place->measure >= draft->measure_count ||
            tb_fraction_compare(tb_mx_sane(place->onset),
                                tb_mx_sane(draft->measures[place->measure].start)) < 0)
        {
            return false;
        }
    }
    return true;
}

static bool is_part_placed(const tb_musicxml_draft *draft, const tb_musicxml_draft_part *part,
                           tb_musicxml_error *error)
{
    if (!are_placed(draft, part->keys, part->key_count, sizeof(tb_musicxml_key)) ||
        !are_placed(draft, part->times, part->time_count, sizeof(tb_musicxml_time)) ||
        !are_placed(draft, part->clefs, part->clef_count, sizeof(tb_musicxml_clef)) ||
        !are_placed(draft, part->transpositions, part->transposition_count,
                    sizeof(tb_musicxml_transposition)) ||
        !are_placed(draft, part->chords, part->chord_count, sizeof(tb_musicxml_chord)) ||
        !are_placed(draft, part->marks, part->mark_count, sizeof(tb_musicxml_mark)))
    {
        return refuse(error, TB_MUSICXML_INVALID, part->name,
                      "a change or a mark is in no measure, or begins before its measure does");
    }
    for (size_t index = 0; index < part->time_count; index++)
    {
        if (part->times[index].fraction_count > 1 &&
            (draft->source == NULL || part->times[index].place.node == TB_XML_NO_NODE))
        {
            return refuse(error, TB_MUSICXML_INVALID, part->name,
                          "a time signature of several fractions needs its element in the source");
        }
    }
    return true;
}

/* Whether everything of a draft is where it can be written. What is written is checked after. */
static bool is_draft(const tb_musicxml_draft *draft, tb_musicxml_error *error)
{
    tb_fraction end = TB_FRACTION_ZERO;
    if (draft->part_count == 0 || draft->measure_count == 0)
    {
        return refuse(error, TB_MUSICXML_INVALID, TB_TEXT(""), "a score has a part and a measure");
    }
    for (size_t index = 0; index < draft->measure_count; index++)
    {
        const tb_musicxml_measure *const measure = &draft->measures[index];
        if (tb_fraction_compare(tb_mx_sane(measure->start), end) != 0)
        {
            return refuse(error, TB_MUSICXML_INVALID, TB_TEXT(""),
                          "a measure does not start where the one before it ends");
        }
        if (!tb_fraction_add(end, tb_mx_sane(measure->length), &end))
        {
            return refuse(error, TB_MUSICXML_TOO_LARGE, TB_TEXT(""),
                          "the score is longer than can be counted");
        }
    }
    for (size_t index = 0; index < draft->part_count; index++)
    {
        if (!is_in_order(draft, &draft->parts[index], error) ||
            !is_part_placed(draft, &draft->parts[index], error))
        {
            return false;
        }
    }
    return true;
}

static bool write_score(tb_mx_writer *writer, tb_musicxml_error *error)
{
    const tb_xml_doctype doctype = {
        .name = TB_TEXT("score-partwise"),
        .public_id = TB_TEXT("-//Recordare//DTD MusicXML 4.0 Partwise//EN"),
        .system_id = TB_TEXT("http://www.musicxml.org/dtds/partwise.dtd")};
    (void)tb_xml_write_declaration(writer->xml);
    (void)tb_xml_write_doctype(writer->xml, &doctype);
    (void)tb_xml_write_begin(writer->xml, TB_TEXT("score-partwise"));
    (void)tb_xml_write_attribute(writer->xml, TB_TEXT("version"), TB_TEXT("4.0"));
    tb_mx_write_header(writer);
    for (size_t part = 0; part < writer->draft->part_count; part++)
    {
        if (!write_part(writer, part))
        {
            return refuse(error, TB_MUSICXML_TOO_LARGE, writer->draft->parts[part].name,
                          "no count of divisions holds every time of the part");
        }
    }
    (void)tb_xml_write_end(writer->xml);
    if (tb_xml_writer_finish(writer->xml) != TB_XML_OK)
    {
        return refuse(error, TB_MUSICXML_INVALID, TB_TEXT(""),
                      "a text of the draft has what XML cannot hold");
    }
    return true;
}

tb_musicxml_result tb_musicxml_write_draft(const tb_musicxml_draft *draft, tb_musicxml_file file,
                                           tb_stream *sink, tb_musicxml_error *error)
{
    tb_musicxml_error found = TB_ZERO;
    tb_stream buffer = TB_ZERO;
    tb_mx_writer writer = TB_ZERO;
    const tb_musicxml_score *score = NULL;
    TB_ASSERT(draft != NULL && sink != NULL);
    found.reason = "";
    writer.draft = draft;
    writer.source = draft->source;
    writer.arena = tb_arena_create(0);
    tb_stream_open_buffer(NULL, &buffer);
    if (tb_xml_writer_create(&buffer, TB_XML_INDENTED, NULL, &writer.xml) != TB_XML_OK)
    {
        found.result = TB_MUSICXML_NO_MEMORY;
        goto cleanup;
    }
    if (is_draft(draft, &found) && write_score(&writer, &found))
    {
        const tb_text text = text_in(&buffer);
        found.result =
            tb_musicxml_read(text.bytes, text.length, NULL, writer.arena, &score, &found);
        if (found.result == TB_MUSICXML_OK)
        {
            found.result = pass_on(text, file, sink);
        }
    }
cleanup:
    tb_xml_writer_destroy(writer.xml);
    (void)tb_stream_close(&buffer);
    tb_arena_destroy(writer.arena);
    if (error != NULL)
    {
        *error = found;
    }
    return found.result;
}
