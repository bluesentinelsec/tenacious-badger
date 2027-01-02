/* Presets as JSON. */
#include "instrument_internal.h"

#include "badger/arena.h"
#include "badger/assert.h"
#include "badger/base64.h"
#include "badger/fmt.h"
#include "badger/str.h"

#include <string.h>

#define TB_INSTRUMENT_FORMAT "badger-instrument"
#define TB_INSTRUMENT_FILE_VERSION 1u
#define TB_INSTRUMENT_MOST_TEXT ((size_t)64 << 20)
#define TB_WHERE_SIZE sizeof(((tb_sound_file_error *)0)->where)

typedef struct preset_reader
{
    tb_sound_reader file;
    const tb_instrument_types *types;
    const tb_effect_types *effects;
    tb_instrument_preset *preset;
} preset_reader;

/* What is read of a sample before it is made. */
typedef struct sample_text
{
    tb_instrument_sample info;
    size_t name_length;
    const char *encoded;
    size_t encoded_length;
} sample_text;

static bool read_sample_member(preset_reader *in, const tb_json_value *value, const char *key,
                               size_t length, const char *where, sample_text *sample)
{
    double number = 0.0;
    float loop[2] = {0};
    if (tb_sound_key_is(key, length, "rate"))
    {
        const bool right = tb_sound_read_number(&in->file, value, where, 100.0, 192000.0, &number);
        sample->info.rate = (float)number;
        return right;
    }
    if (tb_sound_key_is(key, length, "root"))
    {
        const bool right = tb_sound_read_number(&in->file, value, where, 0.0, 127.0, &number);
        sample->info.root = (float)number;
        return right;
    }
    if (tb_sound_key_is(key, length, "notes"))
    {
        return tb_sound_read_pair(&in->file, value, where, 127.0, &sample->info.low_note,
                                  &sample->info.high_note);
    }
    if (tb_sound_key_is(key, length, "loop"))
    {
        /* A float holds every count up to the most samples there may be. */
        const bool right =
            tb_sound_read_pair(&in->file, value, where, 16777216.0, &loop[0], &loop[1]);
        sample->info.loop_start = (size_t)loop[0];
        sample->info.loop_end = (size_t)loop[1];
        return right;
    }
    const bool is_name = tb_sound_key_is(key, length, "name");
    if (!is_name && !tb_sound_key_is(key, length, "pcm16"))
    {
        return tb_sound_fail(&in->file, TB_SOUND_FILE_MALFORMED, tb_json_offset_of(value), where,
                             "a sample has no member \"%.*s\"", (int)(length < 64 ? length : 64),
                             key);
    }
    size_t text_length = 0;
    const char *const text = tb_sound_string_of(value, &text_length);
    if (text == NULL)
    {
        return tb_sound_fail(&in->file, TB_SOUND_FILE_MALFORMED, tb_json_offset_of(value), where,
                             "expected text for \"%.*s\"", (int)length, key);
    }
    if (is_name)
    {
        sample->info.name = text;
        sample->name_length = text_length;
    }
    else
    {
        sample->encoded = text;
        sample->encoded_length = text_length;
    }
    return true;
}

