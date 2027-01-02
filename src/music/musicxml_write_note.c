/* Writing a note: its elements in the order that the schema has them, and what is at it. */
#include "musicxml_writer.h"

#include "badger/language.h"

typedef enum attached_kind
{
    ATTACHED_SLUR,
    ATTACHED_TUPLET,
    ATTACHED_SIGN,
    ATTACHED_LYRIC
} attached_kind;

/* Of a slur or a tuplet: which end, in the order that they are written in at one note. What began
 * before ends before others begin, and what begins at the note it ends at ends last. */
typedef enum attached_end
{
    END_OF_EARLIER,
    BEGINNING,
    END_OF_SAME
} attached_end;

struct tb_mx_attached
{
    size_t note;
    attached_kind kind; /* In this order at one note. */
    attached_end end;
    size_t index; /* Among the part's of its kind. */
};

/* ---------------------------------------------------------------------------
 * What is at which note.
 * ------------------------------------------------------------------------- */

static int compare_attached(const void *left, const void *right, void *context)
{
    const tb_mx_attached *const one = (const tb_mx_attached *)left;
    const tb_mx_attached *const other = (const tb_mx_attached *)right;
    (void)context;
    if (one->note != other->note)
    {
        return one->note < other->note ? -1 : 1;
    }
    if (one->kind != other->kind)
    {
        return one->kind < other->kind ? -1 : 1;
    }
    if (one->end != other->end)
    {
        return one->end < other->end ? -1 : 1;
    }
    return (int)(one->index > other->index) - (int)(one->index < other->index);
}

static void attach(tb_mx_attached *list, size_t *count, const tb_mx_attached *item)
{
    /* A span without one of its ends is attached to no note there. */
    if (item->note != TB_MUSICXML_NO_NOTE)
    {
        list[*count] = *item;
        (*count)++;
    }
}

static void attach_spans(tb_mx_attached *list, size_t *count, attached_kind kind,
                         const tb_musicxml_span *spans, size_t span_count)
{
    for (size_t index = 0; index < span_count; index++)
    {
        const tb_musicxml_span *const span = &spans[index];
        const tb_mx_attached first = {
            .note = span->first_note, .kind = kind, .end = BEGINNING, .index = index};
        const tb_mx_attached last = {.note = span->last_note,
                                     .kind = kind,
                                     .end = span->first_note == span->last_note ? END_OF_SAME
                                                                                : END_OF_EARLIER,
                                     .index = index};
        attach(list, count, &first);
        attach(list, count, &last);
    }
}

tb_mx_attached *tb_mx_attach(tb_mx_writer *writer, size_t *count)
{
    const tb_musicxml_draft_part *const part = writer->part;
    tb_mx_attached *const list = (tb_mx_attached *)tb_arena_calloc(
        writer->arena,
        2 * (part->slur_count + part->tuplet_count) + part->sign_count + part->lyric_count + 1,
        sizeof(tb_mx_attached), TB_ALIGN_OF(tb_mx_attached));
    *count = 0;
    attach_spans(list, count, ATTACHED_SLUR, part->slurs, part->slur_count);
    attach_spans(list, count, ATTACHED_TUPLET, part->tuplets, part->tuplet_count);
    for (size_t index = 0; index < part->sign_count; index++)
    {
        const tb_mx_attached sign = {
            .note = part->signs[index].note, .kind = ATTACHED_SIGN, .index = index};
        attach(list, count, &sign);
    }
    for (size_t index = 0; index < part->lyric_count; index++)
    {
        const tb_mx_attached lyric = {
            .note = part->lyrics[index].note, .kind = ATTACHED_LYRIC, .index = index};
        attach(list, count, &lyric);
    }
    tb_sort(list, *count, sizeof(*list), compare_attached, NULL);
    return list;
}

size_t tb_mx_find_attached(const tb_mx_attached *attached, size_t count, size_t at, size_t note)
{
    while (at < count && attached[at].note < note)
    {
        at++;
    }
    return at;
}

/* ---------------------------------------------------------------------------
 * The note itself.
 * ------------------------------------------------------------------------- */

