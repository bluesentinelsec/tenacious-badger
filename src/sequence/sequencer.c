#include "badger/sequencer.h"

#include "badger/assert.h"
#include "badger/platform.h"

#include "sequence_internal.h"

#include <math.h>

#define MOST_COMMANDS ((size_t)64)
#define POSITION_STEPS 1024.0
/* What is left of a note that is arrived at, for it to be worth beginning. */
#define LEAST_NOTE_SECONDS 0.002
#define LEAST_LOOP_QUARTERS (1.0 / 64.0)

typedef enum command_kind
{
    COMMAND_PLAY,
    COMMAND_PAUSE,
    COMMAND_SEEK,
    COMMAND_LOOP,
    COMMAND_END_LOOP,
    COMMAND_SPEED
} command_kind;

typedef struct player_command
{
    command_kind kind;
    double first;
    double second;
} player_command;

struct tb_sequencer
{
    tb_blocks blocks;
    double rate;

    /* The controlling thread's. */
    double duration_seconds;
    double duration_quarters;
    size_t given_room;   /* Of the last program made. */
    size_t given_tracks; /* Of the last program made. */

    /* Between the two. */
    player_command commands[MOST_COMMANDS];
    tb_platform_atomic_size sent;
    tb_platform_atomic_size taken;
    tb_platform_atomic_pointer incoming;
    tb_platform_atomic_pointer outgoing;
    tb_platform_atomic_size position;
    tb_platform_atomic_u32 is_playing;

    /* The advancing thread's. A place in the piece, and the frame where it was: everything after is
     * counted from there, so that nothing adds up. */
    tb_sequence_program *program;
    bool playing;
    bool looping;
    double loop_from;
    double loop_to;
    double speed;
    double place;
    double place_frame;
    double now; /* Frames since the player was made. */
    size_t cursor;
    size_t found_count;
    tb_music_clock clock; /* Of the last step. */
};

/* ---------------------------------------------------------------------------
 * The controlling thread.
 * ------------------------------------------------------------------------- */

static void release_done(tb_sequencer *sequencer)
{
    tb_returned *next = tb_returned_take(&sequencer->outgoing);
    while (next != NULL)
    {
        tb_sequence_program *const done = (tb_sequence_program *)(void *)next;
        next = next->next;
        tb_sequence_program_destroy(&sequencer->blocks, done);
    }
}

static void note_size(tb_sequencer *sequencer, const tb_sequence_program *program)
{
    sequencer->duration_seconds = program->end_seconds;
    sequencer->duration_quarters = program->end_quarters;
    sequencer->given_room = tb_program_jump_room(program);
    sequencer->given_tracks = program->track_count;
}

tb_sequence_result tb_sequencer_create(const tb_sequence *sequence, float rate,
                                       const tb_allocator *allocator, tb_sequencer **sequencer)
{
    TB_ASSERT(sequence != NULL);
    TB_ASSERT(sequencer != NULL);
    *sequencer = NULL;
    if (!(rate >= 8000.0f && rate <= 384000.0f))
    {
        return TB_SEQUENCE_INVALID;
    }
    const tb_blocks blocks = tb_blocks_make(allocator);
    tb_sequence_program *program = NULL;
    const tb_sequence_result result = tb_sequence_compile(sequence, &blocks, 0, 0, &program);
    if (result != TB_SEQUENCE_OK)
    {
        return result;
    }
    tb_sequencer *const made = TB_BLOCKS_NEW(&blocks, tb_sequencer);
    made->blocks = blocks;
    made->rate = (double)rate;
    made->speed = 1.0;
    made->program = program;
    note_size(made, program);
    *sequencer = made;
    return TB_SEQUENCE_OK;
}

void tb_sequencer_destroy(tb_sequencer *sequencer)
{
    if (sequencer == NULL)
    {
        return;
    }
    const tb_blocks blocks = sequencer->blocks;
    release_done(sequencer);
    tb_sequence_program_destroy(
        &blocks, (tb_sequence_program *)tb_platform_atomic_pointer_load(&sequencer->incoming));
    tb_sequence_program_destroy(&blocks, sequencer->program);
    tb_blocks_free(&blocks, sequencer);
}

