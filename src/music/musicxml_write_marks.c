/* Writing what is between notes: marks, as directions, sounds, barlines and styles of measures, and
 * chord symbols. */
#include "musicxml_writer.h"

#include "badger/language.h"

/* How many lines and spaces a shift of an octave is, as it is written. */
#define ONE_OCTAVE 8

/* ---------------------------------------------------------------------------
 * Where a mark goes.
 * ------------------------------------------------------------------------- */

tb_mx_mark_place tb_mx_place_of_mark(const tb_musicxml_mark *mark, tb_fraction offset,
                                     tb_fraction length)
{
    const bool is_first = offset.numerator == 0;
    const bool is_last = tb_fraction_compare(offset, length) == 0;
    switch (mark->kind)
    {
    case TB_MUSICXML_MARK_REPEAT_START:
    case TB_MUSICXML_MARK_ENDING_START:
        return is_first ? TB_MX_MARK_LEFT : TB_MX_MARK_MIDDLE;
    case TB_MUSICXML_MARK_REPEAT_END:
    case TB_MUSICXML_MARK_ENDING_END:
        return is_last ? TB_MX_MARK_RIGHT : TB_MX_MARK_MIDDLE;
    case TB_MUSICXML_MARK_FERMATA:
        return is_last ? TB_MX_MARK_RIGHT : is_first ? TB_MX_MARK_LEFT : TB_MX_MARK_MIDDLE;
    case TB_MUSICXML_MARK_MULTIPLE_REST:
    case TB_MUSICXML_MARK_MEASURE_REPEAT_START:
    case TB_MUSICXML_MARK_MEASURE_REPEAT_END:
    case TB_MUSICXML_MARK_BEAT_REPEAT_START:
    case TB_MUSICXML_MARK_BEAT_REPEAT_END:
    case TB_MUSICXML_MARK_SLASHES_START:
    case TB_MUSICXML_MARK_SLASHES_END:
        return TB_MX_MARK_ATTRIBUTES;
    case TB_MUSICXML_MARK_SEGNO:
    case TB_MUSICXML_MARK_CODA:
    case TB_MUSICXML_MARK_TO_CODA:
    case TB_MUSICXML_MARK_DA_CAPO:
    case TB_MUSICXML_MARK_DAL_SEGNO:
    case TB_MUSICXML_MARK_FINE:
    case TB_MUSICXML_MARK_TEMPO:
    case TB_MUSICXML_MARK_SWING:
    case TB_MUSICXML_MARK_METRONOME:
    case TB_MUSICXML_MARK_REHEARSAL:
    case TB_MUSICXML_MARK_WORDS:
    case TB_MUSICXML_MARK_LOUDNESS:
    case TB_MUSICXML_MARK_DYNAMICS:
    case TB_MUSICXML_MARK_WEDGE:
    case TB_MUSICXML_MARK_PEDAL:
    case TB_MUSICXML_MARK_OCTAVE_SHIFT:
    case TB_MUSICXML_MARK_DASHES:
    case TB_MUSICXML_MARK_BRACKET:
    case TB_MUSICXML_MARK_OTHER:
        break;
    }
    return TB_MX_MARK_BETWEEN;
}

/* ---------------------------------------------------------------------------
 * Barlines.
 * ------------------------------------------------------------------------- */

/* What a barline has one of at the most, or a fermata, which it has one of above and below. */
typedef enum bar_part
{
    BAR_FERMATA,
    BAR_ENDING,
    BAR_REPEAT
} bar_part;

static bar_part bar_part_of(const tb_musicxml_mark *mark)
{
    return mark->kind == TB_MUSICXML_MARK_FERMATA ? BAR_FERMATA
           : mark->kind == TB_MUSICXML_MARK_ENDING_START ||
                   mark->kind == TB_MUSICXML_MARK_ENDING_END
               ? BAR_ENDING
               : BAR_REPEAT;
}

/* The `barline` of the source that a mark is of, or none. */
static tb_xml_node barline_of(const tb_mx_writer *writer, const tb_musicxml_mark *mark)
{
    return writer->source == NULL || mark->place.node == TB_XML_NO_NODE
               ? TB_XML_NO_NODE
               : tb_mx_source_node(writer, tb_xml_parent(writer->source, mark->place.node),
                                   TB_TEXT("barline"));
}

