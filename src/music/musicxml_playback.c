/* What sounds when a score is played: the order of its music, its tempos, and
 * every note that is struck, in seconds. Time stays a fraction until the last
 * step, so that no rounding adds up. */
#include "musicxml_internal.h"

#include "badger/allocator.h"
#include "badger/assert.h"

#include <string.h>

#define TB_MX_USUAL_TEMPO 120
#define TB_MX_SECONDS_A_MINUTE 60.0
#define TB_MX_NO_EVENT SIZE_MAX
/* How many events back a tie over a repeat or a jump is sought. */
#define TB_MX_OPEN_REACH ((size_t)1024)

/* Marks of one kind from every part, in the order of time. Where two are at one time the last of
 * them holds. */
typedef struct tb_mx_marks
{
    const tb_musicxml_mark **items;
    size_t count;
} tb_mx_marks;

/* How far an event is held, without its swing. */
typedef struct tb_mx_hold
{
    size_t note;   /* The last note of it, */
    uint32_t time; /* and which time that is played. */
    tb_fraction written;
    tb_fraction played;
} tb_mx_hold;

/* All that is worked with. */
typedef struct tb_mx_player
{
    const tb_musicxml_score *score;
    tb_musicxml_error *error;
    const tb_allocator *memory;
    tb_arena *arena;
    tb_musicxml_playback *playback;
    tb_fraction first_tempo;
    size_t room; /* For marks. */
    tb_mx_marks tempos;
    tb_mx_marks swings;
    tb_musicxml_event *events;
    size_t event_room;
    size_t event_count;
    tb_mx_hold *holds;   /* Of each event. */
    size_t *last_events; /* For each note of a part, the event that it may be tied on from. */
    size_t last_room;
} tb_mx_player;

static tb_musicxml_result tb_mx_fail_playback(const tb_mx_player *player, tb_musicxml_fault fault,
                                              const char *reason)
{
    return tb_mx_fail_at(player->error, player->score->document, TB_MUSICXML_TOO_LARGE, fault,
                         tb_xml_root(player->score->document), reason);
}

static tb_musicxml_result tb_mx_fail_long(const tb_mx_player *player)
{
    return tb_mx_fail_playback(player, TB_MUSICXML_FAULT_RANGE,
                               "the score is too long to be held as it is played");
}

/* -------------------------------------------------------------------------
 * Marks.
 * ------------------------------------------------------------------------- */

/* By time. At one time a tempo to play at is after a metronome mark, which is only drawn. */
static int tb_mx_compare_played_marks(const void *left, const void *right, void *context)
{
    const tb_musicxml_mark *const one = *(const tb_musicxml_mark *const *)left;
    const tb_musicxml_mark *const other = *(const tb_musicxml_mark *const *)right;
    const int order = tb_fraction_compare(one->place.onset, other->place.onset);
    const bool is_drawn = one->kind == TB_MUSICXML_MARK_METRONOME;
    (void)context;
    if (order != 0)
    {
        return order;
    }
    if (is_drawn != (other->kind == TB_MUSICXML_MARK_METRONOME))
    {
        return is_drawn ? -1 : 1;
    }
    return (int)(one->place.node > other->place.node) - (int)(one->place.node < other->place.node);
}

static void tb_mx_sort_marks(tb_mx_marks *marks)
{
    if (marks->count > 1)
    {
        tb_sort((void *)marks->items, marks->count, sizeof(*marks->items),
                tb_mx_compare_played_marks, NULL);
    }
}

static void tb_mx_gather_marks(tb_mx_player *player)
{
    for (size_t part = 0; part < player->score->part_count; part++)
    {
        size_t count = 0;
        const tb_musicxml_mark *const marks = tb_musicxml_marks(player->score, part, &count);
        for (size_t index = 0; index < count; index++)
        {
            const tb_musicxml_mark *const mark = &marks[index];
            /* Room was made for as many as there are. */
            TB_ASSERT(player->swings.items != NULL && player->tempos.items != NULL);
            if (mark->kind == TB_MUSICXML_MARK_SWING)
            {
                player->swings.items[player->swings.count] = mark;
                player->swings.count++;
            }
            else if ((mark->kind == TB_MUSICXML_MARK_TEMPO ||
                      mark->kind == TB_MUSICXML_MARK_METRONOME) &&
                     mark->tempo.numerator > 0)
            {
                player->tempos.items[player->tempos.count] = mark;
                player->tempos.count++;
            }
        }
    }
    tb_mx_sort_marks(&player->tempos);
    tb_mx_sort_marks(&player->swings);
}

