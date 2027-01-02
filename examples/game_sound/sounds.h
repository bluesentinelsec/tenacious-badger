/* The sounds of the walk, made by the engine as it starts, so that the
 * example carries no files. A game would read its own from its data, and
 * nothing in walk.c would be different: this stands where the files would. */
#ifndef SOUNDS_H
#define SOUNDS_H

#include "badger/audio.h"
#include "badger/stream.h"

#include <stdbool.h>

typedef enum sound_name
{
    SOUND_FIRE,
    SOUND_BROOK,
    SOUND_CART,
    SOUND_DRIP,
    SOUND_SPARK,
    SOUND_HORN,
    SOUND_CLICK,
    SOUND_CALM,
    SOUND_TENSE,
    SOUND_COUNT
} sound_name;

/* Each is a whole WAV file in memory. */
typedef struct sounds
{
    tb_stream files[SOUND_COUNT];
} sounds;

/* Make them all. False, with the reason on standard error, when one cannot
 * be; sounds_free() is called either way. */
bool sounds_make(sounds *made);
void sounds_free(sounds *made);

/* The path a sound is played by. */
const char *sounds_path(sound_name name);

/* Open one by its path: a tb_audio_open_file_function whose context is the
 * sounds. */
tb_audio_result sounds_open(void *context, const char *path, tb_stream *stream);

#endif
