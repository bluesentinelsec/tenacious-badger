/* What the sources of a score's performance share. */
#ifndef TB_SCORE_INTERNAL_H
#define TB_SCORE_INTERNAL_H

#include "badger/arena.h"
#include "badger/score.h"

/* A change of loudness, which holds or moves until the next. */
typedef struct tb_score_level
{
    double at;
    double end;  /* When it is at `to`; `at` for what does not move. */
    double from; /* 0 to 1, as velocities. */
    double to;
    double struck; /* Of a note that begins at the very time: a sudden accent; or 0. */
} tb_score_level;

/* How loud a part is at each time of the score as written. */
typedef struct tb_score_loudness
{
    tb_score_level *levels;
    size_t count;
} tb_score_loudness;

/* Read the dynamics of a part. */
tb_score_loudness tb_score_read_loudness(const tb_musicxml_score *score, size_t part,
                                         tb_arena *arena);
/* How hard a note is struck at a time, in quarters. */
double tb_score_velocity_at(const tb_score_loudness *loudness, double time);
/* What a dynamic says, as a velocity, and in `struck` that of the note it is at, for those that are
 * sudden. False for one that says no level: then `level` is unchanged. */
bool tb_score_read_dynamic(tb_text name, double *level, double *struck);

/* The key of a drum, as MIDI numbers them. */
float tb_score_drum_key(const tb_musicxml_score *score, size_t part, const tb_musicxml_note *note);

#endif
