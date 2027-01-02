/* A score as a musician plays it: each note that is struck, with what its signs say of it, as the
 * notes and the changes of a sequence. */
#include "score_internal.h"

#include "badger/fmt.h"
#include "badger/language.h"
#include "badger/text.h"

/* The notes of an ornament and a grace note, in quarters: a 32nd. */
#define SHORT_NUMERATOR 1
#define SHORT_DENOMINATOR 8
/* How far the notes of a spread chord are apart. */
#define SPREAD_DENOMINATOR 24
/* How long a note that leads into another goes on once that is struck, to be joined. */
#define OVERLAP_DENOMINATOR 64
/* The most notes that one written note becomes: past it a long trill beats more slowly. */
#define MOST_BEATS 4096
#define ACCENT 1.2
#define STRONG_ACCENT 1.35
#define GHOST_VELOCITY 0.5
#define SOFTEST 0.04
#define FERMATA 2.0
#define SEMITONES 12

/* What is known of a note of the part before any is played. */
typedef struct note_facts
{
    size_t first_sign;
    bool is_joined; /* It goes on from the one before, without an attack. */
    bool is_slid;   /* It is slid to. */
    bool leads;     /* The one after goes on from it. */
} note_facts;

typedef struct performer
{
    const tb_musicxml_score *score;
    tb_score_options options;
    tb_arena *arena;
    tb_musicxml_playback playback;
    tb_sequence *sequence;
    bool failed; /* A time was past what 64 bits hold, or the sequence was full. */
    /* Of the part being played. */
    size_t part;
    const tb_musicxml_note *notes;
    size_t note_count;
    const tb_musicxml_sign *signs;
    size_t sign_count;
    note_facts *facts;
    tb_score_loudness loudness;
    bool is_kit;
    bool is_struck;    /* Its instrument has no joined notes. */
    double held_until; /* By the notes so far. */
    size_t instrument;
} performer;

/* One note as it will sound. */
typedef struct shape
{
    tb_fraction at;
    tb_fraction length;
    tb_fraction key;
    double velocity;
    tb_articulation articulation;
} shape;

/* ---------------------------------------------------------------------------
 * Time. A sum that 64 bits do not hold is noted, and ends the performance.
 * ------------------------------------------------------------------------- */

static tb_fraction part_of(int64_t numerator, int64_t denominator)
{
    tb_fraction made = TB_FRACTION_ZERO;
    (void)tb_fraction_make(numerator, denominator, &made);
    return made;
}

static tb_fraction plus(performer *from, tb_fraction left, tb_fraction right)
{
    tb_fraction sum = left;
    from->failed = !tb_fraction_add(left, right, &sum) || from->failed;
    return sum;
}

static tb_fraction minus(performer *from, tb_fraction left, tb_fraction right)
{
    tb_fraction rest = left;
    from->failed = !tb_fraction_subtract(left, right, &rest) || from->failed;
    return rest;
}

static tb_fraction times(performer *from, tb_fraction left, int64_t numerator, int64_t denominator)
{
    tb_fraction product = left;
    from->failed =
        !tb_fraction_multiply(left, part_of(numerator, denominator), &product) || from->failed;
    return product;
}

static tb_fraction lesser(tb_fraction left, tb_fraction right)
{
    return tb_fraction_compare(left, right) <= 0 ? left : right;
}

static bool is_above_zero(tb_fraction value)
{
    return value.numerator > 0;
}

/* ---------------------------------------------------------------------------
 * What goes into the sequence.
 * ------------------------------------------------------------------------- */

static void keep(performer *from, tb_sequence_result result)
{
    from->failed = from->failed || result == TB_SEQUENCE_TOO_LARGE;
}

static void add_note(performer *from, const shape *of)
{
    const double key = tb_fraction_to_double(of->key);
    const double hard = of->velocity > SOFTEST ? of->velocity : SOFTEST;
    if (!is_above_zero(of->length) || key < 0.0 || key > 127.0)
    {
        return;
    }
    const tb_sequence_note note = {.at = of->at,
                                   .length = of->length,
                                   .note = (float)key,
                                   .velocity = (float)(hard < 1.0 ? hard : 1.0),
                                   .articulation = of->articulation};
    keep(from, tb_sequence_add_note(from->sequence, from->part, &note));
}

static void add_change(performer *from, tb_music_event_kind kind, tb_fraction at,
                       tb_fraction length, double start, double value)
{
    const tb_sequence_change change = {
        .at = at, .length = length, .kind = kind, .value = (float)value, .from = (float)start};
    keep(from, tb_sequence_add_change(from->sequence, from->part, &change));
}

static void bend(performer *from, tb_fraction at, tb_fraction length, double start, double value)
{
    add_change(from, TB_MUSIC_BEND, at, length, start, value);
}

/* ---------------------------------------------------------------------------
 * The signs of a note.
 * ------------------------------------------------------------------------- */

