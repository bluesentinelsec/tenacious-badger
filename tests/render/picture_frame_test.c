/* The picture as it is seen, on every backend: bloom leaves an even scene as it is, glows
 * about what is brighter than white, by how much and as widely as it is asked to, and is
 * the quality's to turn off; what moves is drawn along its way, by the time the shutter
 * is open and whatever the frame rate; and a grade, a vignette, grain and fringes each
 * change what they say and nothing else; and the player's brightness is of the scene and
 * the interface alike. */
#include "badger/canvas.h"
#include "badger/material.h"
#include "badger/picture.h"
#include "badger/renderer.h"
#include "badger/window.h"
#include "engine_test.h"

#include "badger/test.h"
#include "golden.h"

#include <math.h>
#include <stdlib.h>

typedef struct screen
{
    tb_window_system *system;
    tb_window *window;
    tb_renderer *renderer;
    tb_mesh *quad;
    tb_log *log;
} screen;

/* What validation warns of fails the case. */
static bool hear(void *context, const tb_log_record *record, const char *text, size_t text_length)
{
    (void)text;
    (void)text_length;
    (void)context;
    if (record->level >= TB_LOG_WARNING)
    {
        TB_TEST_FAIL("validation: %.*s", (int)record->length, record->message);
    }
    return true;
}

static void close_screen(screen *opened)
{
    tb_mesh_destroy(opened->renderer, opened->quad);
    tb_renderer_destroy(opened->renderer);
    (void)tb_log_shutdown();
    tb_window_destroy(opened->window);
    tb_window_system_close(opened->system);
}

static void ask(screen *opened, bool bloom)
{
    tb_renderer_set_quality(opened->renderer,
                            TB_TEMPORARY(tb_renderer_quality, .render_scale = 1.0f, .bloom = bloom,
                                         .depth_of_field_samples = 64u, .motion_blur_samples = 24u,
                                         .chromatic_aberration = true, .film_grain = 1.0f,
                                         .max_lights = 16));
}

static void open_screen(screen *opened)
{
    static const tb_mesh_vertex vertices[4] = {{{-1, 1, 0}, {0, 0, 1}, {0, 0}},
                                               {{1, 1, 0}, {0, 0, 1}, {1, 0}},
                                               {{-1, -1, 0}, {0, 0, 1}, {0, 1}},
                                               {{1, -1, 0}, {0, 0, 1}, {1, 1}}};
    static const uint32_t indices[6] = {0, 2, 1, 1, 2, 3};
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    tb_renderer_options options = {.profile = TB_RENDERER_PROFILE_FULL};

    *opened = TB_LITERAL(screen){0};
    if (tb_window_system_open(NULL, &opened->system, NULL) != TB_WINDOW_OK)
    {
        TB_TEST_SKIP("no windowing here");
    }
    opened->window = golden_window(opened->system, "picture");
    opened->log = tb_engine_test_log("test.picture", hear, NULL);
    options.window = opened->window;
    options.log = opened->log;
    options.device = TB_LITERAL(tb_rhi_device_options){
        .backend = golden_backend(), .adapter = golden_adapter(), .validation = true};
    if (tb_renderer_create(&options, &opened->renderer, &error) != TB_RHI_OK)
    {
        (void)tb_log_shutdown();
        tb_window_destroy(opened->window);
        tb_window_system_close(opened->system);
        TB_TEST_SKIP("no renderer: %s", error.message);
    }
    opened->quad = tb_mesh_create(opened->renderer, vertices, 4, indices, 6);
    ask(opened, true);
}

/* Draw a frame of a gray, with a lamp of a brightness at a place, a tenth of the
 * picture's height, where that is over 0. The pixels are the renderer's until its next. */
static const uint8_t *draw_lamp(screen *opened, float gray, float lamp, tb_vec3 at)
{
    const tb_camera camera = tb_camera_orthographic(2.0f);
    const uint8_t *pixels = NULL;
    tb_material *material = NULL;
    uint32_t width = 0;
    uint32_t height = 0;

    material = tb_material_create(
        opened->renderer, TB_TEMPORARY(tb_material_desc, .base_color_factor = {0, 0, 0, 1},
                                       .roughness = 1.0f, .emissive_factor = {lamp, lamp, lamp}));
    tb_renderer_capture_next_frame(opened->renderer);
    TB_TEST_REQUIRE(tb_renderer_begin_frame(opened->renderer, &camera,
                                            TB_LITERAL(tb_vec4){gray, gray, gray, 1}));
    if (lamp > 0.0f)
    {
        tb_renderer_draw_mesh_material(
            opened->renderer, opened->quad,
            tb_mat4_mul(tb_mat4_translation(at),
                        tb_mat4_scaling(TB_LITERAL(tb_vec3){0.1f, 0.1f, 1.0f})),
            material);
    }
    TB_TEST_REQUIRE_UINT(tb_renderer_end_frame(opened->renderer), ==, TB_RHI_OK);
    pixels = tb_renderer_captured(opened->renderer, &width, &height);
    TB_TEST_REQUIRE(pixels != NULL);
    TB_TEST_REQUIRE_UINT(width, ==, GOLDEN_WIDTH);
    TB_TEST_REQUIRE_UINT(height, ==, GOLDEN_HEIGHT);
    tb_material_destroy(opened->renderer, material);
    return pixels;
}

/* The same with the lamp in the middle. */
static const uint8_t *draw(screen *opened, float gray, float lamp)
{
    return draw_lamp(opened, gray, lamp, TB_LITERAL(tb_vec3){0, 0, 0});
}

