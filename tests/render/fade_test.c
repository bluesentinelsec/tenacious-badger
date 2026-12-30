/* badger/fade.h hides a change of scene. A fade that jumps, a swap seen
 * before the frame is covered, or a fade in eaten by the time a level took
 * to load are each a flash on the screen: these cases check a fade's cover
 * frame by frame, and that a transition swaps once, under full cover. */
#include "badger/fade.h"

#include "badger/window.h"

#include "badger/test.h"

/* ---------------------------------------------------------------------------
 * A fade.
 * ------------------------------------------------------------------------- */

/* Each ease goes from 0 to 1, and is half way at half its time. */
TB_TEST(fade, eases_run_from_none_to_all)
{
    for (int ease = 0; ease < TB_FADE_EASE_COUNT; ease++)
    {
        TB_TEST_CONTEXT("ease %d", ease);
        TB_TEST_EXPECT_FLOAT(tb_fade_ease_at((tb_fade_ease)ease, -1.0), ==, 0.0);
        TB_TEST_EXPECT_FLOAT(tb_fade_ease_at((tb_fade_ease)ease, 0.0), ==, 0.0);
        TB_TEST_EXPECT_FLOAT_NEAR(tb_fade_ease_at((tb_fade_ease)ease, 0.5), 0.5, 1e-9);
        TB_TEST_EXPECT_FLOAT(tb_fade_ease_at((tb_fade_ease)ease, 1.0), ==, 1.0);
        TB_TEST_EXPECT_FLOAT(tb_fade_ease_at((tb_fade_ease)ease, 2.0), ==, 1.0);
    }
    /* Eased fades start slower than an even one. */
    TB_TEST_EXPECT_FLOAT(tb_fade_ease_at(TB_FADE_EASE_LINEAR, 0.1), ==, 0.1);
    TB_TEST_EXPECT_FLOAT(tb_fade_ease_at(TB_FADE_EASE_SMOOTH, 0.1), <, 0.1);
    TB_TEST_EXPECT_FLOAT(tb_fade_ease_at(TB_FADE_EASE_CUBIC, 0.1), <,
                         tb_fade_ease_at(TB_FADE_EASE_SMOOTH, 0.1));
    TB_TEST_EXPECT_FLOAT(tb_fade_ease_at(TB_FADE_EASE_CUBIC, 0.9), >, 0.9);
    /* A value that is no ease is linear, and has no name. */
    TB_TEST_EXPECT_FLOAT(tb_fade_ease_at(TB_FADE_EASE_COUNT, 0.25), ==, 0.25);
    TB_TEST_EXPECT_STRING(tb_fade_ease_name(TB_FADE_EASE_SMOOTH), ==, "smooth");
    TB_TEST_EXPECT_STRING(tb_fade_ease_name(TB_FADE_EASE_LINEAR), ==, "linear");
    TB_TEST_EXPECT_STRING(tb_fade_ease_name(TB_FADE_EASE_CUBIC), ==, "cubic");
    TB_TEST_EXPECT_STRING(tb_fade_ease_name(TB_FADE_EASE_COUNT), ==, "");
    /* The ease a zeroed description asks for is the smooth one. */
    TB_TEST_EXPECT_INT(TB_FADE_EASE_SMOOTH, ==, 0);
}

/* A fade begun midway starts from how far it covers, never jumping; one of
 * no length is there at once; time that runs backward is none. */
TB_TEST(fade, a_fade_starts_where_the_last_one_is)
{
    tb_fade fade = TB_FADE_CLEAR;

    TB_TEST_EXPECT(tb_fade_done(&fade));
    TB_TEST_EXPECT(!tb_fade_covered(&fade));
    TB_TEST_EXPECT_FLOAT(tb_fade_cover(&fade), ==, 0.0);
    tb_fade_start(&fade, 1.0, 1.0, TB_FADE_EASE_LINEAR);
    tb_fade_advance(&fade, 0.25);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_fade_cover(&fade), 0.25, 1e-9);
    TB_TEST_EXPECT(!tb_fade_done(&fade));
    tb_fade_start(&fade, 0.0, 1.0, TB_FADE_EASE_LINEAR);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_fade_cover(&fade), 0.25, 1e-9);
    tb_fade_advance(&fade, -5.0);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_fade_cover(&fade), 0.25, 1e-9);
    tb_fade_advance(&fade, 1.0);
    TB_TEST_EXPECT(tb_fade_done(&fade));
    TB_TEST_EXPECT_FLOAT(tb_fade_cover(&fade), ==, 0.0);
    tb_fade_start(&fade, 1.0, 0.0, TB_FADE_EASE_SMOOTH);
    TB_TEST_EXPECT(tb_fade_done(&fade));
    TB_TEST_EXPECT(tb_fade_covered(&fade));
    TB_TEST_EXPECT_FLOAT(tb_fade_cover(&fade), ==, 1.0);

    const tb_fade covered = TB_FADE_COVERED;
    TB_TEST_EXPECT(tb_fade_covered(&covered));
    TB_TEST_EXPECT_FLOAT(tb_fade_cover(&covered), ==, 1.0);
}