tb_sequence_result tb_sequencer_replace(tb_sequencer *sequencer, const tb_sequence *sequence)
{
    TB_ASSERT(sequencer != NULL);
    TB_ASSERT(sequence != NULL);
    tb_sequence_program *program = NULL;
    release_done(sequencer);
    if (tb_platform_atomic_pointer_load(&sequencer->incoming) != NULL)
    {
        return TB_SEQUENCE_BUSY;
    }
    const tb_sequence_result result = tb_sequence_compile(
        sequence, &sequencer->blocks, sequencer->given_room, sequencer->given_tracks, &program);
    if (result == TB_SEQUENCE_OK)
    {
        note_size(sequencer, program);
        tb_platform_atomic_pointer_store(&sequencer->incoming, program);
    }
    return result;
}

static bool send(tb_sequencer *sequencer, command_kind kind, double first, double second)
{
    TB_ASSERT(sequencer != NULL);
    const size_t sent = tb_platform_atomic_size_load(&sequencer->sent);
    if (sent - tb_platform_atomic_size_load(&sequencer->taken) == MOST_COMMANDS)
    {
        return false;
    }
    sequencer->commands[sent % MOST_COMMANDS] =
        TB_LITERAL(player_command){.kind = kind, .first = first, .second = second};
    tb_platform_atomic_size_store(&sequencer->sent, sent + 1);
    return true;
}

bool tb_sequencer_play(tb_sequencer *sequencer)
{
    return send(sequencer, COMMAND_PLAY, 0.0, 0.0);
}

bool tb_sequencer_pause(tb_sequencer *sequencer)
{
    return send(sequencer, COMMAND_PAUSE, 0.0, 0.0);
}

bool tb_sequencer_seek(tb_sequencer *sequencer, double quarters)
{
    return send(sequencer, COMMAND_SEEK, quarters > 0.0 ? quarters : 0.0, 0.0);
}

bool tb_sequencer_loop(tb_sequencer *sequencer, double from, double to)
{
    return from >= 0.0 && isfinite(to) && to - from >= LEAST_LOOP_QUARTERS &&
           send(sequencer, COMMAND_LOOP, from, to);
}

bool tb_sequencer_end_loop(tb_sequencer *sequencer)
{
    return send(sequencer, COMMAND_END_LOOP, 0.0, 0.0);
}

bool tb_sequencer_set_speed(tb_sequencer *sequencer, double speed)
{
    /* What is no number is brought to the slowest. */
    const double least = speed > TB_SEQUENCER_LEAST_SPEED ? speed : TB_SEQUENCER_LEAST_SPEED;
    return send(sequencer, COMMAND_SPEED,
                least < TB_SEQUENCER_MOST_SPEED ? least : TB_SEQUENCER_MOST_SPEED, 0.0);
}

double tb_sequencer_position(const tb_sequencer *sequencer)
{
    TB_ASSERT(sequencer != NULL);
    return (double)tb_platform_atomic_size_load(&sequencer->position) / POSITION_STEPS;
}

bool tb_sequencer_is_playing(const tb_sequencer *sequencer)
{
    TB_ASSERT(sequencer != NULL);
    return tb_platform_atomic_u32_load(&sequencer->is_playing) != 0;
}

double tb_sequencer_duration(const tb_sequencer *sequencer, double *quarters)
{
    TB_ASSERT(sequencer != NULL);
    if (quarters != NULL)
    {
        *quarters = sequencer->duration_quarters;
    }
    return sequencer->duration_seconds;
}

/* ---------------------------------------------------------------------------
 * The advancing thread.
 * ------------------------------------------------------------------------- */

static void give(tb_sequencer *sequencer, size_t frame, uint32_t track, const tb_music_event *event)
{
    tb_sequence_program *const program = sequencer->program;
    TB_ASSERT(sequencer->found_count < program->room);
    tb_program_given *const found = &program->found[sequencer->found_count];
    found->track = track;
    found->event = *event;
    found->event.frame = (uint32_t)frame;
    sequencer->found_count++;
}

