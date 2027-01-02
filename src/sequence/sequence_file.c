/* Sequences as JSON. */
#include "sequence_internal.h"

#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/str.h"

#include "../sound/sound_file.h"

#include <math.h>
#include <string.h>

#define SEQUENCE_FORMAT "badger-sequence"
#define SEQUENCE_VERSION 1u
#define MOST_TEXT ((size_t)256 << 20)
#define WHERE_SIZE sizeof(((tb_sound_file_error *)0)->where)

typedef struct kind_name
{
    tb_music_event_kind kind;
    const char *name;
} kind_name;

static const kind_name kinds[] = {
    {TB_MUSIC_BEND, "bend"},
    {TB_MUSIC_PRESSURE, "pressure"},
    {TB_MUSIC_EXPRESSION, "expression"},
    {TB_MUSIC_MODULATION, "modulation"},
    {TB_MUSIC_SUSTAIN, "sustain"},
    {TB_MUSIC_PARAMETER, "parameter"},
    {TB_MUSIC_INSTRUMENT, "instrument"},
};
#define KIND_COUNT (sizeof(kinds) / sizeof(kinds[0]))

typedef struct sequence_reader
{
    tb_sound_reader file;
    tb_sequence *sequence;
} sequence_reader;

static bool refuse(sequence_reader *in, const tb_json_value *at, const char *where, const char *why)
{
    return tb_sound_fail(&in->file, TB_SOUND_FILE_MALFORMED, tb_json_offset_of(at), where, "%s",
                         why);
}

/* ---------------------------------------------------------------------------
 * Reading. Objects are read by a table of their members.
 * ------------------------------------------------------------------------- */

typedef enum member_kind
{
    MEMBER_TIME,
    MEMBER_NUMBER,
    MEMBER_WHOLE,
    MEMBER_NAME
} member_kind;

/* A text within the document. */
typedef struct borrowed_name
{
    const char *bytes;
    size_t length;
} borrowed_name;

typedef struct member
{
    const char *name;
    member_kind kind;
    void *to; /* A tb_fraction, a double, a uint32_t or a borrowed_name. */
    double least;
    double most;
    bool is_required;
} member;

static bool read_digits(const char *text, size_t length, int64_t *number)
{
    int64_t value = 0;
    if (length == 0 || length > 18)
    {
        return false;
    }
    for (size_t index = 0; index < length; index++)
    {
        if (text[index] < '0' || text[index] > '9')
        {
            return false;
        }
        value = value * 10 + (text[index] - '0');
    }
    *number = value;
    return true;
}

/* A whole number, or a text of one or of two with a stroke between them. */
static bool read_time(sequence_reader *in, const tb_json_value *value, const char *where,
                      tb_fraction *time)
{
    size_t length = 0;
    int64_t over = 0;
    int64_t under = 1;
    if (tb_json_as_int64(value, &over) && over >= 0)
    {
        return tb_fraction_make(over, 1, time);
    }
    const char *const text = tb_sound_string_of(value, &length);
    if (text != NULL)
    {
        size_t stroke = 0;
        while (stroke < length && text[stroke] != '/')
        {
            stroke++;
        }
        const bool is_whole = stroke == length;
        if (read_digits(text, stroke, &over) &&
            (is_whole || read_digits(text + stroke + 1, length - stroke - 1, &under)) &&
            under > 0 && tb_fraction_make(over, under, time))
        {
            return true;
        }
    }
    return refuse(in, value, where,
                  "expected quarter notes: a whole number, or a fraction as \"3/2\"");
}

static bool read_member(sequence_reader *in, const tb_json_value *value, const char *where,
                        const member *of)
{
    double number = 0.0;
    switch (of->kind)
    {
    case MEMBER_TIME:
        return read_time(in, value, where, (tb_fraction *)of->to);
    case MEMBER_NUMBER:
        return tb_sound_read_number(&in->file, value, where, of->least, of->most, (double *)of->to);
    case MEMBER_WHOLE:
        if (!tb_sound_read_number(&in->file, value, where, of->least, of->most, &number))
        {
            return false;
        }
        if (floor(number) != number)
        {
            return refuse(in, value, where, "expected a whole number");
        }
        *(uint32_t *)of->to = (uint32_t)number;
        return true;
    case MEMBER_NAME:
        break;
    }
    borrowed_name *const name = (borrowed_name *)of->to;
    name->bytes = tb_sound_string_of(value, &name->length);
    return name->bytes != NULL || refuse(in, value, where, "expected a text");
}

