/* Presets in their compact form, after the parts of sound_file.h:
 *
 *   "TBIN", version u8, name, values, layer count u8, then for each layer: name, type name, type
 *   version u32, zone (5 f32, choke u32), values, sample count u8, and for each sample: name,
 *   rate f32, root f32, low f32, high f32, loop u32 u32, count u32, samples i16. Then effect count
 *   u8, and for each effect: name, type name, type version u32, values. */
#include "instrument_internal.h"

#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/str.h"

#include <math.h>
#include <string.h>

#define COOKED_VERSION 1u

static void pack_layer(tb_sound_packer *out, const tb_instrument_preset *preset,
                       const tb_preset_layer *layer)
{
    const tb_sound_table table = tb_preset_layer_table(layer);
    tb_sound_pack_text(out, layer->name);
    tb_sound_pack_text(out, layer->type->name);
    tb_sound_pack_number(out, layer->type->version, 4);
    tb_sound_pack_float(out, layer->zone.low_note);
    tb_sound_pack_float(out, layer->zone.high_note);
    tb_sound_pack_float(out, layer->zone.low_velocity);
    tb_sound_pack_float(out, layer->zone.high_velocity);
    tb_sound_pack_float(out, layer->zone.fixed_note);
    tb_sound_pack_number(out, layer->zone.choke, 4);
    tb_sound_pack_values(out, &table, preset->values + layer->first);
    tb_sound_pack_number(out, (uint32_t)layer->sample_count, 1);
    for (size_t index = 0; index < layer->sample_count; index++)
    {
        const tb_preset_sample *const sample = &layer->samples[index];
        tb_sound_pack_text(out, sample->name);
        tb_sound_pack_float(out, sample->info.rate);
        tb_sound_pack_float(out, sample->info.root);
        tb_sound_pack_float(out, sample->info.low_note);
        tb_sound_pack_float(out, sample->info.high_note);
        tb_sound_pack_number(out, (uint32_t)sample->info.loop_start, 4);
        tb_sound_pack_number(out, (uint32_t)sample->info.loop_end, 4);
        tb_sound_pack_number(out, (uint32_t)sample->info.count, 4);
        for (size_t frame = 0; frame < sample->info.count; frame++)
        {
            tb_sound_pack_number(out, (uint32_t)sample->kept[frame] & 0xFFFFu, 2);
        }
    }
}

tb_instrument_result tb_instrument_preset_cook(const tb_instrument_preset *preset, tb_stream *sink)
{
    TB_ASSERT(preset != NULL);
    TB_ASSERT(sink != NULL);
    const tb_sound_table common = tb_instrument_common_table();
    tb_sound_packer out = {.sink = sink};
    tb_sound_pack(&out, TB_INSTRUMENT_MAGIC, TB_INSTRUMENT_MAGIC_SIZE);
    tb_sound_pack_number(&out, COOKED_VERSION, 1);
    tb_sound_pack_text(&out, preset->name);
    tb_sound_pack_values(&out, &common, preset->values);
    tb_sound_pack_number(&out, (uint32_t)preset->layer_count, 1);
    for (size_t index = 0; index < preset->layer_count; index++)
    {
        pack_layer(&out, preset, &preset->layers[index]);
    }
    tb_sound_pack_number(&out, (uint32_t)preset->effect_count, 1);
    for (size_t index = 0; index < preset->effect_count; index++)
    {
        const tb_preset_effect *const effect = &preset->effects[index];
        const tb_sound_table table = tb_effect_type_table(effect->type);
        tb_sound_pack_text(&out, effect->name);
        tb_sound_pack_text(&out, effect->type->name);
        tb_sound_pack_number(&out, effect->type->version, 4);
        tb_sound_pack_values(&out, &table, preset->values + effect->first);
    }
    return out.failed ? TB_INSTRUMENT_OUTPUT_FAILED : TB_INSTRUMENT_OK;
}