/* How many marks are at a time or before it. */
static size_t tb_mx_marks_until(const tb_mx_marks *marks, tb_fraction time)
{
    size_t low = 0;
    size_t high = marks->count;
    TB_ASSERT(marks->items != NULL || marks->count == 0);
    while (low < high)
    {
        const size_t middle = low + (high - low) / 2;
        if (tb_fraction_compare(marks->items[middle]->place.onset, time) <= 0)
        {
            low = middle + 1;
        }
        else
        {
            high = middle;
        }
    }
    return low;
}

/* The mark that holds at a time, of those that are for this time through. */
static const tb_musicxml_mark *tb_mx_mark_at(const tb_mx_marks *marks, tb_fraction time,
                                             uint32_t pass)
{
    for (size_t index = tb_mx_marks_until(marks, time); index > 0; index--)
    {
        TB_ASSERT(marks->items != NULL);
        if (tb_musicxml_is_for(marks->items[index - 1]->times, pass))
        {
            return marks->items[index - 1];
        }
    }
    return NULL;
}

/* -------------------------------------------------------------------------
 * Tempos.
 * ------------------------------------------------------------------------- */

/* When a place in a passage is played. */
static bool tb_mx_played_in(const tb_musicxml_passage *passage, tb_fraction written,
                            tb_fraction *played)
{
    return tb_fraction_subtract(written, passage->start, played) &&
           tb_fraction_add(passage->played, *played, played);
}

/* Add a tempo, unless it is the one there is. `tempos` is NULL while they are counted. */
static void tb_mx_add_tempo(tb_musicxml_tempo *tempos, size_t *count, tb_musicxml_tempo *last,
                            tb_fraction played, tb_fraction tempo)
{
    tb_fraction quarters = TB_FRACTION_ZERO;
    if (*count > 0 && tb_fraction_compare(last->tempo, tempo) == 0)
    {
        return;
    }
    if (*count > 0 && tb_fraction_subtract(played, last->played, &quarters))
    {
        last->seconds += tb_fraction_to_double(quarters) * TB_MX_SECONDS_A_MINUTE /
                         tb_fraction_to_double(last->tempo);
    }
    last->played = played;
    last->tempo = tempo;
    if (tempos != NULL)
    {
        tempos[*count] = *last;
    }
    (*count)++;
}

static bool tb_mx_walk_tempos(const tb_mx_player *player, tb_musicxml_tempo *tempos, size_t *count)
{
    const tb_fraction zero = TB_FRACTION_ZERO;
    const tb_musicxml_order *const order = &player->playback->order;
    tb_musicxml_tempo last = TB_ZERO;
    *count = 0;
    for (size_t index = 0; index < order->passage_count; index++)
    {
        const tb_musicxml_passage *const passage = &order->passages[index];
        const tb_musicxml_mark *const held =
            tb_mx_mark_at(&player->tempos, passage->start, passage->time);
        tb_mx_add_tempo(tempos, count, &last, passage->played,
                        held != NULL ? held->tempo : player->first_tempo);
        for (size_t at = tb_mx_marks_until(&player->tempos, passage->start);
             at < player->tempos.count; at++)
        {
            const tb_musicxml_mark *const mark = player->tempos.items[at];
            tb_fraction played = TB_FRACTION_ZERO;
            if (tb_fraction_compare(mark->place.onset, passage->end) >= 0)
            {
                break;
            }
            /* Of several at one time, the last is the one that holds. */
            if (!tb_musicxml_is_for(mark->times, passage->time) ||
                tb_mx_mark_at(&player->tempos, mark->place.onset, passage->time) != mark)
            {
                continue;
            }
            if (!tb_mx_played_in(passage, mark->place.onset, &played))
            {
                return false;
            }
            tb_mx_add_tempo(tempos, count, &last, played, mark->tempo);
        }
    }
    if (*count == 0)
    {
        tb_mx_add_tempo(tempos, count, &last, zero, player->first_tempo);
    }
    return true;
}

