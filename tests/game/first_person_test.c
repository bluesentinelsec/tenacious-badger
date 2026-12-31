/* The first-person controller must look the way the mouse and a stick move, never past
 * straight up or down, fly relative to where it faces but level whatever
 * the pitch, at a speed that does not depend on how many keys are held, and
 * draw from between its last two ticks. Its events must capture the mouse
 * on a click, free it on Escape without quitting, and ask nothing more when
 * the window loses the focus. */
#include "badger/first_person.h"

#include "badger/test.h"

#include <math.h>

#define NEAR 1e-5

static void expect_vec3(tb_vec3 actual, tb_vec3 expected)
{
    TB_TEST_EXPECT_FLOAT_NEAR(actual.x, expected.x, NEAR);
    TB_TEST_EXPECT_FLOAT_NEAR(actual.y, expected.y, NEAR);
    TB_TEST_EXPECT_FLOAT_NEAR(actual.z, expected.z, NEAR);
}

static tb_window_event key_event(tb_key key, bool down)
{
    tb_window_event event = TB_ZERO;

    event.type = down ? TB_WINDOW_EVENT_KEY_DOWN : TB_WINDOW_EVENT_KEY_UP;
    event.key = key;
    return event;
}

static const tb_first_person_look_options plain_look = {.sensitivity = 1.0f, .invert_y = false};

TB_TEST(first_person, spawns_level_holding_nothing_and_not_yet_looking)
{
    const tb_first_person player =
        tb_first_person_spawn(TB_LITERAL(tb_vec3){1.0f, 2.0f, 3.0f}, TB_TAU + 0.5f);

    expect_vec3(player.position, TB_LITERAL(tb_vec3){1.0f, 2.0f, 3.0f});
    expect_vec3(player.previous_position, player.position);
    /* A yaw past a full turn is the same direction, kept within a turn. */
    TB_TEST_EXPECT_FLOAT_NEAR(player.yaw, 0.5f, NEAR);
    TB_TEST_EXPECT_FLOAT(player.pitch, ==, 0.0f);
    TB_TEST_EXPECT(!player.captured);
    TB_TEST_EXPECT_FLOAT(tb_vec2_length(player.intent.move), ==, 0.0f);
    TB_TEST_EXPECT_FLOAT(player.intent.rise, ==, 0.0f);
    TB_TEST_EXPECT(!player.intent.sprint);
}

TB_TEST(first_person, a_level_view_looks_down_negative_z)
{
    tb_vec3 forward = {0};
    tb_vec3 right = {0};
    tb_vec3 up = {0};

    tb_first_person_basis(0.0f, 0.0f, &forward, &right, &up);
    expect_vec3(forward, TB_LITERAL(tb_vec3){0.0f, 0.0f, -1.0f});
    expect_vec3(right, TB_LITERAL(tb_vec3){1.0f, 0.0f, 0.0f});
    expect_vec3(up, TB_LITERAL(tb_vec3){0.0f, 1.0f, 0.0f});
}

TB_TEST(first_person, a_positive_yaw_turns_left)
{
    tb_vec3 forward = {0};
    tb_vec3 right = {0};
    tb_vec3 up = {0};

    tb_first_person_basis(TB_PI * 0.5f, 0.0f, &forward, &right, &up);
    expect_vec3(forward, TB_LITERAL(tb_vec3){-1.0f, 0.0f, 0.0f});
    expect_vec3(right, TB_LITERAL(tb_vec3){0.0f, 0.0f, -1.0f});
    expect_vec3(up, TB_LITERAL(tb_vec3){0.0f, 1.0f, 0.0f});
}