/* The green of a pixel so far right and down of the middle. */
static int green(const uint8_t *pixels, int right, int down)
{
    const size_t x = (size_t)((int)(GOLDEN_WIDTH / 2u) + right);
    const size_t y = (size_t)((int)(GOLDEN_HEIGHT / 2u) + down);

    return pixels[(y * GOLDEN_WIDTH + x) * 4u + 1u];
}

static void bloom_glows_about_what_is_bright_case(void)
{
    screen opened = {0};
    tb_picture picture = {.bloom = 0.1f, .bloom_width = 0.5f};
    const uint8_t *pixels = NULL;
    int near = 0;
    int far = 0;

    open_screen(&opened);
    pixels = draw(&opened, 0.0f, 20.0f);
    TB_TEST_EXPECT_INT(green(pixels, 14, 0), ==, 0);
    TB_TEST_EXPECT_INT(green(pixels, 0, 0), ==, 255);
    const int even = green(draw(&opened, 0.25f, 0.0f), 0, 0);

    tb_renderer_set_picture(opened.renderer, &picture);
    pixels = draw(&opened, 0.25f, 0.0f);
    TB_TEST_EXPECT(abs(green(pixels, 0, 0) - even) <= 1);
    TB_TEST_EXPECT(abs(green(pixels, -(int)(GOLDEN_WIDTH / 2u), 0) - even) <= 1);

    /* The glow is dimmer the farther from the lamp, and alike on every side. */
    pixels = draw(&opened, 0.0f, 20.0f);
    near = green(pixels, 14, 0);
    far = green(pixels, 40, 0);
    TB_TEST_CONTEXT("near %d, far %d", near, far);
    TB_TEST_EXPECT_INT(near, >, far + 8);
    TB_TEST_EXPECT(abs(green(pixels, -15, 0) - near) <= 4);
    TB_TEST_EXPECT(abs(green(pixels, 0, 14) - near) <= 4);
    TB_TEST_EXPECT(abs(green(pixels, 0, -15) - near) <= 4);

    /* A wider one reaches farther. */
    picture.bloom_width = 0.95f;
    tb_renderer_set_picture(opened.renderer, &picture);
    pixels = draw(&opened, 0.0f, 20.0f);
    TB_TEST_CONTEXT("far %d, was %d", green(pixels, 40, 0), far);
    TB_TEST_EXPECT_INT(green(pixels, 40, 0), >, far + 8);

    /* What is dim does not glow. */
    pixels = draw(&opened, 0.0f, 0.05f);
    TB_TEST_EXPECT_INT(green(pixels, 14, 0), <=, 4);

    ask(&opened, false);
    pixels = draw(&opened, 0.0f, 20.0f);
    TB_TEST_EXPECT_INT(green(pixels, 14, 0), ==, 0);
    close_screen(&opened);
}

/* What a frame of a lamp that moves is drawn with. */
typedef struct moving
{
    float from; /* where it was in the last frame, right of the middle */
    float seconds;
    float shutter;
    bool cut;    /* between the two frames */
    bool behind; /* a still, dark square, whose left edge is at the lamp's right one */
} moving;

/* Draw two frames of a lamp, one where it was and one with it in the middle: the pixels of
 * the second. The lamp is 18 pixels wide, and a tenth is 9 of them. */
static const uint8_t *draw_moving(screen *opened, const moving *how)
{
    const tb_camera camera = tb_camera_orthographic(2.0f);
    const tb_mat4 size = tb_mat4_scaling(TB_LITERAL(tb_vec3){0.1f, 0.1f, 1.0f});
    const uint8_t *pixels = NULL;
    uint32_t width = 0;
    uint32_t height = 0;
    tb_material *const lamp = tb_material_create(
        opened->renderer, TB_TEMPORARY(tb_material_desc, .base_color_factor = {0, 0, 0, 1},
                                       .roughness = 1.0f, .emissive_factor = {0.4f, 0.4f, 0.4f}));
    tb_material *const dark = tb_material_create(
        opened->renderer,
        TB_TEMPORARY(tb_material_desc, .base_color_factor = {0, 0, 0, 1}, .roughness = 1.0f));

    tb_renderer_set_picture(opened->renderer, TB_TEMPORARY(tb_picture, .shutter = how->shutter));
    tb_renderer_set_frame_seconds(opened->renderer, how->seconds);
    for (int frame = 0; frame < 2; frame++)
    {
        const tb_vec3 at = {frame == 0 ? how->from : 0.0f, 0, 0};
        if (frame == 1)
        {
            tb_renderer_capture_next_frame(opened->renderer);
        }
        if (frame == 0 || how->cut)
        {
            tb_renderer_camera_cut(opened->renderer);
        }
        TB_TEST_REQUIRE(tb_renderer_begin_frame(opened->renderer, &camera,
                                                TB_LITERAL(tb_vec4){0.05f, 0.05f, 0.05f, 1}));
        tb_renderer_set_object(opened->renderer, 1);
        tb_renderer_draw_mesh_material(opened->renderer, opened->quad,
                                       tb_mat4_mul(tb_mat4_translation(at), size), lamp);
        if (how->behind)
        {
            tb_renderer_set_object(opened->renderer, 2);
            tb_renderer_draw_mesh_material(
                opened->renderer, opened->quad,
                tb_mat4_mul(tb_mat4_translation(TB_LITERAL(tb_vec3){0.2f, 0, 0.5f}), size), dark);
        }
        TB_TEST_REQUIRE_UINT(tb_renderer_end_frame(opened->renderer), ==, TB_RHI_OK);
    }
    pixels = tb_renderer_captured(opened->renderer, &width, &height);
    TB_TEST_REQUIRE(pixels != NULL);
    tb_material_destroy(opened->renderer, dark);
    tb_material_destroy(opened->renderer, lamp);
    return pixels;
}