static tb_musicxml_result tb_mx_make_tempos(tb_mx_player *player)
{
    tb_musicxml_tempo *tempos = NULL;
    size_t count = 0;
    if (!tb_mx_walk_tempos(player, NULL, &count))
    {
        return tb_mx_fail_long(player);
    }
    tempos = (tb_musicxml_tempo *)tb_arena_try_calloc(
        player->arena, count, sizeof(tb_musicxml_tempo), TB_ALIGN_OF(tb_musicxml_tempo));
    if (tempos == NULL)
    {
        return tb_mx_fail_memory_of(player->error);
    }
    (void)tb_mx_walk_tempos(player, tempos, &count);
    player->playback->tempos = tempos;
    player->playback->tempo_count = count;
    return TB_MUSICXML_OK;
}

/* -------------------------------------------------------------------------
 * Swing.
 * ------------------------------------------------------------------------- */

/* How far the beats of a measure are from its start: a pickup's are counted from its end. */
static bool tb_mx_beat_shift(const tb_mx_player *player, size_t part, size_t measure,
                             tb_fraction *shift)
{
    const tb_mx_measure_time *const time = &player->score->times[measure];
    const tb_musicxml_time *const signature =
        measure == 0 ? tb_musicxml_time_at(player->score, part, 1, time->start) : NULL;
    const tb_fraction zero = TB_FRACTION_ZERO;
    *shift = zero;
    return signature == NULL || tb_fraction_compare(signature->length, time->length) <= 0 ||
           tb_fraction_subtract(signature->length, time->length, shift);
}

/* Move a time of a measure that is on the second of two swung notes. false on overflow. */
static bool tb_mx_swing_time(const tb_musicxml_mark *swing, tb_fraction unit, tb_fraction shift,
                             tb_fraction *time)
{
    const int64_t both = (int64_t)swing->swing_first + (int64_t)swing->swing_second;
    tb_fraction share = TB_FRACTION_ZERO;
    tb_fraction units = TB_FRACTION_ZERO;
    tb_fraction moved = TB_FRACTION_ZERO;
    if (!tb_fraction_add(*time, shift, &units) || !tb_fraction_divide(units, unit, &units))
    {
        return false;
    }
    if (units.denominator != 1 || units.numerator % 2 == 0)
    {
        return true;
    }
    /* From the middle of the two to where the first of them ends. */
    return tb_fraction_make((int64_t)swing->swing_first * 2 - both, both, &share) &&
           tb_fraction_multiply(share, unit, &moved) && tb_fraction_add(*time, moved, time);
}

/* Find when a note of a passage begins and ends, in the score as written, with its swing. */
static bool tb_mx_swing_note(const tb_mx_player *player, const tb_musicxml_passage *passage,
                             size_t part, const tb_musicxml_note *note, tb_fraction *onset,
                             tb_fraction *end)
{
    const tb_mx_measure_time *const measure = &player->score->times[note->measure];
    const tb_musicxml_mark *const swing =
        tb_mx_mark_at(&player->swings, note->onset, passage->time);
    tb_fraction begins = note->offset;
    tb_fraction ends = TB_FRACTION_ZERO;
    tb_fraction unit = TB_FRACTION_ZERO;
    tb_fraction shift = TB_FRACTION_ZERO;
    if (!tb_fraction_add(begins, note->duration, &ends))
    {
        return false;
    }
    if (swing != NULL && swing->swing_first != swing->swing_second && note->type >= swing->beat &&
        note->actual_notes == note->normal_notes && !note->is_grace &&
        tb_musicxml_written_length(swing->beat, 0, &unit))
    {
        /* Where a measure ends the next begins, which is on a beat. */
        const bool ends_within = tb_fraction_compare(ends, measure->length) < 0;
        if (!tb_mx_beat_shift(player, part, note->measure, &shift) ||
            !tb_mx_swing_time(swing, unit, shift, &begins) ||
            (ends_within && !tb_mx_swing_time(swing, unit, shift, &ends)))
        {
            return false;
        }
    }
    return tb_fraction_add(measure->start, begins, onset) &&
           tb_fraction_add(measure->start, ends, end);
}

/* -------------------------------------------------------------------------
 * Events.
 * ------------------------------------------------------------------------- */

/* Whether the last note of an event is tied on, the time that it was played. */
static bool tb_mx_is_held_on(const tb_mx_part *music, const tb_mx_hold *hold)
{
    const tb_musicxml_note *const note = &music->notes[hold->note];
    return note->begins_tie && tb_musicxml_is_for(note->begin_tie_times, hold->time);
}

