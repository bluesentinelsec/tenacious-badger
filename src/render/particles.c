/* An effect of particles: how they are born, move, change and die. Drawing them is
 * particle_draw.c's. */
#include "badger/particles.h"

#include "badger/assert.h"
#include "badger/rng.h"

#include <math.h>

/* What a particle has beside what is drawn. */
typedef struct tb_particle_life
{
    float age;
    float life;
    float size; /* when it was born */
    float spin;
    float turn; /* from 0 to 1: it is drawn where the part drawn is over it */
} tb_particle_life;

/* What each birth adds to the last's turn, less its whole: the golden ratio, by which any
 * number of births in a row are spread evenly, so that the part drawn is even too. */
#define TB_PARTICLES_TURN 0.61803399f

struct tb_particles
{
    tb_allocator allocator;
    tb_particle_effect effect;
    tb_rng rng;
    tb_particle *alive;      /* `effect.most` of them, `count` in use */
    tb_particle_life *lives; /* of each of `alive` */
    tb_particle *drawn; /* `effect.most` of them: those of `alive` that are, once some are not */
    size_t count;
    tb_vec3 position;
    tb_quat orientation;
    tb_vec3 last_position; /* at the end of the last update */
    bool placed;           /* once at least, so that `last_position` means something */
    bool emitting;
    float owed;    /* the part of a particle that the rate has yet to give */
    float turn;    /* the last born's */
    float moved;   /* seconds of updates since it was last drawn */
    float seconds; /* since it was made, by which the air's eddies change */
};

static bool tb_particles_is_range(float least, float most)
{
    return least >= 0.0f && most >= least;
}

tb_particles *tb_particles_create(const tb_particle_effect *effect, const tb_allocator *allocator)
{
    const tb_allocator from = tb_allocator_resolve(allocator);
    tb_particles *particles = NULL;

    TB_ASSERT(effect != NULL);
    TB_ASSERT_MSG(effect->most >= 1u, "an effect of a particle or more");
    TB_ASSERT_MSG(effect->rate >= 0.0f, "an effect's rate of 0 or more");
    TB_ASSERT_MSG(effect->life_least > 0.0f && effect->life_most >= effect->life_least,
                  "particles that live for a time");
    TB_ASSERT_MSG(tb_particles_is_range(effect->speed_least, effect->speed_most) &&
                      tb_particles_is_range(effect->size_least, effect->size_most),
                  "an effect's least speed and size of 0 or more, and not over its most");
    TB_ASSERT_MSG(effect->swirl <= 0.0f || effect->swirl_size > 0.0f, "eddies of a size");
    particles = (tb_particles *)tb_allocator_calloc(&from, 1, sizeof(*particles),
                                                    TB_ALIGN_OF(tb_particles));
    particles->allocator = from;
    particles->effect = *effect;
    particles->alive = (tb_particle *)tb_allocator_calloc(&from, effect->most, sizeof(tb_particle),
                                                          TB_ALIGN_OF(tb_particle));
    particles->lives = (tb_particle_life *)tb_allocator_calloc(
        &from, effect->most, sizeof(tb_particle_life), TB_ALIGN_OF(tb_particle_life));
    particles->orientation = tb_quat_identity();
    particles->emitting = true;
    tb_rng_seed(&particles->rng, effect->seed);
    return particles;
}

void tb_particles_destroy(tb_particles *particles)
{
    if (particles == NULL)
    {
        return;
    }
    const tb_allocator from = particles->allocator;
    const size_t most = particles->effect.most;
    tb_allocator_free_array(&from, particles->alive, most, sizeof(tb_particle),
                            TB_ALIGN_OF(tb_particle));
    if (particles->drawn != NULL)
    {
        tb_allocator_free_array(&from, particles->drawn, most, sizeof(tb_particle),
                                TB_ALIGN_OF(tb_particle));
    }
    tb_allocator_free_array(&from, particles->lives, most, sizeof(tb_particle_life),
                            TB_ALIGN_OF(tb_particle_life));
    tb_allocator_free(&from, particles, sizeof(*particles), TB_ALIGN_OF(tb_particles));
}

void tb_particles_place(tb_particles *particles, tb_vec3 position, tb_quat orientation)
{
    TB_ASSERT(particles != NULL);
    particles->position = position;
    particles->orientation = orientation;
    if (!particles->placed)
    {
        particles->last_position = position;
        particles->placed = true;
    }
}

