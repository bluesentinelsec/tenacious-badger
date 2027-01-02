#include "sequence_internal.h"

#include "badger/assert.h"
#include "badger/str.h"

#include <math.h>
#include <string.h>

#define MOST_SPANS ((size_t)65536)

static const tb_fraction zero = TB_FRACTION_ZERO;

const char *tb_sequence_result_name(tb_sequence_result result)
{
    switch (result)
    {
    case TB_SEQUENCE_OK:
        return "ok";
    case TB_SEQUENCE_INVALID:
        return "invalid argument";
    case TB_SEQUENCE_MALFORMED:
        return "malformed";
    case TB_SEQUENCE_UNSUPPORTED:
        return "unsupported";
    case TB_SEQUENCE_TOO_LARGE:
        return "too large";
    case TB_SEQUENCE_BUSY:
        return "busy";
    case TB_SEQUENCE_OUTPUT_FAILED:
        return "output failed";
    }
    return "unknown result";
}

tb_fraction tb_sequence_time(int64_t numerator, int64_t denominator)
{
    tb_fraction time = TB_FRACTION_ZERO;
    (void)tb_fraction_make(numerator, denominator, &time);
    return time;
}

static bool is_time(tb_fraction time)
{
    return time.denominator > 0 && time.numerator >= 0;
}

tb_sequence *tb_sequence_create(const tb_allocator *allocator)
{
    const tb_blocks blocks = tb_blocks_make(allocator);
    tb_sequence *const sequence = TB_BLOCKS_NEW(&blocks, tb_sequence);
    sequence->blocks = blocks;
    sequence->end = zero;
    (void)tb_sequence_set_tempo(sequence, zero, 120.0);
    (void)tb_sequence_set_meter(sequence, zero, 4, 4);
    return sequence;
}

void tb_sequence_destroy(tb_sequence *sequence)
{
    if (sequence == NULL)
    {
        return;
    }
    const tb_blocks blocks = sequence->blocks;
    for (size_t index = 0; index < sequence->track_count; index++)
    {
        tb_blocks_free(&blocks, sequence->tracks[index].notes);
        tb_blocks_free(&blocks, sequence->tracks[index].changes);
        tb_blocks_free(&blocks, sequence->tracks[index].parameters);
    }
    tb_blocks_free(&blocks, sequence->tracks);
    tb_blocks_free(&blocks, sequence->tempos);
    tb_blocks_free(&blocks, sequence->meters);
    tb_blocks_free(&blocks, sequence->swings);
    tb_blocks_free(&blocks, sequence->order);
    tb_blocks_free(&blocks, sequence);
}

/* A copy of an array; NULL of an empty one. */
static void *copy_array(const tb_blocks *blocks, const void *from, size_t count, size_t size)
{
    if (count == 0)
    {
        return NULL;
    }
    void *const copy = tb_blocks_calloc(blocks, count, size);
    memcpy(copy, from, count * size);
    return copy;
}

tb_sequence *tb_sequence_duplicate(const tb_sequence *sequence, const tb_allocator *allocator)
{
    TB_ASSERT(sequence != NULL);
    const tb_blocks blocks = tb_blocks_make(allocator);
    tb_sequence *const copy = TB_BLOCKS_NEW(&blocks, tb_sequence);
    *copy = *sequence;
    copy->blocks = blocks;
    copy->tracks = (tb_sequence_track *)copy_array(&blocks, sequence->tracks, sequence->track_count,
                                                   sizeof(*copy->tracks));
    for (size_t index = 0; index < copy->track_count; index++)
    {
        tb_sequence_track *const track = &copy->tracks[index];
        TB_ASSERT(copy->tracks != NULL);
        track->note_room = track->note_count;
        track->change_room = track->change_count;
        track->notes = (tb_sequence_note *)copy_array(&blocks, track->notes, track->note_count,
                                                      sizeof(*track->notes));
        track->changes = (tb_sequence_change *)copy_array(
            &blocks, track->changes, track->change_count, sizeof(*track->changes));
        track->parameters = (tb_track_parameter *)copy_array(
            &blocks, track->parameters, track->parameter_count, sizeof(*track->parameters));
    }
    copy->tempos = (tb_sequence_tempo *)copy_array(&blocks, sequence->tempos, sequence->tempo_count,
                                                   sizeof(*copy->tempos));
    copy->meters = (tb_sequence_meter *)copy_array(&blocks, sequence->meters, sequence->meter_count,
                                                   sizeof(*copy->meters));
    copy->swings = (tb_sequence_swing *)copy_array(&blocks, sequence->swings, sequence->swing_count,
                                                   sizeof(*copy->swings));
    copy->order = (tb_sequence_span *)copy_array(&blocks, sequence->order, sequence->order_count,
                                                 sizeof(*copy->order));
    return copy;
}