/* How the barline is drawn: as the source says, and a repeat's as repeats are. */
static void write_bar_style(tb_mx_writer *writer, const tb_musicxml_mark *first,
                            const tb_musicxml_mark *repeat)
{
    const tb_xml_node barline = barline_of(writer, first);
    if (tb_mx_source_child(writer, barline, "bar-style") != TB_XML_NO_NODE)
    {
        tb_mx_copy_children(writer, barline, "bar-style");
    }
    else if (repeat != NULL)
    {
        tb_mx_put_text(writer, "bar-style",
                       repeat->kind == TB_MUSICXML_MARK_REPEAT_START ? TB_TEXT("heavy-light")
                                                                     : TB_TEXT("light-heavy"));
    }
}

static void write_ending(tb_mx_writer *writer, const tb_musicxml_mark *ending)
{
    const tb_xml_node node = tb_mx_source_node(writer, ending->place.node, TB_TEXT("ending"));
    const bool is_start = ending->kind == TB_MUSICXML_MARK_ENDING_START;
    const tb_text drawn = tb_mx_source_attribute(writer, node, "type");
    const tb_mx_said said[] = {
        /* A space is how the format has an ending of no number. */
        {"number", ending->times.length > 0 ? ending->times : TB_TEXT(" ")},
        {"type", is_start                                       ? TB_TEXT("start")
                 : tb_text_equal(drawn, TB_TEXT("discontinue")) ? drawn
                                                                : TB_TEXT("stop")},
    };
    tb_mx_put_like(writer, TB_TEXT("ending"), node, said, 2, ending->text);
}

static void write_repeat(tb_mx_writer *writer, const tb_musicxml_mark *repeat)
{
    const bool is_end = repeat->kind == TB_MUSICXML_MARK_REPEAT_END;
    const tb_xml_node node = tb_mx_source_node(writer, repeat->place.node, TB_TEXT("repeat"));
    char times[TB_MX_NUMBER_SIZE] = {0};
    const tb_mx_said said[] = {
        {"direction", is_end ? TB_TEXT("backward") : TB_TEXT("forward")},
        {"times", is_end && repeat->count > 0 && repeat->count != 2
                      ? tb_mx_integer(repeat->count, times)
                      : TB_TEXT("")},
        {"after-jump", is_end && repeat->after_jump ? TB_TEXT("yes") : TB_TEXT("")},
    };
    tb_mx_put_like(writer, TB_TEXT("repeat"), node, said, 3, TB_TEXT(""));
}

/* How many marks go into one barline: no more than it has places for, and those that the source has
 * in two stay in two. */
static size_t count_in_barline(const tb_mx_writer *writer, const size_t *marks, size_t count)
{
    const tb_musicxml_mark *const all = writer->part->marks;
    const tb_xml_node barline = barline_of(writer, &all[marks[0]]);
    bool has[BAR_REPEAT + 1] = {false};
    size_t size = 0;
    while (size < count)
    {
        const tb_musicxml_mark *const mark = &all[marks[size]];
        const tb_xml_node other = barline_of(writer, mark);
        const bar_part part = bar_part_of(mark);
        if ((has[part] && part != BAR_FERMATA) ||
            (other != barline && other != TB_XML_NO_NODE && barline != TB_XML_NO_NODE))
        {
            break;
        }
        has[part] = true;
        size++;
    }
    return size;
}

/* Write what a barline has of one part of it. */
static void write_bar_part(tb_mx_writer *writer, const size_t *marks, size_t count, bar_part part)
{
    for (size_t index = 0; index < count; index++)
    {
        const tb_musicxml_mark *const mark = &writer->part->marks[marks[index]];
        if (bar_part_of(mark) != part)
        {
            continue;
        }
        if (part == BAR_FERMATA)
        {
            const tb_text name = TB_TEXT("fermata");
            tb_mx_put_like(writer, name, tb_mx_source_node(writer, mark->place.node, name), NULL, 0,
                           mark->text);
        }
        else if (part == BAR_ENDING)
        {
            write_ending(writer, mark);
        }
        else
        {
            write_repeat(writer, mark);
        }
    }
}