static bool read_object(sequence_reader *in, const tb_json_value *object, const char *where,
                        const member *members, size_t count)
{
    uint32_t seen = 0;
    if (tb_json_type_of(object) != TB_JSON_OBJECT)
    {
        return refuse(in, object, where, "expected an object");
    }
    for (size_t index = 0; index < tb_json_count(object); index++)
    {
        const char *key = NULL;
        size_t length = 0;
        size_t found = 0;
        char within[WHERE_SIZE] = {0};
        const tb_json_value *const value = tb_json_member_at(object, index, &key, &length);
        while (found < count && !tb_sound_key_is(key, length, members[found].name))
        {
            found++;
        }
        (void)tb_fmt_buffer(within, sizeof(within), "%s.%.*s", where,
                            (int)(length < 64 ? length : 64), key);
        if (found == count)
        {
            return refuse(in, value, within, "there is no such member");
        }
        if (!read_member(in, value, within, &members[found]))
        {
            return false;
        }
        seen |= 1u << found;
    }
    for (size_t index = 0; index < count; index++)
    {
        if (members[index].is_required && (seen & (1u << index)) == 0)
        {
            return tb_sound_fail(&in->file, TB_SOUND_FILE_MALFORMED, tb_json_offset_of(object),
                                 where, "expected \"%s\"", members[index].name);
        }
    }
    return true;
}

/* What the sequence says of what it was given. */
static bool take(sequence_reader *in, const tb_json_value *at, const char *where,
                 tb_sequence_result result, const char *why)
{
    if (result == TB_SEQUENCE_TOO_LARGE)
    {
        return tb_sound_fail(&in->file, TB_SOUND_FILE_TOO_LARGE, tb_json_offset_of(at), where,
                             "more than a sequence holds, or a time too long to be exact");
    }
    return result == TB_SEQUENCE_OK || refuse(in, at, where, why);
}

/* Reads one element of an array, of a track where it is in one. */
typedef bool read_item(sequence_reader *in, const tb_json_value *object, const char *where,
                       size_t track);

static bool read_items(sequence_reader *in, const tb_json_value *array, const char *name,
                       size_t track, read_item *read_one)
{
    if (array == NULL)
    {
        return true;
    }
    if (tb_json_type_of(array) != TB_JSON_ARRAY)
    {
        return refuse(in, array, name, "expected an array");
    }
    for (size_t index = 0; index < tb_json_count(array); index++)
    {
        char where[WHERE_SIZE] = {0};
        (void)tb_fmt_buffer(where, sizeof(where), "%s[%zu]", name, index);
        if (!read_one(in, tb_json_at(array, index), where, track))
        {
            return false;
        }
    }
    return true;
}

static bool read_tempo(sequence_reader *in, const tb_json_value *object, const char *where,
                       size_t track)
{
    tb_fraction at = TB_FRACTION_ZERO;
    double tempo = 0.0;
    const member members[] = {
        {.name = "at", .kind = MEMBER_TIME, .to = &at, .is_required = true},
        {.name = "quarters_per_minute",
         .kind = MEMBER_NUMBER,
         .to = &tempo,
         .least = 1.0,
         .most = 1000.0,
         .is_required = true},
    };
    (void)track;
    return read_object(in, object, where, members, 2) &&
           take(in, object, where, tb_sequence_set_tempo(in->sequence, at, tempo),
                "expected a tempo");
}

static bool read_meter(sequence_reader *in, const tb_json_value *object, const char *where,
                       size_t track)
{
    tb_sequence_meter meter = {.at = TB_FRACTION_ZERO};
    const member members[] = {
        {.name = "at", .kind = MEMBER_TIME, .to = &meter.at, .is_required = true},
        {.name = "beats",
         .kind = MEMBER_WHOLE,
         .to = &meter.beats,
         .least = 1.0,
         .most = 64.0,
         .is_required = true},
        {.name = "unit",
         .kind = MEMBER_WHOLE,
         .to = &meter.unit,
         .least = 1.0,
         .most = 64.0,
         .is_required = true},
    };
    (void)track;
    return read_object(in, object, where, members, 3) &&
           take(in, object, where,
                tb_sequence_set_meter(in->sequence, meter.at, meter.beats, meter.unit),
                "expected a unit of 1, 2, 4, 8, 16, 32 or 64");
}