static void what_moves_is_drawn_along_its_way_case(void)
{
    const float frame = 1.0f / 60.0f;
    screen opened = {0};
    const uint8_t *pixels = NULL;
    int lit = 0;
    int unlit = 0;
    int edge = 0;

    open_screen(&opened);
    /* What is still is sharp. */
    pixels = draw_moving(&opened, TB_TEMPORARY(moving, .seconds = frame, .shutter = frame));
    lit = green(pixels, 0, 0);
    unlit = green(pixels, 0, -40);
    TB_TEST_CONTEXT("lit %d, unlit %d", lit, unlit);
    TB_TEST_REQUIRE_INT(lit, >, unlit + 60);
    TB_TEST_EXPECT(abs(green(pixels, 11, 0) - unlit) <= 1);
    TB_TEST_EXPECT(abs(green(pixels, 7, 0) - lit) <= 1);

    /* What moved 9 pixels in the time the shutter is open is spread by half of them to
     * each side, and no farther, and not across its way. */
    pixels = draw_moving(&opened,
                         TB_TEMPORARY(moving, .from = -0.1f, .seconds = frame, .shutter = frame));
    edge = green(pixels, 11, 0);
    TB_TEST_CONTEXT("edges %d and %d", edge, green(pixels, -12, 0));
    TB_TEST_EXPECT_INT(edge, >, unlit + 10);
    TB_TEST_EXPECT_INT(edge, <, lit - 10);
    TB_TEST_EXPECT_INT(green(pixels, -12, 0), >, unlit + 10);
    /* Where its edge is, it was for half of the time: half of the light, which is shown as
     * 125 between the 38 of none of it and the 163 of all. */
    TB_TEST_EXPECT(abs(green(pixels, -9, 0) - 125) <= 20);
    TB_TEST_EXPECT(abs(green(pixels, 9, 0) - 125) <= 20);
    TB_TEST_EXPECT(abs(green(pixels, 0, 0) - lit) <= 3);
    TB_TEST_EXPECT(abs(green(pixels, 16, 0) - unlit) <= 1);
    TB_TEST_EXPECT(abs(green(pixels, 0, -11) - unlit) <= 1);

    /* The same speed looks the same at twice the frame rate. */
    pixels = draw_moving(
        &opened, TB_TEMPORARY(moving, .from = -0.05f, .seconds = frame * 0.5f, .shutter = frame));
    TB_TEST_CONTEXT("edge %d, was %d", green(pixels, 11, 0), edge);
    TB_TEST_EXPECT(abs(green(pixels, 11, 0) - edge) <= 6);

    /* A shutter open for half as long spreads it half as far. */
    pixels = draw_moving(
        &opened, TB_TEMPORARY(moving, .from = -0.1f, .seconds = frame, .shutter = frame * 0.5f));
    TB_TEST_EXPECT(abs(green(pixels, 12, 0) - unlit) <= 1);

    /* What is still, and before it, stays as it was. */
    pixels = draw_moving(&opened,
                         TB_TEMPORARY(moving, .seconds = frame, .shutter = 0.0f, .behind = true));
    const int still = green(pixels, 10, 0);
    pixels = draw_moving(&opened, TB_TEMPORARY(moving, .from = -0.1f, .seconds = frame,
                                               .shutter = frame, .behind = true));
    TB_TEST_CONTEXT("behind %d, was %d", green(pixels, 10, 0), still);
    TB_TEST_EXPECT(abs(green(pixels, 10, 0) - still) <= 3);

    /* Nothing follows from what was before a cut, and a player may have none. */
    pixels = draw_moving(&opened, TB_TEMPORARY(moving, .from = -0.1f, .seconds = frame,
                                               .shutter = frame, .cut = true));
    TB_TEST_EXPECT(abs(green(pixels, 11, 0) - unlit) <= 1);
    tb_renderer_set_quality(
        opened.renderer, TB_TEMPORARY(tb_renderer_quality, .render_scale = 1.0f, .max_lights = 16));
    pixels = draw_moving(&opened,
                         TB_TEMPORARY(moving, .from = -0.1f, .seconds = frame, .shutter = frame));
    TB_TEST_EXPECT(abs(green(pixels, 11, 0) - unlit) <= 1);
    close_screen(&opened);
}

/* Draw a gray through a picture, and keep a pixel's red, green and blue. */
static void show_gray(screen *opened, float gray, const tb_picture *picture, bool corner,
                      int color[3])
{
    const uint8_t *pixels = NULL;
    const size_t at = corner ? 0u : ((GOLDEN_HEIGHT / 2u) * GOLDEN_WIDTH + GOLDEN_WIDTH / 2u) * 4u;

    tb_renderer_set_picture(opened->renderer, picture);
    pixels = draw(opened, gray, 0.0f);
    for (size_t channel = 0; channel < 3; channel++)
    {
        color[channel] = pixels[at + 2u - channel]; /* captured as BGRA */
    }
}

