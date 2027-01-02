#include "badger/spatial_audio.h"

#include "badger/assert.h"

#include <math.h>

/* How near to the speed of sound anything moves, as far as its pitch goes: at the speed itself it
 * would have none. */
#define MOST_MACH 0.9f

static bool is_finite(tb_vec3 value)
{
    return isfinite(value.x) && isfinite(value.y) && isfinite(value.z);
}

static float clamp(float value, float least, float most)
{
    return fminf(fmaxf(value, least), most);
}

bool tb_spatial_source_valid(const tb_spatial_source *source)
{
    TB_ASSERT(source != NULL);
    return is_finite(source->position) && is_finite(source->velocity) &&
           isfinite(source->near_distance) && source->near_distance > 0.0f &&
           isfinite(source->far_distance) && source->far_distance > source->near_distance &&
           (unsigned)source->curve <= TB_SPATIAL_NONE && source->doppler >= 0.0f &&
           isfinite(source->doppler) && source->sidedness >= 0.0f && source->sidedness <= 1.0f;
}

bool tb_spatial_listener_valid(const tb_spatial_listener *listener)
{
    TB_ASSERT(listener != NULL);
    const tb_vec3 side =
        tb_vec3_cross(tb_vec3_normalize(listener->forward), tb_vec3_normalize(listener->up));
    return is_finite(listener->position) && is_finite(listener->velocity) &&
           is_finite(listener->forward) && is_finite(listener->up) &&
           tb_vec3_length_squared(side) > 1e-6f;
}

float tb_spatial_attenuation(const tb_spatial_source *source, float distance)
{
    TB_ASSERT(source != NULL);
    TB_ASSERT(distance >= 0.0f);
    const float from = source->near_distance;
    const float to = source->far_distance;
    if (source->attenuation != NULL)
    {
        const float own = source->attenuation(source->context, distance);
        return isfinite(own) ? clamp(own, 0.0f, 1.0f) : 0.0f;
    }
    if (distance <= from)
    {
        return 1.0f;
    }
    if (distance >= to)
    {
        return 0.0f;
    }
    const float line = (to - distance) / (to - from);
    float gain = 1.0f;
    switch (source->curve)
    {
    case TB_SPATIAL_INVERSE:
        gain = (from / distance - from / to) / (1.0f - from / to);
        break;
    case TB_SPATIAL_LINEAR:
        gain = line;
        break;
    case TB_SPATIAL_SQUARE:
        gain = line * line;
        break;
    case TB_SPATIAL_NONE:
        break;
    }
    return clamp(gain, 0.0f, 1.0f);
}

/* What movement along the line between the two makes of a pitch. */
static float bend(const tb_spatial_listener *listener, const tb_spatial_source *source,
                  tb_vec3 toward)
{
    const float most = TB_SPATIAL_SPEED_OF_SOUND * MOST_MACH;
    const float nearing =
        clamp(tb_vec3_dot(listener->velocity, toward) * source->doppler, -most, most);
    const float leaving =
        clamp(tb_vec3_dot(source->velocity, toward) * source->doppler, -most, most);
    return clamp((TB_SPATIAL_SPEED_OF_SOUND + nearing) / (TB_SPATIAL_SPEED_OF_SOUND + leaving),
                 1.0f / 16.0f, 16.0f);
}

tb_mixer_place tb_spatial_place(const tb_spatial_listener *listener,
                                const tb_spatial_source *source, uint32_t channels)
{
    TB_ASSERT(listener != NULL);
    TB_ASSERT(source != NULL);
    TB_ASSERT(tb_spatial_listener_valid(listener));
    TB_ASSERT(tb_spatial_source_valid(source));
    const tb_vec3 offset = tb_vec3_sub(source->position, listener->position);
    const float distance = tb_vec3_length(offset);
    const tb_vec3 toward = tb_vec3_normalize(offset);
    const float gain = tb_spatial_attenuation(source, distance);
    const float pitch = bend(listener, source, toward);
    if (channels < 2)
    {
        return TB_LITERAL(tb_mixer_place){gain, gain, pitch};
    }
    const tb_vec3 right = tb_vec3_normalize(
        tb_vec3_cross(tb_vec3_normalize(listener->forward), tb_vec3_normalize(listener->up)));
    const float nearness = fminf(distance / source->near_distance, 1.0f);
    const float side =
        clamp(tb_vec3_dot(toward, right) * nearness * source->sidedness, -1.0f, 1.0f);
    const float angle = (side + 1.0f) * (TB_PI / 4.0f);
    return TB_LITERAL(tb_mixer_place){clamp(gain * cosf(angle), 0.0f, 1.0f),
                                      clamp(gain * sinf(angle), 0.0f, 1.0f), pitch};
}
