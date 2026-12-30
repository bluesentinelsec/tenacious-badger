/* The graphics presets: what each sets, which one the settings are, and the
 * rates a display shows evenly. */
#include "badger/engine_settings.h"
#include "badger/graphics_presets.h"
#include "badger/renderer.h"
#include "badger/settings.h"

#include "badger/test.h"

/* The engine's go from the fastest to the best looking, each drawing more and
 * asking for less, and each a preset the settings can hold. */
TB_TEST(graphics_presets, the_engines_trade_the_rate_for_the_picture)
{
    size_t count = 0;
    const tb_graphics_preset *const presets = tb_graphics_presets(&count);

    TB_TEST_REQUIRE_UINT(count, ==, TB_GRAPHICS_PRESET_COUNT);
    TB_TEST_EXPECT(tb_graphics_presets(NULL) == presets);
    TB_TEST_EXPECT_STRING(presets[TB_GRAPHICS_PRESET_PERFORMANCE].name, ==, "performance");
    TB_TEST_EXPECT_STRING(presets[TB_GRAPHICS_PRESET_BALANCED].name, ==, "balanced");
    TB_TEST_EXPECT_STRING(presets[TB_GRAPHICS_PRESET_QUALITY].name, ==, "quality");
    TB_TEST_EXPECT_UINT(presets[TB_GRAPHICS_PRESET_PERFORMANCE].frame_rate, ==, 60);
    TB_TEST_EXPECT_UINT(presets[TB_GRAPHICS_PRESET_QUALITY].frame_rate, ==, 30);
    /* Rays are the best looking one's alone: a handheld holds 30 with them, no more. */
    TB_TEST_EXPECT(!presets[TB_GRAPHICS_PRESET_BALANCED].ray_tracing);
    TB_TEST_EXPECT(presets[TB_GRAPHICS_PRESET_QUALITY].ray_tracing);
    for (size_t index = 1; index < count; index++)
    {
        TB_TEST_CONTEXT("%s", presets[index].name);
        TB_TEST_EXPECT_UINT(presets[index].frame_rate, <, presets[index - 1u].frame_rate);
        TB_TEST_EXPECT_FLOAT(presets[index].lowest_render_scale, >=,
                             presets[index - 1u].lowest_render_scale);
        for (size_t group = 0; group < TB_QUALITY_GROUP_COUNT; group++)
        {
            TB_TEST_EXPECT_UINT(presets[index].quality[group], >=,
                                presets[index - 1u].quality[group]);
        }
    }
}

/* A preset is what its settings are: applying one makes it the current one, the
 * renderer draws by it, and a player who changes any part has none. */
TB_TEST(graphics_presets, the_current_one_is_what_the_settings_are)
{
    tb_settings *const settings = tb_settings_create();
    tb_engine_settings engine = TB_ZERO;
    size_t count = 0;
    const tb_graphics_preset *const presets = tb_graphics_presets(&count);

    tb_engine_settings_add(settings, NULL, &engine);
    TB_TEST_EXPECT_UINT(tb_graphics_preset_current(presets, count, &engine, NULL, 0), ==, count);
    TB_TEST_EXPECT_UINT(tb_graphics_preset_current(NULL, 0, &engine, NULL, 0), ==, 0);
    for (size_t index = 0; index < count; index++)
    {
        tb_renderer_quality quality = {0};
        tb_graphics_preset_value values[TB_GRAPHICS_PRESET_VALUES] = TB_ZERO;

        TB_TEST_CONTEXT("%s", presets[index].name);
        tb_graphics_preset_apply(&presets[index], &engine, NULL, 60000);
        TB_TEST_EXPECT_UINT(tb_graphics_preset_current(presets, count, &engine, NULL, 60000), ==,
                            index);
        tb_renderer_quality_from_settings(&engine, &quality);
        TB_TEST_EXPECT_FLOAT(quality.target_frame_rate, >=, 30.0f);
        TB_TEST_EXPECT_FLOAT(quality.lowest_render_scale, <=, quality.render_scale);
        TB_TEST_EXPECT_INT(quality.ray_shadows, ==, presets[index].ray_tracing);
        TB_TEST_EXPECT_INT(quality.ray_bounce, ==, presets[index].ray_tracing);
        TB_TEST_EXPECT_UINT(quality.ray_spacing, ==, presets[index].ray_tracing ? 2 : 1);
        TB_TEST_EXPECT_INT(tb_setting_integer(engine.display.frame_limit), ==,
                           (int64_t)quality.target_frame_rate);

        /* Without what it set, the settings are none of them again. */
        tb_graphics_preset_values(&presets[index], &engine, NULL, 60000, values);
        for (size_t value = 0; value < TB_GRAPHICS_PRESET_VALUES; value++)
        {
            tb_setting_clear(values[value].setting, TB_SETTING_LAYER_RUNTIME);
        }
        TB_TEST_EXPECT_UINT(tb_graphics_preset_current(presets, count, &engine, NULL, 60000), ==,
                            count);
    }
    tb_graphics_preset_apply(&presets[TB_GRAPHICS_PRESET_BALANCED], &engine, NULL, 60000);
    TB_TEST_REQUIRE_UINT(tb_setting_set_choice(engine.graphics.quality[TB_QUALITY_GROUP_WATER],
                                               TB_GRAPHICS_QUALITY_ULTRA),
                         ==, TB_SETTING_OK);
    TB_TEST_EXPECT_UINT(tb_graphics_preset_current(presets, count, &engine, NULL, 60000), ==,
                        count);
    tb_settings_destroy(settings);
}