static bool read_sample(preset_reader *in, const tb_json_value *object, const char *where,
                        size_t layer)
{
    const tb_blocks *const blocks = &in->preset->blocks;
    sample_text sample = {
        .info = {.name = "", .rate = 48000.0f, .root = 60.0f, .high_note = 127.0f}};
    unsigned char *bytes = NULL;
    size_t size = 0;
    int16_t *kept = NULL;
    if (tb_json_type_of(object) != TB_JSON_OBJECT)
    {
        return tb_sound_fail(&in->file, TB_SOUND_FILE_MALFORMED, tb_json_offset_of(object), where,
                             "expected an object");
    }
    for (size_t index = 0; index < tb_json_count(object); index++)
    {
        const char *key = NULL;
        size_t length = 0;
        const tb_json_value *const value = tb_json_member_at(object, index, &key, &length);
        if (!read_sample_member(in, value, key, length, where, &sample))
        {
            return false;
        }
    }
    if (sample.encoded == NULL ||
        tb_base64_decode_alloc(sample.encoded, sample.encoded_length, 0, &blocks->allocator, &bytes,
                               &size, NULL) != TB_BASE64_OK)
    {
        return tb_sound_fail(&in->file, TB_SOUND_FILE_MALFORMED, tb_json_offset_of(object), where,
                             "expected \"pcm16\": 16-bit samples, the low byte first, as Base64");
    }
    sample.info.count = size / 2;
    if (size % 2 == 0 && tb_instrument_sample_is_right(&sample.info))
    {
        kept = (int16_t *)tb_blocks_calloc(blocks, sample.info.count, sizeof(*kept));
        for (size_t frame = 0; frame < sample.info.count; frame++)
        {
            const unsigned bits =
                (unsigned)bytes[2 * frame] | ((unsigned)bytes[2 * frame + 1] << 8);
            kept[frame] = (int16_t)(bits >= 0x8000u ? (int)bits - 0x10000 : (int)bits);
        }
    }
    tb_allocator_free(&blocks->allocator, bytes, size + 1, 1);
    if (kept == NULL)
    {
        return tb_sound_fail(&in->file, TB_SOUND_FILE_MALFORMED, tb_json_offset_of(object), where,
                             "the sample is empty, or its loop is not inside it");
    }
    tb_instrument_preset_push_sample(in->preset, &in->preset->layers[layer], &sample.info,
                                     sample.name_length, kept);
    return true;
}

static bool read_samples(preset_reader *in, const tb_json_value *array, size_t layer)
{
    char where[TB_WHERE_SIZE] = {0};
    (void)tb_fmt_buffer(where, sizeof(where), "layers[%zu].samples", layer);
    if (tb_json_type_of(array) != TB_JSON_ARRAY ||
        tb_json_count(array) > TB_INSTRUMENT_MOST_SAMPLES)
    {
        return tb_sound_fail(&in->file, TB_SOUND_FILE_MALFORMED, tb_json_offset_of(array), where,
                             "expected an array of at most %d samples", TB_INSTRUMENT_MOST_SAMPLES);
    }
    for (size_t index = 0; index < tb_json_count(array); index++)
    {
        (void)tb_fmt_buffer(where, sizeof(where), "layers[%zu].samples[%zu]", layer, index);
        if (!read_sample(in, tb_json_at(array, index), where, layer))
        {
            return false;
        }
    }
    return true;
}

/* What is read of a layer before it is made. */
typedef struct layer_text
{
    const char *name;
    size_t name_length;
    const char *type;
    size_t type_length;
    double version;
    tb_instrument_zone zone;
    const tb_json_value *parameters;
    const tb_json_value *samples;
} layer_text;

static bool read_layer_member(preset_reader *in, const tb_json_value *value, const char *key,
                              size_t length, const char *where, layer_text *layer)
{
    tb_instrument_zone *const zone = &layer->zone;
    double number = 0.0;
    if (tb_sound_key_is(key, length, "name"))
    {
        layer->name = tb_sound_string_of(value, &layer->name_length);
        if (layer->name == NULL || !tb_sound_name_is_right(layer->name, layer->name_length) ||
            tb_instrument_preset_has_name(in->preset, layer->name, layer->name_length))
        {
            return tb_sound_fail(
                &in->file, TB_SOUND_FILE_MALFORMED, tb_json_offset_of(value), where,
                "expected a name of a-z, 0-9 and _ that no other layer or effect has");
        }
        return true;
    }
    if (tb_sound_key_is(key, length, "type"))
    {
        layer->type = tb_sound_string_of(value, &layer->type_length);
        return true;
    }
    if (tb_sound_key_is(key, length, "type_version"))
    {
        return tb_sound_read_number(&in->file, value, where, 1.0, 1000000.0, &layer->version);
    }
    if (tb_sound_key_is(key, length, "notes"))
    {
        return tb_sound_read_pair(&in->file, value, where, 127.0, &zone->low_note,
                                  &zone->high_note);
    }
    if (tb_sound_key_is(key, length, "velocities"))
    {
        return tb_sound_read_pair(&in->file, value, where, 1.0, &zone->low_velocity,
                                  &zone->high_velocity);
    }
    if (tb_sound_key_is(key, length, "fixed_note"))
    {
        const bool right = tb_sound_read_number(&in->file, value, where, 0.0, 127.0, &number);
        zone->fixed_note = (float)number;
        return right;
    }
    if (tb_sound_key_is(key, length, "choke"))
    {
        const bool right = tb_sound_read_number(&in->file, value, where, 0.0, 255.0, &number);
        zone->choke = (uint32_t)number;
        return right;
    }
    if (tb_sound_key_is(key, length, "parameters"))
    {
        layer->parameters = value;
        return true;
    }
    if (tb_sound_key_is(key, length, "samples"))
    {
        layer->samples = value;
        return true;
    }
    return tb_sound_fail(&in->file, TB_SOUND_FILE_MALFORMED, tb_json_offset_of(value), where,
                         "a layer has no such member");
}

