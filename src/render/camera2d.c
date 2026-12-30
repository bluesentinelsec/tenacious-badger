/* The 2D camera of badger/camera2d.h: a value, the views and points made
 * from it, and the helpers a game moves it with. */
#include "badger/camera2d.h"

#include "badger/assert.h"
#include "badger/rng.h"

#include <math.h>

/* What spreads a shake's steps over the seeds of its generator. */
#define TB_CAMERA2D_SHAKE_STEP 0x9e3779b97f4a7c15u

static float tb_camera2d_zoom(const tb_camera2d *camera)
{
    TB_ASSERT(camera != NULL);
    TB_ASSERT_MSG(camera->zoom >= 0.0f && isfinite(camera->zoom), "a zoom of more than 0, or 0");
    return camera->zoom > 0.0f ? camera->zoom : 1.0f;
}

/* The point of the screen where the camera's position is shown. */
static tb_vec2 tb_camera2d_center(const tb_camera2d *camera)
{
    const tb_vec2 center = {camera->viewport.x + camera->viewport.width * 0.5f + camera->offset.x,
                            camera->viewport.y + camera->viewport.height * 0.5f + camera->offset.y};

    return center;
}

/* A vector turned clockwise on a screen whose y points down. */
static tb_vec2 tb_camera2d_turn(tb_vec2 vector, float radians)
{
    if (radians == 0.0f)
    {
        return vector;
    }
    const float cosine = cosf(radians);
    const float sine = sinf(radians);
    const tb_vec2 turned = {vector.x * cosine - vector.y * sine,
                            vector.x * sine + vector.y * cosine};

    return turned;
}

tb_vec2 tb_camera2d_to_screen(const tb_camera2d *camera, tb_vec2 world)
{
    const float zoom = tb_camera2d_zoom(camera);
    const tb_vec2 from_camera = tb_vec2_scale(tb_vec2_sub(world, camera->position), zoom);

    return tb_vec2_add(tb_camera2d_center(camera),
                       tb_camera2d_turn(from_camera, -camera->rotation));
}

tb_vec2 tb_camera2d_to_world(const tb_camera2d *camera, tb_vec2 screen)
{
    const float zoom = tb_camera2d_zoom(camera);
    const tb_vec2 from_center = tb_vec2_sub(screen, tb_camera2d_center(camera));

    return tb_vec2_add(camera->position,
                       tb_vec2_scale(tb_camera2d_turn(from_center, camera->rotation), 1.0f / zoom));
}

/* The viewport's pixels in a base view, cut to the base's own clip. A
 * viewport that the clip leaves nothing of is a pixel off the target, since
 * a clip of no size means the whole of it. */
static tb_rhi_rect tb_camera2d_clip(const tb_camera2d *camera, const tb_canvas_view *base)
{
    const tb_vec2 top_left =
        tb_canvas_view_to_pixels(base, TB_LITERAL(tb_vec2){camera->viewport.x, camera->viewport.y});
    const tb_vec2 bottom_right = tb_canvas_view_to_pixels(
        base, TB_LITERAL(tb_vec2){camera->viewport.x + camera->viewport.width,
                                  camera->viewport.y + camera->viewport.height});
    float left = floorf(top_left.x);
    float top = floorf(top_left.y);
    float right = ceilf(bottom_right.x);
    float bottom = ceilf(bottom_right.y);

    if (base->clip.width > 0 && base->clip.height > 0)
    {
        left = fmaxf(left, (float)base->clip.x);
        top = fmaxf(top, (float)base->clip.y);
        right = fminf(right, (float)base->clip.x + (float)base->clip.width);
        bottom = fminf(bottom, (float)base->clip.y + (float)base->clip.height);
    }
    if (!(right > left) || !(bottom > top))
    {
        return TB_LITERAL(tb_rhi_rect){-1, -1, 1, 1};
    }
    return TB_LITERAL(tb_rhi_rect){(int32_t)left, (int32_t)top, (uint32_t)(right - left),
                                   (uint32_t)(bottom - top)};
}

