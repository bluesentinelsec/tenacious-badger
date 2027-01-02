/* Drafts: a score's arrays made a program's own, what comes before the music of one, and the small
 * pieces that everything of it is written with. */
#include "musicxml_writer.h"

#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/language.h"

#include <string.h>

/* Digits after the point of a number that has no end. */
#define MOST_DIGITS 15
/* A percentage that says nothing. */
#define FULL_VOLUME 100

/* ---------------------------------------------------------------------------
 * A draft of a score.
 * ------------------------------------------------------------------------- */

/* A copy of an array in the arena; NULL of none. */
static void *copy_array(tb_arena *arena, const void *items, size_t count, size_t size,
                        size_t alignment)
{
    void *copy = NULL;
    if (count > 0)
    {
        copy = tb_arena_calloc(arena, count, size, alignment);
        memcpy(copy, items, count * size);
    }
    return copy;
}

#define COPY(type, items, count)                                                                   \
    ((type *)copy_array(arena, (items), (count), sizeof(type), TB_ALIGN_OF(type)))

static void draft_part(const tb_musicxml_score *score, size_t index, tb_arena *arena,
                       tb_musicxml_draft_part *draft)
{
    tb_musicxml_part shown = TB_ZERO;
    tb_musicxml_part_at(score, index, &shown);
    draft->id = shown.id;
    draft->name = shown.name;
    draft->abbreviation = shown.abbreviation;
    const tb_musicxml_instrument *const instruments =
        tb_musicxml_instruments(score, index, &draft->instrument_count);
    draft->instruments = COPY(tb_musicxml_instrument, instruments, draft->instrument_count);
    const tb_musicxml_note *const notes = tb_musicxml_notes(score, index, &draft->note_count);
    draft->notes = COPY(tb_musicxml_note, notes, draft->note_count);
    const tb_musicxml_span *const slurs = tb_musicxml_slurs(score, index, &draft->slur_count);
    draft->slurs = COPY(tb_musicxml_span, slurs, draft->slur_count);
    const tb_musicxml_span *const tuplets = tb_musicxml_tuplets(score, index, &draft->tuplet_count);
    draft->tuplets = COPY(tb_musicxml_span, tuplets, draft->tuplet_count);
    const tb_musicxml_sign *const signs = tb_musicxml_signs(score, index, &draft->sign_count);
    draft->signs = COPY(tb_musicxml_sign, signs, draft->sign_count);
    const tb_musicxml_lyric *const lyrics = tb_musicxml_lyrics(score, index, &draft->lyric_count);
    draft->lyrics = COPY(tb_musicxml_lyric, lyrics, draft->lyric_count);
    const tb_musicxml_key *const keys = tb_musicxml_keys(score, index, &draft->key_count);
    draft->keys = COPY(tb_musicxml_key, keys, draft->key_count);
    const tb_musicxml_time *const times = tb_musicxml_times(score, index, &draft->time_count);
    draft->times = COPY(tb_musicxml_time, times, draft->time_count);
    const tb_musicxml_clef *const clefs = tb_musicxml_clefs(score, index, &draft->clef_count);
    draft->clefs = COPY(tb_musicxml_clef, clefs, draft->clef_count);
    const tb_musicxml_transposition *const transpositions =
        tb_musicxml_transpositions(score, index, &draft->transposition_count);
    draft->transpositions =
        COPY(tb_musicxml_transposition, transpositions, draft->transposition_count);
    const tb_musicxml_chord *const chords = tb_musicxml_chords(score, index, &draft->chord_count);
    draft->chords = COPY(tb_musicxml_chord, chords, draft->chord_count);
    const tb_musicxml_mark *const marks = tb_musicxml_marks(score, index, &draft->mark_count);
    draft->marks = COPY(tb_musicxml_mark, marks, draft->mark_count);
}