static bool read_layer(preset_reader *in, const tb_json_value *object, size_t index)
{
    char where[TB_WHERE_SIZE] = {0};
    char within[TB_WHERE_SIZE] = {0};
    char type_name[TB_SOUND_NAME_SIZE] = {0};
    const size_t offset = tb_json_offset_of(object);
    layer_text read = {.name = "",
                       .version = 1.0,
                       .zone = {.high_note = 127.0f, .high_velocity = 1.0f, .fixed_note = -1.0f}};
    (void)tb_fmt_buffer(where, sizeof(where), "layers[%zu]", index);
    if (tb_json_type_of(object) != TB_JSON_OBJECT)
    {
        return tb_sound_fail(&in->file, TB_SOUND_FILE_MALFORMED, offset, where,
                             "expected an object");
    }
    for (size_t member = 0; member < tb_json_count(object); member++)
    {
        const char *key = NULL;
        size_t length = 0;
        const tb_json_value *const value = tb_json_member_at(object, member, &key, &length);
        (void)tb_fmt_buffer(within, sizeof(within), "%s.%.*s", where,
                            (int)(length < 32 ? length : 32), key);
        if (!read_layer_member(in, value, key, length, within, &read))
        {
            return false;
        }
    }
    if (read.type == NULL)
    {
        return tb_sound_fail(&in->file, TB_SOUND_FILE_MALFORMED, offset, where,
                             "expected \"type\", the name of a kind of synthesis");
    }
    memcpy(type_name, read.type,
           read.type_length < sizeof(type_name) ? read.type_length : sizeof(type_name) - 1);
    const tb_instrument_type *const type = tb_instrument_types_find(in->types, type_name);
    if (type == NULL)
    {
        return tb_sound_fail(&in->file, TB_SOUND_FILE_NOT_FOUND, offset, where,
                             "no type \"%s\" is registered", type_name);
    }
    if (read.name_length == 0 && tb_instrument_preset_has_name(in->preset, "", 0))
    {
        return tb_sound_fail(&in->file, TB_SOUND_FILE_MALFORMED, offset, where,
                             "expected a name, since another layer has none");
    }
    const tb_preset_layer *const layer =
        tb_instrument_preset_push_layer(in->preset, type, read.name, read.name_length, &read.zone);
    const tb_sound_table table = tb_preset_layer_table(layer);
    (void)tb_fmt_buffer(within, sizeof(within), "%s.parameters", where);
    if (read.version > (double)type->version)
    {
        return tb_sound_fail(&in->file, TB_SOUND_FILE_UNSUPPORTED, offset, where,
                             "written for version %g of %s, and this is %u", read.version,
                             type_name, (unsigned)type->version);
    }
    if (read.parameters != NULL &&
        !tb_sound_read_values(&in->file, read.parameters, within, &table, (uint32_t)read.version,
                              in->preset->values + layer->first))
    {
        return false;
    }
    return read.samples == NULL || read_samples(in, read.samples, index);
}

