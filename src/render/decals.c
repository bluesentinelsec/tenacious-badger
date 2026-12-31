/* Marks on a scene: a ring of decals, the oldest first, each with the time it has left.
 * Drawing them is decal_draw.c's. */
#include "badger/decals.h"

#include "badger/assert.h"

#include <math.h>

/* Of a mark's time, the part at its end over which it fades. */
#define TB_DECALS_FADE 0.25f
/* The normal of a floor or a ceiling is within this much of the world's up. */
#define TB_DECAL_LEVEL 0.99f

typedef struct tb_decal_mark
{
    tb_decal decal;
    float seconds; /* it stays for; 0 for good */
    float age;
} tb_decal_mark;

struct tb_decals
{
    tb_allocator allocator;
    tb_decal_mark *marks; /* `most` of them, a ring */
    size_t most;
    size_t first; /* the oldest */
    size_t count;
};

tb_mat4 tb_decal_on(tb_vec3 position, tb_vec3 normal, float turn, tb_vec3 size)
{
    const bool level = fabsf(normal.y) > TB_DECAL_LEVEL;
    const tb_vec3 above = level ? TB_LITERAL(tb_vec3){0, 0, -1} : TB_LITERAL(tb_vec3){0, 1, 0};
    const tb_vec3 right = tb_vec3_normalize(tb_vec3_cross(above, normal));
    const tb_vec3 up = tb_vec3_cross(normal, right);
    const float c = cosf(turn);
    const float s = sinf(turn);
    const tb_vec3 x =
        tb_vec3_scale(tb_vec3_add(tb_vec3_scale(right, c), tb_vec3_scale(up, s)), size.x);
    const tb_vec3 y =
        tb_vec3_scale(tb_vec3_sub(tb_vec3_scale(up, c), tb_vec3_scale(right, s)), size.y);
    const tb_vec3 z = tb_vec3_scale(normal, size.z);

    return TB_LITERAL(tb_mat4){.columns = {{x.x, x.y, x.z, 0.0f},
                                           {y.x, y.y, y.z, 0.0f},
                                           {z.x, z.y, z.z, 0.0f},
                                           {position.x, position.y, position.z, 1.0f}}};
}

tb_decals *tb_decals_create(size_t most, const tb_allocator *allocator)
{
    const tb_allocator from = tb_allocator_resolve(allocator);
    tb_decals *decals = NULL;

    TB_ASSERT_MSG(most >= 1, "room for a mark or more");
    decals = TB_ALLOCATOR_NEW(&from, tb_decals);
    decals->allocator = from;
    decals->marks = TB_ALLOCATOR_NEW_ARRAY(&from, tb_decal_mark, most);
    decals->most = most;
    return decals;
}

void tb_decals_destroy(tb_decals *decals)
{
    if (decals == NULL)
    {
        return;
    }
    const tb_allocator from = decals->allocator;
    tb_allocator_free_array(&from, decals->marks, decals->most, sizeof(tb_decal_mark),
                            TB_ALIGN_OF(tb_decal_mark));
    tb_allocator_free(&from, decals, sizeof(*decals), TB_ALIGN_OF(tb_decals));
}

static tb_decal_mark *tb_decals_mark(const tb_decals *decals, size_t index)
{
    return &decals->marks[(decals->first + index) % decals->most];
}

void tb_decals_add(tb_decals *decals, const tb_decal *decal, float seconds)
{
    TB_ASSERT(decals != NULL && decal != NULL && decal->material != NULL);
    TB_ASSERT_MSG(seconds >= 0.0f, "a mark that stays for a time");
    if (decals->count == decals->most)
    {
        decals->first = (decals->first + 1u) % decals->most;
        decals->count--;
    }
    *tb_decals_mark(decals, decals->count) =
        TB_LITERAL(tb_decal_mark){.decal = *decal, .seconds = seconds};
    decals->count++;
}

void tb_decals_update(tb_decals *decals, float seconds)
{
    size_t kept = 0;

    TB_ASSERT(decals != NULL);
    TB_ASSERT_MSG(seconds >= 0.0f, "marks move forward in time");
    for (size_t index = 0; index < decals->count; index++)
    {
        tb_decal_mark mark = *tb_decals_mark(decals, index);

        mark.age += seconds;
        if (mark.seconds > 0.0f && mark.age >= mark.seconds)
        {
            continue;
        }
        *tb_decals_mark(decals, kept) = mark;
        kept++;
    }
    decals->count = kept;
}

void tb_decals_clear(tb_decals *decals)
{
    TB_ASSERT(decals != NULL);
    decals->count = 0;
}

size_t tb_decals_count(const tb_decals *decals)
{
    TB_ASSERT(decals != NULL);
    return decals->count;
}

tb_decal tb_decals_at(const tb_decals *decals, size_t index)
{
    TB_ASSERT(decals != NULL);
    TB_ASSERT_MSG(index < decals->count, "a mark that there is");
    const tb_decal_mark *const mark = tb_decals_mark(decals, index);
    tb_decal decal = mark->decal;

    if (mark->seconds > 0.0f)
    {
        const float left = (mark->seconds - mark->age) / (mark->seconds * TB_DECALS_FADE);
        decal.opacity *= fminf(left, 1.0f);
    }
    return decal;
}

void tb_decals_draw(const tb_decals *decals, tb_renderer *renderer)
{
    TB_ASSERT(decals != NULL);
    for (size_t index = 0; index < decals->count; index++)
    {
        const tb_decal decal = tb_decals_at(decals, index);
        tb_renderer_draw_decal(renderer, &decal);
    }
}