static void a_grade_changes_what_it_says_case(void)
{
    screen opened = {0};
    int plain[3] = {0};
    int shown[3] = {0};
    int corner[3] = {0};

    open_screen(&opened);
    show_gray(&opened, 0.18f, NULL, false, plain);
    show_gray(&opened, 0.18f, NULL, true, corner);
    TB_TEST_EXPECT_INT(corner[1], ==, plain[1]);

    show_gray(&opened, 0.18f, TB_TEMPORARY(tb_picture, .temperature = 0.5f), false, shown);
    TB_TEST_CONTEXT("warm %d %d %d of %d", shown[0], shown[1], shown[2], plain[1]);
    TB_TEST_EXPECT(shown[0] > plain[0] + 5 && shown[2] < plain[2] - 5);

    /* Contrast leaves middle gray, and parts what is over it from what is under. */
    show_gray(&opened, 0.18f, TB_TEMPORARY(tb_picture, .contrast = 0.5f), false, shown);
    TB_TEST_EXPECT(abs(shown[1] - plain[1]) <= 1);
    show_gray(&opened, 0.05f, NULL, false, plain);
    show_gray(&opened, 0.05f, TB_TEMPORARY(tb_picture, .contrast = 0.5f), false, shown);
    TB_TEST_CONTEXT("dark %d, was %d", shown[1], plain[1]);
    TB_TEST_EXPECT_INT(shown[1], <, plain[1] - 5);
    show_gray(&opened, 0.5f, NULL, false, plain);
    show_gray(&opened, 0.5f, TB_TEMPORARY(tb_picture, .contrast = 0.5f), false, shown);
    TB_TEST_CONTEXT("light %d, was %d", shown[1], plain[1]);
    TB_TEST_EXPECT_INT(shown[1], >, plain[1] + 5);

    /* The dark takes the tint of the shadows, and the light hardly. */
    const tb_picture blue = {.shadows = {0.0f, 0.0f, 0.5f}};
    show_gray(&opened, 0.02f, NULL, false, plain);
    show_gray(&opened, 0.02f, &blue, false, shown);
    TB_TEST_EXPECT_INT(shown[1], ==, plain[1]);
    TB_TEST_EXPECT_INT(shown[2], >, plain[2] + 5);
    show_gray(&opened, 3.0f, NULL, false, plain);
    show_gray(&opened, 3.0f, &blue, false, shown);
    TB_TEST_EXPECT(abs(shown[2] - plain[2]) <= 3);

    /* A vignette darkens a corner and not the middle. */
    show_gray(&opened, 0.18f, NULL, false, plain);
    show_gray(&opened, 0.18f, TB_TEMPORARY(tb_picture, .vignette = 0.8f), false, shown);
    show_gray(&opened, 0.18f, TB_TEMPORARY(tb_picture, .vignette = 0.8f), true, corner);
    TB_TEST_EXPECT(abs(shown[1] - plain[1]) <= 1);
    TB_TEST_EXPECT_INT(corner[1], <, plain[1] - 20);
    close_screen(&opened);
}

/* How far the greens of a picture are from a level: their average, and the average of
 * their distances. */
static void spread_of(const uint8_t *pixels, int level, double *mean, double *apart)
{
    *mean = 0.0;
    *apart = 0.0;
    for (size_t pixel = 0; pixel < (size_t)GOLDEN_WIDTH * GOLDEN_HEIGHT; pixel++)
    {
        const int away = (int)pixels[pixel * 4u + 1u] - level;
        *mean += away;
        *apart += abs(away);
    }
    *mean /= (double)GOLDEN_WIDTH * GOLDEN_HEIGHT;
    *apart /= (double)GOLDEN_WIDTH * GOLDEN_HEIGHT;
}

static void grain_and_fringes_are_a_lenss_and_a_films_case(void)
{
    screen opened = {0};
    int plain[3] = {0};
    int first[3] = {0};
    double mean = 0.0;
    double apart = 0.0;
    size_t moved = 0;
    size_t red = 0;
    const uint8_t *pixels = NULL;

    open_screen(&opened);
    /* Grain is about the color it is on, and new in the next frame. */
    show_gray(&opened, 0.18f, NULL, false, plain);
    tb_renderer_set_picture(opened.renderer, TB_TEMPORARY(tb_picture, .film_grain = 1.0f));
    pixels = draw(&opened, 0.18f, 0.0f);
    spread_of(pixels, plain[1], &mean, &apart);
    TB_TEST_CONTEXT("mean %.3f, apart %.3f", mean, apart);
    TB_TEST_EXPECT(mean > -0.6 && mean < 0.6);
    TB_TEST_EXPECT(apart > 4.0 && apart < 14.0);
    for (size_t channel = 0; channel < 3; channel++)
    {
        first[channel] = pixels[channel * 40u + 1u];
    }
    pixels = draw(&opened, 0.18f, 0.0f);
    for (size_t channel = 0; channel < 3; channel++)
    {
        moved += first[channel] != pixels[channel * 40u + 1u];
    }
    TB_TEST_EXPECT_UINT(moved, >, 0);

    /* The fringes part red from blue at an edge away from the middle, and leave what has
     * no edge. */
    tb_renderer_set_picture(opened.renderer,
                            TB_TEMPORARY(tb_picture, .chromatic_aberration = 1.0f));
    pixels = draw(&opened, 0.18f, 0.0f);
    spread_of(pixels, plain[1], &mean, &apart);
    TB_TEST_EXPECT(apart < 0.01);
    pixels = draw_lamp(&opened, 0.0f, 1.0f, TB_LITERAL(tb_vec3){0.9f, 0.7f, 0.0f});
    for (size_t pixel = 0; pixel < (size_t)GOLDEN_WIDTH * GOLDEN_HEIGHT; pixel++)
    {
        red += abs((int)pixels[pixel * 4u] - (int)pixels[pixel * 4u + 2u]) > 40;
    }
    TB_TEST_CONTEXT("%d pixels in color", (int)red);
    TB_TEST_EXPECT_UINT(red, >, 4);
    close_screen(&opened);
}

/* What a frame of a lamp out of focus is drawn with. */
typedef struct focused
{
    float aperture; /* in millimeters */
    float focus;    /* in meters: the lamp is 4 away */
    bool before;    /* a dark square 2 meters away, whose left edge is at the lamp's middle */
    bool flat;      /* seen by a camera with no perspective */
} focused;

