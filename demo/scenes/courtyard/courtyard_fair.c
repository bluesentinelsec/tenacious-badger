/* Where everything of the courtyard's fair is. */
#include "courtyard_fair.h"

#include "badger/assert.h"

#include <math.h>

/* The strings: from the first to the last, how high at their ends, how far they
 * hang in the middle, and half their length. */
#define STRING_FIRST -3.6f
#define STRING_APART 1.35f
#define STRING_HEIGHT 3.7f
#define STRING_SAG 0.9f
#define STRING_HALF 8.4f

/* The rings: the innermost's radius, between two, and how far a visitor walks in
 * a second. A ring is less deep than it is wide, as the yard is. */
#define RING_INNER 3.1f
#define RING_APART 1.6f
#define RING_DEPTH 0.62f
#define RING_MIDDLE -1.0f
#define RING_SPEED 1.15f

#define HILL_FRONT -10.2f
#define HILL_SIZE 2.05f
#define HILL_STEP 1.0f
#define HILL_LOWEST 2.4f

#define GLASS_LEFT -7.0f
#define GLASS_APART 2.0f
#define GLASS_FRONT 3.25f

/* A number from 0 to 1 that an index always gives, near to no other's. */
static float fair_scatter(size_t index)
{
    const float spread = sinf((float)index * 12.9898f + 4.1f) * 43758.547f;
    return spread - floorf(spread);
}

tb_vec3 fair_lantern(size_t index, double seconds)
{
    const size_t string = index / FAIR_STRING_LANTERNS;
    const size_t along = index % FAIR_STRING_LANTERNS;
    const float across = 2.0f * ((float)along + 0.5f) / (float)FAIR_STRING_LANTERNS - 1.0f;
    const float sway =
        0.12f * sinf((float)fmod(seconds, 1000.0 * (double)TB_PI) * 1.2f + (float)string * 1.7f);
    const float hang = 1.0f - across * across;

    TB_ASSERT(index < FAIR_LANTERNS);
    return TB_LITERAL(tb_vec3){across * STRING_HALF, STRING_HEIGHT - STRING_SAG * hang,
                               STRING_FIRST + STRING_APART * (float)string + sway * hang};
}

fair_place fair_visitor(size_t index, double seconds)
{
    const size_t ring = index % FAIR_RINGS;
    const size_t on_ring = FAIR_VISITORS / FAIR_RINGS;
    const float radius = RING_INNER + RING_APART * (float)ring;
    const float way = ring % 2u == 0u ? 1.0f : -1.0f;
    const float around = (float)(index / FAIR_RINGS) + 0.5f * fair_scatter(index);
    const double walked = fmod(seconds * (double)(RING_SPEED / radius), 2.0 * (double)TB_PI);
    const float angle = way * ((float)walked + around * 2.0f * TB_PI / (float)on_ring);

    TB_ASSERT(index < FAIR_VISITORS);
    return TB_LITERAL(fair_place){
        .position = {radius * cosf(angle), 0.0f, RING_MIDDLE - radius * RING_DEPTH * sinf(angle)},
        .turn = angle + (way > 0.0f ? TB_PI : 0.0f)};
}

fair_place fair_hill(size_t index)
{
    const size_t row = index / FAIR_HILL_COLUMNS;
    const size_t column = index % FAIR_HILL_COLUMNS;
    const float middle = 0.5f * (float)(FAIR_HILL_COLUMNS - 1);

    TB_ASSERT(index < FAIR_HILLS);
    return TB_LITERAL(fair_place){
        .position = {((float)column - middle) * HILL_SIZE,
                     HILL_LOWEST + HILL_STEP * (float)row + 0.4f * fair_scatter(index),
                     HILL_FRONT - HILL_SIZE * (float)row},
        .turn = fair_scatter(index + FAIR_HILLS) * 2.0f * TB_PI};
}

fair_place fair_glass(size_t index)
{
    TB_ASSERT(index < FAIR_GLASS);
    return TB_LITERAL(fair_place){
        .position = {GLASS_LEFT + GLASS_APART * (float)index, 0.0f, GLASS_FRONT},
        .turn = 0.5f * (fair_scatter(index) - 0.5f)};
}
