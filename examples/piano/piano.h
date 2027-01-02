/* An instrument played by the keys of a computer: which key is which note,
 * what is held, and the band that sounds it. It knows no window and no
 * device: main.c has those, and piano_test.c has neither. */
#ifndef PIANO_H
#define PIANO_H

#include "badger/audio_device.h"
#include "badger/band.h"
#include "badger/platform.h"
#include "badger/window.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The keys of the keyboard that is shown: three octaves from its lowest C. */
#define PIANO_KEYS 36
/* The octave of the lowest C, as musicians number them: 4 is middle C's. */
#define PIANO_LOWEST_OCTAVE 0
#define PIANO_HIGHEST_OCTAVE 6
/* What holds a note: a key of the computer, or the mouse after them. */
#define PIANO_MOUSE ((size_t)TB_KEY_COUNT)
#define PIANO_HOLDERS ((size_t)TB_KEY_COUNT + 1)

typedef struct piano
{
    tb_band *band;
    int octave;     /* Of the lowest key shown. */
    float velocity; /* How hard keys are played, from 0 to 1. */
    bool pedal;
    int held[PIANO_HOLDERS]; /* The note that each holds and 1, or 0. A note is let go as it was
                                begun, whatever the octave has become. */
    size_t wanted;           /* The instrument of the catalog asked for, */
    bool waits;              /* until the band takes it. */
    /* How long the last key waited for the block that sounds it, in
     * nanoseconds: written by the thread that renders. */
    tb_platform_atomic_size pressed;
    tb_platform_atomic_size waited;
} piano;

/* Make a piano that plays at a rate. False when it cannot be. */
bool piano_open(piano *state, uint32_t rate);
void piano_close(piano *state);

/* Play an instrument of the catalog, by its number. What sounds rings out. */
void piano_choose(piano *state, size_t instrument);

/* Once a frame: what the band was too busy to take is offered again. */
void piano_update(piano *state);

/* Take a key of the computer. False for one that means nothing to it. */
bool piano_key(piano *state, tb_key key, bool down, bool repeat);
/* Hold a note of the keyboard shown with the mouse; -1 to let go. */
void piano_touch(piano *state, int key);
/* Let go of everything: the window lost the keyboard. */
void piano_let_go(piano *state);

/* Whether a key of the keyboard shown is held, by anything. */
bool piano_is_held(const piano *state, int key);
/* The computer's key that plays one of the keyboard shown, or
 * TB_KEY_UNKNOWN. */
tb_key piano_key_of(int key);

/* Render the next frames, for a device or for a test: a
 * tb_audio_render_function whose context is the piano. */
void piano_render(void *context, float *output, size_t frames, uint32_t channels);

/* Seconds that the last key waited before its sound began to be made; less
 * than 0 before there was one. */
double piano_wait(const piano *state);

#endif