/* Whether the music has gone straight on from the end of an event to a note. A note of a broken
 * chord may end before the one it is tied to begins. */
static bool tb_mx_leads_to(const tb_mx_hold *hold, const tb_musicxml_note *note, tb_fraction played)
{
    tb_fraction written = TB_FRACTION_ZERO;
    return tb_fraction_subtract(note->onset, hold->written, &written) &&
           tb_fraction_subtract(played, hold->played, &played) &&
           tb_fraction_compare(written, played) == 0;
}

/* Find the event that a note is tied to, as the music is played: the one of the note its tie comes
 * from, or one that was left open before a repeat or a jump. */
static size_t tb_mx_find_tied_event(const tb_mx_player *player, size_t first_event, size_t part,
                                    size_t position, uint32_t time, tb_fraction played)
{
    const tb_mx_part *const music = &player->score->parts[part];
    const tb_musicxml_note *const note = &music->notes[position];
    if (!note->ends_tie || !tb_musicxml_is_for(note->end_tie_times, time))
    {
        return TB_MX_NO_EVENT;
    }
    if (note->tied_from != TB_MUSICXML_NO_NOTE)
    {
        const size_t event = player->last_events[note->tied_from];
        if (event != TB_MX_NO_EVENT && tb_mx_is_held_on(music, &player->holds[event]) &&
            tb_mx_leads_to(&player->holds[event], note, played))
        {
            return event;
        }
    }
    for (size_t index = player->event_count;
         index > first_event && player->event_count - index < TB_MX_OPEN_REACH; index--)
    {
        const tb_mx_hold *const hold = &player->holds[index - 1];
        const tb_musicxml_note *const before = &music->notes[hold->note];
        if (tb_mx_is_held_on(music, hold) && player->last_events[hold->note] == index - 1 &&
            tb_fraction_compare(before->sounding, note->sounding) == 0 &&
            tb_fraction_compare(hold->played, played) == 0)
        {
            return index - 1;
        }
    }
    return TB_MX_NO_EVENT;
}

/* Put a note in an event, as its last. */
static bool tb_mx_hold_note(tb_mx_player *player, size_t index, const tb_musicxml_passage *passage,
                            const tb_musicxml_note *note, size_t position)
{
    tb_mx_hold *const hold = &player->holds[index];
    hold->note = position;
    hold->time = passage->time;
    player->last_events[position] = index;
    return tb_fraction_add(note->onset, note->duration, &hold->written) &&
           tb_mx_played_in(passage, hold->written, &hold->played);
}

/* Play a note: as an event, or as more of one. */
static tb_musicxml_result tb_mx_play_note(tb_mx_player *player, size_t first_event,
                                          const tb_musicxml_passage *passage, size_t part,
                                          size_t position)
{
    const tb_musicxml_note *const note = &player->score->parts[part].notes[position];
    tb_fraction plain = TB_FRACTION_ZERO;
    tb_fraction onset = TB_FRACTION_ZERO;
    tb_fraction end = TB_FRACTION_ZERO;
    size_t index = TB_MX_NO_EVENT;
    if (note->kind == TB_MUSICXML_REST || note->is_cue ||
        !tb_musicxml_is_for(note->times, passage->time))
    {
        return TB_MUSICXML_OK;
    }
    if (!tb_mx_played_in(passage, note->onset, &plain) ||
        !tb_mx_swing_note(player, passage, part, note, &onset, &end) ||
        !tb_mx_played_in(passage, onset, &onset) || !tb_mx_played_in(passage, end, &end))
    {
        return tb_mx_fail_long(player);
    }
    /* Room was made for every note of every passage. */
    TB_ASSERT(player->events != NULL && player->holds != NULL && player->last_events != NULL);
    index = tb_mx_find_tied_event(player, first_event, part, position, passage->time, plain);
    if (index == TB_MX_NO_EVENT)
    {
        TB_ASSERT(player->event_count < player->event_room);
        index = player->event_count;
        player->event_count++;
        player->events[index].played = onset;
        player->events[index].part = part;
        player->events[index].note = position;
        player->events[index].time = passage->time;
    }
    else
    {
        /* The tie is used: when the music comes back here, it is struck. */
        player->last_events[player->holds[index].note] = TB_MX_NO_EVENT;
    }
    return tb_mx_hold_note(player, index, passage, note, position) &&
                   tb_fraction_subtract(end, player->events[index].played,
                                        &player->events[index].quarters)
               ? TB_MUSICXML_OK
               : tb_mx_fail_long(player);
}