static const tb_musicxml_sign *find_sign(const performer *from, size_t note,
                                         tb_musicxml_sign_family family, tb_text name)
{
    for (size_t index = from->facts[note].first_sign;
         index < from->sign_count && from->signs[index].note == note; index++)
    {
        const tb_musicxml_sign *const sign = &from->signs[index];
        if (sign->family == family && tb_text_equal(sign->name, name))
        {
            return sign;
        }
    }
    return NULL;
}

/* What an articulation does to a note: how much of its length is held, in quarters of it, and how
 * much harder it is struck. */
static const struct
{
    tb_text name;
    int64_t held;
    double harder;
} articulations[] = {
    {TB_TEXT_INIT("staccato"), 2, 1.0},          {TB_TEXT_INIT("staccatissimo"), 1, 1.05},
    {TB_TEXT_INIT("spiccato"), 1, 1.0},          {TB_TEXT_INIT("detached-legato"), 3, 1.0},
    {TB_TEXT_INIT("accent"), 4, ACCENT},         {TB_TEXT_INIT("strong-accent"), 3, STRONG_ACCENT},
    {TB_TEXT_INIT("soft-accent"), 4, 1.1},       {TB_TEXT_INIT("stress"), 4, 1.1},
    {TB_TEXT_INIT("unstress"), 4, 0.85},         {TB_TEXT_INIT("breath-mark"), 3, 1.0},
    {TB_TEXT_INIT("snap-pizzicato"), 4, ACCENT},
};

static void take_articulation(performer *from, const tb_musicxml_sign *sign, shape *of)
{
    for (size_t index = 0; index < sizeof(articulations) / sizeof(articulations[0]); index++)
    {
        if (tb_text_equal(articulations[index].name, sign->name))
        {
            of->length = times(from, of->length, articulations[index].held, 4);
            of->velocity *= from->options.no_dynamics ? 1.0 : articulations[index].harder;
            return;
        }
    }
    if (tb_text_equal(sign->name, TB_TEXT("harmonic")))
    {
        of->articulation = TB_ARTICULATION_HARMONIC;
    }
    else if (tb_text_equal(sign->name, TB_TEXT("stopped")))
    {
        of->articulation = TB_ARTICULATION_MUTE;
    }
}

/* Pitch that moves into a note or away from it, by its sign: from where to where in semitones, and
 * whether in the last half of it or the first. */
static const struct
{
    tb_text name;
    double from;
    double to;
    bool leaves;
} moves[] = {
    {TB_TEXT_INIT("scoop"), -1.0, 0.0, false},
    {TB_TEXT_INIT("plop"), 2.0, 0.0, false},
    {TB_TEXT_INIT("doit"), 0.0, 2.0, true},
    {TB_TEXT_INIT("falloff"), 0.0, -4.0, true},
};

static void take_move(performer *from, const tb_musicxml_sign *sign, const shape *of)
{
    for (size_t index = 0; index < sizeof(moves) / sizeof(moves[0]); index++)
    {
        if (!tb_text_equal(moves[index].name, sign->name))
        {
            continue;
        }
        const tb_fraction half = times(from, of->length, 1, 2);
        const tb_fraction taken = lesser(half, part_of(1, 4));
        const tb_fraction end = plus(from, of->at, of->length);
        if (moves[index].leaves)
        {
            bend(from, minus(from, end, half), half, moves[index].from, moves[index].to);
            bend(from, end, part_of(0, 1), 0.0, 0.0);
        }
        else
        {
            bend(from, of->at, taken, moves[index].from, moves[index].to);
        }
        return;
    }
}

static double number_in(const performer *from, tb_xml_node node, tb_text name)
{
    const tb_xml_document *const document = tb_musicxml_document(from->score);
    const tb_xml_node child = tb_xml_child(document, node, name);
    tb_fraction value = TB_FRACTION_ZERO;
    if (child != TB_XML_NO_NODE)
    {
        (void)tb_fraction_from_text(tb_text_trim(tb_xml_text(document, child), TB_TEXT_WHITESPACE),
                                    &value);
    }
    return tb_fraction_to_double(value);
}

