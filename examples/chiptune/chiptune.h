/* A tune for the sound chips of several machines at once: how it is made,
 * kept as a file, read again, and given to the instruments that play it. */
#ifndef CHIPTUNE_H
#define CHIPTUNE_H

#include "badger/band.h"
#include "badger/sequence.h"

#include <stdbool.h>

/* Compose the tune. Each of its tracks has the name of the instrument that
 * plays it, so that the file says all there is to say. The caller's, for
 * tb_sequence_destroy(). */
tb_sequence *chiptune_compose(void);

/* Write a tune to a file as JSON, and read one. Each says on standard error
 * what went wrong. A tune that is read is the caller's; NULL for none. */
bool chiptune_save(const tb_sequence *tune, const char *path);
tb_sequence *chiptune_load(const char *path);

/* Make a band that plays a tune: the instrument that each track is named
 * after, and a mix with an echo for the first and some crunch for the last.
 * The caller's, for tb_band_destroy(); NULL where the tune names an
 * instrument there is none of, which is said on standard error. */
tb_band *chiptune_gather(const tb_sequence *tune);

#endif