/* A device begins with a preset where its GPU is a Mac's or a processor's own, or it is
 * the software renderer, and none where it is a card or the system's imitation of one. */
TB_TEST(graphics_presets, a_device_begins_with_what_its_gpu_can_hold)
{
    TB_TEST_EXPECT_UINT(tb_graphics_preset_for_device(
                            TB_TEMPORARY(tb_rhi_device_info, .backend = TB_RHI_BACKEND_METAL)),
                        ==, TB_GRAPHICS_PRESET_QUALITY);
    TB_TEST_EXPECT_UINT(
        tb_graphics_preset_for_device(TB_TEMPORARY(tb_rhi_device_info, .integrated = true)), ==,
        TB_GRAPHICS_PRESET_BALANCED);
    TB_TEST_EXPECT_UINT(tb_graphics_preset_for_device(TB_TEMPORARY_ZERO(tb_rhi_device_info)), ==,
                        TB_GRAPHICS_PRESET_COUNT);
    TB_TEST_EXPECT_UINT(tb_graphics_preset_for_device(
                            TB_TEMPORARY(tb_rhi_device_info, .software = true, .integrated = true)),
                        ==, TB_GRAPHICS_PRESET_COUNT);
    TB_TEST_EXPECT_UINT(
        tb_graphics_preset_for_device(
            TB_TEMPORARY(tb_rhi_device_info, .backend = TB_RHI_BACKEND_SOFTWARE, .software = true)),
        ==, TB_GRAPHICS_PRESET_PERFORMANCE);
}

/* The software renderer is asked for a third of each preset's frames, and may draw the
 * scene smaller for them, though never smaller than the renderer draws one. */
TB_TEST(graphics_presets, a_processor_is_asked_for_fewer_and_smaller_frames)
{
    const tb_rhi_device_info processor = {.backend = TB_RHI_BACKEND_SOFTWARE, .software = true};
    tb_settings *const settings = tb_settings_create();
    tb_engine_settings engine = TB_ZERO;

    tb_engine_settings_add(settings, NULL, &engine);
    for (size_t index = 0; index < TB_GRAPHICS_PRESET_COUNT; index++)
    {
        const tb_graphics_preset *const preset = &tb_graphics_presets(NULL)[index];
        TB_TEST_CONTEXT("preset %s", preset->name);
        tb_graphics_preset_apply(preset, &engine, &processor, 0);
        TB_TEST_EXPECT_INT(tb_setting_integer(engine.display.frame_limit), ==,
                           (int64_t)(preset->frame_rate / 3u));
        TB_TEST_EXPECT_INT(tb_setting_integer(engine.graphics.dynamic_resolution), ==,
                           (int64_t)(preset->frame_rate / 3u));
        TB_TEST_EXPECT_FLOAT(tb_setting_number(engine.graphics.lowest_render_scale), <,
                             preset->lowest_render_scale);
        TB_TEST_EXPECT_FLOAT(tb_setting_number(engine.graphics.lowest_render_scale), >=, 0.25);
        TB_TEST_EXPECT_UINT(tb_graphics_preset_current(tb_graphics_presets(NULL),
                                                       TB_GRAPHICS_PRESET_COUNT, &engine,
                                                       &processor, 0),
                            ==, index);
    }
    tb_settings_destroy(settings);
}

/* A preset's rays are for a GPU with hardware for them, and one without draws the rest
 * of the preset and is still said to be drawing it. */
