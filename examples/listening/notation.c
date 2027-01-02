/* Phrases as they are written in phrases.c, made into pieces. */
#include "phrases.h"

#include "badger/fmt.h"
#include "badger/fraction.h"
#include "badger/str.h"
#include "badger/text.h"

#define MOST_NOTES 8 /* Of one chord. */
/* From one string of a strum to the next, of a quarter note. */
#define STRUM_PARTS 50

/* The drums of the catalog's kits, by the numbers that MIDI gave them. */
static const struct
{
    const char *name;
    float note;
} drums[] = {{"kick", 36.0f},  {"sidestick", 37.0f}, {"snare", 38.0f}, {"tap", 39.0f},
             {"sweep", 40.0f}, {"closed", 42.0f},    {"pedal", 44.0f}, {"open", 46.0f},
             {"crash", 49.0f}, {"ride", 51.0f},      {"bell", 53.0f},  {"tom1", 41.0f},
             {"tom2", 45.0f},  {"tom3", 48.0f},      {"tom4", 50.0f}};

/* One word of a line: what sounds, for how long, and how. */
typedef struct word
{
    float notes[MOST_NOTES];
    size_t count;
    tb_fraction length;
    tb_text marks;
} word;

static bool read_note(tb_text name, float *note)
{
    /* Semitones above C, of the letters from A. */
    static const int steps[7] = {9, 11, 0, 2, 4, 5, 7};
    for (size_t index = 0; index < sizeof(drums) / sizeof(drums[0]); index++)
    {
        if (tb_text_equal(name, tb_text_from_cstr(drums[index].name)))
        {
            *note = drums[index].note;
            return true;
        }
    }
    if (name.length < 2 || name.length > 3 || name.bytes[0] < 'A' || name.bytes[0] > 'G')
    {
        return false;
    }
    const char octave = name.bytes[name.length - 1];
    int step = steps[name.bytes[0] - 'A'];
    if (octave < '0' || octave > '8')
    {
        return false;
    }
    if (name.length == 3)
    {
        if (name.bytes[1] != '#' && name.bytes[1] != 'b')
        {
            return false;
        }
        step += name.bytes[1] == '#' ? 1 : -1;
    }
    *note = (float)(12 * (octave - '0' + 1) + step);
    return true;
}

/* `2`, or `3/2`. */
static bool read_length(tb_text text, tb_fraction *length)
{
    tb_text above = {0};
    tb_text below = {0};
    tb_fraction by = tb_sequence_time(1, 1);
    const bool is_divided = tb_text_cut(text, TB_TEXT("/"), &above, &below);
    return tb_fraction_from_text(is_divided ? above : text, length) &&
           (!is_divided || tb_fraction_from_text(below, &by)) &&
           tb_fraction_divide(*length, by, length) && length->numerator > 0;
}

static bool read_word(tb_text text, word *read)
{
    tb_text names = {0};
    tb_text rest = {0};
    tb_text name = {0};
    size_t digits = 0;
    if (!tb_text_cut(text, TB_TEXT(":"), &names, &rest))
    {
        return false;
    }
    while (digits < rest.length &&
           (rest.bytes[digits] == '/' || (rest.bytes[digits] >= '0' && rest.bytes[digits] <= '9')))
    {
        digits++;
    }
    read->marks = tb_text_sub(rest, digits, rest.length);
    if (!read_length(tb_text_sub(rest, 0, digits), &read->length))
    {
        return false;
    }
    for (size_t index = 0; index < read->marks.length; index++)
    {
        if (tb_text_find_char(TB_TEXT("><.mglsv^~"), 0, 10, read->marks.bytes[index]) >= 10)
        {
            return false;
        }
    }
    if (tb_text_equal(names, TB_TEXT("-")))
    {
        return true;
    }
    tb_text_splitter chord = tb_text_split(names, TB_TEXT("+"));
    while (tb_text_split_next(&chord, &name))
    {
        if (read->count == MOST_NOTES || !read_note(name, &read->notes[read->count]))
        {
            return false;
        }
        read->count++;
    }
    return true;
}

static bool is_marked(const word *played, char mark)
{
    return tb_text_find_char(played->marks, 0, played->marks.length, mark) < played->marks.length;
}

