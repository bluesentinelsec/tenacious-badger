/* What the three synthesizers have in common: the music, which is data, and
 * the way each is called. */
#ifndef TUNE_H
#define TUNE_H

#include <stdbool.h>
#include <stddef.h>

#define TUNE_TEMPO 120.0
#define TUNE_STEPS_PER_QUARTER 4
#define TUNE_SECONDS 16.0
/* What rings on after the last note. */
#define TUNE_TAIL_SECONDS 2.0

typedef enum tune_part
{
    TUNE_LEAD,
    TUNE_BASS,
    TUNE_PARTS
} tune_part;

/* A note, in steps of a sixteenth. */
typedef struct tune_note
{
    tune_part part;
    int at;
    int length;
    float note;
    float velocity;
} tune_note;

#define TUNE_MOST_NOTES 256
/* Write the tune out. How many notes it has. */
size_t tune_write(tune_note notes[TUNE_MOST_NOTES]);

/* A way to write the synthesizer. */
typedef struct way
{
    const char *name;
    /* NULL when it cannot be made. */
    void *(*make)(float rate);
    /* The next frames, in stereo. */
    void (*render)(void *state, float *output, size_t frames);
    void (*release)(void *state);
} way;

extern const way with_primitives;
extern const way with_a_band;
extern const way with_own_parts;

#endif