void tb_particles_set_emitting(tb_particles *particles, bool emitting)
{
    TB_ASSERT(particles != NULL);
    particles->emitting = emitting;
}

static float tb_particles_between(tb_particles *particles, float least, float most)
{
    return least + (most - least) * tb_rng_float(&particles->rng);
}

/* A way out of the effect, evenly over the cap of a sphere that its spread cuts. */
static tb_vec3 tb_particles_way(tb_particles *particles)
{
    const float along = tb_particles_between(particles, cosf(particles->effect.spread), 1.0f);
    const float around = tb_particles_between(particles, 0.0f, 2.0f * TB_PI);
    const float out = sqrtf(fmaxf(1.0f - along * along, 0.0f));

    return tb_quat_rotate(particles->orientation,
                          TB_LITERAL(tb_vec3){out * cosf(around), along, out * sinf(around)});
}

/* What of a particle is a matter of its age. */
static void tb_particles_show(const tb_particle_effect *effect, const tb_particle_life *life,
                              tb_particle *shown)
{
    const float share = fminf(life->age / life->life, 1.0f);
    const size_t half = share < 0.5f ? 0 : 1;
    const float frames = (float)(effect->look.columns * effect->look.rows);

    shown->color =
        tb_vec4_lerp(effect->colors[half], effect->colors[half + 1u], share * 2.0f - (float)half);
    shown->size = life->size * (1.0f + (effect->grows - 1.0f) * share);
    if (effect->plays)
    {
        shown->frame = share * (frames - 1.0f);
    }
}

/* The air's velocity at a place: the wind, and eddies in a flow that gathers nowhere, so
 * that what drifts in it stays spread (the ABC flow, of Arnold, Beltrami and Childress). */
static tb_vec3 tb_particles_air(const tb_particles *particles, tb_vec3 at)
{
    const tb_particle_effect *const effect = &particles->effect;

    if (effect->swirl <= 0.0f)
    {
        return effect->wind;
    }
    const float scale = 2.0f * TB_PI / effect->swirl_size;
    /* The eddies drift, a third of the way across themselves each second. */
    const float drift = particles->seconds * 2.0f;
    const tb_vec3 place = {at.x * scale + drift, at.y * scale - drift, at.z * scale + drift * 0.7f};
    const tb_vec3 eddy = {sinf(place.z) + cosf(place.y), sinf(place.x) + cosf(place.z),
                          sinf(place.y) + cosf(place.x)};
    return tb_vec3_add(effect->wind, tb_vec3_scale(eddy, effect->swirl * 0.5f));
}

/* Move a particle on, and age it: false when its life is over. */
static bool tb_particles_step(const tb_particles *particles, size_t index, float seconds)
{
    const tb_particle_effect *const effect = &particles->effect;
    tb_particle *const one = &particles->alive[index];
    tb_particle_life *const life = &particles->lives[index];
    tb_vec3 velocity = one->velocity;

    life->age += seconds;
    if (life->age >= life->life)
    {
        return false;
    }
    if (effect->drag > 0.0f)
    {
        velocity = tb_vec3_lerp(velocity, tb_particles_air(particles, one->position),
                                1.0f - expf(-effect->drag * seconds));
    }
    velocity = tb_vec3_add(velocity, tb_vec3_scale(effect->pull, seconds));
    /* Half way between the velocities, which is exact for a steady pull. */
    one->position = tb_vec3_add(
        one->position, tb_vec3_scale(tb_vec3_add(one->velocity, velocity), seconds * 0.5f));
    one->velocity = velocity;
    one->turn += life->spin * seconds;
    tb_particles_show(effect, life, one);
    return true;
}