/* The first note that is played from a place on. Grace notes that end a measure are at the time the
 * next one begins, and are played with the one they are written in. */
static size_t tb_mx_first_from(const tb_mx_player *player, size_t part, tb_fraction written)
{
    const tb_mx_part *const music = &player->score->parts[part];
    size_t first = tb_musicxml_find_note(player->score, part, written);
    while (first < music->note_count)
    {
        const tb_musicxml_note *const note = &music->notes[first];
        if (note->offset.numerator == 0 || tb_fraction_compare(note->onset, written) != 0 ||
            tb_fraction_compare(note->offset, player->score->times[note->measure].length) != 0)
        {
            break;
        }
        first++;
    }
    return first;
}

/* Find the notes of a passage: how many, from the first. */
static size_t tb_mx_notes_in(const tb_mx_player *player, const tb_musicxml_passage *passage,
                             size_t part, size_t *first)
{
    *first = tb_mx_first_from(player, part, passage->start);
    return tb_mx_first_from(player, part, passage->end) - *first;
}

static tb_musicxml_result tb_mx_make_event_room(tb_mx_player *player)
{
    const tb_musicxml_order *const order = &player->playback->order;
    for (size_t part = 0; part < player->score->part_count; part++)
    {
        const size_t notes = player->score->parts[part].note_count;
        player->last_room = notes > player->last_room ? notes : player->last_room;
        for (size_t index = 0; index < order->passage_count; index++)
        {
            size_t first = 0;
            player->event_room += tb_mx_notes_in(player, &order->passages[index], part, &first);
            if (player->event_room > TB_MUSICXML_MOST_EVENTS)
            {
                player->event_room = 0;
                player->last_room = 0;
                return tb_mx_fail_playback(player, TB_MUSICXML_FAULT_LIMIT,
                                           "the score has more notes than can be played");
            }
        }
    }
    if (player->event_room == 0)
    {
        return TB_MUSICXML_OK;
    }
    player->events = (tb_musicxml_event *)tb_allocator_try_calloc(
        player->memory, player->event_room, sizeof(tb_musicxml_event),
        TB_ALIGN_OF(tb_musicxml_event));
    player->holds = (tb_mx_hold *)tb_allocator_try_calloc(
        player->memory, player->event_room, sizeof(tb_mx_hold), TB_ALIGN_OF(tb_mx_hold));
    player->last_events = (size_t *)tb_allocator_try_calloc(player->memory, player->last_room,
                                                            sizeof(size_t), TB_ALIGN_OF(size_t));
    return player->events != NULL && player->holds != NULL && player->last_events != NULL
               ? TB_MUSICXML_OK
               : tb_mx_fail_memory_of(player->error);
}

/* By time and part, and then as they are played, which is the order they were made in: until the
 * events are sorted, that is what `seconds` holds. */
static int tb_mx_compare_events(const void *left, const void *right, void *context)
{
    const tb_musicxml_event *const one = (const tb_musicxml_event *)left;
    const tb_musicxml_event *const other = (const tb_musicxml_event *)right;
    const int order = tb_fraction_compare(one->played, other->played);
    (void)context;
    if (order != 0)
    {
        return order;
    }
    if (one->part != other->part)
    {
        return one->part < other->part ? -1 : 1;
    }
    return (int)(one->seconds > other->seconds) - (int)(one->seconds < other->seconds);
}

