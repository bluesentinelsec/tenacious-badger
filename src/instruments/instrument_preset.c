/* Presets in memory: layers of types, and one array of values for all that can be set. */
#include "instrument_internal.h"

#include "badger/assert.h"
#include "badger/str.h"

#include <math.h>
#include <string.h>

#define MOST_SAMPLE_COUNT ((size_t)1 << 24)

static const char *const modes[] = {"poly", "mono", "legato"};

const tb_sound_parameter tb_instrument_common_parameters[TB_INSTRUMENT_COMMON_COUNT] = {
    {.name = "volume",
     .unit = TB_SOUND_UNIT_DECIBELS,
     .minimum = -60.0f,
     .maximum = 12.0f,
     .normal = -6.0f,
     .doc = "How loud the whole instrument is."},
    {.name = "pan",
     .minimum = -1.0f,
     .maximum = 1.0f,
     .doc = "Where it is, from left to right, at the same loudness."},
    {.name = "voices",
     .unit = TB_SOUND_UNIT_COUNT,
     .minimum = 1.0f,
     .maximum = (float)TB_INSTRUMENT_MOST_VOICES,
     .normal = 16.0f,
     .fixed = true,
     .doc = "How many notes sound at once."},
    {.name = "mode",
     .unit = TB_SOUND_UNIT_CHOICE,
     .maximum = 2.0f,
     .choices = modes,
     .doc = "Many notes, one at a time, or one that moves without being struck again."},
    {.name = "glide",
     .unit = TB_SOUND_UNIT_SECONDS,
     .maximum = 5.0f,
     .doc = "How long it takes from one note to the next, where one sounds at a time."},
    {.name = "velocity",
     .maximum = 1.0f,
     .normal = 0.7f,
     .doc = "How much softer a soft note is: at 0, all are as loud."},
    {.name = "vibrato_depth",
     .unit = TB_SOUND_UNIT_CENTS,
     .maximum = 200.0f,
     .doc = "How far its vibrato goes each way."},
    {.name = "wheel_depth",
     .unit = TB_SOUND_UNIT_CENTS,
     .maximum = 200.0f,
     .normal = 50.0f,
     .doc = "How much the player's wheel adds to its vibrato."},
    {.name = "vibrato_rate",
     .unit = TB_SOUND_UNIT_HERTZ,
     .minimum = 0.1f,
     .maximum = 20.0f,
     .normal = 5.5f,
     .doc = "How fast its vibrato is."},
    {.name = "vibrato_delay",
     .unit = TB_SOUND_UNIT_SECONDS,
     .maximum = 5.0f,
     .normal = 0.2f,
     .doc = "How long a note sounds before its vibrato comes."},
};

const tb_sound_parameter tb_layer_common_parameters[TB_LAYER_COMMON_COUNT] = {
    {.name = "layer_level",
     .unit = TB_SOUND_UNIT_DECIBELS,
     .minimum = -60.0f,
     .maximum = 12.0f,
     .doc = "How loud the layer is."},
    {.name = "layer_pan", .minimum = -1.0f, .maximum = 1.0f, .doc = "Where the layer is."},
    {.name = "transpose",
     .unit = TB_SOUND_UNIT_SEMITONES,
     .minimum = -48.0f,
     .maximum = 48.0f,
     .doc = "How far above the note played it sounds."},
    {.name = "tune",
     .unit = TB_SOUND_UNIT_CENTS,
     .minimum = -100.0f,
     .maximum = 100.0f,
     .doc = "How far off the note it is tuned."},
    {.name = "one_shot",
     .unit = TB_SOUND_UNIT_SWITCH,
     .maximum = 1.0f,
     .doc =
         "It sounds to its end though its note is let go: for what ends by itself, as drums do."},
};

tb_sound_table tb_preset_layer_table(const tb_preset_layer *layer)
{
    return TB_LITERAL(tb_sound_table){.owner = layer->type->name,
                                      .shared = tb_layer_common_parameters,
                                      .shared_count = TB_LAYER_COMMON_COUNT,
                                      .own = layer->type->parameters,
                                      .own_count = layer->type->parameter_count,
                                      .version = layer->type->version,
                                      .migrate = layer->type->migrate};
}

