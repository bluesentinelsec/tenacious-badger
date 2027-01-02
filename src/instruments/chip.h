/* Private to the engine: what the sound chips of old machines have in common. Their waves are
 * steps, their loudness is a few levels that change now and then, and the programs that played them
 * made chords of one voice by changing its note many times a second. */
#ifndef TB_INSTRUMENT_CHIP_H
#define TB_INSTRUMENT_CHIP_H

#include "badger/dsp.h"
#include "badger/instrument.h"

#include "chip_edges.h"

/* ---------------------------------------------------------------------------
 * Waves with steps in them, at any rate, without the tones that steps fold back. What goes in comes
 * out half of TB_CHIP_EDGE_FRAMES later. Waves are to be around zero, or a note ends with a thump.
 * ------------------------------------------------------------------------- */

typedef struct tb_chip_output
{
    float waiting[TB_CHIP_EDGE_FRAMES];
    size_t at;
    double held; /* Where a wave of levels is. */
} tb_chip_output;

/* The wave went up by `height`, `ago` frames before the one that comes next: from 0 to 1. */
void tb_chip_edge(tb_chip_output *output, double height, double ago);

/* The wave went to a level, where it is held. */
void tb_chip_level(tb_chip_output *output, double level, double ago);

/* The next frame, of a wave that is `value` now, with its steps as they are. */
float tb_chip_next(tb_chip_output *output, double value);

/* ---------------------------------------------------------------------------
 * Loudness, arpeggios and slides.
 * ------------------------------------------------------------------------- */

typedef enum tb_chip_player_parameter
{
    TB_CHIP_ATTACK,
    TB_CHIP_DECAY,
    TB_CHIP_SUSTAIN,
    TB_CHIP_RELEASE,
    TB_CHIP_ARPEGGIO_1,
    TB_CHIP_ARPEGGIO_2,
    TB_CHIP_ARPEGGIO_RATE,
    TB_CHIP_SLIDE,
    TB_CHIP_SLIDE_TIME,
    TB_CHIP_PLAYER_COUNT
} tb_chip_player_parameter;

#define TB_CHIP_SECONDS(name_, normal_, doc_)                                                      \
    {.name = (name_),                                                                              \
     .unit = TB_SOUND_UNIT_SECONDS,                                                                \
     .maximum = 20.0f,                                                                             \
     .normal = (normal_),                                                                          \
     .doc = (doc_)}

#define TB_CHIP_SHARE(name_, normal_, doc_)                                                        \
    {.name = (name_), .maximum = 1.0f, .normal = (normal_), .doc = (doc_)}

#define TB_CHIP_SWITCH(name_, normal_, doc_)                                                       \
    {.name = (name_),                                                                              \
     .unit = TB_SOUND_UNIT_SWITCH,                                                                 \
     .maximum = 1.0f,                                                                              \
     .normal = (normal_),                                                                          \
     .doc = (doc_)}

#define TB_CHIP_INTERVAL(name_, most_, doc_)                                                       \
    {.name = (name_),                                                                              \
     .unit = TB_SOUND_UNIT_SEMITONES,                                                              \
     .minimum = -(most_),                                                                          \
     .maximum = (most_),                                                                           \
     .doc = (doc_)}

/* The rows of tb_chip_player_parameter, for the end of a type's table. */
#define TB_CHIP_PLAYER_ROWS(attack_, decay_, sustain_, release_)                                   \
    TB_CHIP_SECONDS("attack", attack_, "How long a note takes to rise."),                          \
        TB_CHIP_SECONDS("decay", decay_, "How long it takes to fall to where it is held."),        \
        TB_CHIP_SHARE("sustain", sustain_, "How loud it is held."),                                \
        TB_CHIP_SECONDS("release", release_,                                                       \
                        "How long it takes to fall silent once it is let go."),                    \
        TB_CHIP_INTERVAL("arpeggio_1", 36.0f, "The second note of a fast chord."),                 \
        TB_CHIP_INTERVAL("arpeggio_2", 36.0f, "Its third note."),                                  \
        {.name = "arpeggio_rate",                                                                  \
         .unit = TB_SOUND_UNIT_HERTZ,                                                              \
         .minimum = 1.0f,                                                                          \
         .maximum = 200.0f,                                                                        \
         .normal = 50.0f,                                                                          \
         .doc = "How many notes of a fast chord there are in a second."},                          \
        TB_CHIP_INTERVAL("slide", 60.0f, "How far from its note it begins."),                      \
        TB_CHIP_SECONDS("slide_time", 0.1f, "How long it takes to slide there.")

/* How loud a level from 0 to 1 is on a chip. */
typedef float tb_chip_loudness(float level);

typedef struct tb_chip_player
{
    tb_envelope envelope;
    size_t age;      /* Frames. */
    float loudness;  /* As the chip has it now. */
    double interval; /* What the note is multiplied by. */
    size_t silent;   /* Frames since it ended. */
} tb_chip_player;

/* `values` are the rows above, among a voice's parameters. */
void tb_chip_player_start(tb_chip_player *player, const tb_voice *voice, const float *values);
void tb_chip_player_release(tb_chip_player *player, const tb_voice *voice, const float *values);

/* Move on by the frames of a voice, before they are written. `loudness` is NULL for a chip without
 * steps of it, and then `levels` is to be used, which has one for each frame; either may be NULL.
 * Returns false once the note has ended and what was in its output is out. */
bool tb_chip_player_move(tb_chip_player *player, const tb_voice *voice, const float *values,
                         tb_chip_loudness *loudness, float *levels);

/* Sixteen levels in even steps, as Nintendo's first machines have. */
float tb_chip_loudness_even(float level);

/* A frequency as a chip that divides a clock by a whole number comes near it. */
double tb_chip_divided(double frequency, double clock, double most);

/* ---------------------------------------------------------------------------
 * Recordings.
 * ------------------------------------------------------------------------- */

/* The sample of a voice's layer for its note; a small wave of the engine's own where it has none.
 * Never NULL. */
const tb_instrument_sample *tb_chip_sample_of(const tb_voice *voice);

/* The sample after `*at`, which is moved on and round its loop; silence past the end. */
float tb_chip_sample_next(const tb_instrument_sample *sample, size_t *at);

#endif
