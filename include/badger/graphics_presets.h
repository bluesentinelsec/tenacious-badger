/** @file graphics_presets.h
 * @brief Graphics presets: one choice that trades the picture for the frame
 * rate.
 *
 * A preset is a frame rate to hold and what to draw with to hold it: how far to
 * upscale, how small the scene may be drawn, and each quality group. The engine
 * has three, `performance`, `balanced` and `quality`, and a game has whichever
 * it likes in their place.
 *
 * @code{.c}
 * size_t count = 0;
 * const tb_graphics_preset *const presets = tb_graphics_presets(&count);
 *
 * tb_graphics_preset_apply(&presets[TB_GRAPHICS_PRESET_BALANCED], engine, &info, 60000);
 * tb_graphics_preset_current(presets, count, engine, &info, 60000);  // 1
 * @endcode
 *
 * As the overall quality is (tb_engine_settings_quality()), a preset is not a
 * setting of its own: it is what the settings it sets are. A player who changes
 * one of them has none, which a menu calls custom, and their file keeps each
 * setting as they chose it.
 *
 * What upscales is left as it is: a preset goes with any upscaler. A preset that
 * traces rays draws without them where the device or the renderer has none.
 * On the software renderer a preset holds a third of its rate, and draws as small as
 * half its least size to.
 *
 * @par Layer
 * The productivity layer over the settings (badger/engine_settings.h), which are
 * the primitives: tb_graphics_preset_values() says which it sets, and to what.
 * The options menu (badger/options_menu.h) offers presets by itself.
 *
 * @par Threading
 * Thread-safe, as setting and reading each setting is; a reader may see some
 * settings of a preset before the others.
 */
#ifndef TB_GRAPHICS_PRESETS_H
#define TB_GRAPHICS_PRESETS_H

#include "badger/api.h"
#include "badger/engine_settings.h"
#include "badger/rhi.h"
#include "badger/settings.h"
#include "badger/upscaler.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief The engine's presets, as tb_graphics_presets() lists them. */
typedef enum tb_graphics_preset_index
{
    TB_GRAPHICS_PRESET_PERFORMANCE, /**< 60 frames a second, and the picture gives way. */
    TB_GRAPHICS_PRESET_BALANCED,    /**< 40 frames a second. */
    TB_GRAPHICS_PRESET_QUALITY,     /**< 30 frames a second, and the best picture. */
    TB_GRAPHICS_PRESET_COUNT        /**< How many there are. */
} tb_graphics_preset_index;

/** @brief A preset. */
typedef struct tb_graphics_preset
{
    const char *name; /**< What code calls it: "balanced". Required. */
    /** The frames a second to hold, over 0, by drawing smaller when need be; and
     * the most to draw. A display shows the nearest rate it can show evenly
     * (tb_graphics_preset_frame_rate()). */
    uint32_t frame_rate;
    tb_upscaler_mode upscaler_mode; /**< The most the scene is drawn at, and upscaled from. */
    /** The least the scene is drawn at to hold the rate, of the output's
     * resolution each way: 0.25 to 1. */
    double lowest_render_scale;
    /** Each quality group, by its tb_quality_group; anisotropic filtering goes
     * with the textures'. */
    tb_graphics_quality quality[TB_QUALITY_GROUP_COUNT];
    /** Lights the scene with rays, as `graphics.lighting` at `hybrid` does, where the
     * device has hardware for them, and else without, as at `raster`. */
    bool ray_tracing;
    /** The pixels a side that share a ray of soft light, 1 or 2; 0 is 1. */
    uint32_t ray_spacing;
} tb_graphics_preset;

/** @brief One setting a preset sets, and to what. */
typedef struct tb_graphics_preset_value
{
    tb_setting *setting; /**< Borrowed from the engine's settings. */
    /** An integer's or a number's value; or a choice's index. */
    double value;
} tb_graphics_preset_value;

/** @brief How many settings a preset sets. */
#define TB_GRAPHICS_PRESET_VALUES ((size_t)TB_QUALITY_GROUP_COUNT + 7u)

/**
 * @brief The engine's own presets, from the fastest to the best looking.
 * @param[out] count Optional; receives #TB_GRAPHICS_PRESET_COUNT.
 * @return The presets, which live as long as the program and are never NULL.
 * @par Threading Thread-safe.
 */
TB_API const tb_graphics_preset *tb_graphics_presets(size_t *count);

/**
 * @brief The rate nearest a wanted one that a display shows evenly, each frame
 * for as many of its refreshes as the last: 40 on a display of 120 Hz, and 30 on
 * one of 60, where 40 would stutter.
 * @param wanted Frames a second, over 0.
 * @param refresh_millihertz The display's, as tb_display has it; 0 for unknown.
 * @return Frames a second, over 0; `wanted` where the refresh rate is unknown.
 * @par Threading Thread-safe.
 */