/* Draw a lamp 20 pixels wide in the middle: the pixels. */
static const uint8_t *draw_focused(screen *opened, const focused *how)
{
    tb_camera camera =
        how->flat ? tb_camera_orthographic(4.0f) : tb_camera_perspective(tb_radians(53.1301f));
    const tb_vec3 size = {0.2222f, 0.2222f, 1.0f};
    const uint8_t *pixels = NULL;
    uint32_t width = 0;
    uint32_t height = 0;
    tb_material *const lamp = tb_material_create(
        opened->renderer, TB_TEMPORARY(tb_material_desc, .base_color_factor = {0, 0, 0, 1},
                                       .roughness = 1.0f, .emissive_factor = {0.4f, 0.4f, 0.4f}));
    tb_material *const dark = tb_material_create(
        opened->renderer,
        TB_TEMPORARY(tb_material_desc, .base_color_factor = {0, 0, 0, 1}, .roughness = 1.0f));

    camera.position = TB_LITERAL(tb_vec3){0, 0, 4.0f};
    tb_renderer_set_picture(
        opened->renderer, TB_TEMPORARY(tb_picture, .aperture = how->aperture, .focus = how->focus));
    tb_renderer_camera_cut(opened->renderer);
    tb_renderer_capture_next_frame(opened->renderer);
    TB_TEST_REQUIRE(tb_renderer_begin_frame(opened->renderer, &camera,
                                            TB_LITERAL(tb_vec4){0.05f, 0.05f, 0.05f, 1}));
    tb_renderer_draw_mesh_material(opened->renderer, opened->quad, tb_mat4_scaling(size), lamp);
    if (how->before)
    {
        tb_renderer_draw_mesh_material(
            opened->renderer, opened->quad,
            tb_mat4_mul(tb_mat4_translation(TB_LITERAL(tb_vec3){0.5f, 0, 2.0f}),
                        tb_mat4_scaling(TB_LITERAL(tb_vec3){0.5f, 0.5f, 1.0f})),
            dark);
    }
    TB_TEST_REQUIRE_UINT(tb_renderer_end_frame(opened->renderer), ==, TB_RHI_OK);
    pixels = tb_renderer_captured(opened->renderer, &width, &height);
    TB_TEST_REQUIRE(pixels != NULL);
    tb_material_destroy(opened->renderer, dark);
    tb_material_destroy(opened->renderer, lamp);
    return pixels;
}

/* A lens open for 267 mm, focused where 1 / the meters differs by a quarter from what is 4
 * meters away, spreads it by 6 of 180 lines each way. */
#define WIDE_OPEN 267.0f

static void what_is_out_of_focus_is_spread_case(void)
{
    screen opened = {0};
    const uint8_t *pixels = NULL;
    int lit = 0;
    int unlit = 0;
    int dark = 0;
    int edge = 0;

    open_screen(&opened);
    /* What the lens is focused on is as sharp as with no lens. */
    pixels = draw_focused(&opened, TB_TEMPORARY(focused, .aperture = WIDE_OPEN, .focus = 4.0f));
    lit = green(pixels, 0, 0);
    unlit = green(pixels, -40, 0);
    TB_TEST_CONTEXT("lit %d, unlit %d", lit, unlit);
    TB_TEST_REQUIRE_INT(lit, >, unlit + 60);
    TB_TEST_EXPECT(abs(green(pixels, 8, 0) - lit) <= 2);
    TB_TEST_EXPECT(abs(green(pixels, 0, -8) - lit) <= 2);
    TB_TEST_EXPECT(abs(green(pixels, 12, 0) - unlit) <= 2);
    TB_TEST_EXPECT(abs(green(pixels, 0, -13) - unlit) <= 2);

    /* What is behind what is sharp is spread to every side, by so much and no more, and what
     * is nearer than what is sharp is too, over what is behind it. */
    for (int nearer = 0; nearer < 2; nearer++)
    {
        pixels = draw_focused(&opened, TB_TEMPORARY(focused, .aperture = WIDE_OPEN,
                                                    .focus = nearer == 1 ? 1000.0f : 2.0f));
        edge = green(pixels, 13, 0);
        TB_TEST_CONTEXT("nearer %d: %d and %d, edge %d, across %d, far %d", nearer, edge,
                        green(pixels, -14, 0), green(pixels, 10, 0), green(pixels, 0, -14),
                        green(pixels, 20, 0));
        TB_TEST_EXPECT_INT(edge, >, unlit + 10);
        TB_TEST_EXPECT_INT(edge, <, lit - 10);
        TB_TEST_EXPECT(abs(green(pixels, -14, 0) - edge) <= 12);
        TB_TEST_EXPECT(abs(green(pixels, 0, -14) - edge) <= 12);
        /* Half of the light is at its edge: 125, between 38 and 163, as displays show it. */
        TB_TEST_EXPECT(abs(green(pixels, 10, 0) - 125) <= 20);
        TB_TEST_EXPECT(abs(green(pixels, 0, 0) - lit) <= 4);
        TB_TEST_EXPECT(abs(green(pixels, 20, 0) - unlit) <= 2);
    }

    /* What is sharp takes no light from what is spread behind it. */
    pixels = draw_focused(
        &opened, TB_TEMPORARY(focused, .aperture = WIDE_OPEN, .focus = 2.0f, .before = true));
    dark = green(pixels, 30, 0);
    TB_TEST_CONTEXT("dark %d, by the edge %d, beside it %d", dark, green(pixels, 3, 0),
                    green(pixels, -4, 0));
    TB_TEST_EXPECT(abs(green(pixels, 3, 0) - dark) <= 6);
    TB_TEST_EXPECT_INT(green(pixels, -4, 0), >, dark + 40);

    /* No lens spreads anything with no opening, with no perspective, or where the player
     * will have none. */
    pixels = draw_focused(&opened, TB_TEMPORARY(focused, .aperture = 0.0f, .focus = 2.0f));
    TB_TEST_EXPECT(abs(green(pixels, 13, 0) - unlit) <= 1);
    pixels = draw_focused(
        &opened, TB_TEMPORARY(focused, .aperture = WIDE_OPEN, .focus = 2.0f, .flat = true));
    TB_TEST_EXPECT(abs(green(pixels, 13, 0) - unlit) <= 1);
    tb_renderer_set_quality(
        opened.renderer, TB_TEMPORARY(tb_renderer_quality, .render_scale = 1.0f, .max_lights = 16));
    pixels = draw_focused(&opened, TB_TEMPORARY(focused, .aperture = WIDE_OPEN, .focus = 2.0f));
    TB_TEST_EXPECT(abs(green(pixels, 13, 0) - unlit) <= 1);
    close_screen(&opened);
}

