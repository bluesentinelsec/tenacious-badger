/* The phrases that the library's instruments are judged by, and how one is
 * made into a piece. */
#ifndef PHRASES_H
#define PHRASES_H

#include "badger/sequence.h"

#include <stdbool.h>
#include <stddef.h>

#define PHRASE_MOST_LINES 3

typedef struct phrase
{
    const char *name;       /* Of its file, and of nothing else's. */
    const char *instrument; /* In the library's catalog. */
    double tempo;           /* Quarter notes a minute. */
    bool swings;            /* Its eighths are long and short, as jazz has them. */
    const char *listen_for; /* What is right, and what would be wrong. */
    /* What is played, all at once: notes with a space between them, each
     *
     *     NAME[+NAME...]:LENGTH[MARKS]
     *
     * NAME is a note, `C4` being the middle one, `F#3` or `Bb3`; or a drum,
     * as `kick`; or `-`, for a rest. LENGTH is in quarter notes: `1`, `1/2`.
     * MARKS are any of:
     *
     *     >  hard       <  soft       .  short: half as long as it is written
     *     m  muted      g  a ghost    l  joined to the note before
     *     s  slid into  v  vibrato    ^  bent into from two semitones below
     *     ~  strummed: each note of a chord a little after the one before */
    const char *lines[PHRASE_MOST_LINES];
} phrase;

extern const phrase phrases[];
extern const size_t phrase_count;

/* Make a piece of a phrase. The caller's, for tb_sequence_destroy(); NULL for
 * one that is not written as above, with where it goes wrong on standard
 * error. */
tb_sequence *phrase_compose(const phrase *played);

#endif