static bool read_layers(preset_reader *in, const tb_json_value *root, const tb_json_value *layers)
{
    if (layers == NULL || tb_json_type_of(layers) != TB_JSON_ARRAY || tb_json_count(layers) == 0 ||
        tb_json_count(layers) > TB_INSTRUMENT_MOST_LAYERS)
    {
        return tb_sound_fail(&in->file, TB_SOUND_FILE_MALFORMED,
                             tb_json_offset_of(layers == NULL ? root : layers), "layers",
                             "expected an array of 1 to %d layers", TB_INSTRUMENT_MOST_LAYERS);
    }
    for (size_t index = 0; index < tb_json_count(layers); index++)
    {
        if (!read_layer(in, tb_json_at(layers, index), index))
        {
            return false;
        }
    }
    return true;
}

/* What is read of an effect before it is made. */
typedef struct effect_text
{
    const char *name;
    size_t name_length;
    const char *type;
    size_t type_length;
    double version;
    const tb_json_value *parameters;
} effect_text;

static bool read_effect_members(preset_reader *in, const tb_json_value *object, const char *where,
                                effect_text *effect)
{
    for (size_t member = 0; member < tb_json_count(object); member++)
    {
        const char *key = NULL;
        size_t length = 0;
        const tb_json_value *const value = tb_json_member_at(object, member, &key, &length);
        if (tb_sound_key_is(key, length, "name"))
        {
            effect->name = tb_sound_string_of(value, &effect->name_length);
        }
        else if (tb_sound_key_is(key, length, "type"))
        {
            effect->type = tb_sound_string_of(value, &effect->type_length);
        }
        else if (tb_sound_key_is(key, length, "parameters"))
        {
            effect->parameters = value;
        }
        else if (!tb_sound_key_is(key, length, "type_version"))
        {
            return tb_sound_fail(&in->file, TB_SOUND_FILE_MALFORMED, tb_json_offset_of(value),
                                 where, "an effect has no member \"%.*s\"",
                                 (int)(length < 64 ? length : 64), key);
        }
        else if (!tb_sound_read_number(&in->file, value, where, 1.0, 1000000.0, &effect->version))
        {
            return false;
        }
    }
    return true;
}

static bool read_effect(preset_reader *in, const tb_json_value *object, size_t index)
{
    char where[TB_WHERE_SIZE] = {0};
    char within[TB_WHERE_SIZE] = {0};
    char type_name[TB_SOUND_NAME_SIZE] = {0};
    const size_t offset = tb_json_offset_of(object);
    effect_text read = {.version = 1.0};
    (void)tb_fmt_buffer(where, sizeof(where), "effects[%zu]", index);
    (void)tb_fmt_buffer(within, sizeof(within), "%s.parameters", where);
    if (tb_json_type_of(object) != TB_JSON_OBJECT)
    {
        return tb_sound_fail(&in->file, TB_SOUND_FILE_MALFORMED, offset, where,
                             "expected an object");
    }
    if (!read_effect_members(in, object, where, &read))
    {
        return false;
    }
    if (read.type == NULL)
    {
        return tb_sound_fail(&in->file, TB_SOUND_FILE_MALFORMED, offset, where,
                             "expected \"type\", the name of a kind of effect");
    }
    memcpy(type_name, read.type,
           read.type_length < sizeof(type_name) ? read.type_length : sizeof(type_name) - 1);
    const tb_effect_type *const type = tb_effect_types_find(in->effects, type_name);
    if (type == NULL)
    {
        return tb_sound_fail(&in->file, TB_SOUND_FILE_NOT_FOUND, offset, where,
                             "no effect \"%s\" is registered", type_name);
    }
    if (read.name == NULL)
    {
        read.name = type_name;
        read.name_length = tb_str_length(type_name);
    }
    if (!tb_sound_name_is_right(read.name, read.name_length) ||
        tb_instrument_preset_has_name(in->preset, read.name, read.name_length))
    {
        return tb_sound_fail(&in->file, TB_SOUND_FILE_MALFORMED, offset, where,
                             "expected a name of a-z, 0-9 and _ that no other layer or effect has");
    }
    if (read.version > (double)type->version)
    {
        return tb_sound_fail(&in->file, TB_SOUND_FILE_UNSUPPORTED, offset, where,
                             "written for version %g of %s, and this is %u", read.version,
                             type_name, (unsigned)type->version);
    }
    const tb_preset_effect *const effect =
        tb_instrument_preset_push_effect(in->preset, type, read.name, read.name_length);
    const tb_sound_table table = tb_effect_type_table(effect->type);
    return read.parameters == NULL ||
           tb_sound_read_values(&in->file, read.parameters, within, &table, (uint32_t)read.version,
                                in->preset->values + effect->first);
}