tb_sound_table tb_instrument_common_table(void)
{
    return TB_LITERAL(tb_sound_table){.owner = "an instrument",
                                      .own = tb_instrument_common_parameters,
                                      .own_count = TB_INSTRUMENT_COMMON_COUNT,
                                      .version = 1};
}

tb_instrument_preset *tb_instrument_preset_empty(const tb_allocator *allocator)
{
    const tb_sound_table common = tb_instrument_common_table();
    const tb_blocks blocks = tb_blocks_make(allocator);
    tb_instrument_preset *const preset = TB_BLOCKS_NEW(&blocks, tb_instrument_preset);
    preset->blocks = blocks;
    preset->value_count = TB_INSTRUMENT_COMMON_COUNT;
    preset->values = (float *)tb_blocks_calloc(&blocks, preset->value_count, sizeof(float));
    tb_sound_table_reset(&common, preset->values);
    return preset;
}

static tb_instrument_zone every_note(void)
{
    return TB_LITERAL(tb_instrument_zone){
        .high_note = 127.0f, .high_velocity = 1.0f, .fixed_note = -1.0f};
}

tb_preset_layer *tb_instrument_preset_push_layer(tb_instrument_preset *preset,
                                                 const tb_instrument_type *type, const char *name,
                                                 size_t name_length, const tb_instrument_zone *zone)
{
    const size_t count = TB_LAYER_COMMON_COUNT + type->parameter_count;
    tb_preset_layer *layer = NULL;
    preset->layers = (tb_preset_layer *)tb_blocks_realloc_array(
        &preset->blocks, preset->layers, preset->layer_count + 1, sizeof(*preset->layers));
    layer = &preset->layers[preset->layer_count];
    *layer = TB_LITERAL(tb_preset_layer){
        .type = type, .zone = zone == NULL ? every_note() : *zone, .first = preset->value_count};
    if (name_length > 0)
    {
        memcpy(layer->name, name, name_length);
    }
    preset->values = (float *)tb_blocks_realloc_array(&preset->blocks, preset->values,
                                                      preset->value_count + count, sizeof(float));
    const tb_sound_table table = tb_preset_layer_table(layer);
    tb_sound_table_reset(&table, preset->values + layer->first);
    preset->layer_count++;
    preset->value_count += count;
    return layer;
}

tb_preset_effect *tb_instrument_preset_push_effect(tb_instrument_preset *preset,
                                                   const tb_effect_type *type, const char *name,
                                                   size_t name_length)
{
    const size_t count = TB_EFFECT_SHARED_COUNT + type->parameter_count;
    tb_preset_effect *effect = NULL;
    preset->effects = (tb_preset_effect *)tb_blocks_realloc_array(
        &preset->blocks, preset->effects, preset->effect_count + 1, sizeof(*preset->effects));
    effect = &preset->effects[preset->effect_count];
    *effect = TB_LITERAL(tb_preset_effect){.type = type, .first = preset->value_count};
    memcpy(effect->name, name, name_length);
    preset->values = (float *)tb_blocks_realloc_array(&preset->blocks, preset->values,
                                                      preset->value_count + count, sizeof(float));
    const tb_sound_table table = tb_effect_type_table(effect->type);
    tb_sound_table_reset(&table, preset->values + effect->first);
    preset->effect_count++;
    preset->value_count += count;
    return effect;
}

bool tb_instrument_preset_has_name(const tb_instrument_preset *preset, const char *name,
                                   size_t length)
{
    for (size_t index = 0; index < preset->layer_count; index++)
    {
        if (tb_sound_key_is(name, length, preset->layers[index].name))
        {
            return true;
        }
    }
    for (size_t index = 0; index < preset->effect_count; index++)
    {
        if (tb_sound_key_is(name, length, preset->effects[index].name))
        {
            return true;
        }
    }
    return false;
}