static void write_pitch(tb_mx_writer *writer, const tb_musicxml_note *note)
{
    const bool is_pitched = note->kind == TB_MUSICXML_PITCHED;
    const tb_mx_said said[] = {{"measure", note->kind == TB_MUSICXML_REST && note->is_measure_rest
                                               ? TB_TEXT("yes")
                                               : TB_TEXT("")}};
    const tb_text name = is_pitched                            ? TB_TEXT("pitch")
                         : note->kind == TB_MUSICXML_UNPITCHED ? TB_TEXT("unpitched")
                                                               : TB_TEXT("rest");
    tb_mx_begin_like(writer, name, TB_XML_NO_NODE, said, 1);
    if (note->step != '\0')
    {
        tb_mx_put_text(writer, is_pitched ? "step" : "display-step", tb_text_make(&note->step, 1));
        if (is_pitched && tb_mx_sane(note->alter).numerator != 0)
        {
            tb_mx_put_decimal(writer, "alter", note->alter);
        }
        tb_mx_put_integer(writer, is_pitched ? "octave" : "display-octave", note->octave);
    }
    (void)tb_xml_write_end(writer->xml);
}

static void write_tie(tb_mx_writer *writer, const char *name, tb_text type, tb_text times)
{
    (void)tb_xml_write_begin(writer->xml, tb_text_from_cstr(name));
    (void)tb_xml_write_attribute(writer->xml, TB_TEXT("type"), type);
    if (times.length > 0)
    {
        (void)tb_xml_write_attribute(writer->xml, TB_TEXT("time-only"), times);
    }
    (void)tb_xml_write_end(writer->xml);
}

static void write_ties(tb_mx_writer *writer, const tb_musicxml_note *note, bool is_drawn)
{
    const char *const name = is_drawn ? "tied" : "tie";
    const tb_text all = TB_TEXT("");
    if (note->ends_tie)
    {
        write_tie(writer, name, TB_TEXT("stop"), is_drawn ? all : note->end_tie_times);
    }
    if (note->begins_tie)
    {
        write_tie(writer, name, TB_TEXT("start"), is_drawn ? all : note->begin_tie_times);
    }
}

static void write_instrument(tb_mx_writer *writer, const tb_musicxml_note *note)
{
    const size_t part = (size_t)(writer->part - writer->draft->parts);
    if (writer->part->instrument_count > 1 && note->instrument < writer->part->instrument_count)
    {
        (void)tb_xml_write_begin(writer->xml, TB_TEXT("instrument"));
        (void)tb_xml_write_attribute(writer->xml, TB_TEXT("id"),
                                     tb_mx_instrument_id(writer, part, note->instrument));
        (void)tb_xml_write_end(writer->xml);
    }
}

/* What a note is drawn as. One that a program made and says nothing of is drawn as it lasts. */
static tb_musicxml_note_type type_of(const tb_musicxml_note *note, uint32_t *dots)
{
    const tb_fraction ratio = {note->normal_notes > 0 ? note->normal_notes : 1,
                               note->actual_notes > 0 ? note->actual_notes : 1};
    *dots = note->dots;
    if (note->type != TB_MUSICXML_TYPE_NONE || note->node != TB_XML_NO_NODE || note->is_grace ||
        note->is_measure_rest)
    {
        return note->type;
    }
    for (uint32_t type = TB_MUSICXML_TYPE_1024TH; type <= TB_MUSICXML_TYPE_MAXIMA; type++)
    {
        for (uint32_t count = 0; count <= 2; count++)
        {
            tb_fraction length = TB_FRACTION_ZERO;
            if (tb_musicxml_written_length((tb_musicxml_note_type)type, count, &length) &&
                tb_fraction_multiply(length, ratio, &length) &&
                tb_fraction_compare(length, tb_mx_sane(note->duration)) == 0)
            {
                *dots = count;
                return (tb_musicxml_note_type)type;
            }
        }
    }
    return TB_MUSICXML_TYPE_NONE;
}

static void write_ratio(tb_mx_writer *writer, const tb_musicxml_note *note)
{
    const tb_xml_node node = tb_mx_source_child(writer, note->node, "time-modification");
    if (note->actual_notes == note->normal_notes || note->actual_notes == 0 ||
        note->normal_notes == 0)
    {
        return;
    }
    (void)tb_xml_write_begin(writer->xml, TB_TEXT("time-modification"));
    tb_mx_put_integer(writer, "actual-notes", note->actual_notes);
    tb_mx_put_integer(writer, "normal-notes", note->normal_notes);
    tb_mx_copy_children(writer, node, "normal-type");
    tb_mx_copy_children(writer, node, "normal-dot");
    (void)tb_xml_write_end(writer->xml);
}

/* Write an element with the text of a field, and what else the source says of it. */
static void write_field(tb_mx_writer *writer, const tb_musicxml_note *note, const char *name,
                        tb_text text)
{
    if (text.length > 0)
    {
        tb_mx_put_like(writer, tb_text_from_cstr(name),
                       tb_mx_source_child(writer, note->node, name), NULL, 0, text);
    }
}