/* ---------------------------------------------------------------------------
 * Tracks.
 * ------------------------------------------------------------------------- */

static tb_sequence_track *track_of(const tb_sequence *sequence, size_t track)
{
    TB_ASSERT(sequence != NULL);
    TB_ASSERT(track < sequence->track_count);
    return &sequence->tracks[track];
}

tb_sequence_result tb_sequence_add_track(tb_sequence *sequence, const char *name, size_t *track)
{
    TB_ASSERT(sequence != NULL);
    TB_ASSERT(name != NULL);
    if (sequence->track_count == TB_SEQUENCE_MOST_TRACKS)
    {
        return TB_SEQUENCE_TOO_LARGE;
    }
    sequence->tracks = (tb_sequence_track *)tb_blocks_realloc_array(
        &sequence->blocks, sequence->tracks, sequence->track_count + 1, sizeof(*sequence->tracks));
    tb_sequence_track *const made = &sequence->tracks[sequence->track_count];
    memset(made, 0, sizeof(*made));
    size_t length = tb_str_length(name);
    length = length < TB_SEQUENCE_NAME_SIZE ? length : TB_SEQUENCE_NAME_SIZE - 1;
    /* Not in the middle of a character. */
    while (length > 0 && ((unsigned char)name[length] & 0xC0u) == 0x80u)
    {
        length--;
    }
    memcpy(made->name, name, length);
    if (track != NULL)
    {
        *track = sequence->track_count;
    }
    sequence->track_count++;
    return TB_SEQUENCE_OK;
}

size_t tb_sequence_track_count(const tb_sequence *sequence)
{
    TB_ASSERT(sequence != NULL);
    return sequence->track_count;
}

const char *tb_sequence_track_name(const tb_sequence *sequence, size_t track)
{
    return track_of(sequence, track)->name;
}

/* Room for one more of an array that grows by half. */
static void *make_room(const tb_blocks *blocks, void *array, size_t count, size_t *room,
                       size_t size)
{
    if (count < *room)
    {
        return array;
    }
    *room = *room + *room / 2 + 8;
    return tb_blocks_realloc_array(blocks, array, *room, size);
}

static bool move_end(tb_sequence *sequence, tb_fraction at, tb_fraction length)
{
    tb_fraction end = TB_FRACTION_ZERO;
    if (!tb_fraction_add(at, length, &end))
    {
        return false;
    }
    if (tb_fraction_is_below(sequence->end, end))
    {
        sequence->end = end;
    }
    return true;
}

tb_sequence_result tb_sequence_add_note(tb_sequence *sequence, size_t track,
                                        const tb_sequence_note *note)
{
    tb_sequence_track *const to = track_of(sequence, track);
    TB_ASSERT(note != NULL);
    if (!is_time(note->at) || !is_time(note->length) || note->length.numerator == 0 ||
        !(note->note >= 0.0f && note->note <= 127.0f) ||
        !(note->velocity >= 0.0f && note->velocity <= 1.0f) ||
        (unsigned)note->articulation >= TB_ARTICULATION_COUNT)
    {
        return TB_SEQUENCE_INVALID;
    }
    if (to->note_count == TB_SEQUENCE_MOST_EVENTS || !move_end(sequence, note->at, note->length))
    {
        return TB_SEQUENCE_TOO_LARGE;
    }
    to->notes = (tb_sequence_note *)make_room(&sequence->blocks, to->notes, to->note_count,
                                              &to->note_room, sizeof(*to->notes));
    to->notes[to->note_count] = *note;
    to->note_count++;
    return TB_SEQUENCE_OK;
}

size_t tb_sequence_note_count(const tb_sequence *sequence, size_t track)
{
    return track_of(sequence, track)->note_count;
}

tb_sequence_note tb_sequence_note_at(const tb_sequence *sequence, size_t track, size_t index)
{
    const tb_sequence_track *const from = track_of(sequence, track);
    TB_ASSERT(index < from->note_count);
    return from->notes[index];
}