static bool read_swing(sequence_reader *in, const tb_json_value *object, const char *where,
                       size_t track)
{
    tb_sequence_swing swing = {
        .at = TB_FRACTION_ZERO, .pair = TB_FRACTION_ZERO, .share = TB_FRACTION_ZERO};
    const member members[] = {
        {.name = "at", .kind = MEMBER_TIME, .to = &swing.at, .is_required = true},
        {.name = "pair", .kind = MEMBER_TIME, .to = &swing.pair, .is_required = true},
        {.name = "share", .kind = MEMBER_TIME, .to = &swing.share, .is_required = true},
    };
    (void)track;
    return read_object(in, object, where, members, 3) &&
           take(in, object, where,
                tb_sequence_set_swing(in->sequence, swing.at, swing.pair, swing.share),
                "expected a pair above 0, and a share of it between 0 and 1");
}

static bool read_note(sequence_reader *in, const tb_json_value *object, const char *where,
                      size_t track)
{
    tb_sequence_note note = {.at = TB_FRACTION_ZERO, .length = TB_FRACTION_ZERO};
    double number = 0.0;
    double velocity = 0.0;
    borrowed_name articulation = TB_ZERO;
    size_t played = 0;
    const member members[] = {
        {.name = "at", .kind = MEMBER_TIME, .to = &note.at, .is_required = true},
        {.name = "length", .kind = MEMBER_TIME, .to = &note.length, .is_required = true},
        {.name = "note", .kind = MEMBER_NUMBER, .to = &number, .most = 127.0, .is_required = true},
        {.name = "velocity",
         .kind = MEMBER_NUMBER,
         .to = &velocity,
         .most = 1.0,
         .is_required = true},
        {.name = "articulation", .kind = MEMBER_NAME, .to = &articulation},
    };
    if (!read_object(in, object, where, members, 5))
    {
        return false;
    }
    while (articulation.bytes != NULL && played < TB_ARTICULATION_COUNT &&
           !tb_sound_key_is(articulation.bytes, articulation.length,
                            tb_articulation_name((tb_articulation)played)))
    {
        played++;
    }
    if (played == TB_ARTICULATION_COUNT)
    {
        return refuse(in, object, where, "expected normal, mute, ghost, legato, slide or harmonic");
    }
    note.note = (float)number;
    note.velocity = (float)velocity;
    note.articulation = (tb_articulation)played;
    return take(in, object, where, tb_sequence_add_note(in->sequence, track, &note),
                "a note's length is above 0");
}

/* A name of the document, ended with a zero. False when it is too long. */
static bool end_name(borrowed_name from, char *to, size_t size)
{
    if (from.bytes == NULL || from.length >= size ||
        (from.length > 0 && memchr(from.bytes, 0, from.length) != NULL))
    {
        return false;
    }
    memcpy(to, from.bytes, from.length);
    to[from.length] = '\0';
    return true;
}

static bool read_change(sequence_reader *in, const tb_json_value *object, const char *where,
                        size_t track)
{
    const double most = 1000000.0;
    tb_sequence_change change = {.at = TB_FRACTION_ZERO, .length = TB_FRACTION_ZERO};
    double value = 0.0;
    double from = 0.0;
    size_t kind = 0;
    char name[TB_SEQUENCE_PARAMETER_SIZE] = {0};
    borrowed_name kind_text = TB_ZERO;
    borrowed_name parameter = TB_ZERO;
    const member members[] = {
        {.name = "at", .kind = MEMBER_TIME, .to = &change.at, .is_required = true},
        {.name = "length", .kind = MEMBER_TIME, .to = &change.length},
        {.name = "kind", .kind = MEMBER_NAME, .to = &kind_text, .is_required = true},
        {.name = "parameter", .kind = MEMBER_NAME, .to = &parameter},
        {.name = "instrument", .kind = MEMBER_WHOLE, .to = &change.index, .most = 65535.0},
        {.name = "value", .kind = MEMBER_NUMBER, .to = &value, .least = -most, .most = most},
        {.name = "from", .kind = MEMBER_NUMBER, .to = &from, .least = -most, .most = most},
    };
    if (!read_object(in, object, where, members, 7))
    {
        return false;
    }
    while (kind < KIND_COUNT &&
           !tb_sound_key_is(kind_text.bytes, kind_text.length, kinds[kind].name))
    {
        kind++;
    }
    if (kind == KIND_COUNT)
    {
        return refuse(in, object, where,
                      "expected a kind: bend, pressure, expression, modulation, sustain, "
                      "parameter or instrument");
    }
    change.kind = kinds[kind].kind;
    change.value = (float)value;
    change.from = (float)from;
    if (change.kind == TB_MUSIC_PARAMETER &&
        (!end_name(parameter, name, sizeof(name)) ||
         tb_sequence_parameter(in->sequence, track, name, &change.index) != TB_SEQUENCE_OK))
    {
        return refuse(in, object, where, "expected \"parameter\", a name of 1 to 63 bytes");
    }
    return take(in, object, where, tb_sequence_add_change(in->sequence, track, &change),
                "a pedal and an instrument change at once, without a length");
}