static bool is_within(float low, float high, float most)
{
    return low >= 0.0f && low <= high && high <= most;
}

static bool unpack_sample(tb_sound_unpacker *in, tb_instrument_preset *preset, size_t layer)
{
    char name[TB_SOUND_NAME_SIZE] = {0};
    tb_instrument_sample info = {.name = name};
    const bool named = tb_sound_unpack_text(in, name, sizeof(name));
    info.rate = tb_sound_unpack_float(in);
    info.root = tb_sound_unpack_float(in);
    info.low_note = tb_sound_unpack_float(in);
    info.high_note = tb_sound_unpack_float(in);
    info.loop_start = tb_sound_unpack_number(in, 4);
    info.loop_end = tb_sound_unpack_number(in, 4);
    info.count = tb_sound_unpack_number(in, 4);
    if (!named || in->failed || !tb_instrument_sample_is_right(&info) ||
        info.count > (in->length - in->at) / 2)
    {
        return false;
    }
    int16_t *const kept = (int16_t *)tb_blocks_calloc(&preset->blocks, info.count, sizeof(*kept));
    for (size_t frame = 0; frame < info.count; frame++)
    {
        const int bits = (int)tb_sound_unpack_number(in, 2);
        kept[frame] = (int16_t)(bits >= 0x8000 ? bits - 0x10000 : bits);
    }
    tb_instrument_preset_push_sample(preset, &preset->layers[layer], &info, tb_str_length(name),
                                     kept);
    return true;
}

/* Say that a part's type is not the one it was cooked for: `found` is its version here, or 0. */
static void refuse_type(tb_sound_file_error *error, tb_instrument_result *result, const char *part,
                        size_t index, const char *type, uint32_t found)
{
    *result = found == 0 ? TB_INSTRUMENT_NOT_FOUND : TB_INSTRUMENT_UNSUPPORTED;
    (void)tb_fmt_buffer(error->where, sizeof(error->where), "%s[%zu]", part, index);
    (void)tb_fmt_buffer(error->message, sizeof(error->message),
                        found == 0
                            ? "no type \"%s\" is registered"
                            : "cooked for another version of %s: cook it again from its JSON",
                        type);
}

static bool unpack_effect(tb_sound_unpacker *in, const tb_effect_types *types,
                          tb_instrument_preset *preset, tb_sound_file_error *error,
                          tb_instrument_result *result)
{
    char name[TB_SOUND_NAME_SIZE] = {0};
    char type_name[TB_SOUND_NAME_SIZE] = {0};
    const bool named = tb_sound_unpack_text(in, name, sizeof(name));
    const bool typed = tb_sound_unpack_text(in, type_name, sizeof(type_name));
    const uint32_t version = tb_sound_unpack_number(in, 4);
    if (!named || !typed || in->failed ||
        tb_instrument_preset_has_name(preset, name, tb_str_length(name)))
    {
        return false;
    }
    const tb_effect_type *const type = tb_effect_types_find(types, type_name);
    if (type == NULL || type->version != version)
    {
        refuse_type(error, result, "effects", preset->effect_count, type_name,
                    type == NULL ? 0 : type->version);
        return false;
    }
    const tb_preset_effect *const effect =
        tb_instrument_preset_push_effect(preset, type, name, tb_str_length(name));
    const tb_sound_table table = tb_effect_type_table(effect->type);
    return tb_sound_unpack_values(in, &table, preset->values + effect->first);
}

