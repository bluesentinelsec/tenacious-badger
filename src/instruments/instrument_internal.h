/* Private to the engine: what a preset is made of, for the files that read it, write it and play
 * it. */
#ifndef TB_INSTRUMENT_INTERNAL_H
#define TB_INSTRUMENT_INTERNAL_H

#include "badger/instrument.h"

#include "../core/blocks.h"
#include "../effects/effect_slot.h"
#include "../sound/sound_file.h"

#define TB_INSTRUMENT_NAME_SIZE 64

/* The parameters each layer has before its type's. */
typedef enum tb_layer_common
{
    TB_LAYER_LEVEL,
    TB_LAYER_PAN,
    TB_LAYER_TRANSPOSE,
    TB_LAYER_TUNE,
    TB_LAYER_ONE_SHOT,
    TB_LAYER_COMMON_COUNT
} tb_layer_common;

extern const tb_sound_parameter tb_instrument_common_parameters[TB_INSTRUMENT_COMMON_COUNT];
extern const tb_sound_parameter tb_layer_common_parameters[TB_LAYER_COMMON_COUNT];

typedef struct tb_preset_sample
{
    tb_instrument_sample info; /* Its name and samples are the two below. */
    char name[TB_SOUND_NAME_SIZE];
    float *samples;
    int16_t *kept; /* The same, as files keep them. */
} tb_preset_sample;

typedef struct tb_preset_layer
{
    const tb_instrument_type *type;
    char name[TB_SOUND_NAME_SIZE];
    tb_instrument_zone zone;
    size_t first; /* The number of its first parameter. */
    tb_preset_sample *samples;
    tb_instrument_sample *infos; /* What voices are given: the same, one after another. */
    size_t sample_count;
} tb_preset_layer;

typedef struct tb_preset_effect
{
    const tb_effect_type *type;
    char name[TB_SOUND_NAME_SIZE];
    size_t first; /* The number of its first parameter. */
} tb_preset_effect;

struct tb_instrument_preset
{
    tb_blocks blocks;
    char name[TB_INSTRUMENT_NAME_SIZE];
    tb_preset_layer *layers;
    size_t layer_count;
    tb_preset_effect *effects; /* In the order that sound goes through them. */
    size_t effect_count;
    float *values; /* Every parameter's, by number. */
    size_t value_count;
};

/* The effects that a registry's presets may name. */
const tb_effect_types *tb_instrument_types_known_effects(const tb_instrument_types *types);

/* A preset without layers, which its reader adds. */
tb_instrument_preset *tb_instrument_preset_empty(const tb_allocator *allocator);

/* Add a layer whose name and type were checked. */
tb_preset_layer *tb_instrument_preset_push_layer(tb_instrument_preset *preset,
                                                 const tb_instrument_type *type, const char *name,
                                                 size_t name_length,
                                                 const tb_instrument_zone *zone);

/* Add an effect whose name and type were checked, after the others. */
tb_preset_effect *tb_instrument_preset_push_effect(tb_instrument_preset *preset,
                                                   const tb_effect_type *type, const char *name,
                                                   size_t name_length);

/* Whether a layer or an effect has a name. */
bool tb_instrument_preset_has_name(const tb_instrument_preset *preset, const char *name,
                                   size_t length);

/* Add a sample that is right, taking `kept`, a block of the preset's blocks. */
void tb_instrument_preset_push_sample(tb_instrument_preset *preset, tb_preset_layer *layer,
                                      const tb_instrument_sample *info, size_t name_length,
                                      int16_t *kept);

/* Whether what a sample says of itself can be, with `count` samples. */
bool tb_instrument_sample_is_right(const tb_instrument_sample *sample);

/* The parameters of a layer: those each has, and its type's. */
tb_sound_table tb_preset_layer_table(const tb_preset_layer *layer);

/* The parameters of every instrument. */
tb_sound_table tb_instrument_common_table(void);

/* The binary form. */
tb_instrument_result tb_instrument_preset_read_cooked(const tb_instrument_types *types,
                                                      const unsigned char *bytes, size_t length,
                                                      const tb_allocator *allocator,
                                                      tb_instrument_preset **preset,
                                                      tb_sound_file_error *error);

#define TB_INSTRUMENT_MAGIC "TBIN"
#define TB_INSTRUMENT_MAGIC_SIZE ((size_t)4)

#endif
