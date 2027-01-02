/* The controlling side of a band. What it adds is made whole before the rendering thread can see
 * it, and nothing that thread has seen goes before the band does. */
#include "band_internal.h"

#include "badger/assert.h"
#include "badger/str.h"
#include "badger/thread.h"

#include <math.h>
#include <string.h>

#define MOST_GAIN 4.0f

const char *tb_band_result_name(tb_band_result result)
{
    static const char *const names[] = {"ok", "invalid", "not found", "too large", "busy"};
    return (unsigned)result <= (unsigned)TB_BAND_BUSY ? names[result] : "unknown result";
}

tb_band_result tb_band_create(const tb_band_options *options, tb_band **band)
{
    static const tb_band_options usual = TB_BAND_OPTIONS_INIT;
    TB_ASSERT(band != NULL);
    const tb_band_options *const with = options == NULL ? &usual : options;
    *band = NULL;
    if (!(with->rate >= 8000.0f && with->rate <= 192000.0f))
    {
        return TB_BAND_INVALID;
    }
    const tb_blocks blocks = tb_blocks_make(with->allocator);
    tb_band *const made = TB_BLOCKS_NEW(&blocks, tb_band);
    made->blocks = blocks;
    made->rate = with->rate;
    made->types = with->types;
    if (with->types == NULL)
    {
        made->types = tb_instrument_types_create(with->allocator);
        made->owns_types = true;
    }
    *band = made;
    return TB_BAND_OK;
}

static tb_band_part *part_at(const tb_band *band, size_t part)
{
    TB_ASSERT(band != NULL);
    TB_ASSERT(part < tb_platform_atomic_size_load(&band->part_count));
    return band->parts[part];
}

static tb_band_player *find_player(tb_band_part *part, uint32_t number)
{
    const size_t count = tb_platform_atomic_size_load(&part->player_count);
    for (size_t index = 0; index < count; index++)
    {
        if (part->players[index].number == number)
        {
            return &part->players[index];
        }
    }
    return NULL;
}

void tb_band_destroy(tb_band *band)
{
    if (band == NULL)
    {
        return;
    }
    const tb_blocks blocks = band->blocks;
    const size_t parts = tb_platform_atomic_size_load(&band->part_count);
    tb_sequencer_destroy(tb_band_sequencer(band));
    tb_sound_rack_destroy(tb_band_rack(band));
    for (size_t index = 0; index < parts; index++)
    {
        tb_band_part *const part = band->parts[index];
        const size_t players = tb_platform_atomic_size_load(&part->player_count);
        for (size_t player = 0; player < players; player++)
        {
            tb_instrument_destroy(part->players[player].instrument);
        }
        tb_blocks_free(&blocks, part);
    }
    for (size_t index = 0; index < band->name_count; index++)
    {
        tb_blocks_free(&blocks, band->names[index]);
    }
    if (band->owns_types)
    {
        tb_instrument_types_destroy(band->types);
    }
    tb_blocks_free(&blocks, band);
}

tb_instrument_types *tb_band_types(const tb_band *band)
{
    TB_ASSERT(band != NULL);
    return band->types;
}

/* ---------------------------------------------------------------------------
 * Parts.
 * ------------------------------------------------------------------------- */

static void add_player(const tb_band *band, tb_band_part *part, uint32_t number,
                       const tb_instrument_preset *preset)
{
    const size_t count = tb_platform_atomic_size_load(&part->player_count);
    tb_band_player *const player = &part->players[count];
    player->number = number;
    const tb_instrument_result result =
        tb_instrument_create(preset, band->rate, &band->blocks.allocator, &player->instrument);
    /* The band's own rate is one that an instrument takes. */
    TB_ASSERT(result == TB_INSTRUMENT_OK);
    (void)result;
    tb_platform_atomic_size_store(&part->player_count, count + 1);
}