static void write_one_barline(tb_mx_writer *writer, const size_t *marks, size_t count,
                              tb_mx_mark_place place)
{
    const tb_musicxml_mark *repeat = NULL;
    for (size_t index = 0; index < count; index++)
    {
        const tb_musicxml_mark *const mark = &writer->part->marks[marks[index]];
        repeat = bar_part_of(mark) == BAR_REPEAT ? mark : repeat;
    }
    (void)tb_xml_write_begin(writer->xml, TB_TEXT("barline"));
    (void)tb_xml_write_attribute(writer->xml, TB_TEXT("location"),
                                 place == TB_MX_MARK_LEFT     ? TB_TEXT("left")
                                 : place == TB_MX_MARK_MIDDLE ? TB_TEXT("middle")
                                                              : TB_TEXT("right"));
    write_bar_style(writer, &writer->part->marks[marks[0]], repeat);
    write_bar_part(writer, marks, count, BAR_FERMATA);
    write_bar_part(writer, marks, count, BAR_ENDING);
    write_bar_part(writer, marks, count, BAR_REPEAT);
    (void)tb_xml_write_end(writer->xml);
}

void tb_mx_write_barline(tb_mx_writer *writer, const size_t *marks, size_t count,
                         tb_mx_mark_place place)
{
    size_t first = 0;
    while (first < count)
    {
        const size_t size = count_in_barline(writer, marks + first, count - first);
        write_one_barline(writer, marks + first, size, place);
        first += size;
    }
}

/* ---------------------------------------------------------------------------
 * Styles of measures.
 * ------------------------------------------------------------------------- */

void tb_mx_write_style(tb_mx_writer *writer, const tb_musicxml_mark *mark)
{
    const bool is_end = mark->kind == TB_MUSICXML_MARK_MEASURE_REPEAT_END ||
                        mark->kind == TB_MUSICXML_MARK_BEAT_REPEAT_END ||
                        mark->kind == TB_MUSICXML_MARK_SLASHES_END;
    const bool is_beat = mark->kind == TB_MUSICXML_MARK_BEAT_REPEAT_START ||
                         mark->kind == TB_MUSICXML_MARK_BEAT_REPEAT_END;
    const bool is_measure = mark->kind == TB_MUSICXML_MARK_MEASURE_REPEAT_START ||
                            mark->kind == TB_MUSICXML_MARK_MEASURE_REPEAT_END;
    const bool is_rest = mark->kind == TB_MUSICXML_MARK_MULTIPLE_REST;
    const tb_text name = is_rest      ? TB_TEXT("multiple-rest")
                         : is_measure ? TB_TEXT("measure-repeat")
                         : is_beat    ? TB_TEXT("beat-repeat")
                                      : TB_TEXT("slash");
    const tb_xml_node node = tb_mx_source_node(writer, mark->place.node, name);
    const tb_text stems = tb_mx_source_attribute(writer, node, "use-stems");
    const tb_mx_said said[] = {
        {"type", is_rest  ? TB_TEXT("")
                 : is_end ? TB_TEXT("stop")
                          : TB_TEXT("start")},
        {"use-stems", mark->has_stems                       ? TB_TEXT("yes")
                      : tb_text_equal(stems, TB_TEXT("no")) ? stems
                                                            : TB_TEXT("")},
    };
    char number[TB_MX_NUMBER_SIZE] = {0};
    (void)tb_xml_write_begin(writer->xml, TB_TEXT("measure-style"));
    if (mark->place.staff > 0)
    {
        (void)tb_xml_write_attribute(writer->xml, TB_TEXT("number"),
                                     tb_mx_integer(mark->place.staff, number));
    }
    tb_mx_put_like(writer, name, node, said, 2,
                   is_rest || (is_measure && !is_end)
                       ? tb_mx_integer(mark->count > 0 ? mark->count : 1, number)
                       : TB_TEXT(""));
    (void)tb_xml_write_end(writer->xml);
}

/* ---------------------------------------------------------------------------
 * Sounds.
 * ------------------------------------------------------------------------- */

/* The attribute of `sound` that a mark is; NULL for one that is drawn. A segno or a coda with a
 * name is played, and drawn with it. */