/* A guitarist's bends of one note, one after another, each in its share of the note's length. */
static void take_bends(performer *from, size_t note, const shape *of)
{
    const tb_xml_document *const document = tb_musicxml_document(from->score);
    double now = 0.0;
    int64_t count = 0;
    int64_t done = 0;
    for (size_t index = from->facts[note].first_sign;
         index < from->sign_count && from->signs[index].note == note; index++)
    {
        count += tb_text_equal(from->signs[index].name, TB_TEXT("bend")) ? 1 : 0;
    }
    for (size_t index = from->facts[note].first_sign;
         index < from->sign_count && from->signs[index].note == note; index++)
    {
        const tb_musicxml_sign *const sign = &from->signs[index];
        if (!tb_text_equal(sign->name, TB_TEXT("bend")))
        {
            continue;
        }
        const bool released =
            tb_xml_child(document, sign->node, TB_TEXT("release")) != TB_XML_NO_NODE;
        const bool before =
            tb_xml_child(document, sign->node, TB_TEXT("pre-bend")) != TB_XML_NO_NODE;
        const double to = released ? 0.0 : number_in(from, sign->node, TB_TEXT("bend-alter"));
        const tb_fraction at = plus(from, of->at, times(from, of->length, done, count));
        /* It arrives half way, and stays. */
        bend(from, at, before ? part_of(0, 1) : times(from, of->length, 1, 2 * count),
             before ? to : now, to);
        now = to;
        done++;
    }
    if (count > 0)
    {
        bend(from, plus(from, of->at, of->length), part_of(0, 1), 0.0, 0.0);
    }
}

static bool has_ghost_head(const performer *from, const tb_musicxml_note *note)
{
    const tb_xml_document *const document = tb_musicxml_document(from->score);
    const tb_xml_node head = tb_xml_child(document, note->node, TB_TEXT("notehead"));
    tb_text value = TB_ZERO;
    return head != TB_XML_NO_NODE &&
           tb_xml_find_attribute(document, head, TB_TEXT("parentheses"), &value) &&
           tb_text_equal(value, TB_TEXT("yes"));
}

/* Everything that is said of how a note is struck and left. */
static void take_signs(performer *from, const tb_musicxml_event *event, shape *of)
{
    const tb_musicxml_note *const note = &from->notes[event->note];
    const shape written = *of;
    if (from->options.no_articulations)
    {
        return;
    }
    if (note->kind == TB_MUSICXML_PITCHED && !from->is_kit &&
        tb_text_equal(note->notehead, TB_TEXT("x")))
    {
        of->articulation = TB_ARTICULATION_MUTE;
    }
    if (has_ghost_head(from, note))
    {
        of->articulation = TB_ARTICULATION_GHOST;
        of->velocity *= from->options.no_dynamics ? 1.0 : GHOST_VELOCITY;
    }
    for (size_t index = from->facts[event->note].first_sign;
         index < from->sign_count && from->signs[index].note == event->note; index++)
    {
        if (from->signs[index].family == TB_MUSICXML_SIGN_ARTICULATION ||
            from->signs[index].family == TB_MUSICXML_SIGN_TECHNIQUE)
        {
            take_articulation(from, &from->signs[index], of);
            take_move(from, &from->signs[index], &written);
        }
    }
    take_bends(from, event->note, &written);
}

/* ---------------------------------------------------------------------------
 * How loud.
 * ------------------------------------------------------------------------- */

static double velocity_of(const performer *from, const tb_musicxml_note *note, size_t index)
{
    const tb_xml_document *const document = tb_musicxml_document(from->score);
    double level = tb_score_velocity_at(&from->loudness, tb_fraction_to_double(note->onset));
    double struck = 0.0;
    tb_text said = TB_ZERO;
    tb_fraction percent = TB_FRACTION_ZERO;
    if (from->options.no_dynamics)
    {
        return tb_score_velocity_at(&from->loudness, -1.0);
    }
    if (tb_xml_find_attribute(document, note->node, TB_TEXT("dynamics"), &said) &&
        tb_fraction_from_text(tb_text_trim(said, TB_TEXT_WHITESPACE), &percent))
    {
        return tb_fraction_to_double(percent) / 100.0 * 90.0 / 127.0;
    }
    for (size_t at = from->facts[index].first_sign;
         at < from->sign_count && from->signs[at].note == index; at++)
    {
        if (from->signs[at].family == TB_MUSICXML_SIGN_DYNAMICS)
        {
            (void)tb_score_read_dynamic(from->signs[at].name, &level, &struck);
        }
    }
    return struck > 0.0 ? struck : level;
}

/* ---------------------------------------------------------------------------
 * Ornaments: one written note that is many.
 * ------------------------------------------------------------------------- */

/* The semitones from a note to the next of its key, above or below. */
static tb_fraction step_from(performer *from, const tb_musicxml_note *note, int direction)
{
    static const char letters[] = "CDEFGAB";
    static const int semitones[] = {0, 2, 4, 5, 7, 9, 11};
    const tb_musicxml_key *const key =
        tb_musicxml_key_at(from->score, from->part, note->staff, note->onset);
    int place = 0;
    while (place < 6 && letters[place] != note->step)
    {
        place++;
    }
    const int next = (place + direction + 7) % 7;
    const int octave = direction > 0 && next == 0 ? 1 : direction < 0 && place == 0 ? -1 : 0;
    const tb_fraction altered = key != NULL ? key->alters[next] : part_of(0, 1);
    const tb_fraction plain = part_of(semitones[next] - semitones[place] + SEMITONES * octave, 1);
    return minus(from, plus(from, plain, altered), note->alter);
}