TB_TEST(first_person, a_positive_pitch_looks_up_and_keeps_right_level)
{
    const float half = sqrtf(0.5f);
    tb_vec3 forward = {0};
    tb_vec3 right = {0};
    tb_vec3 up = {0};

    tb_first_person_basis(0.0f, TB_PI * 0.25f, &forward, &right, &up);
    expect_vec3(forward, TB_LITERAL(tb_vec3){0.0f, half, -half});
    expect_vec3(right, TB_LITERAL(tb_vec3){1.0f, 0.0f, 0.0f});
    expect_vec3(up, TB_LITERAL(tb_vec3){0.0f, half, half});
}

TB_TEST(first_person, every_basis_is_of_unit_axes_at_right_angles)
{
    static const float yaws[] = {-3.0f, -1.2f, 0.0f, 0.7f, 2.9f};
    static const float pitches[] = {-1.5f, -0.4f, 0.0f, 0.9f, 1.5f};

    for (size_t a = 0; a < TB_TEST_COUNT_OF(yaws); a++)
    {
        for (size_t b = 0; b < TB_TEST_COUNT_OF(pitches); b++)
        {
            tb_vec3 forward = {0};
            tb_vec3 right = {0};
            tb_vec3 up = {0};
            tb_first_person_basis(yaws[a], pitches[b], &forward, &right, &up);
            TB_TEST_CONTEXT("yaw %g, pitch %g", (double)yaws[a], (double)pitches[b]);
            TB_TEST_EXPECT_FLOAT_NEAR(tb_vec3_length(forward), 1.0, NEAR);
            TB_TEST_EXPECT_FLOAT_NEAR(tb_vec3_length(right), 1.0, NEAR);
            TB_TEST_EXPECT_FLOAT_NEAR(tb_vec3_dot(forward, right), 0.0, NEAR);
            TB_TEST_EXPECT_FLOAT_NEAR(tb_vec3_dot(forward, up), 0.0, NEAR);
            /* Right-handed: right cross up is backward. */
            expect_vec3(tb_vec3_cross(right, up), tb_vec3_negate(forward));
            TB_TEST_EXPECT_FLOAT_NEAR(right.y, 0.0, NEAR);
            TB_TEST_EXPECT_FLOAT_NEAR(forward.y, sinf(pitches[b]), NEAR);
        }
    }
}

TB_TEST(first_person, the_orientation_turns_the_camera_to_the_basis)
{
    const tb_quat orientation = tb_first_person_orientation(0.8f, -0.3f);
    tb_vec3 forward = {0};
    tb_vec3 right = {0};
    tb_vec3 up = {0};

    tb_first_person_basis(0.8f, -0.3f, &forward, &right, &up);
    /* A camera looks down -Z before its orientation turns it. */
    expect_vec3(tb_quat_rotate(orientation, TB_LITERAL(tb_vec3){0.0f, 0.0f, -1.0f}), forward);
    expect_vec3(tb_quat_rotate(orientation, TB_LITERAL(tb_vec3){1.0f, 0.0f, 0.0f}), right);
}

TB_TEST(first_person, pitch_stops_short_of_straight_up_and_down)
{
    TB_TEST_EXPECT_FLOAT(tb_first_person_clamp_pitch(3.0f), ==, TB_FIRST_PERSON_MOST_PITCH);
    TB_TEST_EXPECT_FLOAT(tb_first_person_clamp_pitch(-3.0f), ==, -TB_FIRST_PERSON_MOST_PITCH);
    TB_TEST_EXPECT_FLOAT(tb_first_person_clamp_pitch(0.25f), ==, 0.25f);
    TB_TEST_EXPECT(TB_FIRST_PERSON_MOST_PITCH < TB_PI * 0.5f);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_degrees(TB_FIRST_PERSON_MOST_PITCH), 89.0, 1e-3);
}

TB_TEST(first_person, the_mouse_turns_the_view_the_way_it_moves)
{
    tb_first_person player = tb_first_person_spawn(TB_LITERAL(tb_vec3){0}, 0.0f);

    /* To the right turns right: a negative yaw. */
    tb_first_person_look(&player, 100.0, 0.0, &plain_look);
    TB_TEST_EXPECT_FLOAT_NEAR(player.yaw, -100.0f * TB_FIRST_PERSON_LOOK_RADIANS, NEAR);
    /* Toward the player looks down. */
    tb_first_person_look(&player, 0.0, 50.0, &plain_look);
    TB_TEST_EXPECT_FLOAT_NEAR(player.pitch, -50.0f * TB_FIRST_PERSON_LOOK_RADIANS, NEAR);
}

