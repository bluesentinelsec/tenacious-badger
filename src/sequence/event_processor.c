/* The registry of event processors, and one at work. */
#include "badger/event_processor.h"

#include "badger/assert.h"
#include "badger/str.h"

#include "../core/blocks.h"
#include "../sound/sound_file.h"

#include <string.h>

/* A block's events are in four parts, so that there is always room to let go of a note: at most one
 * part of notes begin, one of other things happen, and the ends are of those that begin and of
 * those that sounded before. */
#define PART TB_EVENT_PROCESSOR_MOST_NOTES
#define MOST_GIVEN (4 * PART)

struct tb_event_processor_types
{
    tb_blocks blocks;
    const tb_event_processor_type **types;
    size_t count;
    size_t capacity;
};

struct tb_event_processor
{
    tb_blocks blocks;
    const tb_event_processor_type *type;
    float *values;
    void *state;
    bool is_bypassed;
    bool is_reset;
    uint32_t sounding[TB_EVENT_PROCESSOR_MOST_NOTES];
    size_t sounding_count;
    tb_music_event given[MOST_GIVEN];
    size_t given_count;
    size_t begun; /* Notes that begin in this block. */
    size_t other; /* What is neither a beginning nor an end. */
    size_t dropped;
};

const char *tb_event_processor_result_name(tb_event_processor_result result)
{
    switch (result)
    {
    case TB_EVENT_PROCESSOR_OK:
        return "ok";
    case TB_EVENT_PROCESSOR_INVALID:
        return "invalid argument";
    case TB_EVENT_PROCESSOR_DUPLICATE:
        return "duplicate";
    case TB_EVENT_PROCESSOR_NOT_FOUND:
        return "not found";
    }
    return "unknown result";
}

/* ---------------------------------------------------------------------------
 * The registry.
 * ------------------------------------------------------------------------- */

tb_event_processor_types *tb_event_processor_types_create(const tb_allocator *allocator)
{
    const tb_event_processor_type *const engine[] = {tb_event_processor_type_arpeggiator(),
                                                     tb_event_processor_type_transposer()};
    const tb_blocks blocks = tb_blocks_make(allocator);
    tb_event_processor_types *const types = TB_BLOCKS_NEW(&blocks, tb_event_processor_types);
    types->blocks = blocks;
    for (size_t index = 0; index < sizeof(engine) / sizeof(engine[0]); index++)
    {
        const tb_event_processor_result added = tb_event_processor_types_add(types, engine[index]);
        TB_ASSERT(added == TB_EVENT_PROCESSOR_OK);
        (void)added;
    }
    return types;
}

void tb_event_processor_types_destroy(tb_event_processor_types *types)
{
    if (types == NULL)
    {
        return;
    }
    const tb_blocks blocks = types->blocks;
    tb_blocks_free(&blocks, types->types);
    tb_blocks_free(&blocks, types);
}

static size_t index_of(const tb_event_processor_types *types, const char *name)
{
    size_t index = 0;
    while (index < types->count && !tb_str_equal(types->types[index]->name, name))
    {
        index++;
    }
    return index;
}

tb_event_processor_result tb_event_processor_types_add(tb_event_processor_types *types,
                                                       const tb_event_processor_type *type)
{
    TB_ASSERT(types != NULL);
    TB_ASSERT(type != NULL);
    const tb_sound_table table = {.owner = type->name,
                                  .own = type->parameters,
                                  .own_count = type->parameter_count,
                                  .version = type->version};
    if (type->name == NULL || !tb_sound_name_is_right(type->name, tb_str_length(type->name)) ||
        type->label == NULL || type->version == 0 || type->process == NULL ||
        !tb_sound_table_is_right(&table))
    {
        return TB_EVENT_PROCESSOR_INVALID;
    }
    if (index_of(types, type->name) != types->count)
    {
        return TB_EVENT_PROCESSOR_DUPLICATE;
    }
    if (types->count == types->capacity)
    {
        types->capacity = types->capacity > 0 ? types->capacity * 2 : 8;
        types->types = (const tb_event_processor_type **)tb_blocks_realloc_array(
            &types->blocks, types->types, types->capacity, sizeof(*types->types));
    }
    types->types[types->count] = type;
    types->count++;
    return TB_EVENT_PROCESSOR_OK;
}

tb_event_processor_result tb_event_processor_types_remove(tb_event_processor_types *types,
                                                          const char *name)
{
    TB_ASSERT(types != NULL);
    TB_ASSERT(name != NULL);
    const size_t index = index_of(types, name);
    if (index == types->count)
    {
        return TB_EVENT_PROCESSOR_NOT_FOUND;
    }
    for (size_t at = index; at + 1 < types->count; at++)
    {
        types->types[at] = types->types[at + 1];
    }
    types->count--;
    return TB_EVENT_PROCESSOR_OK;
}

const tb_event_processor_type *tb_event_processor_types_find(const tb_event_processor_types *types,
                                                             const char *name)
{
    TB_ASSERT(types != NULL);
    TB_ASSERT(name != NULL);
    return tb_event_processor_types_at(types, index_of(types, name));
}

size_t tb_event_processor_types_count(const tb_event_processor_types *types)
{
    TB_ASSERT(types != NULL);
    return types->count;
}

const tb_event_processor_type *tb_event_processor_types_at(const tb_event_processor_types *types,
                                                           size_t index)
{
    TB_ASSERT(types != NULL);
    return index < types->count ? types->types[index] : NULL;
}

/* ---------------------------------------------------------------------------
 * One at work.
 * ------------------------------------------------------------------------- */