void tb_sequence_remove_note(tb_sequence *sequence, size_t track, size_t index)
{
    tb_sequence_track *const from = track_of(sequence, track);
    TB_ASSERT(index < from->note_count);
    from->note_count--;
    memmove(from->notes + index, from->notes + index + 1,
            (from->note_count - index) * sizeof(*from->notes));
}

tb_sequence_result tb_sequence_parameter(tb_sequence *sequence, size_t track, const char *name,
                                         uint32_t *number)
{
    tb_sequence_track *const to = track_of(sequence, track);
    TB_ASSERT(name != NULL);
    TB_ASSERT(number != NULL);
    const size_t length = tb_str_length(name);
    if (length == 0 || length >= TB_SEQUENCE_PARAMETER_SIZE)
    {
        return TB_SEQUENCE_INVALID;
    }
    for (size_t index = 0; index < to->parameter_count; index++)
    {
        if (tb_str_equal(to->parameters[index].name, name))
        {
            *number = (uint32_t)index;
            return TB_SEQUENCE_OK;
        }
    }
    to->parameters = (tb_track_parameter *)tb_blocks_realloc_array(
        &sequence->blocks, to->parameters, to->parameter_count + 1, sizeof(*to->parameters));
    tb_track_parameter *const made = &to->parameters[to->parameter_count];
    memset(made, 0, sizeof(*made));
    memcpy(made->name, name, length);
    made->index = (uint32_t)to->parameter_count;
    *number = made->index;
    to->parameter_count++;
    return TB_SEQUENCE_OK;
}

size_t tb_sequence_parameter_count(const tb_sequence *sequence, size_t track)
{
    return track_of(sequence, track)->parameter_count;
}

const char *tb_sequence_parameter_name(const tb_sequence *sequence, size_t track, uint32_t number)
{
    const tb_sequence_track *const from = track_of(sequence, track);
    TB_ASSERT(number < from->parameter_count);
    return from->parameters[number].name;
}

void tb_sequence_bind_parameter(tb_sequence *sequence, size_t track, uint32_t number,
                                uint32_t index)
{
    const tb_sequence_track *const to = track_of(sequence, track);
    TB_ASSERT(number < to->parameter_count);
    to->parameters[number].index = index;
}

static bool is_change(tb_music_event_kind kind)
{
    return kind == TB_MUSIC_BEND || kind == TB_MUSIC_PRESSURE || kind == TB_MUSIC_EXPRESSION ||
           kind == TB_MUSIC_MODULATION || kind == TB_MUSIC_SUSTAIN || kind == TB_MUSIC_PARAMETER ||
           kind == TB_MUSIC_INSTRUMENT;
}

tb_sequence_result tb_sequence_add_change(tb_sequence *sequence, size_t track,
                                          const tb_sequence_change *change)
{
    tb_sequence_track *const to = track_of(sequence, track);
    TB_ASSERT(change != NULL);
    tb_sequence_change made = *change;
    if (made.length.numerator == 0 && made.length.denominator == 0)
    {
        made.length = tb_sequence_time(0, 1); /* One that was left out. */
    }
    if (!is_time(change->at) || !is_time(made.length) || !is_change(change->kind) ||
        !isfinite(change->value) || !isfinite(change->from) ||
        (made.length.numerator != 0 &&
         (change->kind == TB_MUSIC_SUSTAIN || change->kind == TB_MUSIC_INSTRUMENT)) ||
        (change->kind == TB_MUSIC_PARAMETER && change->index >= to->parameter_count))
    {
        return TB_SEQUENCE_INVALID;
    }
    if (to->change_count == TB_SEQUENCE_MOST_EVENTS || !move_end(sequence, change->at, made.length))
    {
        return TB_SEQUENCE_TOO_LARGE;
    }
    to->changes = (tb_sequence_change *)make_room(&sequence->blocks, to->changes, to->change_count,
                                                  &to->change_room, sizeof(*to->changes));
    to->changes[to->change_count] = made;
    to->change_count++;
    return TB_SEQUENCE_OK;
}

size_t tb_sequence_change_count(const tb_sequence *sequence, size_t track)
{
    return track_of(sequence, track)->change_count;
}

tb_sequence_change tb_sequence_change_at(const tb_sequence *sequence, size_t track, size_t index)
{
    const tb_sequence_track *const from = track_of(sequence, track);
    TB_ASSERT(index < from->change_count);
    return from->changes[index];
}

