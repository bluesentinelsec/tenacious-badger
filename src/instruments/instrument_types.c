/* The registry of ways to make a note's sound. */
#include "instrument_internal.h"

#include "badger/assert.h"
#include "badger/str.h"

struct tb_instrument_types
{
    tb_blocks blocks;
    tb_effect_types *effects;
    const tb_instrument_type **types;
    size_t count;
    size_t capacity;
};

const char *tb_instrument_result_name(tb_instrument_result result)
{
    switch (result)
    {
    case TB_INSTRUMENT_OK:
        return "ok";
    case TB_INSTRUMENT_INVALID:
        return "invalid argument";
    case TB_INSTRUMENT_DUPLICATE:
        return "duplicate";
    case TB_INSTRUMENT_NOT_FOUND:
        return "not found";
    case TB_INSTRUMENT_MALFORMED:
        return "malformed";
    case TB_INSTRUMENT_UNSUPPORTED:
        return "unsupported";
    case TB_INSTRUMENT_TOO_LARGE:
        return "too large";
    case TB_INSTRUMENT_BUSY:
        return "busy";
    case TB_INSTRUMENT_OUTPUT_FAILED:
        return "output failed";
    }
    return "unknown result";
}

tb_instrument_types *tb_instrument_types_create(const tb_allocator *allocator)
{
    const tb_instrument_type *const engine[] = {
        tb_instrument_type_subtractive(), tb_instrument_type_plucked(), tb_instrument_type_drum(),
        tb_instrument_type_cymbal(),      tb_instrument_type_sampler(), tb_instrument_type_c64(),
        tb_instrument_type_gameboy(),     tb_instrument_type_nes(),     tb_instrument_type_snes(),
        tb_instrument_type_genesis(),     tb_instrument_type_psg(),     tb_instrument_type_opl(),
        tb_instrument_type_pc_speaker()};
    const tb_blocks blocks = tb_blocks_make(allocator);
    tb_instrument_types *const types = TB_BLOCKS_NEW(&blocks, tb_instrument_types);
    types->blocks = blocks;
    types->effects = tb_effect_types_create(&blocks.allocator);
    for (size_t index = 0; index < sizeof(engine) / sizeof(engine[0]); index++)
    {
        const tb_instrument_result added = tb_instrument_types_add(types, engine[index]);
        TB_ASSERT(added == TB_INSTRUMENT_OK);
        (void)added;
    }
    return types;
}

void tb_instrument_types_destroy(tb_instrument_types *types)
{
    if (types == NULL)
    {
        return;
    }
    const tb_blocks blocks = types->blocks;
    tb_effect_types_destroy(types->effects);
    tb_blocks_free(&blocks, types->types);
    tb_blocks_free(&blocks, types);
}

static size_t index_of(const tb_instrument_types *types, const char *name)
{
    for (size_t index = 0; index < types->count; index++)
    {
        if (tb_str_equal(types->types[index]->name, name))
        {
            return index;
        }
    }
    return types->count;
}

static bool type_is_right(const tb_instrument_type *type)
{
    const tb_preset_layer layer = {.type = type};
    const tb_sound_table table = tb_preset_layer_table(&layer);
    const tb_sound_table common = tb_instrument_common_table();
    if (type->name == NULL || !tb_sound_name_is_right(type->name, tb_str_length(type->name)) ||
        type->label == NULL || type->version == 0 || type->start == NULL || type->render == NULL ||
        !tb_sound_table_is_right(&table))
    {
        return false;
    }
    for (size_t index = 0; index < common.own_count; index++)
    {
        /* In a preset of one layer, a name is a parameter of the layer or of the whole. */
        const char *const name = common.own[index].name;
        if (tb_sound_table_find(&table, name, tb_str_length(name)) != tb_sound_table_count(&table))
        {
            return false;
        }
    }
    return true;
}

tb_instrument_result tb_instrument_types_add(tb_instrument_types *types,
                                             const tb_instrument_type *type)
{
    TB_ASSERT(types != NULL);
    TB_ASSERT(type != NULL);
    if (!type_is_right(type))
    {
        return TB_INSTRUMENT_INVALID;
    }
    if (index_of(types, type->name) != types->count)
    {
        return TB_INSTRUMENT_DUPLICATE;
    }
    if (types->count == types->capacity)
    {
        types->capacity = types->capacity > 0 ? types->capacity * 2 : 32;
        types->types = (const tb_instrument_type **)tb_blocks_realloc_array(
            &types->blocks, types->types, types->capacity, sizeof(*types->types));
    }
    types->types[types->count] = type;
    types->count++;
    return TB_INSTRUMENT_OK;
}

tb_instrument_result tb_instrument_types_remove(tb_instrument_types *types, const char *name)
{
    TB_ASSERT(types != NULL);
    TB_ASSERT(name != NULL);
    const size_t index = index_of(types, name);
    if (index == types->count)
    {
        return TB_INSTRUMENT_NOT_FOUND;
    }
    for (size_t at = index; at + 1 < types->count; at++)
    {
        types->types[at] = types->types[at + 1];
    }
    types->count--;
    return TB_INSTRUMENT_OK;
}

const tb_instrument_type *tb_instrument_types_find(const tb_instrument_types *types,
                                                   const char *name)
{
    TB_ASSERT(types != NULL);
    TB_ASSERT(name != NULL);
    return tb_instrument_types_at(types, index_of(types, name));
}

size_t tb_instrument_types_count(const tb_instrument_types *types)
{
    TB_ASSERT(types != NULL);
    return types->count;
}

const tb_instrument_type *tb_instrument_types_at(const tb_instrument_types *types, size_t index)
{
    TB_ASSERT(types != NULL);
    return index < types->count ? types->types[index] : NULL;
}

tb_effect_types *tb_instrument_types_effects(tb_instrument_types *types)
{
    TB_ASSERT(types != NULL);
    return types->effects;
}

const tb_effect_types *tb_instrument_types_known_effects(const tb_instrument_types *types)
{
    return types->effects;
}