tb_instrument_result tb_instrument_preset_create(const tb_instrument_types *types, const char *type,
                                                 const tb_allocator *allocator,
                                                 tb_instrument_preset **preset)
{
    TB_ASSERT(preset != NULL);
    const tb_instrument_type *const found = tb_instrument_types_find(types, type);
    *preset = NULL;
    if (found == NULL)
    {
        return TB_INSTRUMENT_NOT_FOUND;
    }
    *preset = tb_instrument_preset_empty(allocator);
    (void)tb_instrument_preset_push_layer(*preset, found, "", 0, NULL);
    return TB_INSTRUMENT_OK;
}

void tb_instrument_preset_destroy(tb_instrument_preset *preset)
{
    if (preset == NULL)
    {
        return;
    }
    const tb_blocks blocks = preset->blocks;
    for (size_t index = 0; index < preset->layer_count; index++)
    {
        tb_preset_layer *const layer = &preset->layers[index];
        for (size_t sample = 0; sample < layer->sample_count; sample++)
        {
            tb_blocks_free(&blocks, layer->samples[sample].samples);
            tb_blocks_free(&blocks, layer->samples[sample].kept);
        }
        tb_blocks_free(&blocks, layer->samples);
        tb_blocks_free(&blocks, layer->infos);
    }
    tb_blocks_free(&blocks, preset->layers);
    tb_blocks_free(&blocks, preset->effects);
    tb_blocks_free(&blocks, preset->values);
    tb_blocks_free(&blocks, preset);
}

static int16_t *copy_kept(const tb_blocks *blocks, const int16_t *kept, size_t count)
{
    int16_t *const copy = (int16_t *)tb_blocks_calloc(blocks, count, sizeof(*copy));
    memcpy(copy, kept, count * sizeof(*copy));
    return copy;
}

tb_instrument_preset *tb_instrument_preset_duplicate(const tb_instrument_preset *preset,
                                                     const tb_allocator *allocator)
{
    TB_ASSERT(preset != NULL);
    tb_instrument_preset *const copy = tb_instrument_preset_empty(allocator);
    memcpy(copy->name, preset->name, sizeof(copy->name));
    for (size_t index = 0; index < preset->layer_count; index++)
    {
        const tb_preset_layer *const from = &preset->layers[index];
        tb_preset_layer *const to = tb_instrument_preset_push_layer(
            copy, from->type, from->name, tb_str_length(from->name), &from->zone);
        for (size_t sample = 0; sample < from->sample_count; sample++)
        {
            const tb_preset_sample *const old = &from->samples[sample];
            tb_instrument_preset_push_sample(copy, to, &old->info, tb_str_length(old->name),
                                             copy_kept(&copy->blocks, old->kept, old->info.count));
        }
    }
    for (size_t index = 0; index < preset->effect_count; index++)
    {
        const tb_preset_effect *const from = &preset->effects[index];
        (void)tb_instrument_preset_push_effect(copy, from->type, from->name,
                                               tb_str_length(from->name));
    }
    /* Layers and effects may have been added by turns, so that their numbers are not in order of
     * kind: a copy keeps them. */
    for (size_t index = 0; index < preset->layer_count; index++)
    {
        copy->layers[index].first = preset->layers[index].first;
    }
    for (size_t index = 0; index < preset->effect_count; index++)
    {
        copy->effects[index].first = preset->effects[index].first;
    }
    memcpy(copy->values, preset->values, preset->value_count * sizeof(float));
    return copy;
}

const char *tb_instrument_preset_name(const tb_instrument_preset *preset)
{
    TB_ASSERT(preset != NULL);
    return preset->name;
}

void tb_instrument_preset_rename(tb_instrument_preset *preset, const char *name)
{
    TB_ASSERT(preset != NULL);
    TB_ASSERT(name != NULL);
    size_t length = tb_str_length(name);
    if (length >= TB_INSTRUMENT_NAME_SIZE)
    {
        length = TB_INSTRUMENT_NAME_SIZE - 1;
        /* Not in the middle of a character. */
        while (length > 0 && ((unsigned char)name[length] & 0xC0u) == 0x80u)
        {
            length--;
        }
    }
    memset(preset->name, 0, sizeof(preset->name));
    memcpy(preset->name, name, length);
}

