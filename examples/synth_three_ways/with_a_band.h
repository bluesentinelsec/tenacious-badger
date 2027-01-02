/* What the third way keeps of the second. */
#ifndef WITH_A_BAND_H
#define WITH_A_BAND_H

#include "badger/band.h"
#include "badger/sound_graph.h"

#include <stdbool.h>

/* Say how the parts, `lead` and `bass`, are mixed, in a graph that has an
 * echo for the first. */
typedef bool mix_function(tb_sound_graph *graph);

/* Make the band and have it play the tune: with instruments of a type, which
 * NULL leaves to the engine, and a mix. NULL when it cannot. */
tb_band *band_open(float rate, const tb_instrument_type *type, mix_function *mix);

#endif
