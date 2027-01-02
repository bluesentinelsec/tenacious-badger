#include "musicxml_describe.h"

#include "badger/language.h"

#define PUT(...) ((void)tb_text_builder_append_format(text, __VA_ARGS__))

static void put_text(tb_text_builder *text, tb_text value)
{
    PUT(" '%.*s'", (int)value.length, value.bytes);
}

static void put_fraction(tb_text_builder *text, tb_fraction value)
{
    PUT(" %lld/%lld", (long long)value.numerator, (long long)value.denominator);
}

/* The attributes of an element in the order of their names, but for its ID. */
static void put_attributes(tb_text_builder *text, const tb_xml_document *document, tb_xml_node node)
{
    const size_t count = tb_xml_attribute_count(document, node);
    tb_text last = TB_ZERO;
    for (size_t turn = 0; turn < count; turn++)
    {
        tb_text next = TB_ZERO;
        tb_text value = TB_ZERO;
        for (size_t index = 0; index < count; index++)
        {
            tb_text name = TB_ZERO;
            tb_text said = TB_ZERO;
            tb_xml_attribute_at(document, node, index, &name, &said);
            if (tb_text_compare(name, last) > 0 &&
                (next.length == 0 || tb_text_compare(name, next) < 0))
            {
                next = name;
                value = said;
            }
        }
        last = next;
        /* A number of 1 is what there is without one. */
        if (!tb_text_equal(next, TB_TEXT("id")) && !tb_text_equal(next, TB_TEXT("number")))
        {
            PUT(" %.*s=", (int)next.length, next.bytes);
            put_text(text, value);
        }
    }
}

/* An element with all that it says. */
static void put_node(tb_text_builder *text, const tb_xml_document *document, tb_xml_node node)
{
    const tb_text name = tb_xml_name(document, node);
    PUT(" <%.*s", (int)name.length, name.bytes);
    put_attributes(text, document, node);
    PUT(">");
    put_text(text, tb_text_trim(tb_xml_text(document, node), TB_TEXT_WHITESPACE));
    for (tb_xml_node child = tb_xml_child(document, node, TB_TEXT("")); child != TB_XML_NO_NODE;
         child = tb_xml_next_named(document, child, TB_TEXT("")))
    {
        put_node(text, document, child);
    }
}

static void put_children(tb_text_builder *text, const tb_xml_document *document, tb_xml_node node,
                         tb_text name)
{
    for (tb_xml_node child = tb_xml_child(document, node, name); child != TB_XML_NO_NODE;
         child = tb_xml_next_named(document, child, name))
    {
        put_node(text, document, child);
    }
}

static void put_place(tb_text_builder *text, const char *name, const tb_musicxml_place *place)
{
    PUT("%s m%zu s%u", name, place->measure, place->staff);
    put_fraction(text, place->onset);
}

static void describe_info(tb_text_builder *text, const tb_musicxml_info *info)
{
    const tb_text texts[] = {info->title,          info->work_title,      info->work_number,
                             info->movement_title, info->movement_number, info->composer,
                             info->lyricist,       info->arranger,        info->rights,
                             info->software,       info->encoding_date};
    PUT("info");
    for (size_t index = 0; index < sizeof(texts) / sizeof(texts[0]); index++)
    {
        put_text(text, texts[index]);
    }
    PUT("\n");
}

static void describe_note(tb_text_builder *text, const tb_xml_document *document,
                          const tb_musicxml_note *note, bool with_details)
{
    PUT("note k%d %d%d%d%d %d o%d", (int)note->kind, note->is_chord, note->is_grace, note->is_cue,
        note->is_measure_rest, note->step, note->octave);
    put_fraction(text, note->alter);
    put_fraction(text, note->sounding);
    put_fraction(text, note->onset);
    put_fraction(text, note->offset);
    put_fraction(text, note->duration);
    PUT(" m%zu s%u t%d.%u %u:%u i%zu ~%d%u %d", note->measure, note->staff, (int)note->type,
        note->dots, note->actual_notes, note->normal_notes, note->instrument, (int)note->tremolo,
        note->tremolo_marks, note->has_fermata);
    put_text(text, note->voice);
    put_text(text, note->accidental);
    put_text(text, note->notehead);
    put_text(text, note->times);
    put_text(text, note->begin_tie_times);
    put_text(text, note->end_tie_times);
    PUT(" %d%d %lld %lld", note->begins_tie, note->ends_tie, (long long)note->tied_to,
        (long long)note->tied_from);
    if (with_details)
    {
        put_children(text, document, note->node, TB_TEXT("stem"));
        put_children(text, document, note->node, TB_TEXT("beam"));
        put_children(text, document, note->node, TB_TEXT("grace"));
    }
    PUT("\n");
}

