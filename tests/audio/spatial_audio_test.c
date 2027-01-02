/* Where a sound is heard: each rule by numbers worked out from the geometry, and the facade that
 * keeps its sounds where their sources are. */
#include "badger/spatial_audio.h"
#include "badger/test.h"

#include <math.h>

static const float HALF_POWER = 0.70710678f;

static tb_mixer_place place_at(float x, float y, float z)
{
    const tb_spatial_listener listener = TB_SPATIAL_LISTENER_INIT;
    tb_spatial_source source = TB_SPATIAL_SOURCE_INIT;
    source.curve = TB_SPATIAL_NONE;
    source.position = TB_LITERAL(tb_vec3){x, y, z};
    return tb_spatial_place(&listener, &source, 2);
}

TB_TEST(spatial_audio, a_sound_is_heard_on_the_side_it_is_on)
{
    const tb_mixer_place front = place_at(0.0f, 0.0f, -5.0f);
    const tb_mixer_place back = place_at(0.0f, 0.0f, 5.0f);
    const tb_mixer_place left = place_at(-5.0f, 0.0f, 0.0f);
    const tb_mixer_place right = place_at(5.0f, 0.0f, 0.0f);
    const tb_mixer_place above = place_at(0.0f, 5.0f, 0.0f);
    TB_TEST_EXPECT_FLOAT_NEAR(front.left, HALF_POWER, 1e-6);
    TB_TEST_EXPECT_FLOAT_NEAR(front.right, HALF_POWER, 1e-6);
    TB_TEST_EXPECT_FLOAT_NEAR(back.left, back.right, 1e-6);
    TB_TEST_EXPECT_FLOAT_NEAR(above.left, above.right, 1e-6);
    TB_TEST_EXPECT_FLOAT_NEAR(left.left, 1.0f, 1e-6);
    TB_TEST_EXPECT_FLOAT_NEAR(left.right, 0.0f, 1e-6);
    TB_TEST_EXPECT_FLOAT_NEAR(right.left, 0.0f, 1e-6);
    TB_TEST_EXPECT_FLOAT_NEAR(right.right, 1.0f, 1e-6);
    /* All the way round it has the same power. */
    for (int step = 0; step < 32; step++)
    {
        const float angle = (float)step * TB_PI / 16.0f;
        const tb_mixer_place place = place_at(sinf(angle) * 9.0f, 0.0f, cosf(angle) * 9.0f);
        TB_TEST_EXPECT_FLOAT_NEAR(place.left * place.left + place.right * place.right, 1.0f, 1e-5);
    }
}

TB_TEST(spatial_audio, a_listener_that_turns_hears_the_world_turn)
{
    tb_spatial_listener listener = TB_SPATIAL_LISTENER_INIT;
    tb_spatial_source source = TB_SPATIAL_SOURCE_INIT;
    source.curve = TB_SPATIAL_NONE;
    source.position = TB_LITERAL(tb_vec3){13.0f, 2.0f, -3.0f};
    listener.position = TB_LITERAL(tb_vec3){3.0f, 2.0f, -3.0f};
    listener.forward = TB_LITERAL(tb_vec3){4.0f, 0.0f, 0.0f}; /* Straight at it, at any length. */
    TB_TEST_EXPECT_FLOAT_NEAR(tb_spatial_place(&listener, &source, 2).left, HALF_POWER, 1e-6);
    listener.forward = TB_LITERAL(tb_vec3){0.0f, 0.0f, 1.0f};
    TB_TEST_EXPECT_FLOAT_NEAR(tb_spatial_place(&listener, &source, 2).left, 1.0f, 1e-6);
    /* Standing on its head, its sides are the other way round. */
    listener.up = TB_LITERAL(tb_vec3){0.0f, -1.0f, 0.0f};
    TB_TEST_EXPECT_FLOAT_NEAR(tb_spatial_place(&listener, &source, 2).right, 1.0f, 1e-6);
    source.sidedness = 0.0f;
    TB_TEST_EXPECT_FLOAT_NEAR(tb_spatial_place(&listener, &source, 2).left, HALF_POWER, 1e-6);
    source.sidedness = 1.0f;
    TB_TEST_EXPECT_FLOAT(tb_spatial_place(&listener, &source, 1).left, ==, 1.0f);
}

/* A sound that is walked through goes from one side to the other, and does not jump. */
TB_TEST(spatial_audio, a_sound_that_is_passed_does_not_jump)
{
    tb_mixer_place last = place_at(-2.0f, 0.0f, 0.0f);
    for (int step = -199; step <= 200; step++)
    {
        const tb_mixer_place next = place_at((float)step * 0.01f, 0.0f, 0.0f);
        TB_TEST_EXPECT_FLOAT(fabsf(next.left - last.left), <, 0.01f);
        TB_TEST_EXPECT_FLOAT(fabsf(next.right - last.right), <, 0.01f);
        last = next;
    }
    const tb_mixer_place here = place_at(0.0f, 0.0f, 0.0f);
    TB_TEST_EXPECT_FLOAT_NEAR(here.left, HALF_POWER, 1e-6);
}

static float stairs(void *context, float distance)
{
    return distance < *(const float *)context ? 0.5f : 7.0f;
}