/* Play a note as a row of short ones, each `steps` from it in turn, and then the note itself for
 * what is left. */
static void play_turn(performer *from, const tb_musicxml_note *note, const shape *of,
                      const int *steps, int64_t count, tb_fraction wait)
{
    const tb_fraction left = minus(from, of->length, wait);
    const tb_fraction each =
        lesser(part_of(SHORT_NUMERATOR, SHORT_DENOMINATOR), times(from, left, 1, count + 1));
    shape one = *of;
    if (is_above_zero(wait))
    {
        one.length = wait;
        add_note(from, &one);
        one.at = plus(from, one.at, wait);
    }
    one.length = each;
    for (int64_t index = 0; index < count; index++)
    {
        one.key =
            steps[index] == 0 ? of->key : plus(from, of->key, step_from(from, note, steps[index]));
        add_note(from, &one);
        one.at = plus(from, one.at, each);
    }
    one.key = of->key;
    one.length = minus(from, left, times(from, each, count, 1));
    add_note(from, &one);
}

/* Play a note and another in turns, or a note again and again where `other` is its own. */
static void play_beats(performer *from, const shape *of, tb_fraction other, tb_fraction each)
{
    tb_fraction count = TB_FRACTION_ZERO;
    shape one = *of;
    if (!tb_fraction_divide(of->length, each, &count) || count.numerator <= count.denominator)
    {
        add_note(from, of);
        return;
    }
    int64_t beats = count.numerator / count.denominator;
    beats = beats < MOST_BEATS ? beats : MOST_BEATS;
    one.length = times(from, of->length, 1, beats);
    for (int64_t beat = 0; beat < beats; beat++)
    {
        one.key = beat % 2 == 0 ? of->key : other;
        add_note(from, &one);
        one.at = plus(from, one.at, one.length);
    }
}

static const struct
{
    tb_text name;
    int64_t count;
    int steps[4];
    bool waits; /* For the first half of the note. */
} turns[] = {
    {TB_TEXT_INIT("mordent"), 2, {0, -1}, false},
    {TB_TEXT_INIT("inverted-mordent"), 2, {0, 1}, false},
    {TB_TEXT_INIT("turn"), 3, {1, 0, -1}, false},
    {TB_TEXT_INIT("inverted-turn"), 3, {-1, 0, 1}, false},
    {TB_TEXT_INIT("delayed-turn"), 3, {1, 0, -1}, true},
    {TB_TEXT_INIT("delayed-inverted-turn"), 3, {-1, 0, 1}, true},
};

/* The strokes of a tremolo say how long each of its notes is, with the flags that the note has of
 * its own. */
static tb_fraction stroke_length(const tb_musicxml_note *note)
{
    const uint32_t flags =
        note->type != TB_MUSICXML_TYPE_NONE && note->type < TB_MUSICXML_TYPE_QUARTER
            ? (uint32_t)TB_MUSICXML_TYPE_QUARTER - (uint32_t)note->type
            : 0;
    const uint32_t strokes =
        note->tremolo == TB_MUSICXML_TREMOLO_UNMEASURED || flags + note->tremolo_marks > 5
            ? 3
            : flags + note->tremolo_marks;
    return part_of(1, (int64_t)1 << strokes);
}

/* The note whose sign a note of a chord goes by: the first of the chord. */
static size_t chord_of(const performer *from, size_t note)
{
    while (note > 0 && from->notes[note].is_chord)
    {
        note--;
    }
    return note;
}

/* The other note of a tremolo between two, or none. */
static size_t partner_of(const performer *from, size_t note)
{
    for (size_t index = note + 1; index < from->note_count; index++)
    {
        const tb_musicxml_note *const other = &from->notes[index];
        if (other->measure != from->notes[note].measure)
        {
            break;
        }
        if (!other->is_chord && tb_text_equal(other->voice, from->notes[note].voice))
        {
            return other->tremolo == TB_MUSICXML_TREMOLO_STOP && other->kind == TB_MUSICXML_PITCHED
                       ? index
                       : TB_MUSICXML_NO_NOTE;
        }
    }
    return TB_MUSICXML_NO_NOTE;
}

/* A tremolo that a note has. False where it has none. */
static bool play_tremolo(performer *from, size_t index, const shape *of)
{
    const tb_musicxml_note *const first = &from->notes[chord_of(from, index)];
    shape both = *of;
    if (first->tremolo == TB_MUSICXML_TREMOLO_NONE)
    {
        return false;
    }
    if (first->tremolo == TB_MUSICXML_TREMOLO_START)
    {
        const size_t other = partner_of(from, chord_of(from, index));
        if (other != TB_MUSICXML_NO_NOTE)
        {
            both.length = plus(from, both.length, from->notes[other].duration);
            play_beats(from, &both, from->notes[other].sounding, stroke_length(first));
        }
        else
        {
            add_note(from, of);
        }
        return true;
    }
    if (first->tremolo == TB_MUSICXML_TREMOLO_STOP)
    {
        /* The note before has played it. */
        return true;
    }
    play_beats(from, of, of->key, stroke_length(first));
    return true;
}