static const char *sound_of(const tb_musicxml_mark *mark)
{
    switch (mark->kind)
    {
    case TB_MUSICXML_MARK_SEGNO:
        return mark->text.length > 0 ? "segno" : NULL;
    case TB_MUSICXML_MARK_CODA:
        return mark->text.length > 0 ? "coda" : NULL;
    case TB_MUSICXML_MARK_TO_CODA:
        return "tocoda";
    case TB_MUSICXML_MARK_DA_CAPO:
        return "dacapo";
    case TB_MUSICXML_MARK_DAL_SEGNO:
        return "dalsegno";
    case TB_MUSICXML_MARK_FINE:
        return "fine";
    case TB_MUSICXML_MARK_TEMPO:
        return "tempo";
    case TB_MUSICXML_MARK_LOUDNESS:
        return "dynamics";
    case TB_MUSICXML_MARK_SWING:
        return "swing";
    case TB_MUSICXML_MARK_REPEAT_START:
    case TB_MUSICXML_MARK_REPEAT_END:
    case TB_MUSICXML_MARK_ENDING_START:
    case TB_MUSICXML_MARK_ENDING_END:
    case TB_MUSICXML_MARK_METRONOME:
    case TB_MUSICXML_MARK_REHEARSAL:
    case TB_MUSICXML_MARK_WORDS:
    case TB_MUSICXML_MARK_FERMATA:
    case TB_MUSICXML_MARK_MULTIPLE_REST:
    case TB_MUSICXML_MARK_MEASURE_REPEAT_START:
    case TB_MUSICXML_MARK_MEASURE_REPEAT_END:
    case TB_MUSICXML_MARK_BEAT_REPEAT_START:
    case TB_MUSICXML_MARK_BEAT_REPEAT_END:
    case TB_MUSICXML_MARK_SLASHES_START:
    case TB_MUSICXML_MARK_SLASHES_END:
    case TB_MUSICXML_MARK_DYNAMICS:
    case TB_MUSICXML_MARK_WEDGE:
    case TB_MUSICXML_MARK_PEDAL:
    case TB_MUSICXML_MARK_OCTAVE_SHIFT:
    case TB_MUSICXML_MARK_DASHES:
    case TB_MUSICXML_MARK_BRACKET:
    case TB_MUSICXML_MARK_OTHER:
        break;
    }
    return NULL;
}

static tb_text sound_value(const tb_musicxml_mark *mark, char number[TB_MX_NUMBER_SIZE])
{
    const tb_musicxml_mark_kind kind = mark->kind;
    if (kind == TB_MUSICXML_MARK_TEMPO)
    {
        return tb_mx_decimal(mark->tempo, number);
    }
    if (kind == TB_MUSICXML_MARK_LOUDNESS)
    {
        return tb_mx_decimal(mark->loudness, number);
    }
    if (kind == TB_MUSICXML_MARK_DA_CAPO || kind == TB_MUSICXML_MARK_FINE)
    {
        return TB_TEXT("yes");
    }
    if (mark->text.length > 0)
    {
        return mark->text;
    }
    /* A jump to a sign that has no name goes to the only one. */
    return kind == TB_MUSICXML_MARK_TO_CODA ? TB_TEXT("coda") : TB_TEXT("segno");
}

static void write_swing(tb_mx_writer *writer, const tb_musicxml_mark *mark)
{
    (void)tb_xml_write_begin(writer->xml, TB_TEXT("swing"));
    if (mark->swing_first == mark->swing_second)
    {
        (void)tb_xml_write_element(writer->xml, TB_TEXT("straight"), TB_TEXT(""));
    }
    else
    {
        tb_mx_put_integer(writer, "first", mark->swing_first);
        tb_mx_put_integer(writer, "second", mark->swing_second);
        tb_mx_put_text(writer, "swing-type", tb_mx_type_name(mark->beat));
    }
    tb_mx_put_text(writer, "swing-style", mark->text);
    (void)tb_xml_write_end(writer->xml);
}

