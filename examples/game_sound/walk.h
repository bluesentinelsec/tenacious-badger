/* A walk among things that sound: a yard with a fire, a brook and a cart
 * that goes round, a cellar under it, and ruins beyond. It knows no window
 * and no keys: main.c has those, and game_sound_test.c has neither. */
#ifndef WALK_H
#define WALK_H

#include "badger/audio.h"
#include "badger/math.h"
#include "sounds.h"

#include <stdbool.h>
#include <stddef.h>

/* Meters across a place, and down it. */
#define WALK_WIDTH 40.0f
#define WALK_DEPTH 20.0f
#define WALK_SPEED 6.0f
/* Few, so that a burst of sparks wants more of them than there are. */
#define WALK_VOICES 16
#define WALK_SPARKS 24
#define WALK_MOST_THINGS 3

typedef enum walk_place
{
    WALK_YARD,
    WALK_CELLAR,
    WALK_RUINS,
    WALK_PLACE_COUNT
} walk_place;

/* Something that sounds for as long as its place is the one walked in. */
typedef struct walk_thing
{
    const char *name;
    sound_name sound;
    tb_vec2 position;
    float circles; /* Meters of the circle it goes round its position; 0 for what stays. */
} walk_thing;

typedef struct walk
{
    tb_audio *audio;
    walk_place place;
    tb_vec2 walker;
    bool paused;
    double seconds; /* Since the walk began; time stands while it is paused. */
    tb_mixer_voice things[WALK_MOST_THINGS];
    tb_mixer_voice sparks[WALK_SPARKS]; /* Of the last burst. */
    tb_vec2 spark_at[WALK_SPARKS];
    tb_mixer_voice horn;
} walk;

/* Say how the sound is opened for a walk: where its files are, and how many
 * voices it has. */
void walk_options(tb_audio_options *options, sounds *from);

/* Begin in the yard. False, with the reason on standard error, when a sound
 * cannot be played. */
bool walk_begin(walk *state, tb_audio *audio);

/* Go to another place. Its things begin and the last one's fade; the music
 * goes on where both have the same, and crosses over where they do not. */
bool walk_enter(walk *state, walk_place place);

/* A frame: walk a way, each part of it from -1 to 1, and let all be heard
 * from there. */
void walk_step(walk *state, tb_vec2 way, double seconds);

/* Sparks burst all over the place: more at once than there are voices. */
void walk_burst(walk *state);
/* A horn that must be heard, whatever else there is. */
void walk_call(walk *state);
/* Hold the world and its sounds, or let them go on. The click is the
 * interface's, and is heard either way. */
void walk_pause(walk *state, bool paused);

/* What there is in a place, and what it is called. */
const walk_thing *walk_things(walk_place place, size_t *count);
const char *walk_place_name(walk_place place);
/* Where a thing is now. */
tb_vec2 walk_thing_at(const walk *state, const walk_thing *thing);
/* How many of the last burst are still heard. */
size_t walk_sparks_heard(const walk *state);

#endif