/* A frame of a gray, as linear light, with a square of the canvas in its middle, as it is
 * shown, in a brightness. */
static const uint8_t *draw_brightened(screen *opened, float brightness, float gray, float square)
{
    const tb_camera camera = tb_camera_orthographic(2.0f);
    tb_renderer_quality quality = {
        .render_scale = 1.0f, .brightness = brightness, .max_lights = 16};
    const uint8_t *pixels = NULL;
    uint32_t width = 0;
    uint32_t height = 0;

    tb_renderer_set_quality(opened->renderer, &quality);
    tb_renderer_capture_next_frame(opened->renderer);
    TB_TEST_REQUIRE(tb_renderer_begin_frame(opened->renderer, &camera,
                                            TB_LITERAL(tb_vec4){gray, gray, gray, 1}));
    tb_canvas_fill_rect(opened->renderer,
                        TB_LITERAL(tb_canvas_rect){(float)GOLDEN_WIDTH / 2.0f - 8.0f,
                                                   (float)GOLDEN_HEIGHT / 2.0f - 8.0f, 16.0f,
                                                   16.0f},
                        TB_LITERAL(tb_vec4){square, square, square, 1});
    TB_TEST_REQUIRE_UINT(tb_renderer_end_frame(opened->renderer), ==, TB_RHI_OK);
    pixels = tb_renderer_captured(opened->renderer, &width, &height);
    TB_TEST_REQUIRE(pixels != NULL);
    return pixels;
}

/* What a shown value becomes. */
static int brightened(int shown, float brightness)
{
    return (int)(powf((float)shown / 255.0f, 1.0f / brightness) * 255.0f + 0.5f);
}

/* The scene and the canvas over it grow brighter or darker by the same curve, black and
 * white stay, and 1 and 0 leave a frame as it was. */
static void brightness_is_of_all_that_is_shown_case(void)
{
    static const float asked[] = {0.5f, 1.4f, 2.0f};
    screen opened = {0};

    open_screen(&opened);
    const uint8_t *pixels = draw_brightened(&opened, 1.0f, 0.05f, 0.7f);
    const int scene = green(pixels, 40, 0);
    const int canvas = green(pixels, 0, 0);
    TB_TEST_REQUIRE(scene > 20 && canvas > scene && canvas < 235);
    pixels = draw_brightened(&opened, 0.0f, 0.05f, 0.7f);
    TB_TEST_EXPECT_INT(green(pixels, 40, 0), ==, scene);
    TB_TEST_EXPECT_INT(green(pixels, 0, 0), ==, canvas);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(asked); index++)
    {
        TB_TEST_CONTEXT("brightness %f", (double)asked[index]);
        pixels = draw_brightened(&opened, asked[index], 0.05f, 0.7f);
        TB_TEST_EXPECT(abs(green(pixels, 40, 0) - brightened(scene, asked[index])) <= 1);
        TB_TEST_EXPECT(abs(green(pixels, 0, 0) - brightened(canvas, asked[index])) <= 1);
        pixels = draw_brightened(&opened, asked[index], 0.0f, 1.0f);
        TB_TEST_EXPECT_INT(green(pixels, 40, 0), ==, 0);
        TB_TEST_EXPECT_INT(green(pixels, 0, 0), ==, 255);
    }
    close_screen(&opened);
}

TB_TEST(picture_frame, brightness_is_of_all_that_is_shown_on_d3d12)
{
    golden_draw_on(TB_RHI_BACKEND_D3D12, brightness_is_of_all_that_is_shown_case);
}

TB_TEST(picture_frame, brightness_is_of_all_that_is_shown_on_d3d11)
{
    golden_draw_on(TB_RHI_BACKEND_D3D11, brightness_is_of_all_that_is_shown_case);
}

TB_TEST(picture_frame, brightness_is_of_all_that_is_shown_on_opengl)
{
    golden_draw_on(TB_RHI_BACKEND_OPENGL, brightness_is_of_all_that_is_shown_case);
}

TB_TEST(picture_frame, brightness_is_of_all_that_is_shown_on_vulkan)
{
    golden_draw_on(TB_RHI_BACKEND_VULKAN, brightness_is_of_all_that_is_shown_case);
}

TB_TEST(picture_frame, brightness_is_of_all_that_is_shown_on_metal)
{
    golden_draw_on(TB_RHI_BACKEND_METAL, brightness_is_of_all_that_is_shown_case);
}

TB_TEST(picture_frame, brightness_is_of_all_that_is_shown_on_software)
{
    golden_draw_on(TB_RHI_BACKEND_SOFTWARE, brightness_is_of_all_that_is_shown_case);
}