static bool unpack_layer(tb_sound_unpacker *in, const tb_instrument_types *types,
                         tb_instrument_preset *preset, tb_sound_file_error *error,
                         tb_instrument_result *result)
{
    char name[TB_SOUND_NAME_SIZE] = {0};
    char type_name[TB_SOUND_NAME_SIZE] = {0};
    tb_instrument_zone zone = TB_ZERO;
    const size_t index = preset->layer_count;
    const bool named = tb_sound_unpack_text(in, name, sizeof(name));
    const bool typed = tb_sound_unpack_text(in, type_name, sizeof(type_name));
    const uint32_t version = tb_sound_unpack_number(in, 4);
    zone.low_note = tb_sound_unpack_float(in);
    zone.high_note = tb_sound_unpack_float(in);
    zone.low_velocity = tb_sound_unpack_float(in);
    zone.high_velocity = tb_sound_unpack_float(in);
    zone.fixed_note = tb_sound_unpack_float(in);
    zone.choke = tb_sound_unpack_number(in, 4);
    if (!named || !typed || in->failed || !is_within(zone.low_note, zone.high_note, 127.0f) ||
        !is_within(zone.low_velocity, zone.high_velocity, 1.0f) || !(zone.fixed_note <= 127.0f))
    {
        return false;
    }
    const tb_instrument_type *const type = tb_instrument_types_find(types, type_name);
    if (type == NULL || type->version != version)
    {
        refuse_type(error, result, "layers", index, type_name, type == NULL ? 0 : type->version);
        return false;
    }
    const tb_preset_layer *const layer =
        tb_instrument_preset_push_layer(preset, type, name, tb_str_length(name), &zone);
    const tb_sound_table table = tb_preset_layer_table(layer);
    if (!tb_sound_unpack_values(in, &table, preset->values + layer->first))
    {
        return false;
    }
    const size_t samples = tb_sound_unpack_number(in, 1);
    for (size_t sample = 0; sample < samples; sample++)
    {
        if (sample == TB_INSTRUMENT_MOST_SAMPLES || !unpack_sample(in, preset, index))
        {
            return false;
        }
    }
    return !in->failed;
}

tb_instrument_result tb_instrument_preset_read_cooked(const tb_instrument_types *types,
                                                      const unsigned char *bytes, size_t length,
                                                      const tb_allocator *allocator,
                                                      tb_instrument_preset **preset,
                                                      tb_sound_file_error *error)
{
    tb_sound_unpacker in = {.bytes = bytes, .length = length, .at = TB_INSTRUMENT_MAGIC_SIZE};
    const tb_sound_table common = tb_instrument_common_table();
    tb_instrument_preset *read = NULL;
    bool right = false;
    tb_instrument_result result = TB_INSTRUMENT_OK;
    if (tb_sound_unpack_number(&in, 1) > COOKED_VERSION)
    {
        (void)tb_fmt_buffer(error->message, sizeof(error->message), "cooked by a newer engine");
        return TB_INSTRUMENT_UNSUPPORTED;
    }
    read = tb_instrument_preset_empty(allocator);
    right = tb_sound_unpack_text(&in, read->name, sizeof(read->name)) &&
            tb_sound_unpack_values(&in, &common, read->values);
    const size_t layers = right ? tb_sound_unpack_number(&in, 1) : 0;
    right = right && layers > 0 && layers <= TB_INSTRUMENT_MOST_LAYERS;
    for (size_t index = 0; right && index < layers; index++)
    {
        right = unpack_layer(&in, types, read, error, &result);
    }
    const size_t effects = right ? tb_sound_unpack_number(&in, 1) : 0;
    right = right && !in.failed && effects <= TB_INSTRUMENT_MOST_EFFECTS;
    for (size_t index = 0; right && index < effects; index++)
    {
        right = unpack_effect(&in, tb_instrument_types_known_effects(types), read, error, &result);
    }
    if (right && in.at == length)
    {
        *preset = read;
        return TB_INSTRUMENT_OK;
    }
    tb_instrument_preset_destroy(read);
    if (result == TB_INSTRUMENT_OK)
    {
        result = TB_INSTRUMENT_MALFORMED;
        (void)tb_fmt_buffer(error->message, sizeof(error->message),
                            in.failed ? "it ends too soon" : "damaged near byte %zu", in.at);
    }
    return result;
}
