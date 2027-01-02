/* A sequence made into what a player walks: one list of events, in seconds, with its parts one
 * after another as they are performed, its swing applied and its slow changes cut into steps. */
#include "sequence_internal.h"

#include "badger/assert.h"
#include "badger/sort.h"

#include <math.h>
#include <string.h>

/* A slow change moves this often, and instruments smooth what is between. */
#define STEP_SECONDS 0.005
#define MOST_STEPS 512.0
#define MOST_PROGRAM_EVENTS ((size_t)1 << 24)
#define STEP_ROOM ((size_t)1024)
#define FIRST_NOTE_ID 0x40000000u

typedef enum event_rank
{
    RANK_OFF, /* A note ends before another begins with the same key. */
    RANK_INSTRUMENT,
    RANK_CHANGE,
    RANK_ON
} event_rank;

/* A note's times as swung, as numbers. */
typedef struct timed_note
{
    double written;
    double start;
    double end;
    size_t index;
} timed_note;

typedef struct timed_change
{
    tb_sequence_change change;
    double start;
    double end;
    size_t order;
} timed_change;

/* A part as it is performed. */
typedef struct performed_span
{
    double from;
    double to;
    double offset; /* Performed quarters before it. */
} performed_span;

typedef struct compiler
{
    const tb_sequence *sequence;
    const tb_blocks *blocks;
    tb_sequence_program *program;
    performed_span *spans;
    size_t span_count;
    size_t event_room;
    size_t slot_room;
    uint32_t next_note;
    bool is_full;
} compiler;

/* ---------------------------------------------------------------------------
 * Time.
 * ------------------------------------------------------------------------- */

static double tempo_seconds(const tb_program_tempo *tempo, double quarters)
{
    return tempo->seconds + (quarters - tempo->quarters) / tempo->quarters_per_second;
}

double tb_program_seconds(const tb_sequence_program *program, double quarters)
{
    size_t low = 0;
    size_t high = program->tempo_count;
    while (high - low > 1)
    {
        const size_t middle = low + (high - low) / 2;
        if (program->tempos[middle].quarters <= quarters)
        {
            low = middle;
        }
        else
        {
            high = middle;
        }
    }
    return tempo_seconds(&program->tempos[low], quarters);
}

size_t tb_program_tempo_at(const tb_sequence_program *program, double seconds)
{
    size_t low = 0;
    size_t high = program->tempo_count;
    while (high - low > 1)
    {
        const size_t middle = low + (high - low) / 2;
        if (program->tempos[middle].seconds <= seconds)
        {
            low = middle;
        }
        else
        {
            high = middle;
        }
    }
    return low;
}

double tb_program_quarters(const tb_sequence_program *program, double seconds)
{
    const tb_program_tempo *const tempo = &program->tempos[tb_program_tempo_at(program, seconds)];
    return tempo->quarters + (seconds - tempo->seconds) * tempo->quarters_per_second;
}