static bool read_track(sequence_reader *in, const tb_json_value *object, const char *where,
                       size_t unused)
{
    const tb_json_value *notes = NULL;
    const tb_json_value *changes = NULL;
    borrowed_name text = TB_ZERO;
    char name[TB_SEQUENCE_NAME_SIZE] = {0};
    char within[WHERE_SIZE] = {0};
    size_t track = 0;
    (void)unused;
    if (tb_json_type_of(object) != TB_JSON_OBJECT)
    {
        return refuse(in, object, where, "expected an object");
    }
    for (size_t index = 0; index < tb_json_count(object); index++)
    {
        const char *key = NULL;
        size_t length = 0;
        const tb_json_value *const value = tb_json_member_at(object, index, &key, &length);
        if (tb_sound_key_is(key, length, "name"))
        {
            text.bytes = tb_sound_string_of(value, &text.length);
        }
        else if (tb_sound_key_is(key, length, "notes"))
        {
            notes = value;
        }
        else if (tb_sound_key_is(key, length, "changes"))
        {
            changes = value;
        }
        else
        {
            return refuse(in, value, where, "a track has \"name\", \"notes\" and \"changes\"");
        }
    }
    if (!end_name(text, name, sizeof(name)))
    {
        return refuse(in, object, where, "expected \"name\", of at most 127 bytes");
    }
    if (!take(in, object, where, tb_sequence_add_track(in->sequence, name, &track), ""))
    {
        return false;
    }
    (void)tb_fmt_buffer(within, sizeof(within), "%s.notes", where);
    if (!read_items(in, notes, within, track, read_note))
    {
        return false;
    }
    (void)tb_fmt_buffer(within, sizeof(within), "%s.changes", where);
    return read_items(in, changes, within, track, read_change);
}

static bool read_order(sequence_reader *in, const tb_json_value *array)
{
    const size_t count = tb_json_type_of(array) == TB_JSON_ARRAY ? tb_json_count(array) : 0;
    bool is_read = true;
    if (tb_json_type_of(array) != TB_JSON_ARRAY)
    {
        return refuse(in, array, "order", "expected an array");
    }
    if (count == 0)
    {
        return true;
    }
    tb_sequence_span *const spans =
        (tb_sequence_span *)tb_blocks_calloc(&in->sequence->blocks, count, sizeof(*spans));
    for (size_t index = 0; index < count && is_read; index++)
    {
        char where[WHERE_SIZE] = {0};
        const member members[] = {
            {.name = "from", .kind = MEMBER_TIME, .to = &spans[index].from, .is_required = true},
            {.name = "to", .kind = MEMBER_TIME, .to = &spans[index].to, .is_required = true},
        };
        (void)tb_fmt_buffer(where, sizeof(where), "order[%zu]", index);
        is_read = read_object(in, tb_json_at(array, index), where, members, 2);
    }
    is_read = is_read && take(in, array, "order", tb_sequence_set_order(in->sequence, spans, count),
                              "a part ends after it begins");
    tb_blocks_free(&in->sequence->blocks, spans);
    return is_read;
}

