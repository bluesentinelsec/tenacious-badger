/* The courtyard's fire: a brazier's flames, sparks and smoke, the light they give, and the
 * dust that hangs in the yard's air. */
#include "courtyard.h"

#include "badger/bitmap.h"
#include "badger/light.h"
#include "badger/memory.h"
#include "badger/particles.h"

#include <math.h>

/* Where the brazier's coals are. */
#define FIRE_X (-4.6f)
#define FIRE_Y 0.78f
#define FIRE_Z 2.7f

/* The yard's clock moves the effects by steps no longer than this, so that a slow frame
 * looks as a fast one does; and what they have done before the scene is first seen. */
#define FIRE_STEP (1.0f / 30.0f)
#define FIRE_UNDER_WAY 8.0f
/* The most of the clock's time that is caught up with; the rest is let go. */
#define FIRE_MOST_BEHIND 0.25

typedef enum fire_effect
{
    FIRE_DUST,
    FIRE_SMOKE,
    FIRE_FLAMES,
    FIRE_SPARKS,
    FIRE_EFFECT_COUNT
} fire_effect;

struct courtyard_fire
{
    tb_renderer *renderer;
    tb_texture *puffs;
    tb_texture *bursts;
    tb_particles *effects[FIRE_EFFECT_COUNT];
    tb_light_id light;
    double seconds; /* the yard's time that the effects are at */
};

static tb_texture *fire_load(tb_host_context *context, const char *path)
{
    tb_bitmap *bitmap = NULL;
    tb_bitmap *rgba = NULL;
    tb_bitmap_info info = {0};
    tb_bitmap_error error = {0};
    tb_texture *texture = NULL;

    if (tb_bitmap_load(tb_host_context_files(context), path, NULL, NULL, &bitmap, &error) !=
        TB_BITMAP_OK)
    {
        tb_host_context_log(context, "%s", error.message);
        return NULL;
    }
    rgba = tb_bitmap_convert(bitmap, TB_BITMAP_RGBA8, NULL);
    tb_bitmap_info_of(rgba, &info);
    texture = tb_texture_create(
        tb_host_context_renderer(context),
        &(tb_texture_desc){.width = info.width, .height = info.height, .name = path},
        tb_bitmap_const_pixels(rgba), info.size);
    tb_bitmap_destroy(rgba);
    tb_bitmap_destroy(bitmap);
    return texture;
}

static void fire_advance(courtyard_fire *fire, float seconds)
{
    for (float left = seconds; left > 0.0f; left -= FIRE_STEP)
    {
        for (int effect = 0; effect < FIRE_EFFECT_COUNT; effect++)
        {
            tb_particles_update(fire->effects[effect], fminf(left, FIRE_STEP));
        }
    }
}

courtyard_fire *courtyard_fire_create(tb_host_context *context)
{
    const tb_vec3 coals = {FIRE_X, FIRE_Y, FIRE_Z};
    tb_particle_effect dust = TB_PARTICLE_DUST_INIT;
    tb_particle_effect smoke = TB_PARTICLE_SMOKE_INIT;
    tb_particle_effect flames = TB_PARTICLE_FIRE_INIT;
    tb_particle_effect sparks = TB_PARTICLE_SPARKS_INIT;
    courtyard_fire *const fire = tb_calloc(1, sizeof(*fire));

    fire->renderer = tb_host_context_renderer(context);
    fire->puffs = fire_load(context, "courtyard/smoke.png");
    fire->bursts = fire_load(context, "courtyard/fire.png");
    if (fire->puffs == NULL || fire->bursts == NULL)
    {
        courtyard_fire_destroy(fire);
        return NULL;
    }
    dust.box = (tb_vec3){8.0f, 2.0f, 6.0f};
    smoke.look.texture = fire->puffs;
    smoke.look.columns = 2;
    smoke.look.rows = 2;
    smoke.wind = (tb_vec3){0.35f, 0.0f, -0.15f};
    flames.look.texture = fire->bursts;
    flames.look.columns = 2;
    fire->effects[FIRE_DUST] = tb_particles_create(&dust, NULL);
    fire->effects[FIRE_SMOKE] = tb_particles_create(&smoke, NULL);
    fire->effects[FIRE_FLAMES] = tb_particles_create(&flames, NULL);
    fire->effects[FIRE_SPARKS] = tb_particles_create(&sparks, NULL);
    tb_particles_place(fire->effects[FIRE_DUST], (tb_vec3){0.0f, 2.1f, 0.0f}, tb_quat_identity());
    tb_particles_place(fire->effects[FIRE_SMOKE], tb_vec3_add(coals, (tb_vec3){0.0f, 0.7f, 0.0f}),
                       tb_quat_identity());
    tb_particles_place(fire->effects[FIRE_FLAMES], coals, tb_quat_identity());
    tb_particles_place(fire->effects[FIRE_SPARKS], coals, tb_quat_identity());
    fire_advance(fire, FIRE_UNDER_WAY);
    return fire;
}

void courtyard_fire_destroy(courtyard_fire *fire)
{
    if (fire == NULL)
    {
        return;
    }
    tb_renderer_remove_light(fire->renderer, fire->light);
    for (int effect = 0; effect < FIRE_EFFECT_COUNT; effect++)
    {
        tb_particles_destroy(fire->effects[effect]);
    }
    tb_texture_destroy(fire->renderer, fire->puffs);
    tb_texture_destroy(fire->renderer, fire->bursts);
    tb_free(fire);
}

tb_vec3 courtyard_fire_place(void)
{
    return (tb_vec3){FIRE_X, FIRE_Y, FIRE_Z};
}

void courtyard_fire_update(courtyard_fire *fire, double seconds, bool burning)
{
    const double behind = seconds - fire->seconds;
    const float t = (float)fmod(seconds, 1000.0);
    tb_light light = TB_LIGHT_INIT;

    fire->seconds = seconds;
    if (!burning)
    {
        tb_renderer_remove_light(fire->renderer, fire->light);
        fire->light = (tb_light_id){0};
        return;
    }
    if (behind > 0.0)
    {
        fire_advance(fire, (float)fmin(behind, FIRE_MOST_BEHIND));
    }
    light.position =
        (tb_vec3){FIRE_X + 0.03f * sinf(t * 7.3f), FIRE_Y + 0.55f, FIRE_Z + 0.03f * sinf(t * 8.9f)};
    light.color = (tb_vec3){1.0f, 0.45f, 0.14f};
    light.intensity = 3.0f + 0.4f * sinf(t * 11.0f) + 0.3f * sinf(t * 17.3f);
    light.range = 9.0f;
    light.source_radius = 0.15f;
    if (!tb_renderer_set_light(fire->renderer, fire->light, &light))
    {
        fire->light = tb_renderer_add_light(fire->renderer, &light);
    }
}

void courtyard_fire_draw(courtyard_fire *fire)
{
    for (int effect = 0; effect < FIRE_EFFECT_COUNT; effect++)
    {
        tb_particles_draw(fire->effects[effect], fire->renderer);
    }
}