/* One more, born at a place, which has lived for `seconds` already. */
static void tb_particles_bear(tb_particles *particles, tb_vec3 position, float seconds)
{
    const tb_particle_effect *const effect = &particles->effect;
    const size_t index = particles->count;
    tb_particle *const born = &particles->alive[index];
    tb_particle_life *const life = &particles->lives[index];
    const tb_vec3 way = tb_particles_way(particles);
    tb_vec3 within = {0};

    within.x = tb_particles_between(particles, -effect->box.x, effect->box.x);
    within.y = tb_particles_between(particles, -effect->box.y, effect->box.y);
    within.z = tb_particles_between(particles, -effect->box.z, effect->box.z);
    *born = TB_LITERAL(tb_particle) TB_ZERO;
    *life = TB_LITERAL(tb_particle_life){0};
    particles->turn += TB_PARTICLES_TURN;
    particles->turn -= floorf(particles->turn);
    life->turn = particles->turn;
    born->position = tb_vec3_add(position, tb_quat_rotate(particles->orientation, within));
    born->velocity = tb_vec3_scale(
        way, tb_particles_between(particles, effect->speed_least, effect->speed_most));
    life->life = tb_particles_between(particles, effect->life_least, effect->life_most);
    life->size = tb_particles_between(particles, effect->size_least, effect->size_most);
    if (effect->spin > 0.0f)
    {
        born->turn = tb_particles_between(particles, 0.0f, 2.0f * TB_PI);
        life->spin = tb_particles_between(particles, -effect->spin, effect->spin);
    }
    if (!effect->plays)
    {
        born->frame = (float)tb_rng_below(&particles->rng,
                                          (uint64_t)effect->look.columns * effect->look.rows);
    }
    tb_particles_show(effect, life, born);
    if (tb_particles_step(particles, index, seconds))
    {
        particles->count++;
    }
}

size_t tb_particles_burst(tb_particles *particles, size_t count)
{
    TB_ASSERT(particles != NULL);
    const size_t room = particles->effect.most - particles->count;
    const size_t born = count < room ? count : room;
    for (size_t index = 0; index < born; index++)
    {
        tb_particles_bear(particles, particles->position, 0.0f);
    }
    return born;
}

/* Those the rate gives birth to in a time, each at its own moment of it. */
static void tb_particles_emit(tb_particles *particles, float seconds)
{
    const float rate = particles->effect.rate;
    float due = 0.0f;

    if (!particles->emitting || rate <= 0.0f)
    {
        return;
    }
    due = particles->owed + rate * seconds;
    for (float born = 1.0f; born <= due; born += 1.0f)
    {
        if (particles->count == particles->effect.most)
        {
            break;
        }
        const float ago = (due - born) / rate;
        const float share = seconds > 0.0f ? fminf(ago / seconds, 1.0f) : 0.0f;
        tb_particles_bear(particles,
                          tb_vec3_lerp(particles->position, particles->last_position, share), ago);
    }
    particles->owed = due - floorf(due);
}

void tb_particles_update(tb_particles *particles, float seconds)
{
    size_t index = 0;

    TB_ASSERT(particles != NULL);
    TB_ASSERT_MSG(seconds >= 0.0f, "particles move forward in time");
    while (index < particles->count)
    {
        if (tb_particles_step(particles, index, seconds))
        {
            index++;
            continue;
        }
        particles->count--;
        particles->alive[index] = particles->alive[particles->count];
        particles->lives[index] = particles->lives[particles->count];
    }
    tb_particles_emit(particles, seconds);
    particles->last_position = particles->position;
    particles->seconds += seconds;
    particles->moved += seconds;
}

/* Those of an effect that are drawn where only a part of them is: each is, or is not, for
 * all its life. */
static size_t tb_particles_thin(tb_particles *particles, float share)
{
    size_t count = 0;

    if (particles->drawn == NULL)
    {
        particles->drawn =
            (tb_particle *)tb_allocator_calloc(&particles->allocator, particles->effect.most,
                                               sizeof(tb_particle), TB_ALIGN_OF(tb_particle));
    }
    for (size_t index = 0; index < particles->count; index++)
    {
        if (particles->lives[index].turn < share)
        {
            particles->drawn[count] = particles->alive[index];
            count++;
        }
    }
    return count;
}

void tb_particles_draw(tb_particles *particles, tb_renderer *renderer)
{
    tb_renderer_quality quality = {0};

    TB_ASSERT(particles != NULL);
    tb_renderer_quality_of(renderer, &quality);
    tb_particle_look look = particles->effect.look;

    look.moved = particles->moved;
    particles->moved = 0.0f;
    if (quality.particle_share < 1.0f)
    {
        const size_t count = tb_particles_thin(particles, quality.particle_share);
        tb_renderer_draw_particles(renderer, &look, particles->drawn, count);
        return;
    }
    tb_renderer_draw_particles(renderer, &look, particles->alive, particles->count);
}

const tb_particle *tb_particles_alive(const tb_particles *particles, size_t *count)
{
    TB_ASSERT(particles != NULL && count != NULL);
    *count = particles->count;
    return particles->alive;
}