TB_TEST(graphics_presets, rays_wait_for_a_gpu_with_hardware_for_them)
{
    const tb_rhi_device_info slow = {.backend = TB_RHI_BACKEND_METAL, .rays_in_shaders = true};
    const tb_rhi_device_info fast = {.backend = TB_RHI_BACKEND_METAL};
    tb_settings *const settings = tb_settings_create();
    tb_engine_settings engine = TB_ZERO;
    tb_renderer_quality quality = {0};
    size_t count = 0;
    const tb_graphics_preset *const presets = tb_graphics_presets(&count);

    tb_engine_settings_add(settings, NULL, &engine);
    tb_graphics_preset_begin(&presets[TB_GRAPHICS_PRESET_QUALITY], &engine, &slow, 60000);
    tb_renderer_quality_from_settings(&engine, &quality);
    TB_TEST_EXPECT(!quality.ray_shadows && !quality.ray_reflections && !quality.ray_bounce);
    TB_TEST_EXPECT_UINT(tb_graphics_preset_current(presets, count, &engine, &slow, 60000), ==,
                        TB_GRAPHICS_PRESET_QUALITY);
    TB_TEST_EXPECT_UINT(tb_graphics_preset_current(presets, count, &engine, &fast, 60000), ==,
                        count);
    tb_graphics_preset_apply(&presets[TB_GRAPHICS_PRESET_QUALITY], &engine, &fast, 60000);
    tb_renderer_quality_from_settings(&engine, &quality);
    TB_TEST_EXPECT(quality.ray_shadows && quality.ray_reflections && quality.ray_bounce);
    tb_settings_destroy(settings);
}

/* What a program begins with gives way to everything a person set, and is what
 * their choices go back to. */
TB_TEST(graphics_presets, one_begun_with_is_beneath_what_was_chosen)
{
    tb_settings *const settings = tb_settings_create();
    tb_engine_settings engine = TB_ZERO;
    size_t count = 0;
    const tb_graphics_preset *const presets = tb_graphics_presets(&count);
    tb_setting *shadows = NULL;

    tb_engine_settings_add(settings, NULL, &engine);
    shadows = engine.graphics.quality[TB_QUALITY_GROUP_SHADOWS];
    TB_TEST_REQUIRE_UINT(tb_setting_parse(shadows, TB_SETTING_LAYER_PLAYER_FILE, "ultra", 5, NULL),
                         ==, TB_SETTING_OK);
    tb_graphics_preset_begin(&presets[TB_GRAPHICS_PRESET_BALANCED], &engine, NULL, 90000);
    TB_TEST_EXPECT_UINT(tb_setting_choice(shadows), ==, TB_GRAPHICS_QUALITY_ULTRA);
    TB_TEST_EXPECT_INT(tb_setting_integer(engine.display.frame_limit), ==, 45);
    TB_TEST_EXPECT_UINT(tb_graphics_preset_current(presets, count, &engine, NULL, 90000), ==,
                        count);
    tb_setting_clear(shadows, TB_SETTING_LAYER_PLAYER_FILE);
    tb_graphics_preset_begin(&presets[TB_GRAPHICS_PRESET_BALANCED], &engine, NULL, 90000);
    TB_TEST_EXPECT_UINT(tb_graphics_preset_current(presets, count, &engine, NULL, 90000), ==,
                        TB_GRAPHICS_PRESET_BALANCED);

    tb_graphics_preset_apply(&presets[TB_GRAPHICS_PRESET_QUALITY], &engine, NULL, 90000);
    tb_graphics_preset_begin(&presets[TB_GRAPHICS_PRESET_PERFORMANCE], &engine, NULL, 90000);
    TB_TEST_EXPECT_UINT(tb_graphics_preset_current(presets, count, &engine, NULL, 90000), ==,
                        TB_GRAPHICS_PRESET_QUALITY);
    tb_settings_destroy(settings);
}

/* A rate is shown evenly when each frame stays for as many refreshes: the
 * nearest such rate to the one wanted, faster or slower, by ratio. */
TB_TEST(graphics_presets, a_rate_is_one_the_display_shows_evenly)
{
    static const struct
    {
        uint32_t wanted;
        uint32_t refresh;
        uint32_t expected;
    } cases[] = {
        {60, 0, 60},      {40, 0, 40},                        /* unknown: as wanted */
        {60, 60000, 60},  {40, 60000, 30},  {30, 60000, 30},  /* most displays */
        {60, 59940, 60},  {30, 59940, 30},                    /* television's rates */
        {60, 90000, 45},  {40, 90000, 45},  {30, 90000, 30},  /* a handheld's */
        {60, 120000, 60}, {40, 120000, 40}, {30, 120000, 30}, /* a laptop's */
        {60, 144000, 72}, {40, 144000, 36}, {30, 144000, 29}, /* 28.8 */
        {60, 40000, 40},  {40, 40000, 40},  {30, 40000, 40},  /* set to 40 */
        {60, 500, 60},                                        /* no display's */
    };

    for (size_t index = 0; index < TB_TEST_COUNT_OF(cases); index++)
    {
        TB_TEST_CONTEXT("%u on %u mHz", cases[index].wanted, cases[index].refresh);
        TB_TEST_EXPECT_UINT(
            tb_graphics_preset_frame_rate(cases[index].wanted, cases[index].refresh), ==,
            cases[index].expected);
    }
}