static tb_articulation articulation_of(const word *played)
{
    static const struct
    {
        char mark;
        tb_articulation articulation;
    } marks[] = {{'m', TB_ARTICULATION_MUTE},
                 {'g', TB_ARTICULATION_GHOST},
                 {'l', TB_ARTICULATION_LEGATO},
                 {'s', TB_ARTICULATION_SLIDE}};
    for (size_t index = 0; index < sizeof(marks) / sizeof(marks[0]); index++)
    {
        if (is_marked(played, marks[index].mark))
        {
            return marks[index].articulation;
        }
    }
    return TB_ARTICULATION_NORMAL;
}

/* A hand that moves over a part of a note, from one value to another. */
static bool add_move(tb_sequence *piece, tb_music_event_kind kind, tb_fraction at,
                     tb_fraction length, float from, float value)
{
    const tb_sequence_change change = {
        .at = at, .length = length, .kind = kind, .value = value, .from = from};
    return tb_sequence_add_change(piece, 0, &change) == TB_SEQUENCE_OK;
}

static bool add_word(tb_sequence *piece, tb_fraction at, const word *played)
{
    const tb_fraction third = tb_sequence_time(1, 3);
    const tb_fraction half = tb_sequence_time(1, 2);
    tb_fraction part = {0};
    tb_fraction held = played->length;
    tb_fraction after = {0};
    if (!tb_fraction_multiply(played->length, third, &part) || !tb_fraction_add(at, part, &after) ||
        (is_marked(played, '.') && !tb_fraction_multiply(played->length, half, &held)))
    {
        return false;
    }
    for (size_t index = 0; index < played->count; index++)
    {
        const tb_fraction later =
            tb_sequence_time(is_marked(played, '~') ? (int64_t)index : 0, STRUM_PARTS);
        tb_fraction begins = {0};
        if (!tb_fraction_add(at, later, &begins))
        {
            return false;
        }
        const tb_sequence_note note = {.at = begins,
                                       .length = held,
                                       .note = played->notes[index],
                                       .velocity = is_marked(played, '>')   ? 1.0f
                                                   : is_marked(played, '<') ? 0.4f
                                                                            : 0.7f,
                                       .articulation = articulation_of(played)};
        if (tb_sequence_add_note(piece, 0, &note) != TB_SEQUENCE_OK)
        {
            return false;
        }
    }
    if (is_marked(played, '^') && !add_move(piece, TB_MUSIC_BEND, at, part, -2.0f, 0.0f))
    {
        return false;
    }
    if (is_marked(played, 'v'))
    {
        tb_fraction end = {0};
        return tb_fraction_add(at, played->length, &end) &&
               add_move(piece, TB_MUSIC_MODULATION, after, part, 0.0f, 1.0f) &&
               add_move(piece, TB_MUSIC_MODULATION, end, tb_sequence_time(0, 1), 0.0f, 0.0f);
    }
    return true;
}

tb_sequence *phrase_compose(const phrase *played)
{
    tb_sequence *const piece = tb_sequence_create(NULL);
    bool well =
        tb_sequence_add_track(piece, played->name, NULL) == TB_SEQUENCE_OK &&
        tb_sequence_set_tempo(piece, tb_sequence_time(0, 1), played->tempo) == TB_SEQUENCE_OK;
    if (well && played->swings)
    {
        well = tb_sequence_set_swing(piece, tb_sequence_time(0, 1), tb_sequence_time(1, 1),
                                     tb_sequence_time(2, 3)) == TB_SEQUENCE_OK;
    }
    for (size_t line = 0; well && line < PHRASE_MOST_LINES && played->lines[line] != NULL; line++)
    {
        tb_text_splitter words =
            tb_text_split(tb_text_from_cstr(played->lines[line]), TB_TEXT(" "));
        tb_text text = {0};
        tb_fraction at = TB_FRACTION_ZERO;
        while (well && tb_text_split_next(&words, &text))
        {
            word read = {0};
            well = read_word(text, &read) && add_word(piece, at, &read) &&
                   tb_fraction_add(at, read.length, &at);
            if (!well)
            {
                (void)tb_fmt_print_error("listening: %s: '%.*s' is no note\n", played->name,
                                         (int)text.length, text.bytes);
            }
        }
    }
    if (!well)
    {
        tb_sequence_destroy(piece);
        return NULL;
    }
    return piece;
}