/* Let go of every note of a program that is held at a place, and of the pedals. */
static void leave(tb_sequencer *sequencer, const tb_sequence_program *program, size_t cursor,
                  size_t frame)
{
    TB_ASSERT(cursor == 0 || program->events != NULL);
    for (size_t index = cursor; index > 0 && program->latest_off[index - 1] >= cursor; index--)
    {
        const tb_program_event *const one = &program->events[index - 1];
        if (one->off != TB_PROGRAM_NO_EVENT && one->off >= cursor)
        {
            const tb_music_event off = tb_music_note_off(0, one->event.id);
            give(sequencer, frame, one->track, &off);
        }
    }
    for (size_t index = 0; index < program->slot_count; index++)
    {
        if (program->slots[index].kind == TB_MUSIC_SUSTAIN)
        {
            const tb_music_event up = tb_music_control(0, TB_MUSIC_SUSTAIN, 0.0f);
            give(sequencer, frame, program->slots[index].track, &up);
        }
    }
}

/* The last change of a slot before an event, or NULL. */
static const tb_program_event *last_change(const tb_sequence_program *program,
                                           const tb_program_slot *slot, size_t cursor)
{
    size_t low = 0;
    size_t high = slot->count;
    while (low < high)
    {
        const size_t middle = low + (high - low) / 2;
        if (program->slot_events[slot->first + middle] < cursor)
        {
            low = middle + 1;
        }
        else
        {
            high = middle;
        }
    }
    return low == 0 ? NULL : &program->events[program->slot_events[slot->first + low - 1]];
}

/* Set everything as it is at the place, and begin what is held there. */
static void arrive(tb_sequencer *sequencer, double seconds, size_t frame)
{
    const tb_sequence_program *const program = sequencer->program;
    const tb_music_event reset = tb_music_control(0, TB_MUSIC_RESET_CONTROLS, 0.0f);
    bool is_reset = false;
    sequencer->cursor = tb_program_first_at(program, seconds);
    for (size_t index = 0; index < program->slot_count; index++)
    {
        const tb_program_slot *const slot = &program->slots[index];
        const tb_program_event *const last = last_change(program, slot, sequencer->cursor);
        is_reset = is_reset && slot->track == program->slots[index - 1].track;
        if (!is_reset && slot->kind != TB_MUSIC_INSTRUMENT)
        {
            give(sequencer, frame, slot->track, &reset);
            is_reset = true;
        }
        if (last != NULL)
        {
            give(sequencer, frame, slot->track, &last->event);
        }
        else if (slot->kind == TB_MUSIC_PARAMETER || slot->kind == TB_MUSIC_INSTRUMENT)
        {
            tb_music_event rest = tb_music_control(
                0, slot->kind == TB_MUSIC_PARAMETER ? TB_MUSIC_PARAMETER_REST : TB_MUSIC_INSTRUMENT,
                0.0f);
            rest.index = slot->index;
            give(sequencer, frame, slot->track, &rest);
        }
    }
    /* Back to the earliest that may be held, and then on in their order. */
    size_t first = sequencer->cursor;
    while (first > 0 && program->latest_off[first - 1] >= sequencer->cursor)
    {
        first--;
    }
    for (size_t index = first; index < sequencer->cursor; index++)
    {
        const tb_program_event *const one = &program->events[index];
        if (one->off != TB_PROGRAM_NO_EVENT && one->off >= sequencer->cursor &&
            program->events[one->off].seconds > seconds + LEAST_NOTE_SECONDS)
        {
            give(sequencer, frame, one->track, &one->event);
        }
    }
}

static double seconds_now(const tb_sequencer *sequencer)
{
    return sequencer->playing ? sequencer->place + (sequencer->now - sequencer->place_frame) *
                                                       sequencer->speed / sequencer->rate
                              : sequencer->place;
}

static void go_to(tb_sequencer *sequencer, double seconds)
{
    const double end = sequencer->program->end_seconds;
    sequencer->place = seconds < end ? seconds : end;
    sequencer->place_frame = sequencer->now;
}