static bool read_sequence(sequence_reader *in, const tb_json_value *root)
{
    for (size_t index = 0; index < tb_json_count(root); index++)
    {
        const char *key = NULL;
        size_t length = 0;
        bool is_read = true;
        const tb_json_value *const value = tb_json_member_at(root, index, &key, &length);
        if (tb_sound_key_is(key, length, "tempos"))
        {
            is_read = read_items(in, value, "tempos", 0, read_tempo);
        }
        else if (tb_sound_key_is(key, length, "meters"))
        {
            is_read = read_items(in, value, "meters", 0, read_meter);
        }
        else if (tb_sound_key_is(key, length, "swings"))
        {
            is_read = read_items(in, value, "swings", 0, read_swing);
        }
        else if (tb_sound_key_is(key, length, "order"))
        {
            is_read = read_order(in, value);
        }
        else if (tb_sound_key_is(key, length, "tracks"))
        {
            is_read = read_items(in, value, "tracks", 0, read_track);
        }
        else if (tb_sound_key_is(key, length, "end"))
        {
            tb_fraction end = TB_FRACTION_ZERO;
            is_read = read_time(in, value, "end", &end) &&
                      (tb_fraction_is_below(end, in->sequence->end) ||
                       take(in, value, "end", tb_sequence_set_end(in->sequence, end), ""));
        }
        else if (!tb_sound_key_is(key, length, "format") &&
                 !tb_sound_key_is(key, length, "version"))
        {
            is_read = refuse(in, value, "",
                             "a sequence has \"tempos\", \"meters\", \"swings\", \"order\", "
                             "\"end\" and \"tracks\"");
        }
        if (!is_read)
        {
            return false;
        }
    }
    return true;
}

static tb_sequence_result result_of(tb_sound_file_status status)
{
    switch (status)
    {
    case TB_SOUND_FILE_OK:
        break;
    case TB_SOUND_FILE_MALFORMED:
    case TB_SOUND_FILE_NOT_FOUND:
        return TB_SEQUENCE_MALFORMED;
    case TB_SOUND_FILE_UNSUPPORTED:
        return TB_SEQUENCE_UNSUPPORTED;
    case TB_SOUND_FILE_TOO_LARGE:
        return TB_SEQUENCE_TOO_LARGE;
    }
    return TB_SEQUENCE_OK;
}

tb_sequence_result tb_sequence_load(const char *text, size_t length, const tb_allocator *allocator,
                                    tb_sequence **sequence, tb_sound_file_error *error)
{
    tb_sound_file_error unused = TB_ZERO;
    TB_ASSERT(text != NULL || length == 0);
    TB_ASSERT(sequence != NULL);
    *sequence = NULL;
    sequence_reader in = {
        .file = {.text = text, .length = length, .error = error == NULL ? &unused : error}};
    *in.file.error = unused;
    if (length > MOST_TEXT)
    {
        (void)tb_sound_fail(&in.file, TB_SOUND_FILE_TOO_LARGE, 0, "", "over %zu bytes", MOST_TEXT);
        return TB_SEQUENCE_TOO_LARGE;
    }
    tb_arena *const arena = tb_arena_create(0);
    const tb_json_value *const root =
        tb_sound_read_root(&in.file, arena, SEQUENCE_FORMAT, SEQUENCE_VERSION);
    if (root != NULL)
    {
        in.sequence = tb_sequence_create(allocator);
        if (read_sequence(&in, root))
        {
            *sequence = in.sequence;
        }
        else
        {
            tb_sequence_destroy(in.sequence);
        }
    }
    tb_arena_destroy(arena);
    return result_of(in.file.status);
}

/* ---------------------------------------------------------------------------
 * Writing.
 * ------------------------------------------------------------------------- */

static void write_time(tb_json_writer *out, const char *key, tb_fraction time)
{
    char text[48] = {0};
    if (time.denominator == 1)
    {
        tb_sound_write_key(out, key);
        (void)tb_json_write_int64(out, time.numerator);
        return;
    }
    (void)tb_fmt_buffer(text, sizeof(text), "%lld/%lld", (long long)time.numerator,
                        (long long)time.denominator);
    tb_sound_write_text(out, key, text);
}

static void begin_array(tb_json_writer *out, const char *key)
{
    tb_sound_write_key(out, key);
    (void)tb_json_write_begin_array(out);
}

static void write_whole(tb_json_writer *out, const char *key, uint32_t value)
{
    tb_sound_write_key(out, key);
    (void)tb_json_write_uint64(out, value);
}

static void write_number(tb_json_writer *out, const char *key, float value)
{
    tb_sound_write_key(out, key);
    tb_sound_write_number(out, value);
}

static void write_note(tb_json_writer *out, const tb_sequence_note *note)
{
    (void)tb_json_write_begin_object(out);
    write_time(out, "at", note->at);
    write_time(out, "length", note->length);
    write_number(out, "note", note->note);
    write_number(out, "velocity", note->velocity);
    if (note->articulation != TB_ARTICULATION_NORMAL)
    {
        tb_sound_write_text(out, "articulation", tb_articulation_name(note->articulation));
    }
    (void)tb_json_write_end_object(out);
}