tb_instrument_result tb_instrument_preset_add_layer(tb_instrument_preset *preset,
                                                    const tb_instrument_types *types,
                                                    const char *type, const char *name,
                                                    const tb_instrument_zone *zone)
{
    TB_ASSERT(preset != NULL);
    TB_ASSERT(name != NULL);
    const tb_instrument_type *const found = tb_instrument_types_find(types, type);
    if (found == NULL)
    {
        return TB_INSTRUMENT_NOT_FOUND;
    }
    if (!tb_sound_name_is_right(name, tb_str_length(name)))
    {
        return TB_INSTRUMENT_INVALID;
    }
    if (tb_instrument_preset_has_name(preset, name, tb_str_length(name)))
    {
        return TB_INSTRUMENT_DUPLICATE;
    }
    if (preset->layer_count == TB_INSTRUMENT_MOST_LAYERS)
    {
        return TB_INSTRUMENT_TOO_LARGE;
    }
    (void)tb_instrument_preset_push_layer(preset, found, name, tb_str_length(name), zone);
    return TB_INSTRUMENT_OK;
}

size_t tb_instrument_preset_layers(const tb_instrument_preset *preset)
{
    TB_ASSERT(preset != NULL);
    return preset->layer_count;
}

const tb_instrument_type *tb_instrument_preset_layer(const tb_instrument_preset *preset,
                                                     size_t layer, tb_instrument_zone *zone)
{
    TB_ASSERT(preset != NULL);
    TB_ASSERT(layer < preset->layer_count);
    if (zone != NULL)
    {
        *zone = preset->layers[layer].zone;
    }
    return preset->layers[layer].type;
}

tb_instrument_result tb_instrument_preset_add_effect(tb_instrument_preset *preset,
                                                     tb_instrument_types *types, const char *type,
                                                     const char *name)
{
    TB_ASSERT(preset != NULL);
    const tb_effect_type *const found =
        tb_effect_types_find(tb_instrument_types_effects(types), type);
    const char *const called = name == NULL ? type : name;
    const size_t length = tb_str_length(called);
    if (found == NULL)
    {
        return TB_INSTRUMENT_NOT_FOUND;
    }
    if (!tb_sound_name_is_right(called, length))
    {
        return TB_INSTRUMENT_INVALID;
    }
    if (tb_instrument_preset_has_name(preset, called, length))
    {
        return TB_INSTRUMENT_DUPLICATE;
    }
    if (preset->effect_count == TB_INSTRUMENT_MOST_EFFECTS)
    {
        return TB_INSTRUMENT_TOO_LARGE;
    }
    (void)tb_instrument_preset_push_effect(preset, found, called, length);
    return TB_INSTRUMENT_OK;
}

/* Give a part of the values another length, and what follows it other numbers. */
static void resize_values(tb_instrument_preset *preset, size_t first, size_t before, size_t after)
{
    const size_t follows = preset->value_count - first - before;
    const size_t count = preset->value_count - before + after;
    if (after > before)
    {
        preset->values =
            (float *)tb_blocks_realloc_array(&preset->blocks, preset->values, count, sizeof(float));
    }
    memmove(preset->values + first + after, preset->values + first + before,
            follows * sizeof(float));
    preset->value_count = count;
    for (size_t index = 0; index < preset->layer_count; index++)
    {
        size_t *const at = &preset->layers[index].first;
        *at = *at > first ? *at - before + after : *at;
    }
    for (size_t index = 0; index < preset->effect_count; index++)
    {
        size_t *const at = &preset->effects[index].first;
        *at = *at > first ? *at - before + after : *at;
    }
}

tb_instrument_result tb_instrument_preset_replace_effect(tb_instrument_preset *preset,
                                                         tb_instrument_types *types, size_t effect,
                                                         const char *type)
{
    TB_ASSERT(preset != NULL);
    TB_ASSERT(effect < preset->effect_count);
    const tb_effect_type *const found =
        tb_effect_types_find(tb_instrument_types_effects(types), type);
    tb_preset_effect *const replaced = &preset->effects[effect];
    if (found == NULL)
    {
        return TB_INSTRUMENT_NOT_FOUND;
    }
    resize_values(preset, replaced->first, TB_EFFECT_SHARED_COUNT + replaced->type->parameter_count,
                  TB_EFFECT_SHARED_COUNT + found->parameter_count);
    replaced->type = found;
    const tb_sound_table table = tb_effect_type_table(replaced->type);
    tb_sound_table_reset(&table, preset->values + replaced->first);
    return TB_INSTRUMENT_OK;
}

