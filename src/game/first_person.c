/* The first-person controller: the view's arithmetic, the mouse, and
 * flying. */
#include "badger/first_person.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

/* The aspect `graphics.field_of_view` is given at: 16:9. */
#define TB_FIRST_PERSON_FOV_ASPECT (16.0f / 9.0f)

static const tb_vec3 tb_first_person_up = {0.0f, 1.0f, 0.0f};
static const tb_vec3 tb_first_person_across = {1.0f, 0.0f, 0.0f};
static const tb_vec3 tb_first_person_ahead = {0.0f, 0.0f, -1.0f};

tb_first_person_look_options tb_first_person_look_from_settings(const tb_engine_settings *engine)
{
    return TB_LITERAL(tb_first_person_look_options){
        .sensitivity = (float)tb_setting_number(engine->controls.mouse_sensitivity),
        .invert_y = tb_setting_boolean(engine->controls.mouse_invert_y)};
}

tb_first_person tb_first_person_spawn(tb_vec3 position, float yaw)
{
    tb_first_person player = TB_ZERO;

    player.position = position;
    player.previous_position = position;
    player.yaw = tb_wrap_angle(yaw);
    return player;
}

float tb_first_person_clamp_pitch(float pitch)
{
    return tb_clamp(pitch, -TB_FIRST_PERSON_MOST_PITCH, TB_FIRST_PERSON_MOST_PITCH);
}

tb_quat tb_first_person_orientation(float yaw, float pitch)
{
    const tb_quat turn = tb_quat_from_axis_angle(tb_first_person_up, yaw);
    const tb_quat tilt = tb_quat_from_axis_angle(tb_first_person_across, pitch);

    return tb_quat_normalize(tb_quat_mul(turn, tilt));
}

void tb_first_person_basis(float yaw, float pitch, tb_vec3 *forward, tb_vec3 *right, tb_vec3 *up)
{
    const tb_quat orientation = tb_first_person_orientation(yaw, pitch);

    *forward = tb_quat_rotate(orientation, tb_first_person_ahead);
    *right = tb_quat_rotate(orientation, tb_first_person_across);
    *up = tb_quat_rotate(orientation, tb_first_person_up);
}

float tb_first_person_vertical_fov(float horizontal_degrees)
{
    const float half_width = tanf(tb_radians(horizontal_degrees) * 0.5f);

    return 2.0f * atanf(half_width / TB_FIRST_PERSON_FOV_ASPECT);
}

tb_vec3 tb_first_person_move_direction(float yaw, const tb_first_person_intent *intent)
{
    /* Level forward and right for the yaw alone: (0, 0, -1) and (1, 0, 0)
     * turned about +Y. */
    const tb_vec3 forward = {-sinf(yaw), 0.0f, -cosf(yaw)};
    const tb_vec3 right = {cosf(yaw), 0.0f, -sinf(yaw)};
    tb_vec3 move = tb_vec3_scale(forward, intent->move.y);

    move = tb_vec3_add(move, tb_vec3_scale(right, intent->move.x));
    move.y += intent->rise;
    /* Keys held together, forward and left and up, are no faster than one. */
    if (tb_vec3_length(move) > 1.0f)
    {
        move = tb_vec3_normalize(move);
    }
    return move;
}

void tb_first_person_look(tb_first_person *player, double delta_x, double delta_y,
                          const tb_first_person_look_options *options)
{
    const float step = TB_FIRST_PERSON_LOOK_RADIANS * options->sensitivity;
    const float vertical = options->invert_y ? -1.0f : 1.0f;

    /* The mouse to the right turns right, a negative yaw; toward the player
     * looks down, a negative pitch, unless inverted. */
    player->yaw = tb_wrap_angle(player->yaw - (float)delta_x * step);
    player->pitch = tb_first_person_clamp_pitch(player->pitch - (float)delta_y * step * vertical);
}

void tb_first_person_let_go(tb_first_person *player)
{
    player->intent = TB_LITERAL(tb_first_person_intent) TB_ZERO;
}

bool tb_first_person_event(tb_first_person *player, const tb_window_event *event,
                           const tb_first_person_look_options *options,
                           tb_first_person_mouse *request)
{
    const tb_window_event_type type = event->type;

    *request = TB_FIRST_PERSON_MOUSE_KEEP;
    if (type == TB_WINDOW_EVENT_KEY_DOWN && event->key == TB_KEY_ESCAPE && player->captured)
    {
        *request = TB_FIRST_PERSON_MOUSE_RELEASE;
        return true;
    }
    if (type == TB_WINDOW_EVENT_MOUSE_BUTTON_DOWN && event->button == TB_MOUSE_BUTTON_LEFT &&
        !player->captured)
    {
        *request = TB_FIRST_PERSON_MOUSE_CAPTURE;
        return true;
    }
    if (type == TB_WINDOW_EVENT_MOUSE_RELATIVE_MOTION && player->captured)
    {
        tb_first_person_look(player, event->delta_x, event->delta_y, options);
        return true;
    }
    if (type == TB_WINDOW_EVENT_FOCUS_LOST)
    {
        tb_first_person_let_go(player);
    }
    return false;
}

void tb_first_person_tick(tb_first_person *player, double seconds)
{
    const tb_first_person_intent *const intent = &player->intent;
    const float turn = TB_FIRST_PERSON_STICK_RADIANS_PER_SECOND * (float)seconds;
    float speed = TB_FIRST_PERSON_FLY_SPEED;

    /* A stick to the right turns right, a negative yaw; up looks up. Its
     * sensitivity and inverting are the input's settings modifier's. */
    player->yaw = tb_wrap_angle(player->yaw - intent->look.x * turn);
    player->pitch = tb_first_person_clamp_pitch(player->pitch + intent->look.y * turn);
    const tb_vec3 direction = tb_first_person_move_direction(player->yaw, intent);
    if (intent->sprint)
    {
        speed *= TB_FIRST_PERSON_SPRINT_FACTOR;
    }
    player->previous_position = player->position;
    player->position =
        tb_vec3_add(player->position, tb_vec3_scale(direction, speed * (float)seconds));
}

tb_vec3 tb_first_person_eye(const tb_first_person *player, double alpha)
{
    const float between = tb_clamp((float)alpha, 0.0f, 1.0f);

    return tb_vec3_lerp(player->previous_position, player->position, between);
}
