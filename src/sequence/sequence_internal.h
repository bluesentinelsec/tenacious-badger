/* A sequence as it is kept, and the program that a player makes of one. */
#ifndef TB_SEQUENCE_INTERNAL_H
#define TB_SEQUENCE_INTERNAL_H

#include "badger/sequence.h"

#include "../core/blocks.h"
#include "../sound/returned.h"

#define TB_SEQUENCE_PARAMETER_SIZE 64

typedef struct tb_track_parameter
{
    char name[TB_SEQUENCE_PARAMETER_SIZE];
    uint32_t index; /* What events carry. */
} tb_track_parameter;

typedef struct tb_sequence_track
{
    char name[TB_SEQUENCE_NAME_SIZE];
    tb_sequence_note *notes;
    size_t note_count;
    size_t note_room;
    tb_sequence_change *changes;
    size_t change_count;
    size_t change_room;
    tb_track_parameter *parameters;
    size_t parameter_count;
} tb_sequence_track;

struct tb_sequence
{
    tb_blocks blocks;
    tb_sequence_track *tracks;
    size_t track_count;
    tb_sequence_tempo *tempos;
    size_t tempo_count;
    tb_sequence_meter *meters;
    size_t meter_count;
    tb_sequence_swing *swings;
    size_t swing_count;
    tb_sequence_span *order;
    size_t order_count;
    tb_fraction end;
};

static inline bool tb_fraction_is_below(tb_fraction left, tb_fraction right)
{
    return tb_fraction_compare(left, right) < 0;
}

/* Two times nearer than this are one. */
#define TB_PROGRAM_INSTANT 1e-9
#define TB_PROGRAM_NO_EVENT SIZE_MAX

/* An event, and when it is in seconds of the piece as it is performed. */
typedef struct tb_program_event
{
    double seconds;
    int rank;       /* Which comes first of those at one time. */
    uint32_t order; /* As they were made: the last word on which comes first. */
    uint32_t track;
    tb_music_event event;
    size_t off; /* Of a note's beginning: the event that ends it. Otherwise TB_PROGRAM_NO_EVENT. */
} tb_program_event;

/* One thing of one track that changes, and its changes, in the order of their times. */
typedef struct tb_program_slot
{
    uint32_t track;
    tb_music_event_kind kind;
    uint32_t index; /* What events carry of a parameter; 0 of anything else. */
    size_t first;
    size_t count;
} tb_program_slot;

typedef struct tb_program_tempo
{
    double quarters;
    double seconds;
    double quarters_per_second;
} tb_program_tempo;

/* What a player gives in a step, before it is sorted by track. */
typedef struct tb_program_given
{
    uint32_t track;
    tb_music_event event;
} tb_program_given;

/* A piece as a player walks it. Nothing changes it once it is made, but for what it gives. */
typedef struct tb_sequence_program
{
    tb_returned returned; /* First: how a player hands it back. */
    size_t track_count;
    tb_program_event *events;
    size_t event_count;
    size_t *latest_off; /* The latest end of the notes that begin up to each event. */
    size_t most_sounding;
    tb_program_slot *slots;
    size_t slot_count;
    size_t *slot_events;
    tb_program_tempo *tempos;
    size_t tempo_count;
    double end_quarters;
    double end_seconds;
    /* A step of a player's. */
    size_t room;
    size_t track_room;
    tb_program_given *found;
    tb_music_event *given;
    size_t *given_first; /* Of each track, and where the last one's end. */
} tb_sequence_program;

/* Make a program. Its steps have room for `more_room` events beside those of its own, and for the
 * tracks of what it takes the place of. */
tb_sequence_result tb_sequence_compile(const tb_sequence *sequence, const tb_blocks *blocks,
                                       size_t more_room, size_t track_room,
                                       tb_sequence_program **program);
void tb_sequence_program_destroy(const tb_blocks *blocks, tb_sequence_program *program);

/* The most events that leaving one place for another gives at once. */
size_t tb_program_jump_room(const tb_sequence_program *program);
/* The first event at or after a time. */
size_t tb_program_first_at(const tb_sequence_program *program, double seconds);

/* The tempo that holds at a time. */
size_t tb_program_tempo_at(const tb_sequence_program *program, double seconds);
double tb_program_quarters(const tb_sequence_program *program, double seconds);
double tb_program_seconds(const tb_sequence_program *program, double quarters);

#endif