/* The same fade covers the same at any frame rate: a second of quarters
 * and a second of sixtieths meet at each quarter. */
TB_TEST(fade, a_fade_is_the_same_at_any_frame_rate)
{
    tb_fade coarse = TB_FADE_CLEAR;
    tb_fade fine = TB_FADE_CLEAR;

    tb_fade_start(&coarse, 1.0, 1.0, TB_FADE_EASE_CUBIC);
    tb_fade_start(&fine, 1.0, 1.0, TB_FADE_EASE_CUBIC);
    for (int quarter = 0; quarter < 4; quarter++)
    {
        tb_fade_advance(&coarse, 0.25);
        for (int frame = 0; frame < 15; frame++)
        {
            tb_fade_advance(&fine, 1.0 / 60.0);
        }
        TB_TEST_EXPECT_FLOAT_NEAR(tb_fade_cover(&fine), tb_fade_cover(&coarse), 1e-9);
    }
    TB_TEST_EXPECT(tb_fade_covered(&coarse));
    TB_TEST_EXPECT(tb_fade_covered(&fine));
}

/* A fade's color is its own, at its cover's share of its alpha. */
TB_TEST(fade, a_fade_is_drawn_in_its_color_at_its_cover)
{
    tb_fade fade = TB_FADE_CLEAR;

    fade.color = (tb_vec4){1.0f, 0.5f, 0.25f, 0.8f};
    TB_TEST_EXPECT_FLOAT(tb_fade_color(&fade).w, ==, 0.0f);
    tb_fade_start(&fade, 1.0, 2.0, TB_FADE_EASE_LINEAR);
    tb_fade_advance(&fade, 1.0);
    const tb_vec4 half = tb_fade_color(&fade);
    TB_TEST_EXPECT_FLOAT(half.x, ==, 1.0f);
    TB_TEST_EXPECT_FLOAT(half.y, ==, 0.5f);
    TB_TEST_EXPECT_FLOAT_NEAR(half.w, 0.4f, 1e-6f);
    tb_fade_advance(&fade, 5.0);
    TB_TEST_EXPECT_FLOAT(tb_fade_color(&fade).w, ==, 0.8f);
}

static double late_curve(void *user, double share)
{
    size_t *const asked = user;

    (*asked)++;
    return share < 0.5 ? 0.0 : 1.0;
}

/* A curve of the caller's own is asked in place of the ease. */
TB_TEST(fade, a_curve_of_the_callers_replaces_the_ease)
{
    size_t asked = 0;
    tb_fade fade = TB_FADE_CLEAR;

    fade.curve = late_curve;
    fade.curve_user = &asked;
    tb_fade_start(&fade, 1.0, 1.0, TB_FADE_EASE_LINEAR);
    tb_fade_advance(&fade, 0.25);
    TB_TEST_EXPECT_FLOAT(tb_fade_cover(&fade), ==, 0.0);
    tb_fade_advance(&fade, 0.5);
    TB_TEST_EXPECT_FLOAT(tb_fade_cover(&fade), ==, 1.0);
    TB_TEST_EXPECT_UINT(asked, ==, 2);
}

/* ---------------------------------------------------------------------------
 * A transition.
 * ------------------------------------------------------------------------- */

typedef struct stage
{
    tb_fade_transition transition;
    size_t swaps;
    double cover_at_swap;
    bool chain; /* The swap starts another transition. */
} stage;

static void swap_scene(void *user)
{
    stage *const set = user;

    set->swaps++;
    /* What the frame showed just before the swap: it was fading out, and
     * this is called only once that fade is done. */
    set->cover_at_swap = set->transition.fade.from;
    if (set->chain)
    {
        set->chain = false;
        tb_fade_transition_start(&set->transition, &(tb_fade_transition_desc){.out_seconds = 0.0,
                                                                              .in_seconds = 0.5,
                                                                              .swap = swap_scene,
                                                                              .user = set});
    }
}

/* It fades out, swaps once under full cover, and fades in; the frame after
 * the swap is still covered whole. */