TB_TEST(first_person, sensitivity_scales_and_inverting_flips_the_vertical)
{
    const tb_first_person_look_options inverted = {.sensitivity = 2.0f, .invert_y = true};
    tb_first_person player = tb_first_person_spawn(TB_LITERAL(tb_vec3){0}, 0.0f);

    tb_first_person_look(&player, 10.0, 10.0, &inverted);
    TB_TEST_EXPECT_FLOAT_NEAR(player.yaw, -20.0f * TB_FIRST_PERSON_LOOK_RADIANS, NEAR);
    TB_TEST_EXPECT_FLOAT_NEAR(player.pitch, 20.0f * TB_FIRST_PERSON_LOOK_RADIANS, NEAR);
}

/* The look follows the mouse's settings, read at each event, so that the
 * options menu's changes apply at once. */
TB_TEST(first_person, the_look_follows_the_mouse_settings)
{
    tb_settings *const settings = tb_settings_create();
    tb_engine_settings engine = TB_ZERO;

    tb_engine_settings_add(settings, NULL, &engine);
    TB_TEST_REQUIRE_UINT(tb_setting_set_number(engine.controls.mouse_sensitivity, 2.5), ==,
                         TB_SETTING_OK);
    TB_TEST_REQUIRE_UINT(tb_setting_set_boolean(engine.controls.mouse_invert_y, true), ==,
                         TB_SETTING_OK);
    const tb_first_person_look_options look = tb_first_person_look_from_settings(&engine);
    TB_TEST_EXPECT_FLOAT_NEAR(look.sensitivity, 2.5f, NEAR);
    TB_TEST_EXPECT(look.invert_y);
    tb_settings_destroy(settings);
}

TB_TEST(first_person, looking_far_holds_the_pitch_and_wraps_the_yaw)
{
    tb_first_person player = tb_first_person_spawn(TB_LITERAL(tb_vec3){0}, 0.0f);
    const double full_turn = (double)(TB_TAU / TB_FIRST_PERSON_LOOK_RADIANS);

    tb_first_person_look(&player, 0.0, -100000.0, &plain_look);
    TB_TEST_EXPECT_FLOAT(player.pitch, ==, TB_FIRST_PERSON_MOST_PITCH);
    tb_first_person_look(&player, 0.0, 200000.0, &plain_look);
    TB_TEST_EXPECT_FLOAT(player.pitch, ==, -TB_FIRST_PERSON_MOST_PITCH);
    /* A turn and a quarter to the left ends a quarter turn round, within a turn. */
    tb_first_person_look(&player, -full_turn * 1.25, 0.0, &plain_look);
    TB_TEST_EXPECT(player.yaw >= -TB_PI && player.yaw <= TB_PI);
    TB_TEST_EXPECT_FLOAT_NEAR(fabsf(player.yaw), TB_PI * 0.5f, 1e-3);
}

TB_TEST(first_person, the_field_of_view_is_horizontal_at_sixteen_by_nine)
{
    /* 90 degrees across a 16:9 view is about 58.7 degrees up and down. */
    TB_TEST_EXPECT_FLOAT_NEAR(tb_degrees(tb_first_person_vertical_fov(90.0f)), 58.7155, 1e-3);
    for (float degrees = 60.0f; degrees <= 120.0f; degrees += 15.0f)
    {
        const float vertical = tb_first_person_vertical_fov(degrees);
        TB_TEST_CONTEXT("%g degrees", (double)degrees);
        TB_TEST_EXPECT_FLOAT_NEAR(tanf(vertical * 0.5f) * 16.0f / 9.0f,
                                  tanf(tb_radians(degrees) * 0.5f), NEAR);
    }
}