static void write_sound(tb_mx_writer *writer, const tb_musicxml_mark *mark)
{
    char number[TB_MX_NUMBER_SIZE] = {0};
    (void)tb_xml_write_begin(writer->xml, TB_TEXT("sound"));
    if (mark->kind != TB_MUSICXML_MARK_SWING)
    {
        (void)tb_xml_write_attribute(writer->xml, tb_text_from_cstr(sound_of(mark)),
                                     sound_value(mark, number));
    }
    if (mark->times.length > 0)
    {
        (void)tb_xml_write_attribute(writer->xml, TB_TEXT("time-only"), mark->times);
    }
    if (mark->kind == TB_MUSICXML_MARK_SWING)
    {
        write_swing(writer, mark);
    }
    (void)tb_xml_write_end(writer->xml);
}

/* ---------------------------------------------------------------------------
 * Directions.
 * ------------------------------------------------------------------------- */

static void write_metronome(tb_mx_writer *writer, const tb_musicxml_mark *mark, tb_xml_node node)
{
    char number[TB_MX_NUMBER_SIZE] = {0};
    tb_text text = mark->text;
    /* A tempo is of quarter notes, and so is a mark that says no other. */
    const tb_musicxml_note_type counted =
        mark->beat == TB_MUSICXML_TYPE_NONE && tb_mx_sane(mark->tempo).numerator > 0
            ? TB_MUSICXML_TYPE_QUARTER
            : mark->beat;
    if (counted == TB_MUSICXML_TYPE_NONE && node != TB_XML_NO_NODE)
    {
        /* Two notes that are equal, which no field says. */
        (void)tb_xml_write_node(writer->xml, writer->source, node);
        return;
    }
    if (text.length == 0)
    {
        tb_fraction beat = TB_FRACTION_ZERO;
        tb_fraction count = tb_mx_sane(mark->tempo);
        if (tb_musicxml_written_length(counted, mark->beat_dots, &beat))
        {
            (void)tb_fraction_divide(count, beat, &count);
        }
        text = tb_mx_decimal(count, number);
    }
    tb_mx_begin_like(writer, TB_TEXT("metronome"), node, NULL, 0);
    tb_mx_put_text(writer, "beat-unit", tb_mx_type_name(counted));
    for (uint32_t dot = 0; dot < mark->beat_dots; dot++)
    {
        (void)tb_xml_write_element(writer->xml, TB_TEXT("beat-unit-dot"), TB_TEXT(""));
    }
    tb_mx_put_text(writer, "per-minute", text);
    (void)tb_xml_write_end(writer->xml);
}

static bool is_dynamic(tb_text text)
{
    static const tb_text names[] = {
        TB_TEXT_INIT("p"),    TB_TEXT_INIT("pp"),    TB_TEXT_INIT("ppp"),
        TB_TEXT_INIT("pppp"), TB_TEXT_INIT("ppppp"), TB_TEXT_INIT("pppppp"),
        TB_TEXT_INIT("f"),    TB_TEXT_INIT("ff"),    TB_TEXT_INIT("fff"),
        TB_TEXT_INIT("ffff"), TB_TEXT_INIT("fffff"), TB_TEXT_INIT("ffffff"),
        TB_TEXT_INIT("mp"),   TB_TEXT_INIT("mf"),    TB_TEXT_INIT("sf"),
        TB_TEXT_INIT("sfp"),  TB_TEXT_INIT("sfpp"),  TB_TEXT_INIT("fp"),
        TB_TEXT_INIT("rf"),   TB_TEXT_INIT("rfz"),   TB_TEXT_INIT("sfz"),
        TB_TEXT_INIT("sffz"), TB_TEXT_INIT("fz"),    TB_TEXT_INIT("n"),
        TB_TEXT_INIT("pf"),   TB_TEXT_INIT("sfzp")};
    for (size_t index = 0; index < sizeof(names) / sizeof(names[0]); index++)
    {
        if (tb_text_equal(names[index], text))
        {
            return true;
        }
    }
    return false;
}

static void write_dynamics(tb_mx_writer *writer, const tb_musicxml_mark *mark)
{
    (void)tb_xml_write_begin(writer->xml, TB_TEXT("dynamics"));
    if (is_dynamic(mark->text))
    {
        (void)tb_xml_write_element(writer->xml, mark->text, TB_TEXT(""));
    }
    else
    {
        (void)tb_xml_write_element(writer->xml, TB_TEXT("other-dynamics"), mark->text);
    }
    (void)tb_xml_write_end(writer->xml);
}

