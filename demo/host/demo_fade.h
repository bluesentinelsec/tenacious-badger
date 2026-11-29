/* A fade to black and back: how dark the frame is, eased, over a time.
 *
 * Threading: externally synchronized; the host keeps one, on its thread. */
#ifndef DEMO_FADE_H
#define DEMO_FADE_H

#include <stdbool.h>

/* How a fade's time becomes its darkness. */
typedef enum demo_easing
{
    DEMO_EASING_LINEAR, /* Evenly. */
    DEMO_EASING_SMOOTH, /* Slow at both ends: smoothstep. */
    DEMO_EASING_CUBIC,  /* Slower at both ends: ease in and out, cubic. */
    DEMO_EASING_COUNT
} demo_easing;

/* A fade. Start from DEMO_FADE_CLEAR or DEMO_FADE_BLACK. */
typedef struct demo_fade
{
    double from;     /* Darkness at its start, 0 clear to 1 black. */
    double to;       /* Darkness at its end. */
    double seconds;  /* How long it takes; 0 is at once. */
    double elapsed;  /* How far it is, in seconds. */
    demo_easing easing;
} demo_fade;

/* Clear, and staying so. */
#define DEMO_FADE_CLEAR {0.0, 0.0, 0.0, 0.0, DEMO_EASING_SMOOTH}
/* Black, and staying so. */
#define DEMO_FADE_BLACK {1.0, 1.0, 0.0, 0.0, DEMO_EASING_SMOOTH}

/* Fade from how dark it is now to `to`, over `seconds`, eased. */
void demo_fade_start(demo_fade *fade, double to, double seconds, demo_easing easing);

/* Move the fade on by real time; a negative time is none. */
void demo_fade_advance(demo_fade *fade, double seconds);

/* How dark the frame is: 0 clear to 1 black. */
double demo_fade_darkness(const demo_fade *fade);

/* Whether the fade has reached where it goes. */
bool demo_fade_done(const demo_fade *fade);

/* An easing applied to a share of time, 0 to 1, clamped. */
double demo_ease(demo_easing easing, double share);

/* The easing a word names: "linear", "smooth", "cubic". */
const char *demo_easing_name(demo_easing easing);

#endif