void tb_instrument_preset_remove_effect(tb_instrument_preset *preset, size_t effect)
{
    TB_ASSERT(preset != NULL);
    TB_ASSERT(effect < preset->effect_count);
    resize_values(preset, preset->effects[effect].first,
                  TB_EFFECT_SHARED_COUNT + preset->effects[effect].type->parameter_count, 0);
    for (size_t index = effect; index + 1 < preset->effect_count; index++)
    {
        preset->effects[index] = preset->effects[index + 1];
    }
    preset->effect_count--;
}

size_t tb_instrument_preset_effects(const tb_instrument_preset *preset)
{
    TB_ASSERT(preset != NULL);
    return preset->effect_count;
}

const tb_effect_type *tb_instrument_preset_effect(const tb_instrument_preset *preset, size_t effect,
                                                  const char **name)
{
    TB_ASSERT(preset != NULL);
    TB_ASSERT(effect < preset->effect_count);
    if (name != NULL)
    {
        *name = preset->effects[effect].name;
    }
    return preset->effects[effect].type;
}

bool tb_instrument_sample_is_right(const tb_instrument_sample *sample)
{
    return sample->count > 0 && sample->count <= MOST_SAMPLE_COUNT && sample->rate >= 100.0f &&
           sample->rate <= 192000.0f && sample->root >= 0.0f && sample->root <= 127.0f &&
           sample->low_note <= sample->high_note &&
           (sample->loop_end == 0 ||
            (sample->loop_start < sample->loop_end && sample->loop_end <= sample->count));
}

void tb_instrument_preset_push_sample(tb_instrument_preset *preset, tb_preset_layer *layer,
                                      const tb_instrument_sample *info, size_t name_length,
                                      int16_t *kept)
{
    tb_preset_sample *sample = NULL;
    layer->samples = (tb_preset_sample *)tb_blocks_realloc_array(
        &preset->blocks, layer->samples, layer->sample_count + 1, sizeof(*layer->samples));
    layer->infos = (tb_instrument_sample *)tb_blocks_realloc_array(
        &preset->blocks, layer->infos, layer->sample_count + 1, sizeof(*layer->infos));
    sample = &layer->samples[layer->sample_count];
    *sample = TB_LITERAL(tb_preset_sample){.info = *info, .kept = kept};
    if (name_length > 0)
    {
        const size_t most = sizeof(sample->name) - 1;
        memcpy(sample->name, info->name, name_length < most ? name_length : most);
    }
    sample->samples = (float *)tb_blocks_calloc(&preset->blocks, info->count, sizeof(float));
    for (size_t index = 0; index < info->count; index++)
    {
        sample->samples[index] = (float)kept[index] * (1.0f / 32768.0f);
    }
    layer->sample_count++;
    /* The array may have moved, and with it every name in it. */
    for (size_t index = 0; index < layer->sample_count; index++)
    {
        layer->samples[index].info.name = layer->samples[index].name;
        layer->samples[index].info.samples = layer->samples[index].samples;
        layer->infos[index] = layer->samples[index].info;
    }
}