static void describe_spans(tb_text_builder *text, const char *name, const tb_musicxml_span *spans,
                           size_t count)
{
    for (size_t index = 0; index < count; index++)
    {
        PUT("%s %lld %lld n%u\n", name, (long long)spans[index].first_note,
            (long long)spans[index].last_note, spans[index].number);
    }
}

static void describe_notes(tb_text_builder *text, const tb_musicxml_score *score, size_t part,
                           bool with_details)
{
    const tb_xml_document *const document = tb_musicxml_document(score);
    size_t count = 0;
    const tb_musicxml_note *const notes = tb_musicxml_notes(score, part, &count);
    for (size_t index = 0; index < count; index++)
    {
        describe_note(text, document, &notes[index], with_details);
    }
    const tb_musicxml_span *const slurs = tb_musicxml_slurs(score, part, &count);
    describe_spans(text, "slur", slurs, count);
    const tb_musicxml_span *const tuplets = tb_musicxml_tuplets(score, part, &count);
    describe_spans(text, "tuplet", tuplets, count);
    const tb_musicxml_sign *const signs = tb_musicxml_signs(score, part, &count);
    for (size_t index = 0; index < count; index++)
    {
        const tb_musicxml_sign *const sign = &signs[index];
        PUT("sign %zu f%d e%d n%u", sign->note, (int)sign->family, (int)sign->end, sign->number);
        put_text(text, sign->name);
        put_text(text, sign->text);
        if (with_details)
        {
            put_node(text, document, sign->node);
        }
        PUT("\n");
    }
    const tb_musicxml_lyric *const lyrics = tb_musicxml_lyrics(score, part, &count);
    for (size_t index = 0; index < count; index++)
    {
        const tb_musicxml_lyric *const lyric = &lyrics[index];
        PUT("lyric %zu k%d s%d %d%d%d e%d", lyric->note, (int)lyric->kind, (int)lyric->syllable,
            lyric->is_elided, lyric->is_same_syllable, lyric->has_line, (int)lyric->line_end);
        put_text(text, lyric->verse);
        put_text(text, lyric->name);
        put_text(text, lyric->times);
        put_text(text, lyric->text);
        PUT("\n");
    }
}

static void describe_attributes(tb_text_builder *text, const tb_musicxml_score *score, size_t part)
{
    size_t count = 0;
    const tb_musicxml_key *const keys = tb_musicxml_keys(score, part, &count);
    for (size_t index = 0; index < count; index++)
    {
        put_place(text, "key", &keys[index].place);
        PUT(" %d %d", keys[index].is_traditional, keys[index].fifths);
        put_text(text, keys[index].mode);
        for (size_t letter = 0; letter < 7; letter++)
        {
            put_fraction(text, keys[index].alters[letter]);
        }
        PUT("\n");
    }
    const tb_musicxml_time *const times = tb_musicxml_times(score, part, &count);
    for (size_t index = 0; index < count; index++)
    {
        put_place(text, "time", &times[index].place);
        PUT(" %d %u/%u x%u", times[index].is_senza_misura, times[index].beats,
            times[index].beat_type, times[index].fraction_count);
        put_fraction(text, times[index].length);
        PUT("\n");
    }
    const tb_musicxml_clef *const clefs = tb_musicxml_clefs(score, part, &count);
    for (size_t index = 0; index < count; index++)
    {
        put_place(text, "clef", &clefs[index].place);
        put_text(text, clefs[index].sign);
        PUT(" %d %d\n", clefs[index].line, clefs[index].octave_change);
    }
    const tb_musicxml_transposition *const transpositions =
        tb_musicxml_transpositions(score, part, &count);
    for (size_t index = 0; index < count; index++)
    {
        put_place(text, "transpose", &transpositions[index].place);
        put_fraction(text, transpositions[index].chromatic);
        PUT(" %d %d %d\n", transpositions[index].diatonic, transpositions[index].octave_change,
            transpositions[index].doubling);
    }
}