TB_TEST(first_person, moving_follows_the_yaw_and_stays_level)
{
    tb_first_person_intent intent = {.move = {0.0f, 1.0f}};

    expect_vec3(tb_first_person_move_direction(0.0f, &intent),
                TB_LITERAL(tb_vec3){0.0f, 0.0f, -1.0f});
    expect_vec3(tb_first_person_move_direction(TB_PI * 0.5f, &intent),
                TB_LITERAL(tb_vec3){-1.0f, 0.0f, 0.0f});
    intent.move = TB_LITERAL(tb_vec2){1.0f, 0.0f};
    expect_vec3(tb_first_person_move_direction(0.0f, &intent),
                TB_LITERAL(tb_vec3){1.0f, 0.0f, 0.0f});
    expect_vec3(tb_first_person_move_direction(TB_PI * 0.5f, &intent),
                TB_LITERAL(tb_vec3){0.0f, 0.0f, -1.0f});
    intent.move = TB_LITERAL(tb_vec2){0.0f, -1.0f};
    expect_vec3(tb_first_person_move_direction(TB_PI, &intent),
                TB_LITERAL(tb_vec3){0.0f, 0.0f, -1.0f});
}

TB_TEST(first_person, moving_is_no_faster_whatever_is_held)
{
    const float half = sqrtf(0.5f);
    tb_first_person_intent intent = TB_ZERO;

    expect_vec3(tb_first_person_move_direction(0.3f, &intent), TB_LITERAL(tb_vec3){0});
    /* Forward and left, as WASD give them, then up too: one speed. */
    intent.move = TB_LITERAL(tb_vec2){-1.0f, 1.0f};
    expect_vec3(tb_first_person_move_direction(0.0f, &intent),
                TB_LITERAL(tb_vec3){-half, 0.0f, -half});
    intent.rise = 1.0f;
    TB_TEST_EXPECT_FLOAT_NEAR(tb_vec3_length(tb_first_person_move_direction(1.0f, &intent)), 1.0,
                              NEAR);
    intent.move = TB_LITERAL(tb_vec2){0};
    intent.rise = -1.0f;
    expect_vec3(tb_first_person_move_direction(0.0f, &intent),
                TB_LITERAL(tb_vec3){0.0f, -1.0f, 0.0f});
    /* A stick pushed half way flies at half the speed. */
    intent.rise = 0.0f;
    intent.move = TB_LITERAL(tb_vec2){0.0f, 0.5f};
    expect_vec3(tb_first_person_move_direction(0.0f, &intent),
                TB_LITERAL(tb_vec3){0.0f, 0.0f, -0.5f});
}

TB_TEST(first_person, a_tick_flies_at_the_speed_and_sprinting_is_faster)
{
    tb_first_person player = tb_first_person_spawn(TB_LITERAL(tb_vec3){0.0f, 1.0f, 0.0f}, 0.0f);

    player.pitch = -1.0f; /* looking down does not fly into the floor */
    player.intent.move = TB_LITERAL(tb_vec2){0.0f, 1.0f};
    tb_first_person_tick(&player, 0.5);
    expect_vec3(player.previous_position, TB_LITERAL(tb_vec3){0.0f, 1.0f, 0.0f});
    expect_vec3(player.position,
                TB_LITERAL(tb_vec3){0.0f, 1.0f, -0.5f * TB_FIRST_PERSON_FLY_SPEED});
    player.intent.sprint = true;
    tb_first_person_tick(&player, 0.5);
    expect_vec3(player.position, TB_LITERAL(tb_vec3){0.0f, 1.0f,
                                                     -0.5f * TB_FIRST_PERSON_FLY_SPEED *
                                                         (1.0f + TB_FIRST_PERSON_SPRINT_FACTOR)});
    /* Nothing held: the player stays, and so does where it is drawn. */
    tb_first_person_let_go(&player);
    tb_first_person_tick(&player, 0.5);
    expect_vec3(player.previous_position, player.position);
}