/* Put the events in their order and in seconds, and keep them. */
static tb_musicxml_result tb_mx_keep_events(tb_mx_player *player)
{
    tb_musicxml_playback *const playback = player->playback;
    tb_musicxml_event *kept = NULL;
    if (player->event_count == 0)
    {
        return TB_MUSICXML_OK;
    }
    for (size_t index = 0; index < player->event_count; index++)
    {
        player->events[index].seconds = (double)index;
    }
    if (player->event_count > 1)
    {
        tb_sort(player->events, player->event_count, sizeof(*player->events), tb_mx_compare_events,
                NULL);
    }
    for (size_t index = 0; index < player->event_count; index++)
    {
        tb_musicxml_event *const event = &player->events[index];
        tb_fraction end = TB_FRACTION_ZERO;
        if (!tb_fraction_add(event->played, event->quarters, &end))
        {
            return tb_mx_fail_long(player);
        }
        event->seconds = tb_musicxml_seconds_at(playback, event->played);
        event->duration = tb_musicxml_seconds_at(playback, end) - event->seconds;
    }
    kept = (tb_musicxml_event *)tb_arena_try_calloc(player->arena, player->event_count,
                                                    sizeof(tb_musicxml_event),
                                                    TB_ALIGN_OF(tb_musicxml_event));
    if (kept == NULL)
    {
        return tb_mx_fail_memory_of(player->error);
    }
    memcpy(kept, player->events, player->event_count * sizeof(*kept));
    playback->events = kept;
    playback->event_count = player->event_count;
    return TB_MUSICXML_OK;
}

static tb_musicxml_result tb_mx_make_events(tb_mx_player *player)
{
    const tb_musicxml_order *const order = &player->playback->order;
    tb_musicxml_result result = tb_mx_make_event_room(player);
    for (size_t part = 0; result == TB_MUSICXML_OK && part < player->score->part_count; part++)
    {
        const size_t first_event = player->event_count;
        for (size_t note = 0;
             player->last_events != NULL && note < player->score->parts[part].note_count; note++)
        {
            player->last_events[note] = TB_MX_NO_EVENT;
        }
        for (size_t index = 0; index < order->passage_count; index++)
        {
            size_t first = 0;
            const size_t count = tb_mx_notes_in(player, &order->passages[index], part, &first);
            for (size_t note = first; result == TB_MUSICXML_OK && note < first + count; note++)
            {
                result = tb_mx_play_note(player, first_event, &order->passages[index], part, note);
            }
        }
    }
    return result == TB_MUSICXML_OK ? tb_mx_keep_events(player) : result;
}

/* -------------------------------------------------------------------------
 * The whole.
 * ------------------------------------------------------------------------- */

static bool tb_mx_make_player(tb_mx_player *player)
{
    for (size_t part = 0; part < player->score->part_count; part++)
    {
        player->room += player->score->parts[part].marks.count;
    }
    if (player->room == 0)
    {
        return true;
    }
    player->tempos.items = (const tb_musicxml_mark **)tb_allocator_try_calloc(
        player->memory, player->room, sizeof(tb_musicxml_mark *), TB_ALIGN_OF(tb_musicxml_mark *));
    player->swings.items = (const tb_musicxml_mark **)tb_allocator_try_calloc(
        player->memory, player->room, sizeof(tb_musicxml_mark *), TB_ALIGN_OF(tb_musicxml_mark *));
    return player->tempos.items != NULL && player->swings.items != NULL;
}

static void tb_mx_free_player(tb_mx_player *player)
{
    tb_allocator_free_array(player->memory, (void *)player->tempos.items, player->room,
                            sizeof(tb_musicxml_mark *), TB_ALIGN_OF(tb_musicxml_mark *));
    tb_allocator_free_array(player->memory, (void *)player->swings.items, player->room,
                            sizeof(tb_musicxml_mark *), TB_ALIGN_OF(tb_musicxml_mark *));
    tb_allocator_free_array(player->memory, player->events, player->event_room,
                            sizeof(tb_musicxml_event), TB_ALIGN_OF(tb_musicxml_event));
    tb_allocator_free_array(player->memory, player->holds, player->event_room, sizeof(tb_mx_hold),
                            TB_ALIGN_OF(tb_mx_hold));
    tb_allocator_free_array(player->memory, player->last_events, player->last_room, sizeof(size_t),
                            TB_ALIGN_OF(size_t));
}

/* The tempo until the score gives one, to a thousandth. */
static tb_fraction tb_mx_first_tempo(const tb_musicxml_playing *playing)
{
    static const int64_t parts = 1000;
    static const double most = 1000000.0;
    tb_fraction tempo = TB_FRACTION_ZERO;
    const double asked = playing != NULL ? playing->tempo : 0.0;
    TB_ASSERT(asked >= 0.0 && asked <= most);
    if (!(asked * (double)parts >= 1.0) || asked > most ||
        !tb_fraction_make((int64_t)(asked * (double)parts + 0.5), parts, &tempo))
    {
        tempo.numerator = TB_MX_USUAL_TEMPO;
        tempo.denominator = 1;
    }
    return tempo;
}