static void describe_chord(tb_text_builder *text, const tb_musicxml_chord *chord)
{
    put_place(text, "chord", &chord->place);
    PUT(" %d^%u %d %d k%d i%d /%d", chord->is_alternate, chord->stack, chord->root_step,
        (int)chord->numeral, (int)chord->kind, chord->inversion, chord->bass_step);
    put_fraction(text, chord->length);
    put_fraction(text, chord->root_alter);
    put_fraction(text, chord->bass_alter);
    put_text(text, chord->function);
    put_text(text, chord->kind_text);
    for (size_t index = 0; index < chord->degree_count; index++)
    {
        PUT(" d%d %u", (int)chord->degrees[index].change, chord->degrees[index].value);
        put_fraction(text, chord->degrees[index].alter);
    }
    for (size_t index = 0; index < chord->tone_count; index++)
    {
        PUT(" t%u", chord->tones[index].degree);
        put_fraction(text, chord->tones[index].semitones);
    }
    if (chord->diagram != NULL)
    {
        PUT(" frame %u %u %u", chord->diagram->strings, chord->diagram->frets,
            chord->diagram->first_fret);
        put_text(text, chord->diagram->unplayed);
        for (size_t index = 0; index < chord->diagram->note_count; index++)
        {
            const tb_musicxml_diagram_note *const note = &chord->diagram->notes[index];
            PUT(" %u:%u b%d", note->string, note->fret, (int)note->barre);
            put_text(text, note->finger);
        }
    }
    PUT("\n");
}

static void describe_mark(tb_text_builder *text, const tb_xml_document *document,
                          const tb_musicxml_mark *mark, bool with_details)
{
    put_place(text, "mark", &mark->place);
    PUT(" k%d c%u n%u e%d %d%d b%d.%u %u:%u", (int)mark->kind, mark->count, mark->number,
        (int)mark->end, mark->after_jump, mark->has_stems, (int)mark->beat, mark->beat_dots,
        mark->swing_first, mark->swing_second);
    put_text(text, mark->name);
    put_text(text, mark->text);
    put_text(text, mark->times);
    put_fraction(text, mark->tempo);
    put_fraction(text, mark->loudness);
    /* One `sound` may say what several are written for. */
    if (with_details && !tb_text_equal(tb_xml_name(document, mark->place.node), TB_TEXT("sound")))
    {
        put_node(text, document, mark->place.node);
    }
    PUT("\n");
}

static void describe_part(tb_text_builder *text, const tb_musicxml_score *score, size_t index,
                          bool with_details)
{
    tb_musicxml_part part = TB_ZERO;
    size_t count = 0;
    tb_musicxml_part_at(score, index, &part);
    PUT("part");
    put_text(text, part.id);
    put_text(text, part.name);
    put_text(text, part.abbreviation);
    PUT("\n");
    for (size_t at = 0; at < part.measure_count; at++)
    {
        tb_musicxml_measure measure = TB_ZERO;
        tb_musicxml_measure_at(score, index, at, &measure);
        PUT("measure %d %zu", measure.is_implicit, measure.note_count);
        put_text(text, measure.number);
        put_fraction(text, measure.start);
        put_fraction(text, measure.length);
        PUT("\n");
    }
    const tb_musicxml_instrument *const instruments = tb_musicxml_instruments(score, index, &count);
    for (size_t at = 0; at < count; at++)
    {
        const tb_musicxml_instrument *const instrument = &instruments[at];
        PUT("instrument %u %u %u %u", instrument->midi_channel, instrument->midi_bank,
            instrument->midi_program, instrument->midi_unpitched);
        put_text(text, instrument->id);
        put_text(text, instrument->name);
        put_text(text, instrument->sound);
        put_fraction(text, instrument->volume);
        put_fraction(text, instrument->pan);
        PUT("\n");
    }
    describe_notes(text, score, index, with_details);
    describe_attributes(text, score, index);
    const tb_musicxml_chord *const chords = tb_musicxml_chords(score, index, &count);
    for (size_t at = 0; at < count; at++)
    {
        describe_chord(text, &chords[at]);
    }
    const tb_musicxml_mark *const marks = tb_musicxml_marks(score, index, &count);
    for (size_t at = 0; at < count; at++)
    {
        describe_mark(text, tb_musicxml_document(score), &marks[at], with_details);
    }
}

void musicxml_describe(const tb_musicxml_score *score, bool with_details, tb_text_builder *text)
{
    size_t count = 0;
    const tb_musicxml_group *const groups = tb_musicxml_groups(score, &count);
    describe_info(text, tb_musicxml_info_of(score));
    for (size_t index = 0; index < count; index++)
    {
        const tb_musicxml_group *const group = &groups[index];
        PUT("group %d %d %d %zu+%zu", (int)group->symbol, (int)group->barline,
            group->has_common_time, group->first_part, group->part_count);
        put_text(text, group->name);
        put_text(text, group->abbreviation);
        PUT("\n");
    }
    for (size_t index = 0; index < tb_musicxml_part_count(score); index++)
    {
        describe_part(text, score, index, with_details);
    }
}