void tb_musicxml_draft_of(const tb_musicxml_score *score, tb_arena *arena, tb_musicxml_draft *draft)
{
    TB_ASSERT(score != NULL && arena != NULL && draft != NULL);
    *draft = TB_LITERAL(tb_musicxml_draft) TB_ZERO;
    draft->info = *tb_musicxml_info_of(score);
    draft->source = tb_musicxml_document(score);
    draft->part_count = tb_musicxml_part_count(score);
    draft->parts = (tb_musicxml_draft_part *)tb_arena_calloc(arena, draft->part_count,
                                                             sizeof(tb_musicxml_draft_part),
                                                             TB_ALIGN_OF(tb_musicxml_draft_part));
    draft->measure_count = tb_musicxml_measure_count(score);
    draft->measures = (tb_musicxml_measure *)tb_arena_calloc(
        arena, draft->measure_count, sizeof(tb_musicxml_measure), TB_ALIGN_OF(tb_musicxml_measure));
    for (size_t part = 0; part < draft->part_count; part++)
    {
        tb_musicxml_part shown = TB_ZERO;
        tb_musicxml_part_at(score, part, &shown);
        /* A part that is only listed has no measures; those that have any have the same. */
        for (size_t index = 0; index < shown.measure_count; index++)
        {
            tb_musicxml_measure_at(score, part, index, &draft->measures[index]);
        }
        if (shown.measure_count > 0)
        {
            break;
        }
    }
    const tb_musicxml_group *const groups = tb_musicxml_groups(score, &draft->group_count);
    draft->groups = COPY(tb_musicxml_group, groups, draft->group_count);
    for (size_t index = 0; index < draft->part_count; index++)
    {
        draft_part(score, index, arena, &draft->parts[index]);
    }
}

/* ---------------------------------------------------------------------------
 * Numbers and texts.
 * ------------------------------------------------------------------------- */

tb_fraction tb_mx_sane(tb_fraction fraction)
{
    fraction.denominator = fraction.denominator == 0 ? 1 : fraction.denominator;
    return fraction;
}

tb_text tb_mx_integer(int64_t number, char text[TB_MX_NUMBER_SIZE])
{
    return tb_text_make(text, tb_fmt_buffer(text, TB_MX_NUMBER_SIZE, "%lld", (long long)number));
}

tb_text tb_mx_decimal(tb_fraction number, char text[TB_MX_NUMBER_SIZE])
{
    const tb_fraction of = tb_mx_sane(number);
    int64_t rest = of.numerator % of.denominator;
    const bool is_negative = of.numerator < 0;
    /* The sign is apart, since -1/2 has a whole part of 0. */
    size_t length = tb_fmt_buffer(text, TB_MX_NUMBER_SIZE, "%s%llu", is_negative ? "-" : "",
                                  (unsigned long long)(of.numerator / of.denominator < 0
                                                           ? -(of.numerator / of.denominator)
                                                           : of.numerator / of.denominator));
    rest = rest < 0 ? -rest : rest;
    for (size_t digit = 0; digit < MOST_DIGITS && rest > 0 && rest <= INT64_MAX / 10; digit++)
    {
        if (digit == 0)
        {
            text[length] = '.';
            length++;
        }
        rest *= 10;
        text[length] = (char)('0' + rest / of.denominator);
        length++;
        rest %= of.denominator;
    }
    return tb_text_make(text, length);
}

void tb_mx_put_integer(tb_mx_writer *writer, const char *name, int64_t number)
{
    char text[TB_MX_NUMBER_SIZE] = {0};
    (void)tb_xml_write_element(writer->xml, tb_text_from_cstr(name), tb_mx_integer(number, text));
}

void tb_mx_put_decimal(tb_mx_writer *writer, const char *name, tb_fraction number)
{
    char text[TB_MX_NUMBER_SIZE] = {0};
    (void)tb_xml_write_element(writer->xml, tb_text_from_cstr(name), tb_mx_decimal(number, text));
}

void tb_mx_put_text(tb_mx_writer *writer, const char *name, tb_text text)
{
    if (text.length > 0)
    {
        (void)tb_xml_write_element(writer->xml, tb_text_from_cstr(name), text);
    }
}

void tb_mx_put_duration(tb_mx_writer *writer, tb_fraction duration)
{
    tb_fraction count = TB_FRACTION_ZERO;
    (void)tb_fraction_multiply(tb_mx_sane(duration), writer->divisions, &count);
    tb_mx_put_integer(writer, "duration", count.numerator);
}

/* ---------------------------------------------------------------------------
 * What the source says.
 * ------------------------------------------------------------------------- */