/* How long a note of a spread chord waits for those before it. */
static tb_fraction spread_of(performer *from, size_t note, const shape *of)
{
    const tb_xml_document *const document = tb_musicxml_document(from->score);
    const tb_musicxml_sign *const sign =
        find_sign(from, note, TB_MUSICXML_SIGN_ARPEGGIO, TB_TEXT("arpeggiate"));
    const size_t first = chord_of(from, note);
    int64_t before = 0;
    int64_t count = 0;
    tb_text direction = TB_ZERO;
    if (sign == NULL)
    {
        return part_of(0, 1);
    }
    const bool down =
        tb_xml_find_attribute(document, sign->node, TB_TEXT("direction"), &direction) &&
        tb_text_equal(direction, TB_TEXT("down"));
    for (size_t index = first;
         index < from->note_count && (index == first || from->notes[index].is_chord); index++)
    {
        const int order =
            tb_fraction_compare(from->notes[index].sounding, from->notes[note].sounding);
        before += (down ? order > 0 : order < 0) ? 1 : 0;
        count++;
    }
    return times(from,
                 lesser(part_of(1, SPREAD_DENOMINATOR), times(from, of->length, 1, 2 * count)),
                 before, 1);
}

static void play_ornaments(performer *from, const tb_musicxml_event *event, const shape *of)
{
    const tb_musicxml_note *const note = &from->notes[event->note];
    shape one = *of;
    if (from->options.no_ornaments || play_tremolo(from, event->note, of))
    {
        if (from->options.no_ornaments)
        {
            add_note(from, of);
        }
        return;
    }
    if (note->kind == TB_MUSICXML_PITCHED && is_above_zero(of->length))
    {
        for (size_t index = 0; index < sizeof(turns) / sizeof(turns[0]); index++)
        {
            if (find_sign(from, event->note, TB_MUSICXML_SIGN_ORNAMENT, turns[index].name) != NULL)
            {
                play_turn(from, note, of, turns[index].steps, turns[index].count,
                          turns[index].waits ? times(from, of->length, 1, 2) : part_of(0, 1));
                return;
            }
        }
        if (find_sign(from, event->note, TB_MUSICXML_SIGN_ORNAMENT, TB_TEXT("trill-mark")) != NULL)
        {
            play_beats(from, of, plus(from, of->key, step_from(from, note, 1)),
                       part_of(SHORT_NUMERATOR, SHORT_DENOMINATOR));
            return;
        }
        const tb_fraction wait = spread_of(from, event->note, of);
        one.at = plus(from, one.at, wait);
        one.length = minus(from, one.length, wait);
    }
    add_note(from, &one);
}

/* ---------------------------------------------------------------------------
 * Notes, in the order that they are struck.
 * ------------------------------------------------------------------------- */

/* How many grace notes of a note's voice come between an event and the note, or before the event:
 * those of a chord are one. */
static int64_t graces_beside(const performer *from, size_t index, bool after)
{
    const tb_musicxml_event *const events = from->playback.events;
    const tb_musicxml_event *const event = &events[index];
    int64_t count = 0;
    for (size_t other = after ? index + 1 : index;
         after ? other < from->playback.event_count : other > 0;
         other = after ? other + 1 : other - 1)
    {
        const tb_musicxml_event *const beside = &events[after ? other : other - 1];
        if (beside->part != event->part || tb_fraction_compare(beside->played, event->played) != 0)
        {
            break;
        }
        const tb_musicxml_note *const note = &from->notes[beside->note];
        if (note->is_grace && !note->is_chord &&
            tb_text_equal(note->voice, from->notes[event->note].voice))
        {
            count++;
        }
    }
    return count;
}

/* Grace notes are just before the beat. At the very beginning, where there is no time before, they
 * are on it, and what they lead to waits. */
static void place_graces(performer *from, size_t index, shape *of)
{
    const tb_musicxml_event *const event = &from->playback.events[index];
    const bool is_grace = from->notes[event->note].is_grace;
    const tb_fraction each = part_of(SHORT_NUMERATOR, SHORT_DENOMINATOR);
    const bool has_time = is_above_zero(event->played);
    if (is_grace && has_time)
    {
        const int64_t until = graces_beside(from, index, true) + 1;
        const tb_fraction back =
            lesser(times(from, each, until, 1), times(from, event->played, 1, 2));
        of->at = minus(from, event->played, back);
        of->length = times(from, back, 1, until);
    }
    else if (is_grace)
    {
        const bool is_chord = from->notes[event->note].is_chord;
        of->at = times(from, each, graces_beside(from, index, false) - (is_chord ? 1 : 0), 1);
        of->length = each;
    }
    else if (!has_time)
    {
        const tb_fraction wait = lesser(times(from, each, graces_beside(from, index, false), 1),
                                        times(from, of->length, 1, 2));
        of->at = plus(from, of->at, wait);
        of->length = minus(from, of->length, wait);
    }
}