/* Write a line of which a mark is one end, with what its type says past that. */
static void write_line(tb_mx_writer *writer, tb_text name, const tb_musicxml_mark *mark,
                       tb_xml_node node)
{
    const bool is_shift = mark->kind == TB_MUSICXML_MARK_OCTAVE_SHIFT;
    const bool is_bracket = mark->kind == TB_MUSICXML_MARK_BRACKET;
    const bool has_type =
        mark->kind == TB_MUSICXML_MARK_WEDGE || mark->kind == TB_MUSICXML_MARK_PEDAL || is_shift;
    /* One octave is what is meant without a size. */
    const bool is_usual =
        mark->count == ONE_OCTAVE && tb_mx_source_attribute(writer, node, "size").length == 0;
    char number[TB_MX_NUMBER_SIZE] = {0};
    char size[TB_MX_NUMBER_SIZE] = {0};
    const tb_mx_said said[] = {
        {"type",
         has_type && mark->text.length > 0 ? mark->text : tb_mx_end_type(writer, node, mark->end)},
        {"number", mark->number > 1 ? tb_mx_integer(mark->number, number) : TB_TEXT("")},
        {"size",
         is_shift && mark->count > 0 && !is_usual ? tb_mx_integer(mark->count, size) : TB_TEXT("")},
        /* A bracket must say how it ends, and none is how it does when nobody says. */
        {"line-end", TB_TEXT("none")},
    };
    tb_mx_put_like(writer, name, node, said, is_bracket && node == TB_XML_NO_NODE ? 4 : 3,
                   TB_TEXT(""));
}

static void write_drawn(tb_mx_writer *writer, const tb_musicxml_mark *mark)
{
    static const char *const names[] = {"segno", "coda",         "metronome", "rehearsal",
                                        "words", "octave-shift", "dashes",    "bracket",
                                        "wedge", "pedal"};
    static const tb_musicxml_mark_kind kinds[] = {
        TB_MUSICXML_MARK_SEGNO,     TB_MUSICXML_MARK_CODA,    TB_MUSICXML_MARK_METRONOME,
        TB_MUSICXML_MARK_REHEARSAL, TB_MUSICXML_MARK_WORDS,   TB_MUSICXML_MARK_OCTAVE_SHIFT,
        TB_MUSICXML_MARK_DASHES,    TB_MUSICXML_MARK_BRACKET, TB_MUSICXML_MARK_WEDGE,
        TB_MUSICXML_MARK_PEDAL};
    tb_text name = mark->name;
    for (size_t index = 0; index < sizeof(kinds) / sizeof(kinds[0]); index++)
    {
        name = kinds[index] == mark->kind ? tb_text_from_cstr(names[index]) : name;
    }
    const tb_xml_node node = tb_mx_source_node(writer, mark->place.node, name);
    const tb_musicxml_mark_kind kind = mark->kind;
    if (kind == TB_MUSICXML_MARK_METRONOME)
    {
        write_metronome(writer, mark, node);
    }
    else if (kind == TB_MUSICXML_MARK_DYNAMICS)
    {
        write_dynamics(writer, mark);
    }
    else if (kind == TB_MUSICXML_MARK_SEGNO || kind == TB_MUSICXML_MARK_CODA)
    {
        tb_mx_put_like(writer, name, node, NULL, 0, TB_TEXT(""));
    }
    else if (kind == TB_MUSICXML_MARK_REHEARSAL || kind == TB_MUSICXML_MARK_WORDS ||
             kind == TB_MUSICXML_MARK_OTHER)
    {
        tb_mx_put_like(writer, name, node, NULL, 0, mark->text);
    }
    else
    {
        write_line(writer, name, mark, node);
    }
}

/* The `direction` of the source that a mark is drawn in, or none. */
static tb_xml_node direction_of(const tb_mx_writer *writer, const tb_musicxml_mark *mark)
{
    tb_xml_node node = writer->source == NULL ? TB_XML_NO_NODE : mark->place.node;
    while (node != TB_XML_NO_NODE &&
           !tb_text_equal(tb_xml_name(writer->source, node), TB_TEXT("direction")))
    {
        node = tb_xml_parent(writer->source, node);
    }
    return node;
}