tb_musicxml_result tb_musicxml_play(const tb_musicxml_score *score,
                                    const tb_musicxml_playing *playing,
                                    const tb_allocator *allocator, tb_arena *arena,
                                    tb_musicxml_playback *playback, tb_musicxml_error *error)
{
    const tb_allocator memory = tb_allocator_resolve(allocator);
    const tb_fraction zero = TB_FRACTION_ZERO;
    tb_musicxml_error found = TB_ZERO;
    tb_mx_player player = TB_ZERO;
    tb_arena_mark mark = TB_ZERO;
    tb_musicxml_result result = TB_MUSICXML_OK;
    TB_ASSERT(score != NULL && arena != NULL && playback != NULL);
    memset(playback, 0, sizeof(*playback));
    mark = tb_arena_get_mark(arena);
    player.score = score;
    player.error = &found;
    player.memory = &memory;
    player.arena = arena;
    player.playback = playback;
    player.first_tempo = tb_mx_first_tempo(playing);
    result = tb_musicxml_unfold(score, &memory, arena, &playback->order, &found);
    if (result == TB_MUSICXML_OK && !tb_mx_make_player(&player))
    {
        result = tb_mx_fail_memory_of(&found);
    }
    if (result == TB_MUSICXML_OK)
    {
        tb_mx_gather_marks(&player);
        player.swings.count = playing != NULL && playing->is_straight ? 0 : player.swings.count;
        result = tb_mx_make_tempos(&player);
    }
    if (result == TB_MUSICXML_OK)
    {
        playback->duration = tb_musicxml_seconds_at(playback, playback->order.length);
        result = tb_mx_make_events(&player);
    }
    tb_mx_free_player(&player);
    if (result != TB_MUSICXML_OK)
    {
        tb_arena_rewind(arena, mark);
        memset(playback, 0, sizeof(*playback));
        playback->order.length = zero;
    }
    if (error != NULL)
    {
        *error = found;
    }
    return result;
}

/* -------------------------------------------------------------------------
 * Time.
 * ------------------------------------------------------------------------- */

double tb_musicxml_seconds_at(const tb_musicxml_playback *playback, tb_fraction played)
{
    const tb_musicxml_tempo *tempo = NULL;
    size_t low = 1;
    size_t high = 0;
    TB_ASSERT(playback != NULL && playback->tempo_count > 0);
    high = playback->tempo_count;
    while (low < high)
    {
        const size_t middle = low + (high - low) / 2;
        if (tb_fraction_compare(playback->tempos[middle].played, played) <= 0)
        {
            low = middle + 1;
        }
        else
        {
            high = middle;
        }
    }
    tempo = &playback->tempos[low - 1];
    return tempo->seconds + (tb_fraction_to_double(played) - tb_fraction_to_double(tempo->played)) *
                                TB_MX_SECONDS_A_MINUTE / tb_fraction_to_double(tempo->tempo);
}

double tb_musicxml_played_at(const tb_musicxml_playback *playback, double seconds)
{
    const tb_musicxml_tempo *tempo = NULL;
    size_t low = 1;
    size_t high = 0;
    TB_ASSERT(playback != NULL && playback->tempo_count > 0);
    high = playback->tempo_count;
    while (low < high)
    {
        const size_t middle = low + (high - low) / 2;
        if (playback->tempos[middle].seconds <= seconds)
        {
            low = middle + 1;
        }
        else
        {
            high = middle;
        }
    }
    tempo = &playback->tempos[low - 1];
    return tb_fraction_to_double(tempo->played) + (seconds - tempo->seconds) *
                                                      tb_fraction_to_double(tempo->tempo) /
                                                      TB_MX_SECONDS_A_MINUTE;
}

size_t tb_musicxml_find_event(const tb_musicxml_playback *playback, double seconds)
{
    size_t low = 0;
    size_t high = 0;
    TB_ASSERT(playback != NULL);
    high = playback->event_count;
    while (low < high)
    {
        const size_t middle = low + (high - low) / 2;
        if (playback->events[middle].seconds < seconds)
        {
            low = middle + 1;
        }
        else
        {
            high = middle;
        }
    }
    return low;
}