/* ---------------------------------------------------------------------------
 * Notations.
 * ------------------------------------------------------------------------- */

/* Where the notations of a note are: which element is open, and which within it. */
typedef struct notations
{
    bool is_open;
    tb_text container; /* As `articulations`; empty for none. */
} notations;

static void open_in(tb_mx_writer *writer, notations *at, tb_text container)
{
    if (!at->is_open)
    {
        (void)tb_xml_write_begin(writer->xml, TB_TEXT("notations"));
        at->is_open = true;
    }
    if (tb_text_equal(at->container, container))
    {
        return;
    }
    if (at->container.length > 0)
    {
        (void)tb_xml_write_end(writer->xml);
    }
    if (container.length > 0)
    {
        (void)tb_xml_write_begin(writer->xml, container);
    }
    at->container = container;
}

static void close_notations(tb_mx_writer *writer, notations *at)
{
    if (at->is_open)
    {
        open_in(writer, at, TB_TEXT(""));
        (void)tb_xml_write_end(writer->xml);
    }
}

static tb_text container_of(const notations *at, tb_musicxml_sign_family family)
{
    switch (family)
    {
    case TB_MUSICXML_SIGN_ARTICULATION:
        return TB_TEXT("articulations");
    case TB_MUSICXML_SIGN_ORNAMENT:
        return TB_TEXT("ornaments");
    case TB_MUSICXML_SIGN_TECHNIQUE:
        return TB_TEXT("technical");
    case TB_MUSICXML_SIGN_DYNAMICS:
        return TB_TEXT("dynamics");
    case TB_MUSICXML_SIGN_ACCIDENTAL:
        /* Of the ornament before it, or of the note. */
        return tb_text_equal(at->container, TB_TEXT("ornaments")) ? at->container : TB_TEXT("");
    case TB_MUSICXML_SIGN_ARPEGGIO:
    case TB_MUSICXML_SIGN_GLIDE:
    case TB_MUSICXML_SIGN_FERMATA:
    case TB_MUSICXML_SIGN_OTHER:
        break;
    }
    return TB_TEXT("");
}

/* The `type` of a tremolo. */
static tb_text tremolo_type(tb_musicxml_tremolo tremolo)
{
    switch (tremolo)
    {
    case TB_MUSICXML_TREMOLO_START:
        return TB_TEXT("start");
    case TB_MUSICXML_TREMOLO_STOP:
        return TB_TEXT("stop");
    case TB_MUSICXML_TREMOLO_UNMEASURED:
        return TB_TEXT("unmeasured");
    case TB_MUSICXML_TREMOLO_NONE:
    case TB_MUSICXML_TREMOLO_SINGLE:
        break;
    }
    return TB_TEXT("single");
}

static void write_sign(tb_mx_writer *writer, notations *at, const tb_musicxml_sign *sign)
{
    const tb_xml_node node = tb_mx_source_node(writer, sign->node, sign->name);
    char number[TB_MX_NUMBER_SIZE] = {0};
    const bool is_tremolo = tb_text_equal(sign->name, TB_TEXT("tremolo"));
    const tb_musicxml_tremolo tremolo = writer->part->notes[sign->note].tremolo;
    /* A single one is what is meant without a type. */
    const bool is_usual = tremolo == TB_MUSICXML_TREMOLO_SINGLE &&
                          tb_mx_source_attribute(writer, node, "type").length == 0;
    const tb_mx_said said[] = {
        {"number", sign->number > 1 ? tb_mx_integer(sign->number, number) : TB_TEXT("")},
        {"type", !is_tremolo ? tb_mx_end_type(writer, node, sign->end)
                 : is_usual  ? TB_TEXT("")
                             : tremolo_type(tremolo)},
    };
    open_in(writer, at, container_of(at, sign->family));
    /* A type that is no end, as `top`, is the source's to say. */
    tb_mx_put_like(writer, sign->name, node, said,
                   sign->end == TB_MUSICXML_END_NONE && !is_tremolo ? 1 : 2, sign->text);
}

static void write_span(tb_mx_writer *writer, notations *at, const char *name,
                       const tb_musicxml_span *span, tb_text type)
{
    const tb_text element = tb_text_from_cstr(name);
    tb_xml_node node = tb_mx_source_node(writer, span->node, element);
    char number[TB_MX_NUMBER_SIZE] = {0};
    const tb_mx_said said[] = {
        {"type", type},
        {"number", tb_mx_integer(span->number > 0 ? span->number : 1, number)},
    };
    if (!tb_text_equal(tb_mx_source_attribute(writer, node, "type"), type))
    {
        /* The node is that of the other end. */
        node = TB_XML_NO_NODE;
    }
    open_in(writer, at, TB_TEXT(""));
    tb_mx_put_like(writer, element, node, said, 2, TB_TEXT(""));
}

