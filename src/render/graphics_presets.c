/* The graphics presets: a table of them, and the settings each is. */
#include "badger/graphics_presets.h"

#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/str.h"

#include <math.h>
#include <stdbool.h>

/* The choices of `graphics.lighting` a preset makes. */
enum
{
    TB_PRESET_LIGHTING_RASTER,
    TB_PRESET_LIGHTING_HYBRID
};

/* Bytes of a preset's value as a file writes it, its NUL included. */
#define TB_PRESET_TEXT_CAPACITY 64u

/* Every group at one level. */
#define TB_PRESET_ALL(level)                                                                       \
    {level, level, level, level, level, level, level, level, level, level, level}
TB_STATIC_ASSERT(TB_QUALITY_GROUP_COUNT == 11, "a level for each quality group");

/* The performance preset is low but for what costs a handheld's GPU little, and
 * whose loss is seen more than a smaller scene's: reflections of the sky, the
 * filtering of textures, and lights, each of which costs only the pixels it
 * reaches. The balanced one has more lights than its level for the same reason. */
TB_STATIC_ASSERT(TB_GRAPHICS_QUALITY_LOW == 0, "a group left out of a preset is low");
static const tb_graphics_preset tb_preset_table[TB_GRAPHICS_PRESET_COUNT] = {
    {.name = "performance",
     .frame_rate = 60,
     .upscaler_mode = TB_UPSCALER_MODE_BALANCED,
     .lowest_render_scale = 0.5,
     .quality = {[TB_QUALITY_GROUP_TEXTURES] = TB_GRAPHICS_QUALITY_MEDIUM,
                 [TB_QUALITY_GROUP_REFLECTIONS] = TB_GRAPHICS_QUALITY_MEDIUM,
                 [TB_QUALITY_GROUP_LIGHTS] = TB_GRAPHICS_QUALITY_MEDIUM}},
    {.name = "balanced",
     .frame_rate = 40,
     .upscaler_mode = TB_UPSCALER_MODE_QUALITY,
     .lowest_render_scale = 0.55,
     .quality = {[TB_QUALITY_GROUP_TEXTURES] = TB_GRAPHICS_QUALITY_MEDIUM,
                 [TB_QUALITY_GROUP_GEOMETRY] = TB_GRAPHICS_QUALITY_MEDIUM,
                 [TB_QUALITY_GROUP_SHADING] = TB_GRAPHICS_QUALITY_MEDIUM,
                 [TB_QUALITY_GROUP_SHADOWS] = TB_GRAPHICS_QUALITY_MEDIUM,
                 [TB_QUALITY_GROUP_REFLECTIONS] = TB_GRAPHICS_QUALITY_MEDIUM,
                 [TB_QUALITY_GROUP_LIGHTS] = TB_GRAPHICS_QUALITY_HIGH,
                 [TB_QUALITY_GROUP_DIRECTIONAL_OCCLUSION] = TB_GRAPHICS_QUALITY_MEDIUM,
                 [TB_QUALITY_GROUP_PARTICLES] = TB_GRAPHICS_QUALITY_MEDIUM,
                 [TB_QUALITY_GROUP_DECALS] = TB_GRAPHICS_QUALITY_MEDIUM,
                 [TB_QUALITY_GROUP_WATER] = TB_GRAPHICS_QUALITY_MEDIUM,
                 [TB_QUALITY_GROUP_VOLUMETRICS] = TB_GRAPHICS_QUALITY_MEDIUM}},
    {.name = "quality",
     .frame_rate = 30,
     .upscaler_mode = TB_UPSCALER_MODE_NATIVE,
     .lowest_render_scale = 0.65,
     .quality = TB_PRESET_ALL(TB_GRAPHICS_QUALITY_HIGH),
     .ray_tracing = true,
     .ray_spacing = 2},
};

const tb_graphics_preset *tb_graphics_presets(size_t *count)
{
    if (count != NULL)
    {
        *count = TB_GRAPHICS_PRESET_COUNT;
    }
    return tb_preset_table;
}

uint32_t tb_graphics_preset_frame_rate(uint32_t wanted, uint32_t refresh_millihertz)
{
    const double refresh = (double)refresh_millihertz / 1000.0;

    TB_ASSERT(wanted > 0);
    if (refresh < 1.0)
    {
        return wanted;
    }
    if (refresh <= (double)wanted)
    {
        return (uint32_t)lround(refresh);
    }
    /* A frame for so many refreshes, or for one more: the nearer, by ratio. */
    const double refreshes = floor(refresh / (double)wanted);
    const double over = refresh / refreshes;
    const double under = refresh / (refreshes + 1.0);
    const bool nearer_over = over / (double)wanted <= (double)wanted / under;
    return (uint32_t)lround(fmax(nearer_over ? over : under, 1.0));
}