/* Whether nothing else of the part sounds as an event is struck, but what leads into it. */
static bool is_alone(const performer *from, size_t index)
{
    const tb_musicxml_event *const events = from->playback.events;
    const tb_musicxml_event *const event = &events[index];
    const bool beside_next = index + 1 < from->playback.event_count &&
                             events[index + 1].part == event->part &&
                             tb_fraction_compare(events[index + 1].played, event->played) == 0;
    const bool beside_last = index > 0 && events[index - 1].part == event->part &&
                             tb_fraction_compare(events[index - 1].played, event->played) == 0;
    return !beside_next && !beside_last &&
           from->held_until <= tb_fraction_to_double(event->played) + 1e-9;
}

static void change_instrument(performer *from, const tb_musicxml_event *event)
{
    const size_t instrument = from->notes[event->note].instrument;
    if (from->is_kit || instrument == TB_MUSICXML_NO_INSTRUMENT || instrument == from->instrument)
    {
        return;
    }
    const tb_sequence_change change = {.at = event->played,
                                       .length = TB_FRACTION_ZERO,
                                       .kind = TB_MUSIC_INSTRUMENT,
                                       .index = (uint32_t)instrument};
    from->instrument = instrument;
    keep(from, tb_sequence_add_change(from->sequence, from->part, &change));
}

static void play_event(performer *from, size_t index)
{
    const tb_musicxml_event *const event = &from->playback.events[index];
    const tb_musicxml_note *const note = &from->notes[event->note];
    const note_facts *const facts = &from->facts[event->note];
    shape of = {.at = event->played,
                .length = event->quarters,
                .key = note->sounding,
                .velocity = velocity_of(from, note, event->note),
                .articulation = TB_ARTICULATION_NORMAL};
    if (note->kind == TB_MUSICXML_UNPITCHED || from->is_kit)
    {
        of.key = part_of((int64_t)tb_score_drum_key(from->score, from->part, note), 1);
    }
    change_instrument(from, event);
    place_graces(from, index, &of);
    take_signs(from, event, &of);
    if (!from->options.no_articulations)
    {
        if (facts->is_slid && of.articulation == TB_ARTICULATION_NORMAL && is_alone(from, index))
        {
            of.articulation = TB_ARTICULATION_SLIDE;
        }
        else if (facts->is_joined && of.articulation == TB_ARTICULATION_NORMAL &&
                 !from->is_struck && is_alone(from, index))
        {
            of.articulation = TB_ARTICULATION_LEGATO;
        }
        if (facts->leads && !note->is_grace)
        {
            of.length = plus(from, of.length, part_of(1, OVERLAP_DENOMINATOR));
        }
    }
    play_ornaments(from, event, &of);
    const double end =
        event->played.numerator == 0 && event->quarters.numerator == 0
            ? 0.0
            : tb_fraction_to_double(event->played) + tb_fraction_to_double(event->quarters);
    from->held_until = end > from->held_until ? end : from->held_until;
}

/* ---------------------------------------------------------------------------
 * What is known of a part before it is played.
 * ------------------------------------------------------------------------- */

static size_t note_before(const performer *from, size_t note)
{
    for (size_t index = note; index > 0; index--)
    {
        const tb_musicxml_note *const other = &from->notes[index - 1];
        if (!other->is_chord && !other->is_grace &&
            tb_text_equal(other->voice, from->notes[note].voice))
        {
            return other->kind == TB_MUSICXML_REST ? TB_MUSICXML_NO_NOTE : index - 1;
        }
    }
    return TB_MUSICXML_NO_NOTE;
}

static void join(performer *from, size_t note, bool slid)
{
    const size_t before = note_before(from, note);
    if (before != TB_MUSICXML_NO_NOTE)
    {
        from->facts[note].is_joined = from->facts[note].is_joined || !slid;
        from->facts[note].is_slid = from->facts[note].is_slid || slid;
        from->facts[before].leads = true;
    }
}

static void read_slurs(performer *from)
{
    size_t count = 0;
    const tb_musicxml_span *const slurs = tb_musicxml_slurs(from->score, from->part, &count);
    for (size_t index = 0; index < count; index++)
    {
        const size_t first = slurs[index].first_note;
        const size_t last = slurs[index].last_note;
        if (first == TB_MUSICXML_NO_NOTE || last == TB_MUSICXML_NO_NOTE)
        {
            continue;
        }
        for (size_t note = first + 1; note <= last; note++)
        {
            const tb_musicxml_note *const of = &from->notes[note];
            if (of->kind == TB_MUSICXML_PITCHED && !of->is_chord && !of->is_grace &&
                tb_text_equal(of->voice, from->notes[first].voice))
            {
                join(from, note, false);
            }
        }
    }
}