tb_canvas_view tb_camera2d_view(const tb_camera2d *camera, const tb_canvas_view *base)
{
    const float zoom = tb_camera2d_zoom(camera);

    TB_ASSERT(base != NULL && base->scale > 0.0f);
    /* The world's origin on the screen: the camera's position, back from
     * the viewport's middle. */
    const tb_vec2 origin =
        tb_vec2_sub(tb_camera2d_center(camera), tb_vec2_scale(camera->position, zoom));
    tb_canvas_view view = *base;

    view.origin = tb_canvas_view_to_pixels(base, origin);
    view.scale = base->scale * zoom;
    view.stretch = tb_vec2_scale(base->stretch, zoom);
    if (camera->viewport.width > 0.0f && camera->viewport.height > 0.0f)
    {
        view.clip = tb_camera2d_clip(camera, base);
    }
    return view;
}

tb_canvas_sprite tb_camera2d_sprite(const tb_camera2d *camera, const tb_canvas_sprite *sprite)
{
    const float zoom = tb_camera2d_zoom(camera);

    TB_ASSERT(sprite != NULL);
    tb_canvas_sprite shown = *sprite;
    tb_vec2 size = sprite->size;

    if (size.x == 0.0f && size.y == 0.0f)
    {
        /* As the canvas reads a size of zero: the source's texels, or the
         * image's, or the one texel of a sprite with no image. */
        uint32_t width = 1;
        uint32_t height = 1;

        if (sprite->source.width > 0 && sprite->source.height > 0)
        {
            width = sprite->source.width;
            height = sprite->source.height;
        }
        else if (sprite->image != NULL)
        {
            tb_image_size(sprite->image, &width, &height);
        }
        size = TB_LITERAL(tb_vec2){(float)width, (float)height};
    }
    shown.position = tb_camera2d_to_screen(camera, sprite->position);
    shown.size = tb_vec2_scale(size, zoom);
    shown.rotation = sprite->rotation - camera->rotation;
    return shown;
}

tb_canvas_rect tb_camera2d_bounds(const tb_camera2d *camera)
{
    const float zoom = tb_camera2d_zoom(camera);
    const float half_width = camera->viewport.width * 0.5f / zoom;
    const float half_height = camera->viewport.height * 0.5f / zoom;
    const float cosine = fabsf(cosf(camera->rotation));
    const float sine = fabsf(sinf(camera->rotation));
    const float across = cosine * half_width + sine * half_height;
    const float down = sine * half_width + cosine * half_height;
    const tb_vec2 middle = tb_camera2d_to_world(
        camera, TB_LITERAL(tb_vec2){camera->viewport.x + camera->viewport.width * 0.5f,
                                    camera->viewport.y + camera->viewport.height * 0.5f});
    const tb_canvas_rect bounds = {middle.x - across, middle.y - down, across * 2.0f, down * 2.0f};

    return bounds;
}

/* ---------------------------------------------------------------------------
 * What a game does with a camera.
 * ------------------------------------------------------------------------- */

/* Where a camera goes along one axis: the nearest place that has the
 * target within half a dead zone of it. */
static float tb_camera2d_goal(float position, float target, float dead_zone)
{
    const float half = dead_zone * 0.5f;

    if (target > position + half)
    {
        return target - half;
    }
    if (target < position - half)
    {
        return target + half;
    }
    return position;
}

void tb_camera2d_follow(tb_camera2d *camera, tb_vec2 target, const tb_camera2d_follow_desc *desc,
                        double seconds)
{
    const tb_camera2d_follow_desc none = TB_ZERO;
    const tb_camera2d_follow_desc *const how = desc != NULL ? desc : &none;

    TB_ASSERT(camera != NULL);
    TB_ASSERT_MSG(how->dead_zone.x >= 0.0f && how->dead_zone.y >= 0.0f && how->half_life >= 0.0,
                  "a dead zone and a half life of 0 or more");
    const tb_vec2 goal = {tb_camera2d_goal(camera->position.x, target.x, how->dead_zone.x),
                          tb_camera2d_goal(camera->position.y, target.y, how->dead_zone.y)};

    if (!(how->half_life > 0.0))
    {
        camera->position = goal;
        return;
    }
    if (!(seconds > 0.0))
    {
        return;
    }
    /* What is left of the distance halves every half life, so two steps
     * leave what one step of their sum does. */
    const float left = (float)pow(0.5, seconds / how->half_life);
    camera->position.x = goal.x + (camera->position.x - goal.x) * left;
    camera->position.y = goal.y + (camera->position.y - goal.y) * left;
}

/* A position kept so that a span shown around it stays inside a level's. */
static float tb_camera2d_clamp_axis(float position, float shown, float low, float length)
{
    if (length <= shown)
    {
        return low + length * 0.5f;
    }
    return tb_clamp(position, low + shown * 0.5f, low + length - shown * 0.5f);
}