/* Whether a mark is in the direction of the one before it, for what is drawn or for its sound. A
 * sound that names a staff can only be in a direction. */
static bool is_with(const tb_mx_writer *writer, const tb_musicxml_mark *before,
                    const tb_musicxml_mark *mark)
{
    const tb_xml_node node = direction_of(writer, mark);
    if (mark->place.staff != before->place.staff || sound_of(before) != NULL)
    {
        return false;
    }
    if (node == TB_XML_NO_NODE)
    {
        return sound_of(mark) != NULL;
    }
    return node == direction_of(writer, before);
}

/* Write a direction: what is drawn, its staff, and one sound. */
static void write_direction(tb_mx_writer *writer, const tb_musicxml_mark *const *marks,
                            size_t count)
{
    const tb_musicxml_mark *const last = marks[count - 1];
    const bool has_sound = sound_of(last) != NULL;
    const size_t drawn = has_sound && count > 1 ? count - 1 : count;
    tb_mx_begin_like(writer, TB_TEXT("direction"), direction_of(writer, marks[0]), NULL, 0);
    for (size_t index = 0; index < drawn; index++)
    {
        (void)tb_xml_write_begin(writer->xml, TB_TEXT("direction-type"));
        write_drawn(writer, marks[index]);
        (void)tb_xml_write_end(writer->xml);
    }
    if (marks[0]->place.staff > 0)
    {
        tb_mx_put_integer(writer, "staff", marks[0]->place.staff);
    }
    if (has_sound)
    {
        write_sound(writer, last);
    }
    (void)tb_xml_write_end(writer->xml);
}

void tb_mx_write_directions(tb_mx_writer *writer, const size_t *marks, size_t count)
{
    const tb_musicxml_mark **const group = (const tb_musicxml_mark **)tb_arena_calloc(
        writer->arena, count, sizeof(*group), TB_ALIGN_OF(const tb_musicxml_mark *));
    size_t size = 0;
    for (size_t index = 0; index < count; index++)
    {
        const tb_musicxml_mark *const mark = &writer->part->marks[marks[index]];
        const bool is_sign =
            mark->kind == TB_MUSICXML_MARK_SEGNO || mark->kind == TB_MUSICXML_MARK_CODA;
        if (size > 0 && !is_with(writer, group[size - 1], mark))
        {
            write_direction(writer, group, size);
            size = 0;
        }
        if (size > 0 || sound_of(mark) == NULL || is_sign)
        {
            group[size] = mark;
            size++;
        }
        else
        {
            write_sound(writer, mark);
        }
    }
    if (size > 0)
    {
        write_direction(writer, group, size);
    }
}

/* ---------------------------------------------------------------------------
 * Chord symbols.
 * ------------------------------------------------------------------------- */

/* Write a letter and its alteration in an element of their own, as `root` has them. */
static void write_letter(tb_mx_writer *writer, const char *element, const char *step,
                         const char *alter, char letter, tb_fraction altered)
{
    (void)tb_xml_write_begin(writer->xml, tb_text_from_cstr(element));
    tb_mx_put_text(writer, step, tb_text_make(&letter, 1));
    if (tb_mx_sane(altered).numerator != 0)
    {
        tb_mx_put_decimal(writer, alter, altered);
    }
    (void)tb_xml_write_end(writer->xml);
}

static void write_root(tb_mx_writer *writer, const tb_musicxml_chord *chord)
{
    if (chord->numeral > 0)
    {
        (void)tb_xml_write_begin(writer->xml, TB_TEXT("numeral"));
        tb_mx_put_integer(writer, "numeral-root", chord->numeral);
        if (tb_mx_sane(chord->root_alter).numerator != 0)
        {
            tb_mx_put_decimal(writer, "numeral-alter", chord->root_alter);
        }
        (void)tb_xml_write_end(writer->xml);
    }
    else if (chord->function.length > 0)
    {
        tb_mx_put_text(writer, "function", chord->function);
    }
    else
    {
        /* What is no chord has a root nevertheless, which says nothing. */
        write_letter(writer, "root", "root-step", "root-alter",
                     chord->root_step != '\0' ? chord->root_step : 'C', chord->root_alter);
    }
}