static void write_attached(tb_mx_writer *writer, notations *at, const tb_mx_attached *of)
{
    const tb_musicxml_draft_part *const part = writer->part;
    const tb_text type = of->end == BEGINNING ? TB_TEXT("start") : TB_TEXT("stop");
    switch (of->kind)
    {
    case ATTACHED_SLUR:
        write_span(writer, at, "slur", &part->slurs[of->index], type);
        break;
    case ATTACHED_TUPLET:
        write_span(writer, at, "tuplet", &part->tuplets[of->index], type);
        break;
    case ATTACHED_SIGN:
        write_sign(writer, at, &part->signs[of->index]);
        break;
    case ATTACHED_LYRIC:
        break;
    }
}

static void write_tremolo(tb_mx_writer *writer, notations *at, const tb_musicxml_note *note)
{
    char marks[TB_MX_NUMBER_SIZE] = {0};
    open_in(writer, at, TB_TEXT("ornaments"));
    (void)tb_xml_write_begin(writer->xml, TB_TEXT("tremolo"));
    (void)tb_xml_write_attribute(writer->xml, TB_TEXT("type"), tremolo_type(note->tremolo));
    (void)tb_xml_write_text(writer->xml, tb_mx_integer(note->tremolo_marks, marks));
    (void)tb_xml_write_end(writer->xml);
}

/* Write all that is drawn at a note but its words. */
static void write_notations(tb_mx_writer *writer, const tb_musicxml_note *note,
                            const tb_mx_attached *attached, size_t count)
{
    notations at = TB_ZERO;
    bool has_tremolo = false;
    bool has_fermata = false;
    if (note->begins_tie || note->ends_tie)
    {
        open_in(writer, &at, TB_TEXT(""));
        write_ties(writer, note, true);
    }
    for (size_t index = 0; index < count && attached[index].kind != ATTACHED_LYRIC; index++)
    {
        if (attached[index].kind == ATTACHED_SIGN)
        {
            const tb_musicxml_sign *const sign = &writer->part->signs[attached[index].index];
            has_tremolo = has_tremolo || tb_text_equal(sign->name, TB_TEXT("tremolo"));
            has_fermata = has_fermata || sign->family == TB_MUSICXML_SIGN_FERMATA;
        }
        write_attached(writer, &at, &attached[index]);
    }
    if (note->tremolo != TB_MUSICXML_TREMOLO_NONE && !has_tremolo)
    {
        write_tremolo(writer, &at, note);
    }
    if (note->has_fermata && !has_fermata)
    {
        open_in(writer, &at, TB_TEXT(""));
        (void)tb_xml_write_element(writer->xml, TB_TEXT("fermata"), TB_TEXT(""));
    }
    close_notations(writer, &at);
}

/* ---------------------------------------------------------------------------
 * Lyrics.
 * ------------------------------------------------------------------------- */

static tb_text syllabic_of(tb_musicxml_syllable syllable)
{
    switch (syllable)
    {
    case TB_MUSICXML_SYLLABLE_BEGIN:
        return TB_TEXT("begin");
    case TB_MUSICXML_SYLLABLE_MIDDLE:
        return TB_TEXT("middle");
    case TB_MUSICXML_SYLLABLE_END:
        return TB_TEXT("end");
    case TB_MUSICXML_SYLLABLE_SINGLE:
        break;
    }
    return TB_TEXT("single");
}

static void write_sung(tb_mx_writer *writer, const tb_musicxml_lyric *lyric)
{
    switch (lyric->kind)
    {
    case TB_MUSICXML_LYRIC_TEXT:
        if (lyric->is_elided)
        {
            (void)tb_xml_write_element(writer->xml, TB_TEXT("elision"), TB_TEXT(""));
        }
        if (!lyric->is_same_syllable)
        {
            tb_mx_put_text(writer, "syllabic", syllabic_of(lyric->syllable));
        }
        (void)tb_xml_write_element(writer->xml, TB_TEXT("text"), lyric->text);
        if (lyric->has_line)
        {
            (void)tb_xml_write_element(writer->xml, TB_TEXT("extend"), TB_TEXT(""));
        }
        break;
    case TB_MUSICXML_LYRIC_LINE:
        (void)tb_xml_write_begin(writer->xml, TB_TEXT("extend"));
        if (lyric->line_end != TB_MUSICXML_END_NONE)
        {
            (void)tb_xml_write_attribute(writer->xml, TB_TEXT("type"),
                                         tb_mx_end_type(writer, TB_XML_NO_NODE, lyric->line_end));
        }
        (void)tb_xml_write_end(writer->xml);
        break;
    case TB_MUSICXML_LYRIC_LAUGHING:
        (void)tb_xml_write_element(writer->xml, TB_TEXT("laughing"), TB_TEXT(""));
        break;
    case TB_MUSICXML_LYRIC_HUMMING:
        (void)tb_xml_write_element(writer->xml, TB_TEXT("humming"), TB_TEXT(""));
        break;
    }
}