void tb_camera2d_clamp(tb_camera2d *camera, tb_canvas_rect bounds)
{
    const float zoom = tb_camera2d_zoom(camera);

    TB_ASSERT_MSG(bounds.width >= 0.0f && bounds.height >= 0.0f, "bounds of a size of 0 or more");
    camera->position.x = tb_camera2d_clamp_axis(camera->position.x, camera->viewport.width / zoom,
                                                bounds.x, bounds.width);
    camera->position.y = tb_camera2d_clamp_axis(camera->position.y, camera->viewport.height / zoom,
                                                bounds.y, bounds.height);
}

tb_camera2d tb_camera2d_snapped(const tb_camera2d *camera, float pixels_per_unit)
{
    const float zoom = tb_camera2d_zoom(camera);

    TB_ASSERT_MSG(pixels_per_unit > 0.0f && isfinite(pixels_per_unit),
                  "pixels a unit: more than 0");
    /* The world's origin lands on the pixel nearest where it was: every
     * whole unit of the world is then a whole pixel from it. */
    const float pixels_per_world_unit = zoom * pixels_per_unit;
    const tb_vec2 center = tb_camera2d_center(camera);
    const tb_vec2 center_pixels = tb_vec2_scale(center, pixels_per_unit);
    tb_camera2d snapped = *camera;

    snapped.position.x =
        (center_pixels.x - roundf(center_pixels.x - camera->position.x * pixels_per_world_unit)) /
        pixels_per_world_unit;
    snapped.position.y =
        (center_pixels.y - roundf(center_pixels.y - camera->position.y * pixels_per_world_unit)) /
        pixels_per_world_unit;
    return snapped;
}

void tb_camera2d_shake_start(tb_camera2d_shake *shake, uint64_t seed, float amplitude,
                             double seconds)
{
    TB_ASSERT(shake != NULL);
    TB_ASSERT_MSG(amplitude >= 0.0f && isfinite(amplitude), "an amplitude of 0 or more");
    *shake = TB_LITERAL(tb_camera2d_shake){
        .seed = seed, .amplitude = amplitude, .seconds = seconds > 0.0 ? seconds : 0.0};
}

void tb_camera2d_shake_advance(tb_camera2d_shake *shake, double seconds)
{
    TB_ASSERT(shake != NULL);
    if (seconds > 0.0)
    {
        shake->elapsed += seconds;
    }
}

bool tb_camera2d_shake_active(const tb_camera2d_shake *shake)
{
    TB_ASSERT(shake != NULL);
    return shake->seconds > 0.0 && shake->elapsed < shake->seconds;
}

/* The direction a shake has at one of its steps: each axis from -1 to 1,
 * drawn from the seed and the step alone. */
static tb_vec2 tb_camera2d_shake_direction(uint64_t seed, uint64_t step)
{
    tb_rng rng = {0};
    tb_vec2 direction = {0};

    tb_rng_seed(&rng, seed + step * TB_CAMERA2D_SHAKE_STEP);
    direction.x = tb_rng_float(&rng) * 2.0f - 1.0f;
    direction.y = tb_rng_float(&rng) * 2.0f - 1.0f;
    return direction;
}

tb_vec2 tb_camera2d_shake_offset(const tb_camera2d_shake *shake)
{
    if (!tb_camera2d_shake_active(shake))
    {
        return TB_LITERAL(tb_vec2){0};
    }
    const double frequency =
        shake->frequency > 0.0f ? (double)shake->frequency : (double)TB_CAMERA2D_SHAKE_FREQUENCY;
    const double steps = shake->elapsed * frequency;
    const double whole = floor(steps);
    const float share = (float)(steps - whole);
    const uint64_t step = (uint64_t)whole;
    /* From one direction to the next, eased, so that the camera glides
     * between them however often it is asked. */
    const tb_vec2 from = tb_camera2d_shake_direction(shake->seed, step);
    const tb_vec2 to = tb_camera2d_shake_direction(shake->seed, step + 1);
    const tb_vec2 direction = tb_vec2_lerp(from, to, tb_smoothstep(0.0f, 1.0f, share));
    /* It dies away faster than time passes, as a blow does. */
    const float left = (float)(1.0 - shake->elapsed / shake->seconds);

    return tb_vec2_scale(direction, shake->amplitude * left * left);
}
