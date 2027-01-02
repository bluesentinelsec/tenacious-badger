/* What a band is given unless a program gives it something of its own: instruments of the catalog
 * and the usual mix. Apart, so that a program with its own carries neither. */
#include "band_internal.h"

#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/instrument_catalog.h"

#define ROOM_SEND -18.0f

tb_band_result tb_band_add(tb_band *band, const char *name, const char *instrument, size_t *part)
{
    TB_ASSERT(band != NULL);
    TB_ASSERT(instrument != NULL);
    tb_instrument_preset *preset = NULL;
    if (tb_instrument_catalog_load(band->types, instrument, &band->blocks.allocator, &preset) !=
        TB_INSTRUMENT_OK)
    {
        return TB_BAND_NOT_FOUND;
    }
    const tb_band_result result = tb_band_add_preset(band, name, preset, part);
    tb_instrument_preset_destroy(preset);
    return result;
}

tb_band_result tb_band_make_graph(const tb_band *band, tb_sound_graph **graph)
{
    TB_ASSERT(band != NULL);
    TB_ASSERT(graph != NULL);
    const size_t parts = tb_platform_atomic_size_load(&band->part_count);
    const tb_effect_types *const types = tb_instrument_types_effects(band->types);
    tb_sound_graph *made = tb_sound_graph_create(&band->blocks.allocator);
    bool done = tb_sound_graph_add_effect(made, types, "limiter", "limiter") == TB_SOUND_GRAPH_OK &&
                tb_sound_graph_add_effect(made, types, "reverb", "room") == TB_SOUND_GRAPH_OK &&
                tb_sound_graph_send(made, "limiter", "master", 0.0f) == TB_SOUND_GRAPH_OK &&
                tb_sound_graph_send(made, "room", "limiter", 0.0f) == TB_SOUND_GRAPH_OK;
    const size_t wet = tb_sound_graph_find(made, "room.mix");
    if (wet < tb_sound_graph_parameter_count(made))
    {
        /* The room is beside the parts, and has nothing of them in it as they are. */
        tb_sound_graph_set(made, wet, 1.0f);
    }
    for (size_t part = 0; part < parts && done; part++)
    {
        char name[32] = "";
        tb_fmt_buffer(name, sizeof(name), "part_%zu", part);
        done = tb_sound_graph_add_channel(made, types, name, NULL, 0, "limiter") ==
                   TB_SOUND_GRAPH_OK &&
               tb_sound_graph_send(made, name, "room", ROOM_SEND) == TB_SOUND_GRAPH_OK;
    }
    if (!done)
    {
        tb_sound_graph_destroy(made);
        made = NULL;
    }
    *graph = made;
    return done ? TB_BAND_OK : TB_BAND_NOT_FOUND;
}