TB_API uint32_t tb_graphics_preset_frame_rate(uint32_t wanted, uint32_t refresh_millihertz);

/**
 * @brief Which settings a preset sets, and to what, setting none: for a menu
 * that holds changes until they are applied.
 * @param preset Required.
 * @param engine The engine's settings; required.
 * @param device What draws, by tb_rhi_device_info_of(): one that traces rays without
 * hardware for them (tb_rhi_device_info::rays_in_shaders) is given none by a preset, and
 * the software renderer a third of its rate.
 * NULL for one that does all a preset asks.
 * @param refresh_millihertz The display's, as tb_display has it; 0 for unknown.
 * @param[out] values Required; receives #TB_GRAPHICS_PRESET_VALUES of them, whose
 * settings are borrowed from `engine`.
 * @par Threading Thread-safe.
 */
TB_API void tb_graphics_preset_values(const tb_graphics_preset *preset,
                                      const tb_engine_settings *engine,
                                      const tb_rhi_device_info *device, uint32_t refresh_millihertz,
                                      tb_graphics_preset_value values[TB_GRAPHICS_PRESET_VALUES]);

/**
 * @brief Set the settings a preset sets, in the runtime layer, as an options
 * menu does. The primitive is setting each (tb_graphics_preset_values()).
 * @param preset Required.
 * @param engine The engine's settings; required.
 * @param device What draws, by tb_rhi_device_info_of(): one that traces rays without
 * hardware for them (tb_rhi_device_info::rays_in_shaders) is given none by a preset, and
 * the software renderer a third of its rate.
 * NULL for one that does all a preset asks.
 * @param refresh_millihertz The display's, as tb_display has it; 0 for unknown.
 * @par Threading Thread-safe; a reader may see some settings changed before the
 * others.
 */
TB_API void tb_graphics_preset_apply(const tb_graphics_preset *preset,
                                     const tb_engine_settings *engine,
                                     const tb_rhi_device_info *device, uint32_t refresh_millihertz);

/**
 * @brief Which of the engine's presets a program had better begin with on a device,
 * before its player chooses: #TB_GRAPHICS_PRESET_QUALITY on a Mac's, through Metal,
 * #TB_GRAPHICS_PRESET_BALANCED on an integrated one, a handheld's among them, and
 * #TB_GRAPHICS_PRESET_PERFORMANCE on the software renderer.
 * @param info The device's, by tb_rhi_device_info_of(); required.
 * @return A #tb_graphics_preset_index; or #TB_GRAPHICS_PRESET_COUNT for none, where
 * the settings do as they are.
 * @par Threading Thread-safe.
 */
TB_API size_t tb_graphics_preset_for_device(const tb_rhi_device_info *info);

/**
 * @brief Begin with a preset: set the settings it sets in the layer of the game's
 * defaults (#TB_SETTING_LAYER_DEFAULT_FILE), but for those that a file, the command
 * line or the player already has a value for. The player's file does not keep them,
 * and settings put back to their defaults are the preset's.
 *
 * tb_graphics_preset_apply() is for a player's choice, and goes over what was set.
 * @param preset Required.
 * @param engine The engine's settings; required.
 * @param device What draws, by tb_rhi_device_info_of(): one that traces rays without
 * hardware for them (tb_rhi_device_info::rays_in_shaders) is given none by a preset, and
 * the software renderer a third of its rate.
 * NULL for one that does all a preset asks.
 * @param refresh_millihertz The display's, as tb_display has it; 0 for unknown.
 * @par Threading Thread-safe; a reader may see some settings changed before the
 * others.
 */
TB_API void tb_graphics_preset_begin(const tb_graphics_preset *preset,
                                     const tb_engine_settings *engine,
                                     const tb_rhi_device_info *device, uint32_t refresh_millihertz);

/**
 * @brief Which preset the settings are.
 * @param presets Required, unless `count` is 0.
 * @param count How many there are.
 * @param engine The engine's settings; required.
 * @param device What draws, by tb_rhi_device_info_of(): one that traces rays without
 * hardware for them (tb_rhi_device_info::rays_in_shaders) is given none by a preset, and
 * the software renderer a third of its rate.
 * NULL for one that does all a preset asks.
 * @param refresh_millihertz The display's, as when the preset was applied.
 * @return Its index; `count` when they are none of them: custom.
 * @par Threading Thread-safe.
 */
TB_API size_t tb_graphics_preset_current(const tb_graphics_preset *presets, size_t count,
                                         const tb_engine_settings *engine,
                                         const tb_rhi_device_info *device,
                                         uint32_t refresh_millihertz);

#endif