static bool read_effects(preset_reader *in, const tb_json_value *effects)
{
    if (effects == NULL)
    {
        return true;
    }
    if (tb_json_type_of(effects) != TB_JSON_ARRAY ||
        tb_json_count(effects) > TB_INSTRUMENT_MOST_EFFECTS)
    {
        return tb_sound_fail(&in->file, TB_SOUND_FILE_MALFORMED, tb_json_offset_of(effects),
                             "effects", "expected an array of at most %d effects",
                             TB_INSTRUMENT_MOST_EFFECTS);
    }
    for (size_t index = 0; index < tb_json_count(effects); index++)
    {
        if (!read_effect(in, tb_json_at(effects, index), index))
        {
            return false;
        }
    }
    return true;
}

static bool read_preset(preset_reader *in, const tb_json_value *root)
{
    const tb_sound_table common = tb_instrument_common_table();
    const tb_json_value *layers = NULL;
    const tb_json_value *effects = NULL;
    for (size_t index = 0; index < tb_json_count(root); index++)
    {
        const char *key = NULL;
        size_t length = 0;
        size_t text_length = 0;
        const tb_json_value *const value = tb_json_member_at(root, index, &key, &length);
        const char *const text = tb_sound_string_of(value, &text_length);
        if (tb_sound_key_is(key, length, "name") && text != NULL)
        {
            char name[TB_INSTRUMENT_NAME_SIZE + 4] = {0};
            memcpy(name, text, text_length < sizeof(name) - 1 ? text_length : sizeof(name) - 1);
            tb_instrument_preset_rename(in->preset, name);
        }
        else if (tb_sound_key_is(key, length, "parameters"))
        {
            if (!tb_sound_read_values(&in->file, value, "parameters", &common, common.version,
                                      in->preset->values))
            {
                return false;
            }
        }
        else if (tb_sound_key_is(key, length, "layers"))
        {
            layers = value;
        }
        else if (tb_sound_key_is(key, length, "effects"))
        {
            effects = value;
        }
        else if (!tb_sound_key_is(key, length, "format") &&
                 !tb_sound_key_is(key, length, "version"))
        {
            return tb_sound_fail(&in->file, TB_SOUND_FILE_MALFORMED, tb_json_offset_of(value), "",
                                 "an instrument has no member \"%.*s\"",
                                 (int)(length < 64 ? length : 64), key);
        }
    }
    return read_layers(in, root, layers) && read_effects(in, effects);
}

static tb_instrument_result result_of(tb_sound_file_status status)
{
    switch (status)
    {
    case TB_SOUND_FILE_OK:
        break;
    case TB_SOUND_FILE_MALFORMED:
        return TB_INSTRUMENT_MALFORMED;
    case TB_SOUND_FILE_NOT_FOUND:
        return TB_INSTRUMENT_NOT_FOUND;
    case TB_SOUND_FILE_UNSUPPORTED:
        return TB_INSTRUMENT_UNSUPPORTED;
    case TB_SOUND_FILE_TOO_LARGE:
        return TB_INSTRUMENT_TOO_LARGE;
    }
    return TB_INSTRUMENT_OK;
}

