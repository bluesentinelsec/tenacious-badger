/* A fade to black and back: how dark the frame is, eased, over a time.
 *
 * Threading: externally synchronized; the host keeps one, on its thread. */
#ifndef TB_HOST_FADE_H
#define TB_HOST_FADE_H

#include <stdbool.h>

/* How a fade's time becomes its darkness. */
typedef enum tb_host_easing
{
    TB_HOST_EASING_LINEAR, /* Evenly. */
    TB_HOST_EASING_SMOOTH, /* Slow at both ends: smoothstep. */
    TB_HOST_EASING_CUBIC,  /* Slower at both ends: ease in and out, cubic. */
    TB_HOST_EASING_COUNT
} tb_host_easing;

/* A fade. Start from TB_HOST_FADE_CLEAR or TB_HOST_FADE_BLACK. */
typedef struct tb_host_fade
{
    double from;    /* Darkness at its start, 0 clear to 1 black. */
    double to;      /* Darkness at its end. */
    double seconds; /* How long it takes; 0 is at once. */
    double elapsed; /* How far it is, in seconds. */
    tb_host_easing easing;
} tb_host_fade;

/* Clear, and staying so. */
#define TB_HOST_FADE_CLEAR {0.0, 0.0, 0.0, 0.0, TB_HOST_EASING_SMOOTH}
/* Black, and staying so. */
#define TB_HOST_FADE_BLACK {1.0, 1.0, 0.0, 0.0, TB_HOST_EASING_SMOOTH}

/* Fade from how dark it is now to `to`, over `seconds`, eased. */
void tb_host_fade_start(tb_host_fade *fade, double to, double seconds, tb_host_easing easing);

/* Move the fade on by real time; a negative time is none. */
void tb_host_fade_advance(tb_host_fade *fade, double seconds);

/* How dark the frame is: 0 clear to 1 black. */
double tb_host_fade_darkness(const tb_host_fade *fade);

/* Whether the fade has reached where it goes. */
bool tb_host_fade_done(const tb_host_fade *fade);

/* An easing applied to a share of time, 0 to 1, clamped. */
double tb_host_ease(tb_host_easing easing, double share);

/* The easing a word names: "linear", "smooth", "cubic". */
const char *tb_host_easing_name(tb_host_easing easing);

#endif