void tb_sequence_remove_change(tb_sequence *sequence, size_t track, size_t index)
{
    tb_sequence_track *const from = track_of(sequence, track);
    TB_ASSERT(index < from->change_count);
    from->change_count--;
    memmove(from->changes + index, from->changes + index + 1,
            (from->change_count - index) * sizeof(*from->changes));
}

/* ---------------------------------------------------------------------------
 * What holds from a time on. Each is an array in the order of its times, whose elements begin with
 * the time.
 * ------------------------------------------------------------------------- */

/* Put an element in its place, or over one at its very time. */
static void *put_in_time(const tb_blocks *blocks, void *array, size_t *count, size_t size,
                         const void *element)
{
    unsigned char *bytes = (unsigned char *)array;
    const tb_fraction at = *(const tb_fraction *)element;
    size_t place = 0;
    while (place < *count &&
           tb_fraction_is_below(*(const tb_fraction *)(const void *)(bytes + place * size), at))
    {
        place++;
    }
    const bool is_there =
        place < *count &&
        tb_fraction_compare(*(const tb_fraction *)(const void *)(bytes + place * size), at) == 0;
    if (!is_there)
    {
        bytes = (unsigned char *)tb_blocks_realloc_array(blocks, array, *count + 1, size);
        memmove(bytes + (place + 1) * size, bytes + place * size, (*count - place) * size);
        (*count)++;
    }
    memcpy(bytes + place * size, element, size);
    return bytes;
}

tb_sequence_result tb_sequence_set_tempo(tb_sequence *sequence, tb_fraction at,
                                         double quarters_per_minute)
{
    TB_ASSERT(sequence != NULL);
    const tb_sequence_tempo tempo = {.at = at, .quarters_per_minute = quarters_per_minute};
    if (!is_time(at) || !(quarters_per_minute >= 1.0 && quarters_per_minute <= 1000.0))
    {
        return TB_SEQUENCE_INVALID;
    }
    sequence->tempos = (tb_sequence_tempo *)put_in_time(
        &sequence->blocks, sequence->tempos, &sequence->tempo_count, sizeof(tempo), &tempo);
    return TB_SEQUENCE_OK;
}

size_t tb_sequence_tempo_count(const tb_sequence *sequence)
{
    TB_ASSERT(sequence != NULL);
    return sequence->tempo_count;
}

tb_sequence_tempo tb_sequence_tempo_at(const tb_sequence *sequence, size_t index)
{
    TB_ASSERT(sequence != NULL);
    TB_ASSERT(index < sequence->tempo_count);
    return sequence->tempos[index];
}

tb_sequence_result tb_sequence_set_meter(tb_sequence *sequence, tb_fraction at, uint32_t beats,
                                         uint32_t unit)
{
    TB_ASSERT(sequence != NULL);
    const tb_sequence_meter meter = {.at = at, .beats = beats, .unit = unit};
    if (!is_time(at) || beats == 0 || beats > 64 || unit == 0 || unit > 64 ||
        (unit & (unit - 1)) != 0)
    {
        return TB_SEQUENCE_INVALID;
    }
    sequence->meters = (tb_sequence_meter *)put_in_time(
        &sequence->blocks, sequence->meters, &sequence->meter_count, sizeof(meter), &meter);
    return TB_SEQUENCE_OK;
}

size_t tb_sequence_meter_count(const tb_sequence *sequence)
{
    TB_ASSERT(sequence != NULL);
    return sequence->meter_count;
}

tb_sequence_meter tb_sequence_meter_at(const tb_sequence *sequence, size_t index)
{
    TB_ASSERT(sequence != NULL);
    TB_ASSERT(index < sequence->meter_count);
    return sequence->meters[index];
}