static void obey(tb_sequencer *sequencer, const player_command *command)
{
    const tb_sequence_program *const program = sequencer->program;
    switch (command->kind)
    {
    case COMMAND_PLAY:
        if (!sequencer->playing)
        {
            sequencer->playing = true;
            sequencer->place_frame = sequencer->now;
            arrive(sequencer, sequencer->place, 0);
        }
        break;
    case COMMAND_PAUSE:
        if (sequencer->playing)
        {
            leave(sequencer, program, sequencer->cursor, 0);
            go_to(sequencer, seconds_now(sequencer));
            sequencer->playing = false;
        }
        break;
    case COMMAND_SEEK:
        if (sequencer->playing)
        {
            leave(sequencer, program, sequencer->cursor, 0);
        }
        go_to(sequencer, tb_program_seconds(program, command->first));
        if (sequencer->playing)
        {
            arrive(sequencer, sequencer->place, 0);
        }
        break;
    case COMMAND_LOOP:
        sequencer->looping = true;
        sequencer->loop_from = command->first;
        sequencer->loop_to = command->second;
        break;
    case COMMAND_END_LOOP:
        sequencer->looping = false;
        break;
    case COMMAND_SPEED:
        sequencer->place = seconds_now(sequencer);
        sequencer->place_frame = sequencer->now;
        sequencer->speed = command->first;
        break;
    }
}

static bool has_room_to_jump(const tb_sequencer *sequencer)
{
    return sequencer->program->room - sequencer->found_count >=
           tb_program_jump_room(sequencer->program);
}

static void take_up_program(tb_sequencer *sequencer)
{
    tb_sequence_program *const given =
        (tb_sequence_program *)tb_platform_atomic_pointer_load(&sequencer->incoming);
    if (given == NULL)
    {
        return;
    }
    tb_sequence_program *const before = sequencer->program;
    const double quarters = tb_program_quarters(before, seconds_now(sequencer));
    sequencer->program = given;
    if (sequencer->playing)
    {
        leave(sequencer, before, sequencer->cursor, 0);
    }
    go_to(sequencer, tb_program_seconds(given, quarters));
    if (sequencer->playing)
    {
        arrive(sequencer, sequencer->place, 0);
    }
    tb_returned_add(&sequencer->outgoing, &before->returned);
    tb_platform_atomic_pointer_store(&sequencer->incoming, NULL);
}

/* Take what was sent. False when there was no room for all of it, and the rest waits. */
static bool take_commands(tb_sequencer *sequencer)
{
    size_t taken = tb_platform_atomic_size_load(&sequencer->taken);
    const size_t sent = tb_platform_atomic_size_load(&sequencer->sent);
    while (taken != sent)
    {
        if (!has_room_to_jump(sequencer))
        {
            return false;
        }
        obey(sequencer, &sequencer->commands[taken % MOST_COMMANDS]);
        taken++;
        tb_platform_atomic_size_store(&sequencer->taken, taken);
    }
    return true;
}

/* Begin a step where the player is. Returns how many of some frames its tempo holds for. */
static size_t begin_step(tb_sequencer *sequencer, size_t frames)
{
    const tb_sequence_program *const program = sequencer->program;
    const double seconds_per_frame = sequencer->speed / sequencer->rate;
    const double seconds = seconds_now(sequencer);
    const size_t holds = tb_program_tempo_at(program, seconds + 0.5 * seconds_per_frame);
    sequencer->clock.quarters = tb_program_quarters(program, seconds);
    sequencer->clock.quarters_per_frame =
        program->tempos[holds].quarters_per_second * seconds_per_frame;
    sequencer->clock.running = sequencer->playing;
    if (!sequencer->playing || holds + 1 == program->tempo_count)
    {
        return frames;
    }
    const double until =
        floor(sequencer->place_frame +
              (program->tempos[holds + 1].seconds - sequencer->place) / seconds_per_frame + 0.5) -
        sequencer->now;
    return until >= 1.0 && until < (double)frames ? (size_t)until : frames;
}