TB_TEST(fade_transition, it_fades_out_swaps_once_under_cover_and_fades_in)
{
    stage set = {.transition = TB_FADE_TRANSITION_INIT};

    TB_TEST_EXPECT(!tb_fade_transition_active(&set.transition));
    TB_TEST_EXPECT(!tb_fade_transition_advance(&set.transition, 1.0));
    tb_fade_transition_start(&set.transition,
                             &(tb_fade_transition_desc){.out_seconds = 0.5,
                                                        .in_seconds = 0.25,
                                                        .ease = TB_FADE_EASE_LINEAR,
                                                        .swap = swap_scene,
                                                        .user = &set});
    TB_TEST_EXPECT(tb_fade_transition_active(&set.transition));
    TB_TEST_EXPECT_INT(set.transition.phase, ==, TB_FADE_TRANSITION_OUT);
    /* A color with no alpha, as a zeroed description has, is black. */
    TB_TEST_EXPECT_FLOAT(set.transition.fade.color.w, ==, 1.0f);

    TB_TEST_EXPECT(tb_fade_transition_advance(&set.transition, 0.25));
    TB_TEST_EXPECT_FLOAT_NEAR(tb_fade_cover(&set.transition.fade), 0.5, 1e-9);
    TB_TEST_EXPECT_UINT(set.swaps, ==, 0);
    TB_TEST_EXPECT(tb_fade_transition_advance(&set.transition, 0.25));
    TB_TEST_EXPECT_UINT(set.swaps, ==, 1);
    TB_TEST_EXPECT_FLOAT(set.cover_at_swap, ==, 1.0);
    TB_TEST_EXPECT_INT(set.transition.phase, ==, TB_FADE_TRANSITION_IN);
    TB_TEST_EXPECT_FLOAT(tb_fade_cover(&set.transition.fade), ==, 1.0);

    /* The swap loaded a level for two seconds: that frame's time is not
     * the fade's, which begins with the next. */
    TB_TEST_EXPECT(tb_fade_transition_advance(&set.transition, 2.0));
    TB_TEST_EXPECT_FLOAT(tb_fade_cover(&set.transition.fade), ==, 1.0);
    TB_TEST_EXPECT(tb_fade_transition_advance(&set.transition, 0.125));
    TB_TEST_EXPECT_FLOAT_NEAR(tb_fade_cover(&set.transition.fade), 0.5, 1e-9);
    TB_TEST_EXPECT(!tb_fade_transition_advance(&set.transition, 0.125));
    TB_TEST_EXPECT(!tb_fade_transition_active(&set.transition));
    TB_TEST_EXPECT_FLOAT(tb_fade_cover(&set.transition.fade), ==, 0.0);
    TB_TEST_EXPECT_UINT(set.swaps, ==, 1);
    TB_TEST_EXPECT(!tb_fade_transition_advance(&set.transition, 1.0));
    TB_TEST_EXPECT_UINT(set.swaps, ==, 1);
}

/* With no length it cuts: covered, swapped and clear again in two calls;
 * and with no swap it only fades. */
TB_TEST(fade_transition, it_cuts_with_no_length_and_fades_with_no_swap)
{
    stage set = {.transition = TB_FADE_TRANSITION_INIT};

    tb_fade_transition_start(&set.transition,
                             &(tb_fade_transition_desc){.swap = swap_scene, .user = &set});
    TB_TEST_EXPECT(tb_fade_transition_advance(&set.transition, 0.016));
    TB_TEST_EXPECT_UINT(set.swaps, ==, 1);
    TB_TEST_EXPECT(!tb_fade_transition_advance(&set.transition, 0.016));
    TB_TEST_EXPECT_FLOAT(tb_fade_cover(&set.transition.fade), ==, 0.0);

    tb_fade_transition_start(&set.transition,
                             &(tb_fade_transition_desc){.out_seconds = 0.1,
                                                        .in_seconds = 0.1,
                                                        .color = {1.0f, 1.0f, 1.0f, 0.5f}});
    TB_TEST_EXPECT_FLOAT(set.transition.fade.color.x, ==, 1.0f);
    TB_TEST_EXPECT_FLOAT(set.transition.fade.color.w, ==, 0.5f);
    TB_TEST_EXPECT(tb_fade_transition_advance(&set.transition, 0.1));
    TB_TEST_EXPECT(tb_fade_transition_advance(&set.transition, 0.0));
    TB_TEST_EXPECT(!tb_fade_transition_advance(&set.transition, 0.1));
    TB_TEST_EXPECT_UINT(set.swaps, ==, 1);
}

/* A transition begun while another fades out takes its place, from where
 * the frame is, and the first one's swap is never called; a swap may start
 * the next transition itself. */