tb_xml_node tb_mx_source_node(const tb_mx_writer *writer, tb_xml_node node, tb_text name)
{
    return writer->source != NULL && node != TB_XML_NO_NODE &&
                   tb_text_equal(tb_xml_name(writer->source, node), name)
               ? node
               : TB_XML_NO_NODE;
}

tb_xml_node tb_mx_source_child(const tb_mx_writer *writer, tb_xml_node node, const char *name)
{
    return writer->source != NULL && node != TB_XML_NO_NODE
               ? tb_xml_child(writer->source, node, tb_text_from_cstr(name))
               : TB_XML_NO_NODE;
}

tb_text tb_mx_source_attribute(const tb_mx_writer *writer, tb_xml_node node, const char *name)
{
    return writer->source != NULL && node != TB_XML_NO_NODE
               ? tb_mx_attribute_of(writer->source, node, tb_text_from_cstr(name))
               : TB_TEXT("");
}

void tb_mx_copy_children(tb_mx_writer *writer, tb_xml_node node, const char *name)
{
    for (tb_xml_node child = tb_mx_source_child(writer, node, name); child != TB_XML_NO_NODE;
         child = tb_xml_next_named(writer->source, child, tb_text_from_cstr(name)))
    {
        (void)tb_xml_write_node(writer->xml, writer->source, child);
    }
}

static bool is_said(const tb_mx_said *said, size_t count, tb_text name)
{
    for (size_t index = 0; index < count; index++)
    {
        if (tb_text_equal(tb_text_from_cstr(said[index].name), name))
        {
            return true;
        }
    }
    return false;
}

void tb_mx_begin_like(tb_mx_writer *writer, tb_text name, tb_xml_node node, const tb_mx_said *said,
                      size_t count)
{
    const tb_xml_node like = tb_mx_source_node(writer, node, name);
    const size_t attributes =
        like == TB_XML_NO_NODE ? 0 : tb_xml_attribute_count(writer->source, like);
    (void)tb_xml_write_begin(writer->xml, name);
    for (size_t index = 0; index < count; index++)
    {
        if (said[index].value.length > 0)
        {
            (void)tb_xml_write_attribute(writer->xml, tb_text_from_cstr(said[index].name),
                                         said[index].value);
        }
    }
    for (size_t index = 0; index < attributes; index++)
    {
        tb_text attribute = TB_ZERO;
        tb_text value = TB_ZERO;
        tb_xml_attribute_at(writer->source, like, index, &attribute, &value);
        /* An ID would be there twice if what has it is. */
        if (!is_said(said, count, attribute) && !tb_text_equal(attribute, TB_TEXT("id")))
        {
            (void)tb_xml_write_attribute(writer->xml, attribute, value);
        }
    }
}

void tb_mx_put_like(tb_mx_writer *writer, tb_text name, tb_xml_node node, const tb_mx_said *said,
                    size_t count, tb_text text)
{
    const tb_xml_node like = tb_mx_source_node(writer, node, name);
    tb_mx_begin_like(writer, name, node, said, count);
    if (text.length > 0)
    {
        (void)tb_xml_write_text(writer->xml, text);
    }
    else
    {
        tb_mx_copy_children(writer, like, "");
    }
    (void)tb_xml_write_end(writer->xml);
}

tb_text tb_mx_end_type(const tb_mx_writer *writer, tb_xml_node node, tb_musicxml_end end)
{
    /* `change` and `continue` are both neither end. */
    const tb_text type = tb_mx_source_attribute(writer, node, "type");
    if (type.length > 0 && tb_mx_end_of(type) == end)
    {
        return type;
    }
    switch (end)
    {
    case TB_MUSICXML_END_START:
        return TB_TEXT("start");
    case TB_MUSICXML_END_CONTINUE:
        return TB_TEXT("continue");
    case TB_MUSICXML_END_STOP:
        return TB_TEXT("stop");
    case TB_MUSICXML_END_NONE:
        break;
    }
    return TB_TEXT("");
}

/* ---------------------------------------------------------------------------
 * Before the music.
 * ------------------------------------------------------------------------- */

/* A text made in the arena. */
static tb_text make_text(tb_mx_writer *writer, const char *format, size_t one, size_t other)
{
    const tb_allocator allocator = tb_arena_allocator(writer->arena);
    return tb_text_from_cstr(tb_fmt_string(&allocator, format, one, other));
}