static void write_change(tb_json_writer *out, const tb_sequence_track *track,
                         const tb_sequence_change *change)
{
    size_t kind = 0;
    while (kind + 1 < KIND_COUNT && kinds[kind].kind != change->kind)
    {
        kind++;
    }
    (void)tb_json_write_begin_object(out);
    write_time(out, "at", change->at);
    tb_sound_write_text(out, "kind", kinds[kind].name);
    if (change->kind == TB_MUSIC_INSTRUMENT)
    {
        write_whole(out, "instrument", change->index);
        (void)tb_json_write_end_object(out);
        return;
    }
    if (change->kind == TB_MUSIC_PARAMETER)
    {
        tb_sound_write_text(out, "parameter", track->parameters[change->index].name);
    }
    if (change->length.numerator != 0)
    {
        write_time(out, "length", change->length);
        write_number(out, "from", change->from);
    }
    write_number(out, "value", change->value);
    (void)tb_json_write_end_object(out);
}

static void write_times(tb_json_writer *out, const tb_sequence *sequence)
{
    begin_array(out, "tempos");
    for (size_t index = 0; index < sequence->tempo_count; index++)
    {
        (void)tb_json_write_begin_object(out);
        write_time(out, "at", sequence->tempos[index].at);
        tb_sound_write_key(out, "quarters_per_minute");
        (void)tb_json_write_double(out, sequence->tempos[index].quarters_per_minute);
        (void)tb_json_write_end_object(out);
    }
    (void)tb_json_write_end_array(out);
    begin_array(out, "meters");
    for (size_t index = 0; index < sequence->meter_count; index++)
    {
        (void)tb_json_write_begin_object(out);
        write_time(out, "at", sequence->meters[index].at);
        write_whole(out, "beats", sequence->meters[index].beats);
        write_whole(out, "unit", sequence->meters[index].unit);
        (void)tb_json_write_end_object(out);
    }
    (void)tb_json_write_end_array(out);
    begin_array(out, "swings");
    for (size_t index = 0; index < sequence->swing_count; index++)
    {
        (void)tb_json_write_begin_object(out);
        write_time(out, "at", sequence->swings[index].at);
        write_time(out, "pair", sequence->swings[index].pair);
        write_time(out, "share", sequence->swings[index].share);
        (void)tb_json_write_end_object(out);
    }
    (void)tb_json_write_end_array(out);
    begin_array(out, "order");
    for (size_t index = 0; index < sequence->order_count; index++)
    {
        (void)tb_json_write_begin_object(out);
        write_time(out, "from", sequence->order[index].from);
        write_time(out, "to", sequence->order[index].to);
        (void)tb_json_write_end_object(out);
    }
    (void)tb_json_write_end_array(out);
    write_time(out, "end", sequence->end);
}

tb_sequence_result tb_sequence_save(const tb_sequence *sequence, tb_stream *sink)
{
    TB_ASSERT(sequence != NULL);
    TB_ASSERT(sink != NULL);
    tb_json_writer *const out =
        tb_json_writer_create(sink, TB_JSON_INDENTED, &sequence->blocks.allocator);
    (void)tb_json_write_begin_object(out);
    tb_sound_write_text(out, "format", SEQUENCE_FORMAT);
    write_whole(out, "version", SEQUENCE_VERSION);
    write_times(out, sequence);
    begin_array(out, "tracks");
    for (size_t index = 0; index < sequence->track_count; index++)
    {
        const tb_sequence_track *const track = &sequence->tracks[index];
        (void)tb_json_write_begin_object(out);
        tb_sound_write_text(out, "name", track->name);
        begin_array(out, "notes");
        for (size_t note = 0; note < track->note_count; note++)
        {
            write_note(out, &track->notes[note]);
        }
        (void)tb_json_write_end_array(out);
        begin_array(out, "changes");
        for (size_t change = 0; change < track->change_count; change++)
        {
            write_change(out, track, &track->changes[change]);
        }
        (void)tb_json_write_end_array(out);
        (void)tb_json_write_end_object(out);
    }
    (void)tb_json_write_end_array(out);
    (void)tb_json_write_end_object(out);
    const tb_json_result result = tb_json_writer_finish(out);
    tb_json_writer_destroy(out);
    return result == TB_JSON_OK ? TB_SEQUENCE_OK : TB_SEQUENCE_OUTPUT_FAILED;
}