tb_band_result tb_band_add_preset(tb_band *band, const char *name,
                                  const tb_instrument_preset *preset, size_t *part)
{
    TB_ASSERT(band != NULL);
    TB_ASSERT(name != NULL);
    TB_ASSERT(preset != NULL);
    const size_t count = tb_platform_atomic_size_load(&band->part_count);
    float sides[2] = {0};
    if (count == TB_BAND_MOST_PARTS)
    {
        return TB_BAND_TOO_LARGE;
    }
    tb_band_part *const made = TB_BLOCKS_NEW(&band->blocks, tb_band_part);
    size_t length = tb_str_length(name);
    length = length < TB_BAND_NAME_SIZE ? length : TB_BAND_NAME_SIZE - 1;
    /* Not in the middle of a character. */
    while (length > 0 && ((unsigned char)name[length] & 0xC0u) == 0x80u)
    {
        length--;
    }
    memcpy(made->name, name, length);
    tb_platform_atomic_u32_store(&made->gain, tb_band_bits(1.0f));
    tb_band_sides(made, sides);
    tb_ramp_set(&made->sides[0], sides[0]);
    tb_ramp_set(&made->sides[1], sides[1]);
    add_player(band, made, 0, preset);
    band->parts[count] = made;
    tb_platform_atomic_size_store(&band->part_count, count + 1);
    if (part != NULL)
    {
        *part = count;
    }
    return TB_BAND_OK;
}

tb_band_result tb_band_set_instrument(tb_band *band, size_t part, uint32_t number,
                                      const tb_instrument_preset *preset)
{
    TB_ASSERT(preset != NULL);
    tb_band_part *const to = part_at(band, part);
    const tb_band_player *const there = find_player(to, number);
    if (there != NULL)
    {
        return tb_instrument_replace(there->instrument, preset) == TB_INSTRUMENT_OK ? TB_BAND_OK
                                                                                    : TB_BAND_BUSY;
    }
    if (tb_platform_atomic_size_load(&to->player_count) == TB_BAND_MOST_INSTRUMENTS)
    {
        return TB_BAND_TOO_LARGE;
    }
    add_player(band, to, number, preset);
    return TB_BAND_OK;
}

size_t tb_band_part_count(const tb_band *band)
{
    TB_ASSERT(band != NULL);
    return tb_platform_atomic_size_load(&band->part_count);
}

const char *tb_band_part_name(const tb_band *band, size_t part)
{
    return part_at(band, part)->name;
}

tb_instrument *tb_band_instrument(const tb_band *band, size_t part, uint32_t number)
{
    const tb_band_player *const player = find_player(part_at(band, part), number);
    return player == NULL ? NULL : player->instrument;
}

bool tb_band_set_parameter(tb_band *band, size_t part, const char *name, float value)
{
    TB_ASSERT(name != NULL);
    const tb_band_part *const of = part_at(band, part);
    const size_t count = tb_platform_atomic_size_load(&of->player_count);
    size_t having = 0;
    size_t moved = 0;
    for (size_t index = 0; index < count; index++)
    {
        tb_instrument *const instrument = of->players[index].instrument;
        const tb_instrument_preset *const preset = tb_instrument_get_preset(instrument);
        const size_t parameter = tb_instrument_preset_find(preset, name);
        if (parameter < tb_instrument_preset_parameter_count(preset))
        {
            having++;
            moved += tb_instrument_set(instrument, parameter, value) ? 1u : 0u;
        }
    }
    return having > 0 && moved == having;
}

void tb_band_sides(const tb_band_part *part, float sides[2])
{
    const float gain = tb_band_value(tb_platform_atomic_u32_load(&part->gain));
    const float pan = tb_band_value(tb_platform_atomic_u32_load(&part->pan));
    sides[0] = pan > 0.0f ? gain * (1.0f - pan) : gain;
    sides[1] = pan < 0.0f ? gain * (1.0f + pan) : gain;
}

static float within(float value, float least, float most)
{
    const float above = value > least ? value : least;
    return above < most ? above : most;
}

