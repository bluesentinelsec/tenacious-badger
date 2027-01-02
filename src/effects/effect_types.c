/* The registry of ways to change a sound. */
#include "effect_slot.h"

#include "badger/assert.h"
#include "badger/str.h"

#include "../core/blocks.h"

struct tb_effect_types
{
    tb_blocks blocks;
    const tb_effect_type **types;
    size_t count;
    size_t capacity;
};

const char *tb_effect_result_name(tb_effect_result result)
{
    switch (result)
    {
    case TB_EFFECT_OK:
        return "ok";
    case TB_EFFECT_INVALID:
        return "invalid argument";
    case TB_EFFECT_DUPLICATE:
        return "duplicate";
    case TB_EFFECT_NOT_FOUND:
        return "not found";
    }
    return "unknown result";
}

tb_effect_types *tb_effect_types_create(const tb_allocator *allocator)
{
    const tb_effect_type *const engine[] = {
        tb_effect_type_compressor(), tb_effect_type_limiter(), tb_effect_type_gate(),
        tb_effect_type_equalizer(),  tb_effect_type_filter(),  tb_effect_type_distortion(),
        tb_effect_type_amplifier(),  tb_effect_type_cabinet(), tb_effect_type_crusher(),
        tb_effect_type_delay(),      tb_effect_type_reverb(),  tb_effect_type_chorus(),
        tb_effect_type_flanger(),    tb_effect_type_phaser(),  tb_effect_type_tremolo(),
    };
    const tb_blocks blocks = tb_blocks_make(allocator);
    tb_effect_types *const types = TB_BLOCKS_NEW(&blocks, tb_effect_types);
    types->blocks = blocks;
    for (size_t index = 0; index < sizeof(engine) / sizeof(engine[0]); index++)
    {
        const tb_effect_result added = tb_effect_types_add(types, engine[index]);
        TB_ASSERT(added == TB_EFFECT_OK);
        (void)added;
    }
    return types;
}

void tb_effect_types_destroy(tb_effect_types *types)
{
    if (types == NULL)
    {
        return;
    }
    const tb_blocks blocks = types->blocks;
    tb_blocks_free(&blocks, types->types);
    tb_blocks_free(&blocks, types);
}

static size_t index_of(const tb_effect_types *types, const char *name)
{
    size_t index = 0;
    while (index < types->count && !tb_str_equal(types->types[index]->name, name))
    {
        index++;
    }
    return index;
}

tb_effect_result tb_effect_types_add(tb_effect_types *types, const tb_effect_type *type)
{
    TB_ASSERT(types != NULL);
    TB_ASSERT(type != NULL);
    const tb_sound_table table = tb_effect_type_table(type);
    if (type->name == NULL || !tb_sound_name_is_right(type->name, tb_str_length(type->name)) ||
        type->label == NULL || type->version == 0 || type->process == NULL ||
        !tb_sound_table_is_right(&table))
    {
        return TB_EFFECT_INVALID;
    }
    if (index_of(types, type->name) != types->count)
    {
        return TB_EFFECT_DUPLICATE;
    }
    if (types->count == types->capacity)
    {
        types->capacity = types->capacity > 0 ? types->capacity * 2 : 32;
        types->types = (const tb_effect_type **)tb_blocks_realloc_array(
            &types->blocks, types->types, types->capacity, sizeof(*types->types));
    }
    types->types[types->count] = type;
    types->count++;
    return TB_EFFECT_OK;
}

tb_effect_result tb_effect_types_remove(tb_effect_types *types, const char *name)
{
    TB_ASSERT(types != NULL);
    TB_ASSERT(name != NULL);
    const size_t index = index_of(types, name);
    if (index == types->count)
    {
        return TB_EFFECT_NOT_FOUND;
    }
    for (size_t at = index; at + 1 < types->count; at++)
    {
        types->types[at] = types->types[at + 1];
    }
    types->count--;
    return TB_EFFECT_OK;
}

const tb_effect_type *tb_effect_types_find(const tb_effect_types *types, const char *name)
{
    TB_ASSERT(types != NULL);
    TB_ASSERT(name != NULL);
    return tb_effect_types_at(types, index_of(types, name));
}

size_t tb_effect_types_count(const tb_effect_types *types)
{
    TB_ASSERT(types != NULL);
    return types->count;
}

const tb_effect_type *tb_effect_types_at(const tb_effect_types *types, size_t index)
{
    TB_ASSERT(types != NULL);
    return index < types->count ? types->types[index] : NULL;
}
