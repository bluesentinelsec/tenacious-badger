/* Private to the engine: frequency modulation as Yamaha's chips have it. An operator is a wave with
 * its own loudness, whose phase others push. Which push which is an arrangement. */
#ifndef TB_INSTRUMENT_FM_H
#define TB_INSTRUMENT_FM_H

#include "badger/dsp.h"
#include "badger/instrument.h"

#define TB_FM_MOST_OPERATORS 4

/* The rows that each operator has, in the order of tb_fm_row. */
typedef enum tb_fm_row
{
    TB_FM_LEVEL,
    TB_FM_MULTIPLE,
    TB_FM_DETUNE,
    TB_FM_ATTACK,
    TB_FM_DECAY,
    TB_FM_SUSTAIN,
    TB_FM_FALL,
    TB_FM_RELEASE,
    TB_FM_VELOCITY,
    TB_FM_ROWS
} tb_fm_row;

#define TB_FM_SECONDS(name_, normal_, doc_)                                                        \
    {.name = (name_),                                                                              \
     .unit = TB_SOUND_UNIT_SECONDS,                                                                \
     .maximum = 60.0f,                                                                             \
     .normal = (normal_),                                                                          \
     .doc = (doc_)}

/* `n_` is the operator's number, as "1". Times to fall are for the whole range of 96 dB. */
#define TB_FM_OPERATOR_ROWS(n_, level_, multiple_, detune_, attack_, decay_, sustain_, fall_,      \
                            release_, velocity_)                                                   \
    {.name = "level_" n_,                                                                          \
     .unit = TB_SOUND_UNIT_DECIBELS,                                                               \
     .minimum = -96.0f,                                                                            \
     .normal = (level_),                                                                           \
     .doc = "How loud operator " n_ " is, or how far it pushes others."},                          \
        {.name = "multiple_" n_,                                                                   \
         .unit = TB_SOUND_UNIT_COUNT,                                                              \
         .maximum = 15.0f,                                                                         \
         .normal = (multiple_),                                                                    \
         .doc = "How many times the note's frequency it has; 0 is a half."},                       \
        {.name = "detune_" n_,                                                                     \
         .unit = TB_SOUND_UNIT_CENTS,                                                              \
         .minimum = -50.0f,                                                                        \
         .maximum = 50.0f,                                                                         \
         .normal = (detune_),                                                                      \
         .doc = "How far out of tune it is."},                                                     \
        TB_FM_SECONDS("attack_" n_, attack_, "How long it takes to rise."),                        \
        TB_FM_SECONDS("decay_" n_, decay_, "How long it would take to fall to nothing at first."), \
        {.name = "sustain_" n_,                                                                    \
         .unit = TB_SOUND_UNIT_DECIBELS,                                                           \
         .minimum = -96.0f,                                                                        \
         .normal = (sustain_),                                                                     \
         .doc = "Where it stops falling so."},                                                     \
        TB_FM_SECONDS("fall_" n_, fall_, "How long it would take to fall from there; 0 is held."), \
        TB_FM_SECONDS("release_" n_, release_, "How long it would take to fall once let go."),     \
        {.name = "velocity_" n_,                                                                   \
         .maximum = 1.0f,                                                                          \
         .normal = (velocity_),                                                                    \
         .doc = "How much softer a soft note makes it."}

/* Who pushes whom. Operators are numbered from 0, and push only later ones. */
typedef struct tb_fm_arrangement
{
    unsigned char pushed_by[TB_FM_MOST_OPERATORS]; /* A bit for each operator that does. */
    unsigned char heard;                           /* A bit for each that is heard. */
    unsigned char count;                           /* Operators. */
} tb_fm_arrangement;

/* A wave by its number, at a phase in turns. */
typedef double tb_fm_wave(int wave, double phase);

/* What all operators of a voice share, for one call. */
typedef struct tb_fm_desc
{
    const tb_fm_arrangement *arrangement;
    const float *rows;    /* TB_FM_ROWS for each operator, `stride` apart. */
    size_t stride;        /* From one operator's rows to the next's. */
    tb_fm_wave *wave;     /* NULL for sines. */
    const int *waves;     /* The number of each operator's. */
    double feedback;      /* Turns that the first pushes itself. */
    double key_scale;     /* How much faster high notes rise and fall, 0 to 1. */
    const float *vibrato; /* A factor of the pitch for each frame, or NULL for none. */
    const float *tremolo; /* A factor of what is heard for each frame, or NULL for none. */
} tb_fm_desc;

typedef enum tb_fm_stage
{
    TB_FM_RISES,
    TB_FM_FALLS,
    TB_FM_HELD,
    TB_FM_LET_GO,
    TB_FM_SILENT
} tb_fm_stage;

/* What an operator does in a frame, which its rows and the note decide. */
typedef struct tb_fm_plan
{
    double speed; /* Turns in a frame, of a hertz. */
    double level;
    double sustain;
    double rise; /* The factor of a frame, of each stage. */
    double decay;
    double fall;
    double let_go;
} tb_fm_plan;

typedef struct tb_fm_operator
{
    tb_fm_stage stage;
    double phase;
    double below; /* Decibels under the top, while it rises. */
    double gain;
    /* The plan, and what it was made of: most notes keep theirs from beginning to end. */
    tb_fm_plan plan;
    float planned[TB_FM_ROWS];
    float planned_for[3]; /* The note, its velocity and the key scale. */
    bool is_planned;
} tb_fm_operator;

typedef struct tb_fm_voice
{
    tb_fm_operator operators[TB_FM_MOST_OPERATORS];
    double last[2]; /* What the first wrote, for its feedback. */
} tb_fm_voice;

void tb_fm_release(tb_fm_voice *state, size_t count);

/* Write a voice's frames. Returns false once nothing of it is heard. */
/* The factors of a pitch, and of a loudness, that a slow oscillator moves by so many cents each way
 * and so many decibels down. Returns `factors`, or NULL where it moves nothing. */
const float *tb_fm_vibrato(const float *slow, float cents, float *factors, size_t count);
const float *tb_fm_tremolo(const float *slow, float decibels, float *factors, size_t count);

bool tb_fm_render(tb_fm_voice *state, const tb_voice *voice, const tb_fm_desc *desc);

#endif
