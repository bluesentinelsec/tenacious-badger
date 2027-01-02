/* An instrument plays with no sound device, no mixer and no sequencer: its
 * type's preset, a note and somewhere to put the samples are all this
 * program names. It plays one note, and tells its key from the samples by
 * how often they cross zero. */
#include "badger/instrument.h"
#include "badger/fmt.h"
#include "badger/music_event.h"

#include <stddef.h>
#include <stdlib.h>

#define RATE 48000
/* The A above middle C, a wave of which crosses zero twice. */
#define KEY 69.0f
#define CROSSINGS_A_SECOND 880
#define BLOCK 256
#define BLOCKS 188 /* A second, and a little. */

int main(void)
{
    const tb_music_event key = tb_music_note_on(0, 1, KEY, 1.0f);
    tb_instrument_types *const types = tb_instrument_types_create(NULL);
    tb_instrument_preset *preset = NULL;
    tb_instrument *instrument = NULL;
    size_t crossings = 0;
    size_t heard = 0;
    bool above = false;
    int status = EXIT_FAILURE;

    tb_instrument_result result = tb_instrument_preset_create(types, "nes", NULL, &preset);
    if (result == TB_INSTRUMENT_OK)
    {
        result = tb_instrument_create(preset, (float)RATE, NULL, &instrument);
    }
    if (result != TB_INSTRUMENT_OK)
    {
        (void)tb_fmt_print_error("isolation_instrument: no instrument: %s\n",
                                 tb_instrument_result_name(result));
        goto cleanup;
    }
    for (size_t block = 0; block < BLOCKS; block++)
    {
        float left[BLOCK] = {0};
        float right[BLOCK] = {0};
        tb_instrument_render(instrument, &key, block == 0 ? 1 : 0, left, right, BLOCK);
        for (size_t frame = 0; frame < BLOCK && heard < RATE; frame++, heard++)
        {
            const bool now = left[frame] > 0.0f;
            crossings += now != above ? 1 : 0;
            above = now;
        }
    }
    if (crossings + 20 < CROSSINGS_A_SECOND || crossings > CROSSINGS_A_SECOND + 20)
    {
        (void)tb_fmt_print_error("isolation_instrument: %zu crossings in a second, not %d\n",
                                 crossings, CROSSINGS_A_SECOND);
        goto cleanup;
    }
    (void)tb_fmt_print("isolation_instrument: a note of %zu Hz\n", (crossings + 1) / 2);
    status = EXIT_SUCCESS;
cleanup:
    tb_instrument_destroy(instrument);
    tb_instrument_preset_destroy(preset);
    tb_instrument_types_destroy(types);
    return status;
}
