/* The courtyard's marks: scorched stone about the brazier, puddles, plaster chipped off the
 * walls, and the wet footprints of those who walk round, which dry behind them. */
#include "courtyard.h"

#include "badger/decals.h"
#include "badger/material.h"
#include "badger/memory.h"

#include <math.h>

/* How far apart the walkers' steps are, to each side of their way, and how large a shoe is. */
#define STEP_LENGTH 0.42f
#define STEP_ASIDE 0.09f
#define STEP_SHOE 0.34f
#define STEP_SECONDS ((double)(STEP_LENGTH / COURTYARD_WALK_SPEED))
/* How long a footprint takes to dry, and how many there are at once. */
#define STEP_DRIES 7.0f
#define STEP_MOST 128u

/* The sheet's four pictures: across, then down. */
typedef enum mark_picture
{
    MARK_SCORCH,
    MARK_PUDDLE,
    MARK_SHOE,
    MARK_CHIPS,
    MARK_PICTURE_COUNT
} mark_picture;

/* One that is always there. */
typedef struct yard_mark
{
    mark_picture picture;
    tb_vec3 place;
    tb_vec3 normal;
    float turn;
    tb_vec3 size;
    float opacity;
} yard_mark;

static const yard_mark yard_marks[] = {
    {MARK_SCORCH, {-4.6f, 0.0f, 2.7f}, {0, 1, 0}, 0.0f, {3.0f, 3.0f, 0.5f}, 0.95f},
    {MARK_PUDDLE, {-2.7f, 0.0f, 1.1f}, {0, 1, 0}, 0.3f, {2.6f, 2.2f, 0.1f}, 0.92f},
    {MARK_PUDDLE, {0.9f, 0.0f, 1.5f}, {0, 1, 0}, 2.4f, {3.0f, 2.0f, 0.1f}, 0.92f},
    {MARK_PUDDLE, {3.2f, 0.0f, -1.9f}, {0, 1, 0}, 4.0f, {2.2f, 2.4f, 0.1f}, 0.92f},
    {MARK_CHIPS, {-9.0f, 2.6f, 0.9f}, {1, 0, 0}, 0.4f, {2.4f, 2.4f, 0.3f}, 1.0f},
    {MARK_CHIPS, {9.0f, 3.1f, 1.7f}, {-1, 0, 0}, 2.0f, {2.0f, 2.0f, 0.3f}, 1.0f},
    {MARK_CHIPS, {5.4f, 1.6f, -8.0f}, {0, 0, 1}, 1.1f, {2.2f, 2.2f, 0.3f}, 1.0f}};

struct courtyard_marks
{
    tb_renderer *renderer;
    tb_texture *pictures;
    tb_texture *normals;
    tb_material *materials[MARK_PICTURE_COUNT];
    tb_decals *steps;
    double seconds; /* the yard's time that the footprints are at */
};

courtyard_marks *courtyard_marks_create(tb_host_context *context)
{
    static const float roughness[MARK_PICTURE_COUNT] = {0.95f, 0.04f, 0.25f, 0.9f};
    courtyard_marks *const marks = (courtyard_marks *)tb_calloc(1, sizeof(*marks));

    marks->renderer = tb_host_context_renderer(context);
    marks->pictures = courtyard_load_texture(context, "courtyard/marks.png", TB_TEXTURE_COLOR);
    marks->normals =
        courtyard_load_texture(context, "courtyard/marks_normal.png", TB_TEXTURE_NORMAL);
    if (marks->pictures == NULL || marks->normals == NULL)
    {
        courtyard_marks_destroy(marks);
        return NULL;
    }
    for (int picture = 0; picture < MARK_PICTURE_COUNT; picture++)
    {
        tb_material_desc desc = TB_MATERIAL_DESC_INIT;

        desc.base_color = marks->pictures;
        desc.normal = marks->normals;
        desc.roughness = roughness[picture];
        desc.uv_scale = TB_LITERAL(tb_vec2){0.5f, 0.5f};
        desc.uv_offset =
            TB_LITERAL(tb_vec2){0.5f * (float)(picture % 2), 0.5f * (float)(picture / 2)};
        desc.name = "courtyard mark";
        marks->materials[picture] = tb_material_create(marks->renderer, &desc);
    }
    marks->steps = tb_decals_create(STEP_MOST, NULL);
    /* Those who walk have been walking for as long as a print lasts. */
    marks->seconds = -(double)STEP_DRIES;
    return marks;
}

void courtyard_marks_destroy(courtyard_marks *marks)
{
    if (marks == NULL)
    {
        return;
    }
    tb_decals_destroy(marks->steps);
    for (int picture = 0; picture < MARK_PICTURE_COUNT; picture++)
    {
        tb_material_destroy(marks->renderer, marks->materials[picture]);
    }
    tb_texture_destroy(marks->renderer, marks->pictures);
    tb_texture_destroy(marks->renderer, marks->normals);
    tb_free(marks);
}

/* The print of one walker's step, by its number since the yard's time began. */
static void marks_add_step(courtyard_marks *marks, int walker, double step)
{
    const double at = step * STEP_SECONDS;
    const tb_vec3 place = courtyard_walker_place(walker, at);
    const tb_vec3 way =
        tb_vec3_normalize(tb_vec3_sub(courtyard_walker_place(walker, at + STEP_SECONDS), place));
    const float side = fmod(fabs(step), 2.0) < 1.0 ? STEP_ASIDE : -STEP_ASIDE;
    const tb_vec3 foot = {place.x - way.z * side, 0.0f, place.z + way.x * side};
    tb_decal print = TB_DECAL_INIT;

    print.material = marks->materials[MARK_SHOE];
    print.opacity = 0.75f;
    print.transform = tb_decal_on(foot, TB_LITERAL(tb_vec3){0, 1, 0}, atan2f(-way.x, -way.z),
                                  TB_LITERAL(tb_vec3){STEP_SHOE, STEP_SHOE, 0.1f});
    tb_decals_add(marks->steps, &print, STEP_DRIES);
}

void courtyard_marks_update(courtyard_marks *marks, double seconds)
{
    double from = marks->seconds;

    if (seconds < from || seconds - from > (double)STEP_DRIES)
    {
        tb_decals_clear(marks->steps);
        from = seconds - (double)STEP_DRIES;
    }
    for (double step = floor(from / STEP_SECONDS) + 1.0; step * STEP_SECONDS <= seconds;
         step += 1.0)
    {
        const double at = step * STEP_SECONDS;

        tb_decals_update(marks->steps, (float)fmax(at - from, 0.0));
        from = at;
        for (int walker = 0; walker < COURTYARD_WALKERS; walker++)
        {
            marks_add_step(marks, walker, step);
        }
    }
    tb_decals_update(marks->steps, (float)fmax(seconds - from, 0.0));
    marks->seconds = seconds;
}

void courtyard_marks_draw(const courtyard_marks *marks)
{
    for (size_t index = 0; index < sizeof(yard_marks) / sizeof(yard_marks[0]); index++)
    {
        const yard_mark *const mark = &yard_marks[index];
        tb_decal decal = TB_DECAL_INIT;

        decal.material = marks->materials[mark->picture];
        decal.opacity = mark->opacity;
        decal.transform = tb_decal_on(mark->place, mark->normal, mark->turn, mark->size);
        tb_renderer_draw_decal(marks->renderer, &decal);
    }
    tb_decals_draw(marks->steps, marks->renderer);
}