/* Play up to some frames. Returns how many make one step. */
static size_t play_frames(tb_sequencer *sequencer, size_t most)
{
    size_t frames = begin_step(sequencer, most);
    const tb_sequence_program *const program = sequencer->program;
    const double frames_per_second = sequencer->rate / sequencer->speed;
    const double loop_to = tb_program_seconds(program, sequencer->loop_to);
    while (sequencer->playing)
    {
        const bool loops = sequencer->looping && sequencer->place < loop_to - TB_PROGRAM_INSTANT;
        const double stop = loops ? loop_to : program->end_seconds;
        const tb_program_event *const next =
            sequencer->cursor < program->event_count ? &program->events[sequencer->cursor] : NULL;
        const bool has_event =
            next != NULL && (!loops || next->seconds < stop - TB_PROGRAM_INSTANT);
        const double exact =
            sequencer->place_frame +
            ((has_event ? next->seconds : stop) - sequencer->place) * frames_per_second;
        const double frame = floor(exact + 0.5) - sequencer->now;
        if (frame >= (double)frames)
        {
            break;
        }
        const size_t at = frame > 0.0 ? (size_t)frame : 0;
        if (has_event)
        {
            if (sequencer->found_count == program->room)
            {
                return at;
            }
            give(sequencer, at, next->track, &next->event);
            sequencer->cursor++;
            continue;
        }
        if (at > 0 || !has_room_to_jump(sequencer))
        {
            return at;
        }
        leave(sequencer, program, sequencer->cursor, 0);
        if (loops)
        {
            sequencer->place = tb_program_seconds(program, sequencer->loop_from);
            sequencer->place_frame = exact;
            arrive(sequencer, sequencer->place, 0);
        }
        else
        {
            sequencer->place = stop;
            sequencer->playing = false;
        }
        frames = begin_step(sequencer, most);
    }
    return frames;
}

/* Put what was found where tb_sequencer_events() finds it: each track's together. */
static void sort_by_track(tb_sequencer *sequencer)
{
    tb_sequence_program *const program = sequencer->program;
    size_t *const first = program->given_first;
    for (size_t track = 0; track <= program->track_room + 1; track++)
    {
        first[track] = 0;
    }
    /* Counted two places on, so that filling them in leaves each track's beginning in its own. */
    for (size_t index = 0; index < sequencer->found_count; index++)
    {
        first[program->found[index].track + 2]++;
    }
    for (size_t track = 2; track <= program->track_room + 1; track++)
    {
        first[track] += first[track - 1];
    }
    for (size_t index = 0; index < sequencer->found_count; index++)
    {
        const tb_program_given *const found = &program->found[index];
        program->given[first[found->track + 1]] = found->event;
        first[found->track + 1]++;
    }
}

size_t tb_sequencer_advance(tb_sequencer *sequencer, size_t frames)
{
    TB_ASSERT(sequencer != NULL);
    size_t done = 0;
    /* A frame's number in a step is 32 bits. */
    const size_t most = frames < ((size_t)1 << 30) ? frames : (size_t)1 << 30;
    sequencer->found_count = 0;
    take_up_program(sequencer);
    if (take_commands(sequencer))
    {
        done = play_frames(sequencer, most);
    }
    sequencer->now += (double)done;
    sort_by_track(sequencer);
    const double quarters = tb_program_quarters(sequencer->program, seconds_now(sequencer));
    tb_platform_atomic_size_store(&sequencer->position, (size_t)(quarters * POSITION_STEPS + 0.5));
    tb_platform_atomic_u32_store(&sequencer->is_playing, sequencer->playing ? 1u : 0u);
    return done;
}

tb_music_clock tb_sequencer_clock(const tb_sequencer *sequencer)
{
    TB_ASSERT(sequencer != NULL);
    return sequencer->clock;
}

const tb_music_event *tb_sequencer_events(const tb_sequencer *sequencer, size_t track,
                                          size_t *count)
{
    TB_ASSERT(sequencer != NULL);
    TB_ASSERT(count != NULL);
    const tb_sequence_program *const program = sequencer->program;
    if (track >= program->track_room)
    {
        *count = 0;
        return program->given;
    }
    *count = program->given_first[track + 1] - program->given_first[track];
    return program->given + program->given_first[track];
}