tb_event_processor *tb_event_processor_create(const tb_event_processor_type *type,
                                              const float *values, const tb_allocator *allocator)
{
    TB_ASSERT(type != NULL);
    const tb_blocks blocks = tb_blocks_make(allocator);
    tb_event_processor *const made = TB_BLOCKS_NEW(&blocks, tb_event_processor);
    made->blocks = blocks;
    made->type = type;
    made->values = (float *)tb_blocks_calloc(&blocks, type->parameter_count + 1, sizeof(float));
    made->state = tb_blocks_calloc(&blocks, 1, type->state_size + 1);
    for (size_t index = 0; index < type->parameter_count; index++)
    {
        made->values[index] = tb_sound_parameter_keep(
            &type->parameters[index],
            values != NULL ? values[index] : type->parameters[index].normal);
    }
    return made;
}

void tb_event_processor_destroy(tb_event_processor *processor)
{
    if (processor == NULL)
    {
        return;
    }
    const tb_blocks blocks = processor->blocks;
    tb_blocks_free(&blocks, processor->values);
    tb_blocks_free(&blocks, processor->state);
    tb_blocks_free(&blocks, processor);
}

size_t tb_event_processor_find(const tb_event_processor *processor, const char *name)
{
    TB_ASSERT(processor != NULL);
    TB_ASSERT(name != NULL);
    return tb_sound_parameter_find(processor->type->parameters, processor->type->parameter_count,
                                   name, tb_str_length(name));
}

void tb_event_processor_set(tb_event_processor *processor, size_t index, float value)
{
    TB_ASSERT(processor != NULL);
    TB_ASSERT(index < processor->type->parameter_count);
    processor->values[index] = tb_sound_parameter_keep(&processor->type->parameters[index], value);
}

float tb_event_processor_get(const tb_event_processor *processor, size_t index)
{
    TB_ASSERT(processor != NULL);
    TB_ASSERT(index < processor->type->parameter_count);
    return processor->values[index];
}

void tb_event_processor_reset(tb_event_processor *processor)
{
    TB_ASSERT(processor != NULL);
    processor->is_reset = true;
}

void tb_event_processor_bypass(tb_event_processor *processor, bool bypassed)
{
    TB_ASSERT(processor != NULL);
    processor->is_reset = processor->is_reset || processor->is_bypassed != bypassed;
    processor->is_bypassed = bypassed;
}

size_t tb_event_processor_dropped(const tb_event_processor *processor)
{
    TB_ASSERT(processor != NULL);
    return processor->dropped;
}

/* Where a note is among those that sound, or how many there are. */
static size_t find_sounding(const tb_event_processor *processor, uint32_t id)
{
    size_t index = 0;
    while (index < processor->sounding_count && processor->sounding[index] != id)
    {
        index++;
    }
    return index;
}

static void put(tb_event_processor *processor, const tb_music_event *event)
{
    TB_ASSERT(processor->given_count < MOST_GIVEN);
    processor->given[processor->given_count] = *event;
    processor->given_count++;
}

static bool give_beginning(tb_event_processor *processor, const tb_music_event *event)
{
    const bool is_again = find_sounding(processor, event->id) != processor->sounding_count;
    if (processor->begun == PART || (!is_again && processor->sounding_count == PART))
    {
        processor->dropped++;
        return false;
    }
    if (!is_again)
    {
        processor->sounding[processor->sounding_count] = event->id;
        processor->sounding_count++;
    }
    processor->begun++;
    put(processor, event);
    return true;
}

bool tb_event_processor_give(tb_event_processor *processor, const tb_music_event *event)
{
    TB_ASSERT(processor != NULL);
    TB_ASSERT(event != NULL);
    if (event->kind == TB_MUSIC_NOTE_ON)
    {
        return give_beginning(processor, event);
    }
    if (event->kind == TB_MUSIC_NOTE_OFF)
    {
        const size_t index = find_sounding(processor, event->id);
        if (index < processor->sounding_count)
        {
            processor->sounding_count--;
            processor->sounding[index] = processor->sounding[processor->sounding_count];
            put(processor, event);
        }
        return true;
    }
    if (processor->other == PART)
    {
        processor->dropped++;
        return false;
    }
    if (event->kind == TB_MUSIC_RELEASE_ALL || event->kind == TB_MUSIC_SILENCE)
    {
        processor->sounding_count = 0;
    }
    processor->other++;
    put(processor, event);
    return true;
}

static void begin_again(tb_event_processor *processor)
{
    while (processor->sounding_count > 0)
    {
        const tb_music_event off =
            tb_music_note_off(0, processor->sounding[processor->sounding_count - 1]);
        (void)tb_event_processor_give(processor, &off);
    }
    memset(processor->state, 0, processor->type->state_size);
    processor->is_reset = false;
}

const tb_music_event *tb_event_processor_run(tb_event_processor *processor,
                                             const tb_music_clock *clock,
                                             const tb_music_event *events, size_t event_count,
                                             size_t frames, size_t *given_count)
{
    TB_ASSERT(processor != NULL);
    TB_ASSERT(clock != NULL);
    TB_ASSERT(events != NULL || event_count == 0);
    TB_ASSERT(given_count != NULL);
    processor->given_count = 0;
    processor->begun = 0;
    processor->other = 0;
    if (processor->is_reset)
    {
        begin_again(processor);
    }
    if (processor->is_bypassed)
    {
        for (size_t index = 0; index < event_count; index++)
        {
            (void)tb_event_processor_give(processor, &events[index]);
        }
    }
    else
    {
        const tb_event_block block = {.state = processor->state,
                                      .parameters = processor->values,
                                      .clock = *clock,
                                      .events = events,
                                      .event_count = event_count,
                                      .frames = frames,
                                      .to = processor};
        processor->type->process(&block);
    }
    *given_count = processor->given_count;
    return processor->given;
}