tb_fraction tb_sequence_bar_start(const tb_sequence *sequence, uint32_t bar)
{
    TB_ASSERT(sequence != NULL);
    uint32_t first = 0; /* The bar that a time signature begins with. */
    for (size_t index = 0; index < sequence->meter_count; index++)
    {
        const tb_sequence_meter *const meter = &sequence->meters[index];
        const tb_fraction length = tb_sequence_time(4 * (int64_t)meter->beats, meter->unit);
        uint32_t bars = UINT32_MAX;
        if (index + 1 < sequence->meter_count)
        {
            tb_fraction apart = TB_FRACTION_ZERO;
            tb_fraction count = TB_FRACTION_ZERO;
            if (!tb_fraction_subtract(sequence->meters[index + 1].at, meter->at, &apart) ||
                !tb_fraction_divide(apart, length, &count))
            {
                return zero;
            }
            /* A bar cut short by the next time signature is a bar. */
            const int64_t whole = count.numerator / count.denominator +
                                  (count.numerator % count.denominator != 0 ? 1 : 0);
            bars = whole < (int64_t)UINT32_MAX ? (uint32_t)whole : UINT32_MAX;
        }
        if (bar - first < bars)
        {
            tb_fraction start = TB_FRACTION_ZERO;
            return tb_fraction_multiply(length, tb_sequence_time(bar - first, 1), &start) &&
                           tb_fraction_add(start, meter->at, &start)
                       ? start
                       : zero;
        }
        first += bars;
    }
    return zero;
}

tb_sequence_result tb_sequence_set_swing(tb_sequence *sequence, tb_fraction at, tb_fraction pair,
                                         tb_fraction share)
{
    TB_ASSERT(sequence != NULL);
    const tb_sequence_swing swing = {.at = at, .pair = pair, .share = share};
    if (!is_time(at) || !is_time(pair) || pair.numerator == 0 || !is_time(share) ||
        share.numerator == 0 || share.numerator >= share.denominator)
    {
        return TB_SEQUENCE_INVALID;
    }
    sequence->swings = (tb_sequence_swing *)put_in_time(
        &sequence->blocks, sequence->swings, &sequence->swing_count, sizeof(swing), &swing);
    return TB_SEQUENCE_OK;
}

size_t tb_sequence_swing_count(const tb_sequence *sequence)
{
    TB_ASSERT(sequence != NULL);
    return sequence->swing_count;
}

tb_sequence_swing tb_sequence_swing_at(const tb_sequence *sequence, size_t index)
{
    TB_ASSERT(sequence != NULL);
    TB_ASSERT(index < sequence->swing_count);
    return sequence->swings[index];
}

/* ---------------------------------------------------------------------------
 * The order of its parts, and its end.
 * ------------------------------------------------------------------------- */

tb_sequence_result tb_sequence_set_order(tb_sequence *sequence, const tb_sequence_span *spans,
                                         size_t count)
{
    TB_ASSERT(sequence != NULL);
    TB_ASSERT(spans != NULL || count == 0);
    if (count > MOST_SPANS)
    {
        return TB_SEQUENCE_TOO_LARGE;
    }
    for (size_t index = 0; index < count; index++)
    {
        if (!is_time(spans[index].from) || !is_time(spans[index].to) ||
            !tb_fraction_is_below(spans[index].from, spans[index].to))
        {
            return TB_SEQUENCE_INVALID;
        }
    }
    tb_sequence_span *const kept =
        (tb_sequence_span *)copy_array(&sequence->blocks, spans, count, sizeof(*spans));
    tb_blocks_free(&sequence->blocks, sequence->order);
    sequence->order = kept;
    sequence->order_count = count;
    return TB_SEQUENCE_OK;
}

size_t tb_sequence_order_count(const tb_sequence *sequence)
{
    TB_ASSERT(sequence != NULL);
    return sequence->order_count;
}

tb_sequence_span tb_sequence_order_at(const tb_sequence *sequence, size_t index)
{
    TB_ASSERT(sequence != NULL);
    TB_ASSERT(index < sequence->order_count);
    return sequence->order[index];
}

tb_sequence_result tb_sequence_set_end(tb_sequence *sequence, tb_fraction end)
{
    TB_ASSERT(sequence != NULL);
    if (!is_time(end))
    {
        return TB_SEQUENCE_INVALID;
    }
    sequence->end = end;
    for (size_t track = 0; track < sequence->track_count; track++)
    {
        const tb_sequence_track *const of = &sequence->tracks[track];
        for (size_t index = 0; index < of->note_count; index++)
        {
            (void)move_end(sequence, of->notes[index].at, of->notes[index].length);
        }
        for (size_t index = 0; index < of->change_count; index++)
        {
            (void)move_end(sequence, of->changes[index].at, of->changes[index].length);
        }
    }
    return TB_SEQUENCE_OK;
}

tb_fraction tb_sequence_end(const tb_sequence *sequence)
{
    TB_ASSERT(sequence != NULL);
    return sequence->end;
}