tb_text tb_mx_part_id(tb_mx_writer *writer, size_t part)
{
    const tb_text id = writer->draft->parts[part].id;
    return id.length > 0 ? id : make_text(writer, "P%zu", part + 1, 0);
}

tb_text tb_mx_instrument_id(tb_mx_writer *writer, size_t part, size_t instrument)
{
    const tb_text id = writer->draft->parts[part].instruments[instrument].id;
    return id.length > 0 ? id : make_text(writer, "P%zu-I%zu", part + 1, instrument + 1);
}

static void write_creator(tb_mx_writer *writer, const char *type, tb_text name)
{
    if (name.length > 0)
    {
        (void)tb_xml_write_begin(writer->xml, TB_TEXT("creator"));
        (void)tb_xml_write_attribute(writer->xml, TB_TEXT("type"), tb_text_from_cstr(type));
        (void)tb_xml_write_text(writer->xml, name);
        (void)tb_xml_write_end(writer->xml);
    }
}

static void write_info(tb_mx_writer *writer)
{
    const tb_musicxml_info *const info = &writer->draft->info;
    const bool has_title = info->movement_title.length > 0 || info->work_title.length > 0;
    if (info->work_number.length + info->work_title.length > 0)
    {
        (void)tb_xml_write_begin(writer->xml, TB_TEXT("work"));
        tb_mx_put_text(writer, "work-number", info->work_number);
        tb_mx_put_text(writer, "work-title", info->work_title);
        (void)tb_xml_write_end(writer->xml);
    }
    tb_mx_put_text(writer, "movement-number", info->movement_number);
    tb_mx_put_text(writer, "movement-title", has_title ? info->movement_title : info->title);
    if (info->composer.length + info->lyricist.length + info->arranger.length +
            info->rights.length + info->software.length + info->encoding_date.length ==
        0)
    {
        return;
    }
    (void)tb_xml_write_begin(writer->xml, TB_TEXT("identification"));
    write_creator(writer, "composer", info->composer);
    write_creator(writer, "lyricist", info->lyricist);
    write_creator(writer, "arranger", info->arranger);
    tb_mx_put_text(writer, "rights", info->rights);
    if (info->software.length + info->encoding_date.length > 0)
    {
        (void)tb_xml_write_begin(writer->xml, TB_TEXT("encoding"));
        tb_mx_put_text(writer, "software", info->software);
        tb_mx_put_text(writer, "encoding-date", info->encoding_date);
        (void)tb_xml_write_end(writer->xml);
    }
    (void)tb_xml_write_end(writer->xml);
}

static void begin_group(tb_mx_writer *writer, const tb_musicxml_group *group, tb_text number)
{
    static const tb_text symbols[] = {TB_TEXT_INIT("none"), TB_TEXT_INIT("brace"),
                                      TB_TEXT_INIT("line"), TB_TEXT_INIT("bracket"),
                                      TB_TEXT_INIT("square")};
    static const tb_text barlines[] = {TB_TEXT_INIT("no"), TB_TEXT_INIT("yes"),
                                       TB_TEXT_INIT("Mensurstrich")};
    (void)tb_xml_write_begin(writer->xml, TB_TEXT("part-group"));
    (void)tb_xml_write_attribute(writer->xml, TB_TEXT("type"), TB_TEXT("start"));
    (void)tb_xml_write_attribute(writer->xml, TB_TEXT("number"), number);
    tb_mx_put_text(writer, "group-name", group->name);
    tb_mx_put_text(writer, "group-abbreviation", group->abbreviation);
    tb_mx_put_text(writer, "group-symbol", symbols[group->symbol]);
    tb_mx_put_text(writer, "group-barline", barlines[group->barline]);
    if (group->has_common_time)
    {
        (void)tb_xml_write_element(writer->xml, TB_TEXT("group-time"), TB_TEXT(""));
    }
    (void)tb_xml_write_end(writer->xml);
}