void tb_band_set_gain(tb_band *band, size_t part, float gain)
{
    tb_platform_atomic_u32_store(&part_at(band, part)->gain,
                                 tb_band_bits(within(gain, 0.0f, MOST_GAIN)));
}

void tb_band_set_pan(tb_band *band, size_t part, float pan)
{
    const float side = isfinite(pan) ? within(pan, -1.0f, 1.0f) : 0.0f;
    tb_platform_atomic_u32_store(&part_at(band, part)->pan, tb_band_bits(side));
}

/* ---------------------------------------------------------------------------
 * Live.
 * ------------------------------------------------------------------------- */

bool tb_band_send(tb_band *band, size_t part, const tb_music_event *event)
{
    TB_ASSERT(band != NULL);
    TB_ASSERT(part < tb_platform_atomic_size_load(&band->part_count));
    TB_ASSERT(event != NULL);
    const size_t sent = tb_platform_atomic_size_load(&band->sent);
    if (sent - tb_platform_atomic_size_load(&band->taken) == TB_BAND_QUEUE)
    {
        tb_platform_atomic_size_store(&band->dropped,
                                      tb_platform_atomic_size_load(&band->dropped) + 1);
        return false;
    }
    tb_band_sent *const to = &band->sent_events[sent % TB_BAND_QUEUE];
    to->part = part;
    to->event = *event;
    to->event.frame = 0;
    if (event->id != 0)
    {
        to->event.id = event->id | TB_BAND_SENT_NOTE;
    }
    tb_platform_atomic_size_store(&band->sent, sent + 1);
    return true;
}

void tb_band_listen(tb_band *band, size_t part, tb_midi_input *input, tb_midi_map *map)
{
    TB_ASSERT((input == NULL) == (map == NULL));
    tb_band_part *const to = part_at(band, part);
    if (tb_platform_atomic_pointer_exchange(&to->input, NULL) != NULL)
    {
        tb_platform_atomic_u32_store(&to->lets_go, 1);
    }
    /* A block that begins from here on finds no input. */
    while (tb_platform_atomic_u32_load(&band->rendering) != 0)
    {
        tb_thread_yield();
    }
    to->map = map;
    tb_platform_atomic_pointer_store(&to->input, input);
}

/* ---------------------------------------------------------------------------
 * Pieces.
 * ------------------------------------------------------------------------- */

/* The number of a parameter's name, or false when there is no room for it. */
static bool number_name(tb_band *band, const char *name, uint32_t *number)
{
    size_t index = 0;
    while (index < band->name_count && !tb_str_equal(band->names[index], name))
    {
        index++;
    }
    if (index == TB_BAND_MOST_NAMES)
    {
        return false;
    }
    if (index == band->name_count)
    {
        band->names[index] = tb_blocks_copy_string(&band->blocks, name);
        band->name_count++;
    }
    *number = (uint32_t)index;
    return true;
}

/* Let a piece number its parameters as the band does. */
static bool number_parameters(tb_band *band, tb_sequence *piece)
{
    const size_t tracks = tb_sequence_track_count(piece);
    for (size_t track = 0; track < tracks; track++)
    {
        const size_t count = tb_sequence_parameter_count(piece, track);
        for (uint32_t parameter = 0; parameter < count; parameter++)
        {
            uint32_t number = 0;
            if (!number_name(band, tb_sequence_parameter_name(piece, track, parameter), &number))
            {
                return false;
            }
            tb_sequence_bind_parameter(piece, track, parameter, number);
        }
    }
    return true;
}