size_t tb_program_first_at(const tb_sequence_program *program, double seconds)
{
    size_t low = 0;
    size_t high = program->event_count;
    while (low < high)
    {
        const size_t middle = low + (high - low) / 2;
        if (program->events[middle].seconds < seconds - TB_PROGRAM_INSTANT)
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

size_t tb_program_jump_room(const tb_sequence_program *program)
{
    return 2 * program->most_sounding + 2 * program->track_count + program->slot_count;
}

static bool is_power_of_two(int64_t number)
{
    return (number & (number - 1)) == 0;
}

/* Where a time goes in its pair. False where 64 bits cannot hold it, and it is left. */
static bool swing_in_pair(const tb_sequence_swing *swing, tb_fraction at, tb_fraction *swung)
{
    const tb_fraction half = {1, 2};
    const tb_fraction one = {1, 1};
    tb_fraction pairs = TB_FRACTION_ZERO;
    if (!tb_fraction_subtract(at, swing->at, &pairs) ||
        !tb_fraction_divide(pairs, swing->pair, &pairs) || !is_power_of_two(pairs.denominator))
    {
        return false;
    }
    tb_fraction within = {pairs.numerator % pairs.denominator, pairs.denominator};
    const tb_fraction whole = {pairs.numerator / pairs.denominator, 1};
    tb_fraction before = TB_FRACTION_ZERO;
    tb_fraction share = swing->share;
    if (!tb_fraction_is_below(within, half))
    {
        before = swing->share;
        if (!tb_fraction_subtract(within, half, &within) ||
            !tb_fraction_subtract(one, swing->share, &share))
        {
            return false;
        }
    }
    tb_fraction moved = TB_FRACTION_ZERO;
    return tb_fraction_divide(within, half, &moved) && tb_fraction_multiply(moved, share, &moved) &&
           tb_fraction_add(moved, before, &moved) && tb_fraction_add(moved, whole, &moved) &&
           tb_fraction_multiply(moved, swing->pair, &moved) &&
           tb_fraction_add(moved, swing->at, swung);
}

static double swing_time(const tb_sequence *sequence, tb_fraction at)
{
    tb_fraction swung = at;
    size_t index = sequence->swing_count;
    while (index > 0 && tb_fraction_is_below(at, sequence->swings[index - 1].at))
    {
        index--;
    }
    if (index > 0 && swing_in_pair(&sequence->swings[index - 1], at, &swung) &&
        index < sequence->swing_count && tb_fraction_is_below(sequence->swings[index].at, swung))
    {
        /* A pair that the next swing cuts short does not reach into it. */
        swung = at;
    }
    return tb_fraction_to_double(swung);
}

/* ---------------------------------------------------------------------------
 * Parts, and the tempos they are performed with.
 * ------------------------------------------------------------------------- */

static void make_spans(compiler *to)
{
    const tb_sequence *const sequence = to->sequence;
    const size_t count = sequence->order_count > 0 ? sequence->order_count : 1;
    double offset = 0.0;
    to->spans = (performed_span *)tb_blocks_calloc(to->blocks, count, sizeof(*to->spans));
    if (sequence->order_count == 0)
    {
        to->spans[0].to = tb_fraction_to_double(sequence->end);
        to->span_count = 1;
        offset = to->spans[0].to;
    }
    for (size_t index = 0; index < sequence->order_count; index++)
    {
        const tb_sequence_span *const span = &sequence->order[index];
        const double from = tb_fraction_to_double(span->from);
        const double until = tb_fraction_to_double(span->to);
        performed_span *const last = to->span_count == 0 ? NULL : &to->spans[to->span_count - 1];
        if (last != NULL && last->to == from)
        {
            /* Played straight on, with the notes that are held over. */
            last->to = until;
        }
        else
        {
            to->spans[to->span_count] =
                TB_LITERAL(performed_span){.from = from, .to = until, .offset = offset};
            to->span_count++;
        }
        offset += until - from;
    }
    to->program->end_quarters = offset;
}

static void add_tempo(tb_sequence_program *program, double quarters, double quarters_per_minute)
{
    const double rate = quarters_per_minute / 60.0;
    tb_program_tempo made = {.quarters = quarters, .quarters_per_second = rate};
    if (program->tempo_count > 0)
    {
        const tb_program_tempo *const last = &program->tempos[program->tempo_count - 1];
        if (last->quarters_per_second == rate)
        {
            return;
        }
        made.seconds = tempo_seconds(last, quarters);
    }
    program->tempos[program->tempo_count] = made;
    program->tempo_count++;
}

static bool make_tempos(compiler *to)
{
    const tb_sequence *const sequence = to->sequence;
    tb_sequence_program *const program = to->program;
    size_t count = 0;
    for (size_t pass = 0; pass < 2; pass++)
    {
        for (size_t index = 0; index < to->span_count; index++)
        {
            const performed_span *const span = &to->spans[index];
            size_t holds = 0;
            while (holds + 1 < sequence->tempo_count &&
                   tb_fraction_to_double(sequence->tempos[holds + 1].at) <= span->from)
            {
                holds++;
            }
            for (size_t tempo = holds; tempo < sequence->tempo_count; tempo++)
            {
                const double at = tb_fraction_to_double(sequence->tempos[tempo].at);
                if (tempo > holds && at >= span->to)
                {
                    break;
                }
                if (pass == 0)
                {
                    count++;
                    continue;
                }
                add_tempo(program, span->offset + (tempo == holds ? 0.0 : at - span->from),
                          sequence->tempos[tempo].quarters_per_minute);
            }
        }
        if (count > MOST_PROGRAM_EVENTS)
        {
            return false;
        }
        if (pass == 0)
        {
            program->tempos =
                (tb_program_tempo *)tb_blocks_calloc(to->blocks, count, sizeof(*program->tempos));
        }
    }
    program->end_seconds = tb_program_seconds(program, program->end_quarters);
    return true;
}

/* ---------------------------------------------------------------------------
 * Events.
 * ------------------------------------------------------------------------- */

static void add_event(compiler *to, double quarters, event_rank rank, uint32_t track,
                      const tb_music_event *event)
{
    tb_sequence_program *const program = to->program;
    if (program->event_count == MOST_PROGRAM_EVENTS)
    {
        to->is_full = true;
        return;
    }
    if (program->event_count == to->event_room)
    {
        to->event_room = to->event_room + to->event_room / 2 + 64;
        program->events = (tb_program_event *)tb_blocks_realloc_array(
            to->blocks, program->events, to->event_room, sizeof(*program->events));
    }
    program->events[program->event_count] =
        TB_LITERAL(tb_program_event){.seconds = tb_program_seconds(program, quarters),
                                     .rank = (int)rank,
                                     .order = (uint32_t)program->event_count,
                                     .track = track,
                                     .event = *event,
                                     .off = TB_PROGRAM_NO_EVENT};
    program->event_count++;
}

static int compare_notes(const void *left, const void *right, void *context)
{
    const timed_note *const one = (const timed_note *)left;
    const timed_note *const other = (const timed_note *)right;
    (void)context;
    if (one->written != other->written)
    {
        return one->written < other->written ? -1 : 1;
    }
    return one->index < other->index ? -1 : (one->index > other->index ? 1 : 0);
}

static void add_note(compiler *to, const performed_span *span, uint32_t track,
                     const timed_note *timed, const tb_sequence_note *note)
{
    const double start = timed->start < span->to ? timed->start : timed->written;
    const double end = timed->end < span->to ? timed->end : span->to;
    const uint32_t id = FIRST_NOTE_ID + to->next_note;
    tb_music_event on = tb_music_note_on(0, id, note->note, note->velocity);
    const tb_music_event off = tb_music_note_off(0, id);
    on.articulation = note->articulation;
    to->next_note++;
    add_event(to, span->offset + (start - span->from), RANK_ON, track, &on);
    add_event(to, span->offset + (end - span->from), RANK_OFF, track, &off);
}

static void add_notes(compiler *to, uint32_t track)
{
    const tb_sequence_track *const from = &to->sequence->tracks[track];
    if (from->note_count == 0)
    {
        return;
    }
    timed_note *const timed =
        (timed_note *)tb_blocks_calloc(to->blocks, from->note_count, sizeof(*timed));
    for (size_t index = 0; index < from->note_count; index++)
    {
        const tb_sequence_note *const note = &from->notes[index];
        tb_fraction end = note->at;
        (void)tb_fraction_add(note->at, note->length, &end);
        const double start = swing_time(to->sequence, note->at);
        const double swung_end = swing_time(to->sequence, end);
        timed[index] = TB_LITERAL(timed_note){
            .written = tb_fraction_to_double(note->at),
            .start = start,
            /* A tuplet's end is not swung, and may come before a beginning that is. */
            .end = swung_end > start ? swung_end : start + tb_fraction_to_double(note->length),
            .index = index};
    }
    tb_sort(timed, from->note_count, sizeof(*timed), compare_notes, NULL);
    for (size_t index = 0; index < to->span_count && !to->is_full; index++)
    {
        const performed_span *const span = &to->spans[index];
        size_t low = 0;
        size_t high = from->note_count;
        while (low < high)
        {
            const size_t middle = low + (high - low) / 2;
            if (timed[middle].written < span->from)
            {
                low = middle + 1;
            }
            else
            {
                high = middle;
            }
        }
        /* One without an order is played to its end, whatever that rounds to. */
        for (; low < from->note_count && !to->is_full &&
               (timed[low].written < span->to || to->sequence->order_count == 0);
             low++)
        {
            add_note(to, span, track, &timed[low], &from->notes[timed[low].index]);
        }
    }
    tb_blocks_free(to->blocks, timed);
}

static uint32_t slot_index_of(const tb_sequence_change *change)
{
    return change->kind == TB_MUSIC_PARAMETER ? change->index : 0;
}

static int compare_changes(const void *left, const void *right, void *context)
{
    const timed_change *const one = (const timed_change *)left;
    const timed_change *const other = (const timed_change *)right;
    (void)context;
    if (one->change.kind != other->change.kind)
    {
        return one->change.kind < other->change.kind ? -1 : 1;
    }
    if (slot_index_of(&one->change) != slot_index_of(&other->change))
    {
        return slot_index_of(&one->change) < slot_index_of(&other->change) ? -1 : 1;
    }
    if (one->start != other->start)
    {
        return one->start < other->start ? -1 : 1;
    }
    return one->order < other->order ? -1 : (one->order > other->order ? 1 : 0);
}

static void add_change_event(compiler *to, double quarters, uint32_t track,
                             const tb_sequence_change *change, double value)
{
    tb_music_event event = tb_music_control(0, change->kind, (float)value);
    event_rank rank = RANK_CHANGE;
    if (change->kind == TB_MUSIC_PARAMETER)
    {
        event.index = to->sequence->tracks[track].parameters[change->index].index;
    }
    else if (change->kind == TB_MUSIC_INSTRUMENT)
    {
        event.index = change->index;
        rank = RANK_INSTRUMENT;
    }
    add_event(to, quarters, rank, track, &event);
}

static double value_at(const timed_change *timed, double quarters)
{
    const double whole = timed->end - timed->start;
    const double from = (double)timed->change.from;
    const double value = (double)timed->change.value;
    return quarters >= timed->end || whole <= 0.0
               ? value
               : from + (value - from) * (quarters - timed->start) / whole;
}

/* A change as it is from `start`, until `cut`. Both are times as written. */
static void add_change(compiler *to, const performed_span *span, uint32_t track,
                       const timed_change *timed, double start, double cut)
{
    const double shift = span->offset - span->from;
    add_change_event(to, start + shift, track, &timed->change, value_at(timed, start));
    if (timed->end <= start)
    {
        return;
    }
    const double seconds = tb_program_seconds(to->program, timed->end + shift) -
                           tb_program_seconds(to->program, start + shift);
    const double steps = fmin(fmax(ceil(seconds / STEP_SECONDS), 1.0), MOST_STEPS);
    for (double step = 1.0; step <= steps && !to->is_full; step += 1.0)
    {
        const double at = step == steps ? timed->end : start + (timed->end - start) * step / steps;
        if (at >= cut)
        {
            break;
        }
        add_change_event(to, at + shift, track, &timed->change, value_at(timed, at));
    }
}

/* Everything that one thing does, in every part. */
static void add_slot(compiler *to, uint32_t track, const timed_change *changes, size_t count)
{
    const double forever = (double)INFINITY;
    for (size_t index = 0; index < to->span_count && !to->is_full; index++)
    {
        const performed_span *const span = &to->spans[index];
        const bool is_whole = to->sequence->order_count == 0;
        const double until = is_whole ? forever : span->to;
        size_t next = 0;
        while (next < count && changes[next].start < span->from)
        {
            next++;
        }
        const double first = next < count ? changes[next].start : forever;
        if (next > 0 && first > span->from)
        {
            /* As it was left by what is written before, whether that was played or not. */
            add_change(to, span, track, &changes[next - 1], span->from,
                       first < until ? first : until);
        }
        else if (index > 0 && first > span->from)
        {
            /* Not yet changed here, though another part may have: back to rest. */
            tb_sequence_change rest = changes[0].change;
            tb_music_event event = tb_music_control(0, rest.kind, 0.0f);
            if (rest.kind == TB_MUSIC_PARAMETER)
            {
                event = tb_music_control(0, TB_MUSIC_PARAMETER_REST, 0.0f);
                event.index = to->sequence->tracks[track].parameters[rest.index].index;
            }
            else if (rest.kind == TB_MUSIC_EXPRESSION)
            {
                event.value = 1.0f;
            }
            add_event(to, span->offset,
                      rest.kind == TB_MUSIC_INSTRUMENT ? RANK_INSTRUMENT : RANK_CHANGE, track,
                      &event);
        }
        for (; next < count && changes[next].start < until && !to->is_full; next++)
        {
            const double after = next + 1 < count ? changes[next + 1].start : forever;
            if (after > changes[next].start)
            {
                add_change(to, span, track, &changes[next], changes[next].start,
                           after < until ? after : until);
            }
        }
    }
}

static void add_slot_record(compiler *to, uint32_t track, const tb_sequence_change *change)
{
    tb_sequence_program *const program = to->program;
    if (program->slot_count == to->slot_room)
    {
        to->slot_room = to->slot_room + to->slot_room / 2 + 8;
        program->slots = (tb_program_slot *)tb_blocks_realloc_array(
            to->blocks, program->slots, to->slot_room, sizeof(*program->slots));
    }
    program->slots[program->slot_count] = TB_LITERAL(tb_program_slot){
        .track = track,
        .kind = change->kind,
        .index = change->kind == TB_MUSIC_PARAMETER
                     ? to->sequence->tracks[track].parameters[change->index].index
                     : 0};
    program->slot_count++;
}

static void add_changes(compiler *to, uint32_t track)
{
    const tb_sequence_track *const from = &to->sequence->tracks[track];
    if (from->change_count == 0)
    {
        return;
    }
    timed_change *const timed =
        (timed_change *)tb_blocks_calloc(to->blocks, from->change_count, sizeof(*timed));
    for (size_t index = 0; index < from->change_count; index++)
    {
        const tb_sequence_change *const change = &from->changes[index];
        tb_fraction end = change->at;
        (void)tb_fraction_add(change->at, change->length, &end);
        timed[index] = TB_LITERAL(timed_change){.change = *change,
                                                .start = swing_time(to->sequence, change->at),
                                                .end = swing_time(to->sequence, end),
                                                .order = index};
    }
    tb_sort(timed, from->change_count, sizeof(*timed), compare_changes, NULL);
    size_t first = 0;
    while (first < from->change_count)
    {
        size_t last = first + 1;
        while (last < from->change_count && timed[last].change.kind == timed[first].change.kind &&
               slot_index_of(&timed[last].change) == slot_index_of(&timed[first].change))
        {
            last++;
        }
        add_slot_record(to, track, &timed[first].change);
        add_slot(to, track, timed + first, last - first);
        first = last;
    }
    tb_blocks_free(to->blocks, timed);
}

/* ---------------------------------------------------------------------------
 * What makes finding a place in it quick.
 * ------------------------------------------------------------------------- */

static int compare_events(const void *left, const void *right, void *context)
{
    const tb_program_event *const one = (const tb_program_event *)left;
    const tb_program_event *const other = (const tb_program_event *)right;
    (void)context;
    if (one->seconds != other->seconds)
    {
        return one->seconds < other->seconds ? -1 : 1;
    }
    if (one->rank != other->rank)
    {
        return one->rank < other->rank ? -1 : 1;
    }
    return one->order < other->order ? -1 : (one->order > other->order ? 1 : 0);
}

/* Join the beginnings of notes to their ends. */
static void join_notes(compiler *to)
{
    tb_sequence_program *const program = to->program;
    size_t *const ons =
        (size_t *)tb_blocks_calloc(to->blocks, (size_t)to->next_note + 1, sizeof(*ons));
    size_t sounding = 0;
    size_t latest = 0;
    program->latest_off =
        (size_t *)tb_blocks_calloc(to->blocks, program->event_count + 1, sizeof(size_t));
    for (size_t index = 0; index < program->event_count; index++)
    {
        const tb_music_event *const event = &program->events[index].event;
        if (event->kind == TB_MUSIC_NOTE_ON)
        {
            ons[event->id - FIRST_NOTE_ID] = index;
            sounding++;
            program->most_sounding =
                sounding > program->most_sounding ? sounding : program->most_sounding;
        }
        else if (event->kind == TB_MUSIC_NOTE_OFF)
        {
            program->events[ons[event->id - FIRST_NOTE_ID]].off = index;
            sounding--;
        }
    }
    for (size_t index = 0; index < program->event_count; index++)
    {
        const size_t off = program->events[index].off;
        latest = off != TB_PROGRAM_NO_EVENT && off > latest ? off : latest;
        program->latest_off[index] = latest;
    }
    tb_blocks_free(to->blocks, ons);
}

/* A track's slots in the order that arriving at a place sets them: which instrument, and then what
 * that instrument is told. */
static int slot_kind_place(tb_music_event_kind kind)
{
    return kind == TB_MUSIC_INSTRUMENT ? -1 : (int)kind;
}

static size_t slot_of(const tb_sequence_program *program, const tb_program_event *event)
{
    const bool is_parameter =
        event->event.kind == TB_MUSIC_PARAMETER || event->event.kind == TB_MUSIC_PARAMETER_REST;
    const int kind = slot_kind_place(is_parameter ? TB_MUSIC_PARAMETER : event->event.kind);
    const uint32_t number = is_parameter ? event->event.index : 0;
    size_t low = 0;
    size_t high = program->slot_count;
    while (low < high)
    {
        const size_t middle = low + (high - low) / 2;
        const tb_program_slot *const slot = &program->slots[middle];
        const int slot_kind = slot_kind_place(slot->kind);
        const bool is_before = slot->track != event->track
                                   ? slot->track < event->track
                                   : (slot_kind != kind ? slot_kind < kind : slot->index < number);
        if (is_before)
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

static int compare_slots(const void *left, const void *right, void *context)
{
    const tb_program_slot *const one = (const tb_program_slot *)left;
    const tb_program_slot *const other = (const tb_program_slot *)right;
    (void)context;
    if (one->track != other->track)
    {
        return one->track < other->track ? -1 : 1;
    }
    if (one->kind != other->kind)
    {
        return slot_kind_place(one->kind) < slot_kind_place(other->kind) ? -1 : 1;
    }
    return one->index < other->index ? -1 : (one->index > other->index ? 1 : 0);
}

/* Two parameters of a track may be bound to one of its instrument's: they are one slot. */
static void merge_slots(tb_sequence_program *program)
{
    size_t kept = 1;
    for (size_t index = 1; index < program->slot_count; index++)
    {
        if (compare_slots(&program->slots[kept - 1], &program->slots[index], NULL) != 0)
        {
            program->slots[kept] = program->slots[index];
            kept++;
        }
    }
    program->slot_count = kept;
}

static void join_slots(compiler *to)
{
    tb_sequence_program *const program = to->program;
    size_t total = 0;
    if (program->slot_count == 0)
    {
        return;
    }
    tb_sort(program->slots, program->slot_count, sizeof(*program->slots), compare_slots, NULL);
    merge_slots(program);
    for (size_t index = 0; index < program->event_count; index++)
    {
        if (program->events[index].rank != RANK_OFF && program->events[index].rank != RANK_ON)
        {
            program->slots[slot_of(program, &program->events[index])].count++;
            total++;
        }
    }
    for (size_t index = 1; index < program->slot_count; index++)
    {
        program->slots[index].first =
            program->slots[index - 1].first + program->slots[index - 1].count;
    }
    program->slot_events = (size_t *)tb_blocks_calloc(to->blocks, total + 1, sizeof(size_t));
    for (size_t index = 0; index < program->slot_count; index++)
    {
        program->slots[index].count = 0;
    }
    for (size_t index = 0; index < program->event_count; index++)
    {
        if (program->events[index].rank != RANK_OFF && program->events[index].rank != RANK_ON)
        {
            tb_program_slot *const slot =
                &program->slots[slot_of(program, &program->events[index])];
            program->slot_events[slot->first + slot->count] = index;
            slot->count++;
        }
    }
}

void tb_sequence_program_destroy(const tb_blocks *blocks, tb_sequence_program *program)
{
    if (program == NULL)
    {
        return;
    }
    tb_blocks_free(blocks, program->events);
    tb_blocks_free(blocks, program->latest_off);
    tb_blocks_free(blocks, program->slots);
    tb_blocks_free(blocks, program->slot_events);
    tb_blocks_free(blocks, program->tempos);
    tb_blocks_free(blocks, program->found);
    tb_blocks_free(blocks, program->given);
    tb_blocks_free(blocks, program->given_first);
    tb_blocks_free(blocks, program);
}

tb_sequence_result tb_sequence_compile(const tb_sequence *sequence, const tb_blocks *blocks,
                                       size_t more_room, size_t track_room,
                                       tb_sequence_program **program)
{
    compiler to = {.sequence = sequence, .blocks = blocks};
    TB_ASSERT(sequence != NULL);
    *program = NULL;
    to.program = TB_BLOCKS_NEW(blocks, tb_sequence_program);
    tb_sequence_program *const made = to.program;
    made->track_count = sequence->track_count;
    make_spans(&to);
    to.is_full = !make_tempos(&to);
    for (size_t track = 0; track < sequence->track_count && !to.is_full; track++)
    {
        add_changes(&to, (uint32_t)track);
        add_notes(&to, (uint32_t)track);
    }
    tb_blocks_free(blocks, to.spans);
    if (to.is_full)
    {
        tb_sequence_program_destroy(blocks, made);
        return TB_SEQUENCE_TOO_LARGE;
    }
    tb_sort(made->events, made->event_count, sizeof(*made->events), compare_events, NULL);
    join_notes(&to);
    join_slots(&to);
    made->track_room = track_room > made->track_count ? track_room : made->track_count;
    made->room = 2 * tb_program_jump_room(made) + more_room + STEP_ROOM;
    made->found = (tb_program_given *)tb_blocks_calloc(blocks, made->room, sizeof(*made->found));
    made->given = (tb_music_event *)tb_blocks_calloc(blocks, made->room, sizeof(*made->given));
    made->given_first =
        (size_t *)tb_blocks_calloc(blocks, made->track_room + 2, sizeof(*made->given_first));
    *program = made;
    return TB_SEQUENCE_OK;
}