void tb_graphics_preset_values(const tb_graphics_preset *preset, const tb_engine_settings *engine,
                               uint32_t refresh_millihertz,
                               tb_graphics_preset_value values[TB_GRAPHICS_PRESET_VALUES])
{
    TB_ASSERT(preset != NULL && engine != NULL && values != NULL);
    TB_ASSERT(preset->frame_rate > 0);
    const double rate =
        (double)tb_graphics_preset_frame_rate(preset->frame_rate, refresh_millihertz);
    const tb_graphics_quality textures = preset->quality[TB_QUALITY_GROUP_TEXTURES];

    for (size_t group = 0; group < TB_QUALITY_GROUP_COUNT; group++)
    {
        values[group] = (tb_graphics_preset_value){engine->graphics.quality[group],
                                                   (double)preset->quality[group]};
    }
    tb_graphics_preset_value *const others = &values[TB_QUALITY_GROUP_COUNT];
    others[0] =
        (tb_graphics_preset_value){engine->graphics.upscaler_mode, (double)preset->upscaler_mode};
    others[1] = (tb_graphics_preset_value){engine->graphics.dynamic_resolution, rate};
    others[2] = (tb_graphics_preset_value){engine->graphics.lowest_render_scale,
                                           preset->lowest_render_scale};
    others[3] = (tb_graphics_preset_value){engine->display.frame_limit, rate};
    /* 2x at low to 16x at ultra, as the overall quality sets it. */
    others[4] =
        (tb_graphics_preset_value){engine->graphics.anisotropic_filtering, (double)textures + 1.0};
    others[5] = (tb_graphics_preset_value){
        engine->graphics.lighting,
        (double)(preset->ray_tracing ? TB_PRESET_LIGHTING_HYBRID : TB_PRESET_LIGHTING_RASTER)};
    others[6] = (tb_graphics_preset_value){
        engine->graphics.ray_spacing, preset->ray_spacing == 0 ? 1.0 : (double)preset->ray_spacing};
}

void tb_graphics_preset_apply(const tb_graphics_preset *preset, const tb_engine_settings *engine,
                              uint32_t refresh_millihertz)
{
    tb_graphics_preset_value values[TB_GRAPHICS_PRESET_VALUES] = {0};

    tb_graphics_preset_values(preset, engine, refresh_millihertz, values);
    for (size_t index = 0; index < TB_GRAPHICS_PRESET_VALUES; index++)
    {
        tb_setting *const setting = values[index].setting;
        const double value = values[index].value;

        if (tb_setting_type_of(setting) == TB_SETTING_CHOICE)
        {
            (void)tb_setting_set_choice(setting, (size_t)value);
        }
        else if (tb_setting_type_of(setting) == TB_SETTING_INTEGER)
        {
            (void)tb_setting_set_integer(setting, (int64_t)value);
        }
        else
        {
            (void)tb_setting_set_number(setting, value);
        }
    }
}

size_t tb_graphics_preset_for_device(const tb_rhi_device_info *info)
{
    TB_ASSERT(info != NULL);
    return info->integrated && !info->software ? (size_t)TB_GRAPHICS_PRESET_BALANCED
                                               : (size_t)TB_GRAPHICS_PRESET_COUNT;
}

void tb_graphics_preset_begin(const tb_graphics_preset *preset, const tb_engine_settings *engine,
                              uint32_t refresh_millihertz)
{
    tb_graphics_preset_value values[TB_GRAPHICS_PRESET_VALUES] = {0};

    tb_graphics_preset_values(preset, engine, refresh_millihertz, values);
    for (size_t index = 0; index < TB_GRAPHICS_PRESET_VALUES; index++)
    {
        tb_setting *const setting = values[index].setting;
        const double value = values[index].value;
        char text[TB_PRESET_TEXT_CAPACITY] = {0};

        if (tb_setting_source(setting) != TB_SETTING_LAYER_BUILT_IN)
        {
            continue;
        }
        if (tb_setting_type_of(setting) == TB_SETTING_CHOICE)
        {
            (void)tb_fmt_buffer(text, sizeof(text), "%s",
                                tb_setting_choice_name(setting, (size_t)value));
        }
        else if (tb_setting_type_of(setting) == TB_SETTING_INTEGER)
        {
            (void)tb_fmt_buffer(text, sizeof(text), "%lld", (long long)value);
        }
        else
        {
            (void)tb_fmt_buffer(text, sizeof(text), "%.6f", value);
        }
        (void)tb_setting_parse(setting, TB_SETTING_LAYER_DEFAULT_FILE, text, tb_str_length(text),
                               NULL);
    }
}

static double tb_preset_setting_value(const tb_setting *setting)
{
    if (tb_setting_type_of(setting) == TB_SETTING_CHOICE)
    {
        return (double)tb_setting_choice(setting);
    }
    if (tb_setting_type_of(setting) == TB_SETTING_INTEGER)
    {
        return (double)tb_setting_integer(setting);
    }
    return tb_setting_number(setting);
}

size_t tb_graphics_preset_current(const tb_graphics_preset *presets, size_t count,
                                  const tb_engine_settings *engine, uint32_t refresh_millihertz)
{
    TB_ASSERT(presets != NULL || count == 0);
    for (size_t index = 0; index < count; index++)
    {
        tb_graphics_preset_value values[TB_GRAPHICS_PRESET_VALUES] = {0};
        size_t same = 0;

        tb_graphics_preset_values(&presets[index], engine, refresh_millihertz, values);
        while (same < TB_GRAPHICS_PRESET_VALUES &&
               tb_preset_setting_value(values[same].setting) == values[same].value)
        {
            same++;
        }
        if (same == TB_GRAPHICS_PRESET_VALUES)
        {
            return index;
        }
    }
    return count;
}