TB_TEST(picture_frame, bloom_glows_about_what_is_bright_on_d3d12)
{
    golden_draw_on(TB_RHI_BACKEND_D3D12, bloom_glows_about_what_is_bright_case);
}

TB_TEST(picture_frame, bloom_glows_about_what_is_bright_on_d3d11)
{
    golden_draw_on(TB_RHI_BACKEND_D3D11, bloom_glows_about_what_is_bright_case);
}

TB_TEST(picture_frame, bloom_glows_about_what_is_bright_on_opengl)
{
    golden_draw_on(TB_RHI_BACKEND_OPENGL, bloom_glows_about_what_is_bright_case);
}

TB_TEST(picture_frame, bloom_glows_about_what_is_bright_on_vulkan)
{
    golden_draw_on(TB_RHI_BACKEND_VULKAN, bloom_glows_about_what_is_bright_case);
}

TB_TEST(picture_frame, bloom_glows_about_what_is_bright_on_metal)
{
    golden_draw_on(TB_RHI_BACKEND_METAL, bloom_glows_about_what_is_bright_case);
}

TB_TEST(picture_frame, bloom_glows_about_what_is_bright_on_software)
{
    golden_draw_on(TB_RHI_BACKEND_SOFTWARE, bloom_glows_about_what_is_bright_case);
}

TB_TEST(picture_frame, a_grade_changes_what_it_says_on_d3d12)
{
    golden_draw_on(TB_RHI_BACKEND_D3D12, a_grade_changes_what_it_says_case);
}

TB_TEST(picture_frame, a_grade_changes_what_it_says_on_d3d11)
{
    golden_draw_on(TB_RHI_BACKEND_D3D11, a_grade_changes_what_it_says_case);
}

TB_TEST(picture_frame, a_grade_changes_what_it_says_on_opengl)
{
    golden_draw_on(TB_RHI_BACKEND_OPENGL, a_grade_changes_what_it_says_case);
}

TB_TEST(picture_frame, a_grade_changes_what_it_says_on_vulkan)
{
    golden_draw_on(TB_RHI_BACKEND_VULKAN, a_grade_changes_what_it_says_case);
}

TB_TEST(picture_frame, a_grade_changes_what_it_says_on_metal)
{
    golden_draw_on(TB_RHI_BACKEND_METAL, a_grade_changes_what_it_says_case);
}

TB_TEST(picture_frame, a_grade_changes_what_it_says_on_software)
{
    golden_draw_on(TB_RHI_BACKEND_SOFTWARE, a_grade_changes_what_it_says_case);
}

TB_TEST(picture_frame, grain_and_fringes_are_a_lenss_and_a_films_on_d3d12)
{
    golden_draw_on(TB_RHI_BACKEND_D3D12, grain_and_fringes_are_a_lenss_and_a_films_case);
}

TB_TEST(picture_frame, grain_and_fringes_are_a_lenss_and_a_films_on_d3d11)
{
    golden_draw_on(TB_RHI_BACKEND_D3D11, grain_and_fringes_are_a_lenss_and_a_films_case);
}

TB_TEST(picture_frame, grain_and_fringes_are_a_lenss_and_a_films_on_opengl)
{
    golden_draw_on(TB_RHI_BACKEND_OPENGL, grain_and_fringes_are_a_lenss_and_a_films_case);
}

TB_TEST(picture_frame, grain_and_fringes_are_a_lenss_and_a_films_on_vulkan)
{
    golden_draw_on(TB_RHI_BACKEND_VULKAN, grain_and_fringes_are_a_lenss_and_a_films_case);
}

TB_TEST(picture_frame, grain_and_fringes_are_a_lenss_and_a_films_on_metal)
{
    golden_draw_on(TB_RHI_BACKEND_METAL, grain_and_fringes_are_a_lenss_and_a_films_case);
}

TB_TEST(picture_frame, grain_and_fringes_are_a_lenss_and_a_films_on_software)
{
    golden_draw_on(TB_RHI_BACKEND_SOFTWARE, grain_and_fringes_are_a_lenss_and_a_films_case);
}

TB_TEST(picture_frame, what_moves_is_drawn_along_its_way_on_d3d12)
{
    golden_draw_on(TB_RHI_BACKEND_D3D12, what_moves_is_drawn_along_its_way_case);
}

TB_TEST(picture_frame, what_moves_is_drawn_along_its_way_on_d3d11)
{
    golden_draw_on(TB_RHI_BACKEND_D3D11, what_moves_is_drawn_along_its_way_case);
}

TB_TEST(picture_frame, what_moves_is_drawn_along_its_way_on_opengl)
{
    golden_draw_on(TB_RHI_BACKEND_OPENGL, what_moves_is_drawn_along_its_way_case);
}

TB_TEST(picture_frame, what_moves_is_drawn_along_its_way_on_vulkan)
{
    golden_draw_on(TB_RHI_BACKEND_VULKAN, what_moves_is_drawn_along_its_way_case);
}

TB_TEST(picture_frame, what_moves_is_drawn_along_its_way_on_metal)
{
    golden_draw_on(TB_RHI_BACKEND_METAL, what_moves_is_drawn_along_its_way_case);
}

TB_TEST(picture_frame, what_moves_is_drawn_along_its_way_on_software)
{
    golden_draw_on(TB_RHI_BACKEND_SOFTWARE, what_moves_is_drawn_along_its_way_case);
}

TB_TEST(picture_frame, what_is_out_of_focus_is_spread_on_d3d12)
{
    golden_draw_on(TB_RHI_BACKEND_D3D12, what_is_out_of_focus_is_spread_case);
}