/* Write the groups that begin before a part, or those that end before it. */
static void write_groups(tb_mx_writer *writer, size_t part, bool are_ending)
{
    const size_t count = writer->draft->group_count;
    for (size_t at = 0; at < count; at++)
    {
        /* The inner end before the outer. */
        const size_t index = are_ending ? count - 1 - at : at;
        const tb_musicxml_group *const group = &writer->draft->groups[index];
        char number[TB_MX_NUMBER_SIZE] = {0};
        (void)tb_mx_integer((int64_t)index + 1, number);
        if (!are_ending && group->first_part == part)
        {
            begin_group(writer, group, tb_text_from_cstr(number));
        }
        else if (are_ending && group->first_part + group->part_count == part)
        {
            (void)tb_xml_write_begin(writer->xml, TB_TEXT("part-group"));
            (void)tb_xml_write_attribute(writer->xml, TB_TEXT("type"), TB_TEXT("stop"));
            (void)tb_xml_write_attribute(writer->xml, TB_TEXT("number"), tb_text_from_cstr(number));
            (void)tb_xml_write_end(writer->xml);
        }
    }
}

static void write_midi(tb_mx_writer *writer, const tb_musicxml_instrument *of, tb_text id)
{
    static const char *const names[] = {"midi-channel", "midi-bank", "midi-program",
                                        "midi-unpitched"};
    const uint32_t numbers[] = {of->midi_channel, of->midi_bank, of->midi_program,
                                of->midi_unpitched};
    const tb_fraction volume = of->volume;
    const tb_fraction pan = tb_mx_sane(of->pan);
    /* Zeroed memory has no volume at all, which is not silence. */
    const bool has_volume =
        volume.denominator != 0 &&
        tb_fraction_compare(volume, TB_LITERAL(tb_fraction){FULL_VOLUME, 1}) != 0;
    if (numbers[0] + numbers[1] + numbers[2] + numbers[3] == 0 && !has_volume && pan.numerator == 0)
    {
        return;
    }
    (void)tb_xml_write_begin(writer->xml, TB_TEXT("midi-instrument"));
    (void)tb_xml_write_attribute(writer->xml, TB_TEXT("id"), id);
    for (size_t index = 0; index < sizeof(numbers) / sizeof(numbers[0]); index++)
    {
        if (numbers[index] > 0)
        {
            tb_mx_put_integer(writer, names[index], numbers[index]);
        }
    }
    if (has_volume)
    {
        tb_mx_put_decimal(writer, "volume", volume);
    }
    if (pan.numerator != 0)
    {
        tb_mx_put_decimal(writer, "pan", pan);
    }
    (void)tb_xml_write_end(writer->xml);
}

static void write_listed_part(tb_mx_writer *writer, size_t index)
{
    const tb_musicxml_draft_part *const part = &writer->draft->parts[index];
    (void)tb_xml_write_begin(writer->xml, TB_TEXT("score-part"));
    (void)tb_xml_write_attribute(writer->xml, TB_TEXT("id"), tb_mx_part_id(writer, index));
    (void)tb_xml_write_element(writer->xml, TB_TEXT("part-name"), part->name);
    tb_mx_put_text(writer, "part-abbreviation", part->abbreviation);
    for (size_t at = 0; at < part->instrument_count; at++)
    {
        (void)tb_xml_write_begin(writer->xml, TB_TEXT("score-instrument"));
        (void)tb_xml_write_attribute(writer->xml, TB_TEXT("id"),
                                     tb_mx_instrument_id(writer, index, at));
        (void)tb_xml_write_element(writer->xml, TB_TEXT("instrument-name"),
                                   part->instruments[at].name);
        tb_mx_put_text(writer, "instrument-sound", part->instruments[at].sound);
        (void)tb_xml_write_end(writer->xml);
    }
    for (size_t at = 0; at < part->instrument_count; at++)
    {
        write_midi(writer, &part->instruments[at], tb_mx_instrument_id(writer, index, at));
    }
    (void)tb_xml_write_end(writer->xml);
}

void tb_mx_write_header(tb_mx_writer *writer)
{
    write_info(writer);
    (void)tb_xml_write_begin(writer->xml, TB_TEXT("part-list"));
    for (size_t part = 0; part < writer->draft->part_count; part++)
    {
        write_groups(writer, part, true);
        write_groups(writer, part, false);
        write_listed_part(writer, part);
    }
    write_groups(writer, writer->draft->part_count, true);
    (void)tb_xml_write_end(writer->xml);
}