TB_TEST(first_person, frames_draw_between_the_last_two_ticks)
{
    tb_first_person player = tb_first_person_spawn(TB_LITERAL(tb_vec3){0}, 0.0f);

    player.intent.rise = 1.0f;
    tb_first_person_tick(&player, 1.0);
    expect_vec3(tb_first_person_eye(&player, 0.0), TB_LITERAL(tb_vec3){0});
    expect_vec3(tb_first_person_eye(&player, 0.25),
                TB_LITERAL(tb_vec3){0.0f, 0.25f * TB_FIRST_PERSON_FLY_SPEED, 0.0f});
    expect_vec3(tb_first_person_eye(&player, 1.0), player.position);
    /* Past either end, the ends. */
    expect_vec3(tb_first_person_eye(&player, 2.0), player.position);
    expect_vec3(tb_first_person_eye(&player, -1.0), TB_LITERAL(tb_vec3){0});
}

TB_TEST(first_person, a_stick_turns_the_view_at_its_rate)
{
    tb_first_person player = tb_first_person_spawn(TB_LITERAL(tb_vec3){0}, 0.0f);

    /* All the way right for a quarter of a second turns right by a quarter
     * of the rate; up looks up; the view does not move the player. */
    player.intent.look = TB_LITERAL(tb_vec2){1.0f, 0.0f};
    tb_first_person_tick(&player, 0.25);
    TB_TEST_EXPECT_FLOAT_NEAR(player.yaw, -0.25f * TB_FIRST_PERSON_STICK_RADIANS_PER_SECOND, NEAR);
    player.intent.look = TB_LITERAL(tb_vec2){0.0f, 0.5f};
    tb_first_person_tick(&player, 0.25);
    TB_TEST_EXPECT_FLOAT_NEAR(player.pitch, 0.125f * TB_FIRST_PERSON_STICK_RADIANS_PER_SECOND,
                              NEAR);
    expect_vec3(player.position, TB_LITERAL(tb_vec3){0});
    /* Held long enough, it stops short of straight up. */
    tb_first_person_tick(&player, 100.0);
    TB_TEST_EXPECT_FLOAT_NEAR(player.pitch, TB_FIRST_PERSON_MOST_PITCH, NEAR);
}

TB_TEST(first_person, keys_are_the_controls_not_the_players)
{
    tb_first_person player = tb_first_person_spawn(TB_LITERAL(tb_vec3){0}, 0.0f);
    tb_first_person_mouse request = TB_FIRST_PERSON_MOUSE_CAPTURE;

    /* Movement reaches the player as actions: its keys go on to the loop. */
    const tb_window_event w = key_event(TB_KEY_W, true);
    TB_TEST_EXPECT(!tb_first_person_event(&player, &w, &plain_look, &request));
    TB_TEST_EXPECT_INT(request, ==, TB_FIRST_PERSON_MOUSE_KEEP);
    TB_TEST_EXPECT_FLOAT(tb_vec2_length(player.intent.move), ==, 0.0f);
}

TB_TEST(first_person, escape_frees_the_mouse_and_only_then_quits)
{
    tb_first_person player = tb_first_person_spawn(TB_LITERAL(tb_vec3){0}, 0.0f);
    tb_first_person_mouse request = TB_FIRST_PERSON_MOUSE_KEEP;
    const tb_window_event escape = key_event(TB_KEY_ESCAPE, true);
    const tb_window_event escape_up = key_event(TB_KEY_ESCAPE, false);

    /* Looking, Escape frees the mouse, and the loop does not see it. */
    player.captured = true;
    TB_TEST_EXPECT(tb_first_person_event(&player, &escape, &plain_look, &request));
    TB_TEST_EXPECT_INT(request, ==, TB_FIRST_PERSON_MOUSE_RELEASE);
    TB_TEST_EXPECT(!tb_first_person_event(&player, &escape_up, &plain_look, &request));
    TB_TEST_EXPECT_INT(request, ==, TB_FIRST_PERSON_MOUSE_KEEP);
    /* Free, Escape is the loop's, which quits. */
    player.captured = false;
    TB_TEST_EXPECT(!tb_first_person_event(&player, &escape, &plain_look, &request));
    TB_TEST_EXPECT_INT(request, ==, TB_FIRST_PERSON_MOUSE_KEEP);
}