TB_TEST(spatial_audio, every_curve_goes_from_full_to_nothing)
{
    tb_spatial_source source = TB_SPATIAL_SOURCE_INIT;
    float edge = 4.0f;
    source.near_distance = 2.0f;
    source.far_distance = 10.0f;
    for (int curve = TB_SPATIAL_INVERSE; curve <= TB_SPATIAL_NONE; curve++)
    {
        float last = 1.0f;
        source.curve = (tb_spatial_curve)curve;
        TB_TEST_CONTEXT("curve %d", curve);
        TB_TEST_EXPECT_FLOAT(tb_spatial_attenuation(&source, 0.0f), ==, 1.0f);
        TB_TEST_EXPECT_FLOAT(tb_spatial_attenuation(&source, 2.0f), ==, 1.0f);
        for (float distance = 2.0f; distance < 10.0f; distance += 0.1f)
        {
            const float gain = tb_spatial_attenuation(&source, distance);
            TB_TEST_EXPECT_FLOAT(gain, <=, last);
            last = gain;
        }
        TB_TEST_EXPECT_FLOAT(tb_spatial_attenuation(&source, 10.0f), ==, 0.0f);
    }
    source.curve = TB_SPATIAL_INVERSE;
    TB_TEST_EXPECT_FLOAT_NEAR(tb_spatial_attenuation(&source, 4.0f), 0.375f, 1e-6);
    source.curve = TB_SPATIAL_LINEAR;
    TB_TEST_EXPECT_FLOAT_NEAR(tb_spatial_attenuation(&source, 4.0f), 0.75f, 1e-6);
    source.curve = TB_SPATIAL_SQUARE;
    TB_TEST_EXPECT_FLOAT_NEAR(tb_spatial_attenuation(&source, 4.0f), 0.5625f, 1e-6);
    source.attenuation = stairs;
    source.context = &edge;
    TB_TEST_EXPECT_FLOAT(tb_spatial_attenuation(&source, 3.0f), ==, 0.5f);
    TB_TEST_EXPECT_FLOAT(tb_spatial_attenuation(&source, 30.0f), ==, 1.0f);
}

TB_TEST(spatial_audio, movement_bends_the_pitch_as_in_air)
{
    tb_spatial_listener listener = TB_SPATIAL_LISTENER_INIT;
    tb_spatial_source source = TB_SPATIAL_SOURCE_INIT;
    source.position = TB_LITERAL(tb_vec3){0.0f, 0.0f, -10.0f};
    source.velocity = TB_LITERAL(tb_vec3){0.0f, 0.0f, 34.3f}; /* A tenth of sound's, nearer. */
    TB_TEST_EXPECT_FLOAT_NEAR(tb_spatial_place(&listener, &source, 2).pitch, 1.0f / 0.9f, 1e-5);
    source.velocity = TB_LITERAL(tb_vec3){0.0f, 0.0f, -34.3f};
    TB_TEST_EXPECT_FLOAT_NEAR(tb_spatial_place(&listener, &source, 2).pitch, 1.0f / 1.1f, 1e-5);
    source.velocity = TB_LITERAL(tb_vec3){34.3f, 0.0f, 0.0f}; /* Across, neither. */
    TB_TEST_EXPECT_FLOAT_NEAR(tb_spatial_place(&listener, &source, 2).pitch, 1.0f, 1e-6);
    listener.velocity = TB_LITERAL(tb_vec3){0.0f, 0.0f, -34.3f};
    TB_TEST_EXPECT_FLOAT_NEAR(tb_spatial_place(&listener, &source, 2).pitch, 1.1f, 1e-5);
    source.doppler = 0.0f;
    TB_TEST_EXPECT_FLOAT(tb_spatial_place(&listener, &source, 2).pitch, ==, 1.0f);
    /* Faster than sound it still has a pitch that a mixer takes. */
    source.doppler = 1.0f;
    source.velocity = TB_LITERAL(tb_vec3){0.0f, 0.0f, 5000.0f};
    listener.velocity = TB_LITERAL(tb_vec3){0.0f, 0.0f, -5000.0f};
    TB_TEST_EXPECT_FLOAT(tb_spatial_place(&listener, &source, 2).pitch, ==, 16.0f);
}

TB_TEST(spatial_audio, what_cannot_be_placed_is_told)
{
    const tb_spatial_source good = TB_SPATIAL_SOURCE_INIT;
    const tb_spatial_listener hears = TB_SPATIAL_LISTENER_INIT;
    tb_spatial_source source = good;
    tb_spatial_listener listener = hears;
    TB_TEST_EXPECT(tb_spatial_source_valid(&source));
    source.near_distance = 0.0f;
    TB_TEST_EXPECT(!tb_spatial_source_valid(&source));
    source = good;
    source.far_distance = 1.0f;
    TB_TEST_EXPECT(!tb_spatial_source_valid(&source));
    source = good;
    source.position.y = NAN;
    TB_TEST_EXPECT(!tb_spatial_source_valid(&source));
    source = good;
    source.doppler = -1.0f;
    TB_TEST_EXPECT(!tb_spatial_source_valid(&source));
    source = good;
    source.sidedness = 2.0f;
    TB_TEST_EXPECT(!tb_spatial_source_valid(&source));
    TB_TEST_EXPECT(tb_spatial_listener_valid(&listener));
    listener.up = TB_LITERAL(tb_vec3){0.0f, 0.0f, 2.0f};
    TB_TEST_EXPECT(!tb_spatial_listener_valid(&listener));
    listener = hears;
    listener.forward = TB_LITERAL(tb_vec3){0.0f, 0.0f, 0.0f};
    TB_TEST_EXPECT(!tb_spatial_listener_valid(&listener));
}