static void read_signs(performer *from)
{
    from->signs = tb_musicxml_signs(from->score, from->part, &from->sign_count);
    size_t sign = 0;
    for (size_t note = 0; note < from->note_count; note++)
    {
        while (sign < from->sign_count && from->signs[sign].note < note)
        {
            sign++;
        }
        from->facts[note].first_sign = sign;
    }
    for (size_t index = 0; index < from->sign_count; index++)
    {
        const tb_musicxml_sign *const of = &from->signs[index];
        if (of->end != TB_MUSICXML_END_STOP)
        {
            continue;
        }
        if (of->family == TB_MUSICXML_SIGN_GLIDE)
        {
            join(from, of->note, true);
        }
        else if (tb_text_equal(of->name, TB_TEXT("hammer-on")) ||
                 tb_text_equal(of->name, TB_TEXT("pull-off")))
        {
            join(from, of->note, false);
        }
    }
}

static bool is_struck(const performer *from)
{
    static const tb_text names[] = {TB_TEXT_INIT("piano"), TB_TEXT_INIT("electric-piano"),
                                    TB_TEXT_INIT("genesis-bell"), TB_TEXT_INIT("opl-chimes")};
    const tb_text name = tb_text_from_cstr(tb_score_instrument(from->score, from->part, 0));
    for (size_t index = 0; index < sizeof(names) / sizeof(names[0]); index++)
    {
        if (tb_text_equal(names[index], name))
        {
            return true;
        }
    }
    return from->is_kit;
}

/* The pedal, wherever its music comes round. */
static void play_pedal(performer *from)
{
    size_t count = 0;
    const tb_musicxml_mark *const marks = tb_musicxml_marks(from->score, from->part, &count);
    for (size_t index = 0; index < from->playback.order.passage_count && !from->options.no_pedal;
         index++)
    {
        const tb_musicxml_passage *const passage = &from->playback.order.passages[index];
        for (size_t at = 0; at < count; at++)
        {
            const tb_musicxml_mark *const mark = &marks[at];
            if (mark->kind != TB_MUSICXML_MARK_PEDAL ||
                tb_fraction_compare(mark->place.onset, passage->start) < 0 ||
                tb_fraction_compare(mark->place.onset, passage->end) > 0)
            {
                continue;
            }
            const tb_fraction played =
                plus(from, passage->played, minus(from, mark->place.onset, passage->start));
            const bool up = tb_text_equal(mark->text, TB_TEXT("stop")) ||
                            tb_text_equal(mark->text, TB_TEXT("change")) ||
                            tb_text_equal(mark->text, TB_TEXT("discontinue"));
            const bool down = tb_text_equal(mark->text, TB_TEXT("start")) ||
                              tb_text_equal(mark->text, TB_TEXT("change")) ||
                              tb_text_equal(mark->text, TB_TEXT("sostenuto")) ||
                              tb_text_equal(mark->text, TB_TEXT("resume"));
            /* One at the end of a passage is of it only when it lets go: what is pressed there is
             * for the music after it. */
            const bool at_end = tb_fraction_compare(mark->place.onset, passage->end) == 0;
            if (up)
            {
                add_change(from, TB_MUSIC_SUSTAIN, played, part_of(0, 1), 0.0, 0.0);
            }
            if (down && !at_end)
            {
                add_change(from, TB_MUSIC_SUSTAIN, played, part_of(0, 1), 0.0, 1.0);
            }
        }
    }
}

static void play_part(performer *from, size_t part)
{
    tb_musicxml_part of = TB_ZERO;
    char name[TB_SEQUENCE_NAME_SIZE] = {0};
    const tb_arena_mark before = tb_arena_get_mark(from->arena);
    tb_musicxml_part_at(from->score, part, &of);
    (void)tb_fmt_buffer(name, sizeof(name), "%.*s", (int)of.name.length, of.name.bytes);
    from->part = part;
    from->notes = tb_musicxml_notes(from->score, part, &from->note_count);
    from->facts = (note_facts *)tb_arena_calloc(from->arena, from->note_count + 1,
                                                sizeof(note_facts), TB_ALIGN_OF(note_facts));
    from->loudness = tb_score_read_loudness(from->score, part, from->arena);
    from->is_kit = tb_score_is_kit(from->score, part);
    from->is_struck = is_struck(from);
    from->held_until = 0.0;
    from->instrument = 0;
    read_signs(from);
    read_slurs(from);
    keep(from, tb_sequence_add_track(from->sequence, name, NULL));
    for (size_t index = 0; index < from->playback.event_count && !from->failed; index++)
    {
        if (from->playback.events[index].part == part)
        {
            play_event(from, index);
        }
    }
    play_pedal(from);
    tb_arena_rewind(from->arena, before);
}