tb_instrument_result tb_instrument_preset_load(const tb_instrument_types *types, const void *bytes,
                                               size_t length, const tb_allocator *allocator,
                                               tb_instrument_preset **preset,
                                               tb_sound_file_error *error)
{
    tb_sound_file_error unused = TB_ZERO;
    TB_ASSERT(types != NULL);
    TB_ASSERT(bytes != NULL || length == 0);
    TB_ASSERT(preset != NULL);
    *preset = NULL;
    preset_reader in = {.file = {.text = (const char *)bytes,
                                 .length = length,
                                 .error = error == NULL ? &unused : error},
                        .types = types,
                        .effects = tb_instrument_types_known_effects(types)};
    *in.file.error = unused;
    if (length >= TB_INSTRUMENT_MAGIC_SIZE &&
        memcmp(bytes, TB_INSTRUMENT_MAGIC, TB_INSTRUMENT_MAGIC_SIZE) == 0)
    {
        return tb_instrument_preset_read_cooked(types, (const unsigned char *)bytes, length,
                                                allocator, preset, in.file.error);
    }
    if (length > TB_INSTRUMENT_MOST_TEXT)
    {
        (void)tb_sound_fail(&in.file, TB_SOUND_FILE_TOO_LARGE, 0, "", "over %zu bytes",
                            TB_INSTRUMENT_MOST_TEXT);
        return TB_INSTRUMENT_TOO_LARGE;
    }
    tb_arena *const arena = tb_arena_create(0);
    const tb_json_value *const root =
        tb_sound_read_root(&in.file, arena, TB_INSTRUMENT_FORMAT, TB_INSTRUMENT_FILE_VERSION);
    if (root != NULL)
    {
        in.preset = tb_instrument_preset_empty(allocator);
        if (read_preset(&in, root))
        {
            *preset = in.preset;
        }
        else
        {
            tb_instrument_preset_destroy(in.preset);
        }
    }
    tb_arena_destroy(arena);
    return result_of(in.file.status);
}

/* ---------------------------------------------------------------------------
 * Writing. A writer that failed refuses what follows, and says so at the end.
 * ------------------------------------------------------------------------- */

static void write_pair(tb_json_writer *out, const char *key, float low, float high)
{
    tb_sound_write_key(out, key);
    (void)tb_json_write_begin_array(out);
    tb_sound_write_number(out, low);
    tb_sound_write_number(out, high);
    (void)tb_json_write_end_array(out);
}

static void write_sample(tb_json_writer *out, const tb_preset_sample *sample,
                         const tb_blocks *blocks)
{
    const size_t size = sample->info.count * 2;
    unsigned char *const bytes = (unsigned char *)tb_blocks_alloc(blocks, size);
    char *text = NULL;
    size_t length = 0;
    for (size_t frame = 0; frame < sample->info.count; frame++)
    {
        const unsigned bits = (unsigned)sample->kept[frame] & 0xFFFFu;
        bytes[2 * frame] = (unsigned char)(bits & 0xFFu);
        bytes[2 * frame + 1] = (unsigned char)(bits >> 8);
    }
    (void)tb_json_write_begin_object(out);
    tb_sound_write_text(out, "name", sample->name);
    tb_sound_write_key(out, "rate");
    tb_sound_write_number(out, sample->info.rate);
    tb_sound_write_key(out, "root");
    tb_sound_write_number(out, sample->info.root);
    write_pair(out, "notes", sample->info.low_note, sample->info.high_note);
    if (sample->info.loop_end != 0)
    {
        tb_sound_write_key(out, "loop");
        (void)tb_json_write_begin_array(out);
        (void)tb_json_write_uint64(out, sample->info.loop_start);
        (void)tb_json_write_uint64(out, sample->info.loop_end);
        (void)tb_json_write_end_array(out);
    }
    tb_sound_write_key(out, "pcm16");
    if (tb_base64_encode_alloc(bytes, size, 0, &blocks->allocator, &text, &length) == TB_BASE64_OK)
    {
        (void)tb_json_write_string(out, text, length);
        tb_allocator_free(&blocks->allocator, text, length + 1, 1);
    }
    (void)tb_json_write_end_object(out);
    tb_blocks_free(blocks, bytes);
}