TB_TEST(fade_transition, a_new_one_takes_the_place_of_one_under_way)
{
    stage first = {.transition = TB_FADE_TRANSITION_INIT};
    stage second = {.transition = TB_FADE_TRANSITION_INIT};

    tb_fade_transition_start(&first.transition,
                             &(tb_fade_transition_desc){.out_seconds = 1.0,
                                                        .in_seconds = 1.0,
                                                        .ease = TB_FADE_EASE_LINEAR,
                                                        .swap = swap_scene,
                                                        .user = &first});
    (void)tb_fade_transition_advance(&first.transition, 0.5);
    tb_fade_transition_start(&first.transition,
                             &(tb_fade_transition_desc){.out_seconds = 1.0,
                                                        .in_seconds = 1.0,
                                                        .ease = TB_FADE_EASE_LINEAR,
                                                        .swap = swap_scene,
                                                        .user = &second});
    TB_TEST_EXPECT_FLOAT_NEAR(tb_fade_cover(&first.transition.fade), 0.5, 1e-9);
    (void)tb_fade_transition_advance(&first.transition, 1.0);
    TB_TEST_EXPECT_UINT(first.swaps, ==, 0);
    TB_TEST_EXPECT_UINT(second.swaps, ==, 1);

    stage chained = {.transition = TB_FADE_TRANSITION_INIT, .chain = true};
    tb_fade_transition_start(&chained.transition,
                             &(tb_fade_transition_desc){.swap = swap_scene, .user = &chained});
    TB_TEST_EXPECT(tb_fade_transition_advance(&chained.transition, 0.1));
    TB_TEST_EXPECT_UINT(chained.swaps, ==, 1);
    TB_TEST_EXPECT_INT(chained.transition.phase, ==, TB_FADE_TRANSITION_OUT);
    TB_TEST_EXPECT(tb_fade_transition_advance(&chained.transition, 0.1));
    TB_TEST_EXPECT_UINT(chained.swaps, ==, 2);
    TB_TEST_EXPECT_INT(chained.transition.phase, ==, TB_FADE_TRANSITION_IN);
}

/* ---------------------------------------------------------------------------
 * Drawing.
 * ------------------------------------------------------------------------- */

/* On the null backend, a fade that covers something is one quad, over the
 * frame or over the viewport; one that covers nothing is none. */
TB_TEST(fade, it_draws_one_rectangle_and_none_when_clear)
{
    tb_window_system *system = NULL;
    tb_window *window = NULL;
    tb_renderer *renderer = NULL;
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    tb_renderer_options options = {0};
    tb_canvas_stats stats = {0};
    tb_fade fade = TB_FADE_CLEAR;

    if (tb_window_system_open(NULL, &system, NULL) != TB_WINDOW_OK)
    {
        TB_TEST_SKIP("no windowing here");
    }
    TB_TEST_REQUIRE_UINT(
        tb_window_create(
            system,
            &(tb_window_options){.title = "fade", .width = 160, .height = 120, .fixed_size = true},
            &window, NULL),
        ==, TB_WINDOW_OK);
    options.window = window;
    options.device = (tb_rhi_device_options){.backend = TB_RHI_BACKEND_NULL};
    if (tb_renderer_create(&options, &renderer, &error) != TB_RHI_OK)
    {
        tb_window_destroy(window);
        tb_window_system_close(system);
        TB_TEST_SKIP("no renderer: %s", error.message);
    }
    const tb_camera camera = tb_camera_orthographic(10.0f);

    TB_TEST_REQUIRE(tb_renderer_begin_frame(renderer, &camera, (tb_vec4){0, 0, 0, 1}));
    tb_fade_draw(&fade, renderer, NULL);
    tb_renderer_end_frame(renderer);
    tb_canvas_stats_of(renderer, &stats);
    TB_TEST_EXPECT_UINT(stats.quads, ==, 0);

    tb_fade_start(&fade, 1.0, 1.0, TB_FADE_EASE_LINEAR);
    tb_fade_advance(&fade, 0.5);
    TB_TEST_REQUIRE(tb_renderer_begin_frame(renderer, &camera, (tb_vec4){0, 0, 0, 1}));
    const tb_viewport viewport = tb_renderer_viewport(renderer);
    tb_canvas_set_layer(renderer, 100);
    tb_fade_draw(&fade, renderer, NULL);
    tb_fade_draw(&fade, renderer, &viewport);
    tb_renderer_end_frame(renderer);
    tb_canvas_stats_of(renderer, &stats);
    TB_TEST_EXPECT_UINT(stats.quads + stats.dropped, ==, 2);

    tb_renderer_destroy(renderer);
    tb_window_destroy(window);
    tb_window_system_close(system);
}