/* ---------------------------------------------------------------------------
 * What is the whole score's.
 * ------------------------------------------------------------------------- */

static double tempo_at(const performer *from, tb_fraction played)
{
    double tempo = tb_fraction_to_double(from->playback.tempos[0].tempo);
    for (size_t index = 1; index < from->playback.tempo_count &&
                           tb_fraction_compare(from->playback.tempos[index].played, played) <= 0;
         index++)
    {
        tempo = tb_fraction_to_double(from->playback.tempos[index].tempo);
    }
    return tempo;
}

static void set_tempo(performer *from, tb_fraction at, double tempo)
{
    const double most = tempo < 1000.0 ? tempo : 1000.0;
    keep(from, tb_sequence_set_tempo(from->sequence, at, most > 1.0 ? most : 1.0));
}

/* The time under a fermata is as long again. Two notes under one, in two parts, are one. */
static void hold_fermatas(performer *from)
{
    tb_fraction until = TB_FRACTION_ZERO;
    for (size_t index = 0; index < from->playback.event_count; index++)
    {
        const tb_musicxml_event *const event = &from->playback.events[index];
        size_t count = 0;
        const tb_musicxml_note *const notes = tb_musicxml_notes(from->score, event->part, &count);
        for (size_t note = event->note; note < count;)
        {
            const tb_fraction at =
                plus(from, event->played, minus(from, notes[note].onset, notes[event->note].onset));
            if (notes[note].has_fermata && is_above_zero(notes[note].duration) &&
                tb_fraction_compare(at, until) >= 0)
            {
                until = plus(from, at, notes[note].duration);
                set_tempo(from, at, tempo_at(from, at) / FERMATA);
                set_tempo(from, until, tempo_at(from, until));
            }
            if (notes[note].tied_to == TB_MUSICXML_NO_NOTE || notes[note].tied_to <= note)
            {
                break;
            }
            note = notes[note].tied_to;
        }
    }
}

static void set_meter(performer *from, const tb_musicxml_time *time, tb_fraction at)
{
    if (!time->is_senza_misura)
    {
        /* One that a sequence does not know is only not counted. */
        keep(from, tb_sequence_set_meter(from->sequence, at, time->beats, time->beat_type));
    }
}

static void set_meters(performer *from)
{
    size_t count = 0;
    const tb_musicxml_time *const times_of =
        tb_musicxml_part_count(from->score) > 0 ? tb_musicxml_times(from->score, 0, &count) : NULL;
    for (size_t index = 0; index < from->playback.order.passage_count; index++)
    {
        const tb_musicxml_passage *const passage = &from->playback.order.passages[index];
        const tb_musicxml_time *const held = tb_musicxml_time_at(from->score, 0, 1, passage->start);
        if (held != NULL)
        {
            set_meter(from, held, passage->played);
        }
        for (size_t at = 0; at < count; at++)
        {
            if (tb_fraction_compare(times_of[at].place.onset, passage->start) > 0 &&
                tb_fraction_compare(times_of[at].place.onset, passage->end) < 0)
            {
                set_meter(from, &times_of[at],
                          plus(from, passage->played,
                               minus(from, times_of[at].place.onset, passage->start)));
            }
        }
    }
}

static void play_all(performer *from)
{
    for (size_t index = 0; index < from->playback.tempo_count; index++)
    {
        set_tempo(from, from->playback.tempos[index].played,
                  tb_fraction_to_double(from->playback.tempos[index].tempo));
    }
    if (!from->options.no_fermatas)
    {
        hold_fermatas(from);
    }
    set_meters(from);
    for (size_t part = 0; part < tb_musicxml_part_count(from->score) && !from->failed; part++)
    {
        play_part(from, part);
    }
    keep(from, tb_sequence_set_end(from->sequence, from->playback.order.length));
}

tb_musicxml_result tb_score_perform(const tb_musicxml_score *score, const tb_score_options *options,
                                    const tb_allocator *allocator, tb_sequence **sequence,
                                    tb_musicxml_error *error)
{
    performer from = TB_ZERO;
    *sequence = NULL;
    from.score = score;
    if (options != NULL)
    {
        from.options = *options;
    }
    from.arena = tb_arena_create(0);
    tb_musicxml_result result =
        tb_musicxml_play(score, &from.options.playing, NULL, from.arena, &from.playback, error);
    if (result != TB_MUSICXML_OK)
    {
        goto cleanup;
    }
    from.sequence = tb_sequence_create(allocator);
    play_all(&from);
    if (from.failed)
    {
        result = TB_MUSICXML_TOO_LARGE;
        if (error != NULL)
        {
            *error = TB_LITERAL(tb_musicxml_error){
                .result = result, .reason = "its performance is more than a sequence holds"};
        }
        tb_sequence_destroy(from.sequence);
        goto cleanup;
    }
    *sequence = from.sequence;
cleanup:
    tb_arena_destroy(from.arena);
    return result;
}