static void write_layer(tb_json_writer *out, const tb_instrument_preset *preset,
                        const tb_preset_layer *layer)
{
    const tb_sound_table table = tb_preset_layer_table(layer);
    (void)tb_json_write_begin_object(out);
    if (layer->name[0] != '\0')
    {
        tb_sound_write_text(out, "name", layer->name);
    }
    tb_sound_write_text(out, "type", layer->type->name);
    tb_sound_write_key(out, "type_version");
    (void)tb_json_write_uint64(out, layer->type->version);
    write_pair(out, "notes", layer->zone.low_note, layer->zone.high_note);
    write_pair(out, "velocities", layer->zone.low_velocity, layer->zone.high_velocity);
    if (layer->zone.fixed_note >= 0.0f)
    {
        tb_sound_write_key(out, "fixed_note");
        tb_sound_write_number(out, layer->zone.fixed_note);
    }
    if (layer->zone.choke != 0)
    {
        tb_sound_write_key(out, "choke");
        (void)tb_json_write_uint64(out, layer->zone.choke);
    }
    tb_sound_write_key(out, "parameters");
    tb_sound_write_values(out, &table, preset->values + layer->first);
    if (layer->sample_count > 0)
    {
        tb_sound_write_key(out, "samples");
        (void)tb_json_write_begin_array(out);
        for (size_t index = 0; index < layer->sample_count; index++)
        {
            write_sample(out, &layer->samples[index], &preset->blocks);
        }
        (void)tb_json_write_end_array(out);
    }
    (void)tb_json_write_end_object(out);
}

static void write_effect(tb_json_writer *out, const tb_instrument_preset *preset,
                         const tb_preset_effect *effect)
{
    const tb_sound_table table = tb_effect_type_table(effect->type);
    (void)tb_json_write_begin_object(out);
    tb_sound_write_text(out, "name", effect->name);
    tb_sound_write_text(out, "type", effect->type->name);
    tb_sound_write_key(out, "type_version");
    (void)tb_json_write_uint64(out, effect->type->version);
    tb_sound_write_key(out, "parameters");
    tb_sound_write_values(out, &table, preset->values + effect->first);
    (void)tb_json_write_end_object(out);
}

tb_instrument_result tb_instrument_preset_save(const tb_instrument_preset *preset, tb_stream *sink)
{
    TB_ASSERT(preset != NULL);
    TB_ASSERT(sink != NULL);
    const tb_sound_table common = tb_instrument_common_table();
    tb_json_writer *const out =
        tb_json_writer_create(sink, TB_JSON_INDENTED, &preset->blocks.allocator);
    (void)tb_json_write_begin_object(out);
    tb_sound_write_text(out, "format", TB_INSTRUMENT_FORMAT);
    tb_sound_write_key(out, "version");
    (void)tb_json_write_uint64(out, TB_INSTRUMENT_FILE_VERSION);
    tb_sound_write_text(out, "name", preset->name);
    tb_sound_write_key(out, "parameters");
    tb_sound_write_values(out, &common, preset->values);
    tb_sound_write_key(out, "layers");
    (void)tb_json_write_begin_array(out);
    for (size_t index = 0; index < preset->layer_count; index++)
    {
        write_layer(out, preset, &preset->layers[index]);
    }
    (void)tb_json_write_end_array(out);
    if (preset->effect_count > 0)
    {
        tb_sound_write_key(out, "effects");
        (void)tb_json_write_begin_array(out);
        for (size_t index = 0; index < preset->effect_count; index++)
        {
            write_effect(out, preset, &preset->effects[index]);
        }
        (void)tb_json_write_end_array(out);
    }
    (void)tb_json_write_end_object(out);
    const tb_json_result result = tb_json_writer_finish(out);
    tb_json_writer_destroy(out);
    return result == TB_JSON_OK ? TB_INSTRUMENT_OK : TB_INSTRUMENT_OUTPUT_FAILED;
}