tb_instrument_result tb_instrument_preset_add_sample(tb_instrument_preset *preset, size_t layer,
                                                     const tb_instrument_sample *sample)
{
    int16_t *kept = NULL;
    TB_ASSERT(preset != NULL);
    TB_ASSERT(layer < preset->layer_count);
    TB_ASSERT(sample != NULL);
    if (sample->samples == NULL || !tb_instrument_sample_is_right(sample))
    {
        return TB_INSTRUMENT_INVALID;
    }
    if (preset->layers[layer].sample_count == TB_INSTRUMENT_MOST_SAMPLES)
    {
        return TB_INSTRUMENT_TOO_LARGE;
    }
    kept = (int16_t *)tb_blocks_calloc(&preset->blocks, sample->count, sizeof(*kept));
    for (size_t index = 0; index < sample->count; index++)
    {
        const float scaled = sample->samples[index] * 32768.0f;
        const float held = scaled > -32768.0f ? scaled : -32768.0f;
        kept[index] = (int16_t)floorf((held < 32767.0f ? held : 32767.0f) + 0.5f);
    }
    tb_instrument_preset_push_sample(preset, &preset->layers[layer], sample,
                                     sample->name == NULL ? 0 : tb_str_length(sample->name), kept);
    return TB_INSTRUMENT_OK;
}

size_t tb_instrument_preset_parameter_count(const tb_instrument_preset *preset)
{
    TB_ASSERT(preset != NULL);
    return preset->value_count;
}

/* A layer or an effect, as what finds a parameter needs it. */
typedef struct preset_part
{
    const char *name;
    size_t first;
    tb_sound_table table;
} preset_part;

static preset_part part_at(const tb_instrument_preset *preset, size_t index)
{
    if (index < preset->layer_count)
    {
        const tb_preset_layer *const layer = &preset->layers[index];
        return TB_LITERAL(preset_part){
            .name = layer->name, .first = layer->first, .table = tb_preset_layer_table(layer)};
    }
    const tb_preset_effect *const effect = &preset->effects[index - preset->layer_count];
    return TB_LITERAL(preset_part){
        .name = effect->name, .first = effect->first, .table = tb_effect_type_table(effect->type)};
}

const tb_sound_parameter *tb_instrument_preset_parameter(const tb_instrument_preset *preset,
                                                         size_t index, const char **part)
{
    TB_ASSERT(preset != NULL);
    TB_ASSERT(index < preset->value_count);
    for (size_t at = 0;
         index >= TB_INSTRUMENT_COMMON_COUNT && at < preset->layer_count + preset->effect_count;
         at++)
    {
        const preset_part owner = part_at(preset, at);
        if (index >= owner.first && index - owner.first < tb_sound_table_count(&owner.table))
        {
            if (part != NULL)
            {
                *part = owner.name;
            }
            return tb_sound_table_at(&owner.table, index - owner.first);
        }
    }
    if (part != NULL)
    {
        *part = "";
    }
    return &tb_instrument_common_parameters[index];
}

size_t tb_instrument_preset_find(const tb_instrument_preset *preset, const char *name)
{
    TB_ASSERT(preset != NULL);
    TB_ASSERT(name != NULL);
    const size_t length = tb_str_length(name);
    const size_t dot = tb_str_find_char(name, 0, length, '.');
    const bool has_part = dot < length;
    const char *const own = has_part ? name + dot + 1 : name;
    const size_t own_length = has_part ? length - dot - 1 : length;
    const size_t common = tb_sound_parameter_find(tb_instrument_common_parameters,
                                                  TB_INSTRUMENT_COMMON_COUNT, own, own_length);
    if (!has_part && common < TB_INSTRUMENT_COMMON_COUNT)
    {
        return common;
    }
    for (size_t index = 0; index < preset->layer_count + preset->effect_count; index++)
    {
        const preset_part part = part_at(preset, index);
        if (!tb_sound_key_is(name, has_part ? dot : 0, part.name))
        {
            continue;
        }
        const size_t found = tb_sound_table_find(&part.table, own, own_length);
        if (found < tb_sound_table_count(&part.table))
        {
            return part.first + found;
        }
    }
    return preset->value_count;
}

float tb_instrument_preset_get(const tb_instrument_preset *preset, size_t index)
{
    TB_ASSERT(preset != NULL);
    TB_ASSERT(index < preset->value_count);
    return preset->values[index];
}

void tb_instrument_preset_set(tb_instrument_preset *preset, size_t index, float value)
{
    TB_ASSERT(preset != NULL);
    TB_ASSERT(index < preset->value_count);
    preset->values[index] =
        tb_sound_parameter_keep(tb_instrument_preset_parameter(preset, index, NULL), value);
}