TB_TEST(first_person, a_left_click_captures_a_free_mouse)
{
    tb_first_person player = tb_first_person_spawn(TB_LITERAL(tb_vec3){0}, 0.0f);
    tb_first_person_mouse request = TB_FIRST_PERSON_MOUSE_KEEP;
    tb_window_event click = {.type = TB_WINDOW_EVENT_MOUSE_BUTTON_DOWN,
                             .button = TB_MOUSE_BUTTON_LEFT};

    TB_TEST_EXPECT(tb_first_person_event(&player, &click, &plain_look, &request));
    TB_TEST_EXPECT_INT(request, ==, TB_FIRST_PERSON_MOUSE_CAPTURE);
    /* Once captured, a click is left for firing, later. */
    player.captured = true;
    TB_TEST_EXPECT(!tb_first_person_event(&player, &click, &plain_look, &request));
    TB_TEST_EXPECT_INT(request, ==, TB_FIRST_PERSON_MOUSE_KEEP);
    player.captured = false;
    click.button = TB_MOUSE_BUTTON_RIGHT;
    TB_TEST_EXPECT(!tb_first_person_event(&player, &click, &plain_look, &request));
    TB_TEST_EXPECT_INT(request, ==, TB_FIRST_PERSON_MOUSE_KEEP);
}

TB_TEST(first_person, the_mouse_turns_the_view_only_while_captured)
{
    tb_first_person player = tb_first_person_spawn(TB_LITERAL(tb_vec3){0}, 0.0f);
    tb_first_person_mouse request = TB_FIRST_PERSON_MOUSE_KEEP;
    const tb_window_event motion = {
        .type = TB_WINDOW_EVENT_MOUSE_RELATIVE_MOTION, .delta_x = 10.0, .delta_y = -10.0};

    TB_TEST_EXPECT(!tb_first_person_event(&player, &motion, &plain_look, &request));
    TB_TEST_EXPECT_FLOAT(player.yaw, ==, 0.0f);
    player.captured = true;
    TB_TEST_EXPECT(tb_first_person_event(&player, &motion, &plain_look, &request));
    TB_TEST_EXPECT_FLOAT_NEAR(player.yaw, -10.0f * TB_FIRST_PERSON_LOOK_RADIANS, NEAR);
    TB_TEST_EXPECT_FLOAT_NEAR(player.pitch, 10.0f * TB_FIRST_PERSON_LOOK_RADIANS, NEAR);
}

TB_TEST(first_person, losing_the_focus_lets_go_of_every_key)
{
    tb_first_person player = tb_first_person_spawn(TB_LITERAL(tb_vec3){0}, 0.0f);
    tb_first_person_mouse request = TB_FIRST_PERSON_MOUSE_KEEP;
    const tb_window_event lost = {.type = TB_WINDOW_EVENT_FOCUS_LOST};

    player.intent.move = TB_LITERAL(tb_vec2){0.0f, 1.0f};
    player.intent.sprint = true;
    /* The loop sees it too, to pause. */
    TB_TEST_EXPECT(!tb_first_person_event(&player, &lost, &plain_look, &request));
    TB_TEST_EXPECT_FLOAT(tb_vec2_length(player.intent.move), ==, 0.0f);
    TB_TEST_EXPECT(!player.intent.sprint);
    TB_TEST_EXPECT_INT(request, ==, TB_FIRST_PERSON_MOUSE_KEEP);
}
