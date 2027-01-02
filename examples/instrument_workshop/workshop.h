/* An instrument in the making: what it is now, the band that sounds it, and
 * the file it is kept in. It knows no widgets and no device: main.c has
 * those, and workshop_test.c has neither. */
#ifndef WORKSHOP_H
#define WORKSHOP_H

#include "badger/band.h"
#include "badger/watcher.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define WORKSHOP_TEXT 512
#define WORKSHOP_PATH 1024

typedef struct workshop
{
    tb_band *band;
    /* What the band was too busy to take, or NULL: it is offered again each
     * update. */
    tb_instrument_preset *waiting;
    tb_watcher *watcher; /* NULL where the system cannot watch. */
    uint64_t known;      /* The hash of what the file held when it was last read or written. */
    float rate;
    char path[WORKSHOP_PATH];
    char name[WORKSHOP_PATH]; /* The path's last part, as a watcher says it. */
    char said[WORKSHOP_TEXT]; /* What happened last, for who works here. */
} workshop;

/* Open a file, or begin one from the catalog's piano where there is none.
 * False, with the reason said, when there can be no instrument at all. */
bool workshop_open(workshop *shop, const char *path, float rate);
void workshop_close(workshop *shop);

/* Once a frame. True when the instrument is another than it was: its file
 * was changed by another program. */
bool workshop_update(workshop *shop);

/* What the instrument is now: its name, its parameters and their values. */
const tb_instrument_preset *workshop_preset(const workshop *shop);

/* Begin again from an instrument of the catalog, or from a type of the
 * registry with every parameter as it normally is. */
bool workshop_begin_from(workshop *shop, const char *name);
bool workshop_begin_type(workshop *shop, const char *type);

/* Move a parameter. One that cannot move while the instrument plays makes it
 * anew. */
void workshop_set(workshop *shop, size_t parameter, float value);

/* Where a value is on a slider, from 0 to 1, and back: what is counted in
 * hertz goes by octaves, and times are finer where they are short. */
float workshop_position(const tb_sound_parameter *parameter, float value);
float workshop_value(const tb_sound_parameter *parameter, float position);

/* Hold a note, from 0 to 127, or let it go. */
void workshop_note(workshop *shop, int note, bool down);

/* Write the instrument to its file; and a phrase played by it to a WAV file
 * of the same name. */
bool workshop_save(workshop *shop);
bool workshop_export(workshop *shop);

#endif