/* Write the lyrics of a note: an element for each, with those that go on from it. */
static void write_lyrics(tb_mx_writer *writer, const tb_mx_attached *attached, size_t count)
{
    bool is_open = false;
    for (size_t index = 0; index < count; index++)
    {
        const tb_musicxml_lyric *const lyric = &writer->part->lyrics[attached[index].index];
        if (attached[index].kind != ATTACHED_LYRIC)
        {
            continue;
        }
        if (!is_open || (!lyric->is_elided && !lyric->is_same_syllable))
        {
            const tb_mx_said said[] = {
                {"number", lyric->verse.length > 0 ? lyric->verse : TB_TEXT("1")},
                {"name", lyric->name},
                {"time-only", lyric->times},
            };
            if (is_open)
            {
                (void)tb_xml_write_end(writer->xml);
            }
            tb_mx_begin_like(writer, TB_TEXT("lyric"), lyric->node, said, 3);
            is_open = true;
        }
        write_sung(writer, lyric);
    }
    if (is_open)
    {
        (void)tb_xml_write_end(writer->xml);
    }
}

/* ---------------------------------------------------------------------------
 * All of it.
 * ------------------------------------------------------------------------- */

static void write_flag(tb_mx_writer *writer, const tb_musicxml_note *note, const char *name,
                       bool is_said)
{
    if (is_said)
    {
        tb_mx_put_like(writer, tb_text_from_cstr(name),
                       tb_mx_source_child(writer, note->node, name), NULL, 0, TB_TEXT(""));
    }
}

/* What is drawn of a note itself. */
static void write_looks(tb_mx_writer *writer, const tb_musicxml_note *note)
{
    const tb_xml_node head = tb_mx_source_child(writer, note->node, "notehead");
    uint32_t dots = 0;
    const tb_musicxml_note_type type = type_of(note, &dots);
    write_field(writer, note, "type", tb_mx_type_name(type));
    for (uint32_t dot = 0; dot < dots; dot++)
    {
        (void)tb_xml_write_element(writer->xml, TB_TEXT("dot"), TB_TEXT(""));
    }
    write_field(writer, note, "accidental", note->accidental);
    write_ratio(writer, note);
    tb_mx_copy_children(writer, note->node, "stem");
    /* A usual head may be in parentheses, which the source says. */
    write_field(writer, note, "notehead",
                note->notehead.length == 0 && head != TB_XML_NO_NODE ? TB_TEXT("normal")
                                                                     : note->notehead);
    tb_mx_copy_children(writer, note->node, "notehead-text");
    if (writer->staves > 1)
    {
        tb_mx_put_integer(writer, "staff", note->staff > 0 ? note->staff : 1);
    }
    tb_mx_copy_children(writer, note->node, "beam");
}

void tb_mx_write_note(tb_mx_writer *writer, size_t index, const tb_mx_attached *attached,
                      size_t count, size_t first)
{
    const tb_musicxml_note *const note = &writer->part->notes[index];
    const size_t end = tb_mx_find_attached(attached, count, first, index + 1);
    const tb_mx_said said[] = {{"time-only", note->times}};
    tb_mx_begin_like(writer, TB_TEXT("note"), note->node, said, 1);
    write_flag(writer, note, "grace", note->is_grace);
    write_flag(writer, note, "cue", note->is_cue);
    write_flag(writer, note, "chord", note->is_chord);
    write_pitch(writer, note);
    if (!note->is_grace)
    {
        tb_mx_put_duration(writer, note->duration);
    }
    if (!note->is_cue)
    {
        /* A cue is not played, and has only the ties that are drawn. */
        write_ties(writer, note, false);
    }
    write_instrument(writer, note);
    tb_mx_put_text(writer, "voice", note->voice.length > 0 ? note->voice : TB_TEXT("1"));
    write_looks(writer, note);
    write_notations(writer, note, attached + first, end - first);
    write_lyrics(writer, attached + first, end - first);
    (void)tb_xml_write_end(writer->xml);
}