TB_TEST(picture_frame, what_is_out_of_focus_is_spread_on_d3d11)
{
    golden_draw_on(TB_RHI_BACKEND_D3D11, what_is_out_of_focus_is_spread_case);
}

TB_TEST(picture_frame, what_is_out_of_focus_is_spread_on_opengl)
{
    golden_draw_on(TB_RHI_BACKEND_OPENGL, what_is_out_of_focus_is_spread_case);
}

TB_TEST(picture_frame, what_is_out_of_focus_is_spread_on_vulkan)
{
    golden_draw_on(TB_RHI_BACKEND_VULKAN, what_is_out_of_focus_is_spread_case);
}

TB_TEST(picture_frame, what_is_out_of_focus_is_spread_on_metal)
{
    golden_draw_on(TB_RHI_BACKEND_METAL, what_is_out_of_focus_is_spread_case);
}

TB_TEST(picture_frame, what_is_out_of_focus_is_spread_on_software)
{
    golden_draw_on(TB_RHI_BACKEND_SOFTWARE, what_is_out_of_focus_is_spread_case);
}

/* A square of the canvas in a color, over a scene of a gray, corrected for a vision. */
static const uint8_t *draw_corrected(screen *opened, tb_color_vision vision, float strength,
                                     tb_vec4 square)
{
    const tb_camera camera = tb_camera_orthographic(2.0f);
    const uint8_t *pixels = NULL;
    uint32_t width = 0;
    uint32_t height = 0;

    tb_renderer_set_quality(opened->renderer,
                            TB_TEMPORARY(tb_renderer_quality, .render_scale = 1.0f,
                                         .color_vision = vision, .color_vision_strength = strength,
                                         .max_lights = 16));
    tb_renderer_capture_next_frame(opened->renderer);
    TB_TEST_REQUIRE(tb_renderer_begin_frame(opened->renderer, &camera,
                                            TB_LITERAL(tb_vec4){0.05f, 0.05f, 0.05f, 1}));
    tb_canvas_fill_rect(opened->renderer,
                        TB_LITERAL(tb_canvas_rect){(float)GOLDEN_WIDTH / 2.0f - 8.0f,
                                                   (float)GOLDEN_HEIGHT / 2.0f - 8.0f, 16.0f,
                                                   16.0f},
                        square);
    TB_TEST_REQUIRE_UINT(tb_renderer_end_frame(opened->renderer), ==, TB_RHI_OK);
    pixels = tb_renderer_captured(opened->renderer, &width, &height);
    TB_TEST_REQUIRE(pixels != NULL);
    return pixels;
}

/* A pure red is given the green and blue that part it from a green, worked out by hand from
 * the published matrices; a gray is left, and so is everything at no strength. */
static void colors_are_corrected_for_a_vision_case(void)
{
    static const struct
    {
        tb_color_vision vision;
        float strength;
        int green;
        int blue;
    } cases[] = {{TB_COLOR_VISION_FULL, 1.0f, 0, 0},
                 {TB_COLOR_VISION_DEUTERANOPIA, 0.0f, 0, 0},
                 {TB_COLOR_VISION_DEUTERANOPIA, 0.5f, 81, 131},
                 {TB_COLOR_VISION_DEUTERANOPIA, 1.0f, 112, 180}};
    const size_t middle = ((size_t)GOLDEN_WIDTH * (GOLDEN_HEIGHT / 2u) + GOLDEN_WIDTH / 2u) * 4u;
    screen opened = {0};

    open_screen(&opened);
    const int scene =
        green(draw_corrected(&opened, TB_COLOR_VISION_FULL, 1.0f, TB_LITERAL(tb_vec4){1, 0, 0, 1}),
              40, 0);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(cases); index++)
    {
        TB_TEST_CONTEXT("vision %d by %f", (int)cases[index].vision, (double)cases[index].strength);
        const uint8_t *const pixels = draw_corrected(
            &opened, cases[index].vision, cases[index].strength, TB_LITERAL(tb_vec4){1, 0, 0, 1});
        TB_TEST_EXPECT_INT(pixels[middle + 2u], ==, 255);
        TB_TEST_EXPECT(abs((int)pixels[middle + 1u] - cases[index].green) <= 1);
        TB_TEST_EXPECT(abs((int)pixels[middle] - cases[index].blue) <= 1);
        TB_TEST_EXPECT(abs(green(pixels, 40, 0) - scene) <= 1);
    }
    close_screen(&opened);
}

TB_TEST(picture_frame, colors_are_corrected_for_a_vision_on_d3d12)
{
    golden_draw_on(TB_RHI_BACKEND_D3D12, colors_are_corrected_for_a_vision_case);
}

TB_TEST(picture_frame, colors_are_corrected_for_a_vision_on_d3d11)
{
    golden_draw_on(TB_RHI_BACKEND_D3D11, colors_are_corrected_for_a_vision_case);
}

TB_TEST(picture_frame, colors_are_corrected_for_a_vision_on_opengl)
{
    golden_draw_on(TB_RHI_BACKEND_OPENGL, colors_are_corrected_for_a_vision_case);
}

TB_TEST(picture_frame, colors_are_corrected_for_a_vision_on_vulkan)
{
    golden_draw_on(TB_RHI_BACKEND_VULKAN, colors_are_corrected_for_a_vision_case);
}

TB_TEST(picture_frame, colors_are_corrected_for_a_vision_on_metal)
{
    golden_draw_on(TB_RHI_BACKEND_METAL, colors_are_corrected_for_a_vision_case);
}

TB_TEST(picture_frame, colors_are_corrected_for_a_vision_on_software)
{
    golden_draw_on(TB_RHI_BACKEND_SOFTWARE, colors_are_corrected_for_a_vision_case);
}
