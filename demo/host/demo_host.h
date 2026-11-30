/* The host: a window as the settings describe it, a renderer on it, the
 * shell, the director, and the game loop that runs them, one frame at a
 * time, with the scene the player chose.
 *
 * Threading: stage-owned; demo_host_run() runs on the main thread, which
 * owns the window. */
#ifndef DEMO_HOST_H
#define DEMO_HOST_H

#include "demo.h"

#include "badger/engine_settings.h"
#include "badger/settings.h"

#include <stdbool.h>
#include <stddef.h>

/* The host's own settings, in the `demo` family. */
typedef struct demo_host_settings
{
    tb_setting *fade_seconds; /* demo.fade_seconds: each fade's length. */
    tb_setting *fade_easing;  /* demo.fade_easing: linear, smooth or cubic. */
} demo_host_settings;

/* How the host runs. */
typedef struct demo_host_options
{
    tb_settings *settings;            /* Required. */
    const tb_engine_settings *engine; /* Required. */
    const demo_host_settings *host;   /* Required. */
    const char *player_path;          /* The player's settings file; NULL saves none. */
    const demo_entry *entries;        /* The demos. */
    size_t entry_count;
    const char *const *categories; /* The top-level categories, in order. */
    size_t category_count;
    const char *start; /* A demo to play at once, by name; NULL for home. */
    /* Play `start` at once, with no home screen before it and no fade, and
     * exit when it ends: a scene run by itself, as a test or a card's
     * capture runs it. */
    bool direct;
    /* Run on a clock of one tick a frame, whatever the time, so that frame N
     * shows the scene at the same simulated time on every run: what a
     * card's capture asks, with `direct`. */
    bool fixed_clock;
    const char *navigate; /* A test's actions, one a frame, as demo_input_named() names. */
    /* With developer.frame_count, save the last frame as this PNG file;
     * NULL for none. */
    const char *capture;
    bool developer;     /* Read the content from the source tree, and watch it. */
    bool software;      /* Ask for a software adapter. */
    bool validation;    /* Turn on the graphics API's validation. */
    bool audio;         /* Open the audio device when a scene asks. */
    bool trace;         /* Write each screen and choice to standard output. */
    demo_launch launch; /* What the command line asked of the demos. */
} demo_host_options;

/* Add the `demo` family and its settings to a registry. */
void demo_host_add_settings(tb_settings *settings, demo_host_settings *host);

/* Run until the player exits, or developer.frame_count frames have run.
 * Returns the process's exit status: a failure too when a scene run
 * `direct` could not be shown. With `capture`, the last frame is saved as a
 * BMP file when its name ends in .bmp, and as a PNG file otherwise. */
int demo_host_run(const demo_host_options *options);

#endif