static void write_degree(tb_mx_writer *writer, const tb_musicxml_degree *degree)
{
    static const tb_text changes[] = {TB_TEXT_INIT("add"), TB_TEXT_INIT("alter"),
                                      TB_TEXT_INIT("subtract")};
    (void)tb_xml_write_begin(writer->xml, TB_TEXT("degree"));
    tb_mx_put_integer(writer, "degree-value", degree->value);
    tb_mx_put_decimal(writer, "degree-alter", degree->alter);
    tb_mx_put_text(writer, "degree-type", changes[degree->change]);
    (void)tb_xml_write_end(writer->xml);
}

static void write_chord(tb_mx_writer *writer, const tb_musicxml_chord *chord)
{
    write_root(writer, chord);
    (void)tb_xml_write_begin(writer->xml, TB_TEXT("kind"));
    if (chord->kind_text.length > 0)
    {
        (void)tb_xml_write_attribute(writer->xml, TB_TEXT("text"), chord->kind_text);
    }
    (void)tb_xml_write_text(writer->xml,
                            tb_text_from_cstr(tb_musicxml_chord_kind_name(chord->kind)));
    (void)tb_xml_write_end(writer->xml);
    /* One of 0 is what a chord usually is, and is written where the source says so. */
    if (chord->inversion > 0 ||
        (chord->inversion == 0 &&
         tb_mx_source_child(writer, chord->place.node, "inversion") != TB_XML_NO_NODE))
    {
        tb_mx_put_integer(writer, "inversion", chord->inversion);
    }
    if (chord->bass_step != '\0')
    {
        write_letter(writer, "bass", "bass-step", "bass-alter", chord->bass_step,
                     chord->bass_alter);
    }
    for (size_t index = 0; index < chord->degree_count; index++)
    {
        write_degree(writer, &chord->degrees[index]);
    }
}

static void write_diagram(tb_mx_writer *writer, const tb_musicxml_diagram *diagram)
{
    const tb_mx_said said[] = {{"unplayed", diagram->unplayed}};
    tb_mx_begin_like(writer, TB_TEXT("frame"), diagram->node, said, 1);
    tb_mx_put_integer(writer, "frame-strings", diagram->strings);
    tb_mx_put_integer(writer, "frame-frets", diagram->frets);
    if (diagram->first_fret > 1)
    {
        tb_mx_put_integer(writer, "first-fret", diagram->first_fret);
    }
    for (size_t index = 0; index < diagram->note_count; index++)
    {
        const tb_musicxml_diagram_note *const note = &diagram->notes[index];
        (void)tb_xml_write_begin(writer->xml, TB_TEXT("frame-note"));
        tb_mx_put_integer(writer, "string", note->string);
        tb_mx_put_integer(writer, "fret", note->fret);
        tb_mx_put_text(writer, "fingering", note->finger);
        if (note->barre != TB_MUSICXML_END_NONE)
        {
            const tb_mx_said barre[] = {
                {"type", tb_mx_end_type(writer, TB_XML_NO_NODE, note->barre)}};
            tb_mx_put_like(writer, TB_TEXT("barre"), TB_XML_NO_NODE, barre, 1, TB_TEXT(""));
        }
        (void)tb_xml_write_end(writer->xml);
    }
    (void)tb_xml_write_end(writer->xml);
}

void tb_mx_write_harmony(tb_mx_writer *writer, size_t index)
{
    const tb_musicxml_chord *const chords = writer->part->chords;
    const tb_musicxml_chord *const first = &chords[index];
    const tb_mx_said said[] = {{"type", first->is_alternate ? TB_TEXT("alternate") : TB_TEXT("")}};
    tb_mx_begin_like(writer, TB_TEXT("harmony"), first->place.node, said, 1);
    do
    {
        write_chord(writer, &chords[index]);
        index++;
    } while (index < writer->part->chord_count && chords[index].stack > 0);
    if (first->diagram != NULL)
    {
        write_diagram(writer, first->diagram);
    }
    if (first->place.staff > 0)
    {
        tb_mx_put_integer(writer, "staff", first->place.staff);
    }
    (void)tb_xml_write_end(writer->xml);
}