tb_band_result tb_band_change(tb_band *band, const tb_sequence *piece)
{
    TB_ASSERT(band != NULL);
    TB_ASSERT(piece != NULL);
    tb_sequencer *const there = tb_band_sequencer(band);
    tb_sequencer *made = NULL;
    tb_sequence *const copy = tb_sequence_duplicate(piece, &band->blocks.allocator);
    tb_sequence_result result = TB_SEQUENCE_TOO_LARGE;
    if (number_parameters(band, copy))
    {
        result = there != NULL
                     ? tb_sequencer_replace(there, copy)
                     : tb_sequencer_create(copy, band->rate, &band->blocks.allocator, &made);
    }
    tb_sequence_destroy(copy);
    if (made != NULL)
    {
        tb_platform_atomic_pointer_store(&band->sequencer, made);
    }
    if (result == TB_SEQUENCE_BUSY)
    {
        return TB_BAND_BUSY;
    }
    return result == TB_SEQUENCE_OK ? TB_BAND_OK : TB_BAND_TOO_LARGE;
}

tb_band_result tb_band_play(tb_band *band, const tb_sequence *piece)
{
    const tb_band_result result = tb_band_change(band, piece);
    if (result != TB_BAND_OK)
    {
        return result;
    }
    tb_sequencer *const sequencer = tb_band_sequencer(band);
    return tb_sequencer_end_loop(sequencer) && tb_sequencer_seek(sequencer, 0.0) &&
                   tb_sequencer_play(sequencer)
               ? TB_BAND_OK
               : TB_BAND_BUSY;
}

tb_sequencer *tb_band_sequencer(const tb_band *band)
{
    TB_ASSERT(band != NULL);
    return (tb_sequencer *)tb_platform_atomic_pointer_load(&band->sequencer);
}

/* ---------------------------------------------------------------------------
 * The mix.
 * ------------------------------------------------------------------------- */

tb_band_result tb_band_set_graph(tb_band *band, const tb_sound_graph *graph)
{
    TB_ASSERT(band != NULL);
    TB_ASSERT(graph != NULL);
    tb_sound_rack *const there = tb_band_rack(band);
    tb_sound_rack *made = NULL;
    if (there != NULL)
    {
        return tb_sound_rack_replace(there, graph) == TB_SOUND_GRAPH_OK ? TB_BAND_OK : TB_BAND_BUSY;
    }
    const tb_sound_graph_result result =
        tb_sound_rack_create(graph, band->rate, &band->blocks.allocator, &made);
    /* The band's own rate is one that a rack takes. */
    TB_ASSERT(result == TB_SOUND_GRAPH_OK);
    (void)result;
    tb_platform_atomic_pointer_store(&band->rack, made);
    return TB_BAND_OK;
}

tb_sound_rack *tb_band_rack(const tb_band *band)
{
    TB_ASSERT(band != NULL);
    return (tb_sound_rack *)tb_platform_atomic_pointer_load(&band->rack);
}

void tb_band_get_status(const tb_band *band, tb_band_status *status)
{
    TB_ASSERT(band != NULL);
    TB_ASSERT(status != NULL);
    const size_t parts = tb_platform_atomic_size_load(&band->part_count);
    const tb_sequencer *const sequencer = tb_band_sequencer(band);
    const tb_sound_rack *const rack = tb_band_rack(band);
    tb_sound_rack_status mixed = {.silent = true};
    size_t voices = 0;
    bool silent =
        tb_platform_atomic_size_load(&band->sent) == tb_platform_atomic_size_load(&band->taken);
    for (size_t index = 0; index < parts; index++)
    {
        const tb_band_part *const part = band->parts[index];
        const size_t players = tb_platform_atomic_size_load(&part->player_count);
        for (size_t player = 0; player < players; player++)
        {
            tb_instrument_status one = {0};
            tb_instrument_get_status(part->players[player].instrument, &one);
            voices += one.voices;
            silent = silent && one.silent;
        }
    }
    if (rack != NULL)
    {
        tb_sound_rack_get_status(rack, &mixed);
    }
    *status = TB_LITERAL(tb_band_status){
        .voices = voices,
        .dropped = tb_platform_atomic_size_load(&band->dropped),
        .missing = tb_platform_atomic_size_load(&band->missing),
        .playing = sequencer != NULL && tb_sequencer_is_playing(sequencer),
        .silent = silent && mixed.silent,
    };
}
