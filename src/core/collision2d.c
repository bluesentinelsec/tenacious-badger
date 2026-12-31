/* The shapes of badger/collision2d.h: overlap and contact of any two, rays
 * against each, and a box swept against a box.
 *
 * Every shape is a core of points with a radius around it: a box is four
 * points, a circle one, a capsule two, a polygon its corners. Two shapes
 * overlap when their cores are no farther apart than their radii, so one
 * routine serves every pair: the cores' separation along their faces'
 * normals when the cores overlap, and the distance between their nearest
 * features when they do not. */
#include "badger/collision2d.h"

#include "badger/assert.h"

#include <float.h>
#include <math.h>

/* The corners of a box's core. */
#define TB_COLLISION2D_BOX_POINTS 4u

/* A shape as points and a radius. */
typedef struct tb_collision2d_core
{
    tb_vec2 storage[TB_COLLISION2D_BOX_POINTS]; /* The points of a box, a circle and a capsule. */
    const tb_vec2 *points;
    size_t count;
    float radius;
    /* 1 when (edge.y, -edge.x) points out of a polygon's edge, -1 when in. */
    float winding;
    bool is_box; /* Its faces are the axes', whatever its size. */
} tb_collision2d_core;

static bool tb_collision2d_finite(tb_vec2 value)
{
    return isfinite(value.x) && isfinite(value.y);
}

static float tb_collision2d_cross(tb_vec2 a, tb_vec2 b)
{
    return a.x * b.y - a.y * b.x;
}

static bool tb_collision2d_box_valid(tb_aabb2d box)
{
    return tb_collision2d_finite(box.minimum) && tb_collision2d_finite(box.maximum) &&
           box.minimum.x <= box.maximum.x && box.minimum.y <= box.maximum.y;
}

/* ---------------------------------------------------------------------------
 * Boxes and shapes.
 * ------------------------------------------------------------------------- */

tb_aabb2d tb_aabb2d_from_rect(float x, float y, float width, float height)
{
    TB_ASSERT_MSG(width >= 0.0f && height >= 0.0f, "a size of 0 or more");
    const tb_aabb2d box = {.minimum = {x, y}, .maximum = {x + width, y + height}};

    return box;
}

tb_aabb2d tb_aabb2d_from_center(tb_vec2 center, tb_vec2 half_size)
{
    TB_ASSERT_MSG(half_size.x >= 0.0f && half_size.y >= 0.0f, "a size of 0 or more");
    const tb_aabb2d box = {.minimum = tb_vec2_sub(center, half_size),
                           .maximum = tb_vec2_add(center, half_size)};

    return box;
}

tb_aabb2d tb_aabb2d_translate(tb_aabb2d box, tb_vec2 by)
{
    const tb_aabb2d moved = {.minimum = tb_vec2_add(box.minimum, by),
                             .maximum = tb_vec2_add(box.maximum, by)};

    return moved;
}

tb_aabb2d tb_aabb2d_union(tb_aabb2d a, tb_aabb2d b)
{
    const tb_aabb2d both = {.minimum = tb_vec2_min(a.minimum, b.minimum),
                            .maximum = tb_vec2_max(a.maximum, b.maximum)};

    return both;
}

bool tb_aabb2d_contains_point(tb_aabb2d box, tb_vec2 point)
{
    return point.x >= box.minimum.x && point.x <= box.maximum.x && point.y >= box.minimum.y &&
           point.y <= box.maximum.y;
}

bool tb_aabb2d_overlaps(tb_aabb2d a, tb_aabb2d b)
{
    return a.minimum.x <= b.maximum.x && a.maximum.x >= b.minimum.x && a.minimum.y <= b.maximum.y &&
           a.maximum.y >= b.minimum.y;
}

tb_shape2d tb_shape2d_box(tb_aabb2d box)
{
    TB_ASSERT_MSG(tb_collision2d_box_valid(box), "a finite box, its minimum at most its maximum");
    tb_shape2d shape = {.type = TB_SHAPE2D_BOX};

    shape.as.box = box;
    return shape;
}

tb_shape2d tb_shape2d_circle(tb_vec2 center, float radius)
{
    TB_ASSERT_MSG(tb_collision2d_finite(center) && radius >= 0.0f && isfinite(radius),
                  "a finite circle of a radius of 0 or more");
    tb_shape2d shape = {.type = TB_SHAPE2D_CIRCLE};

    shape.as.circle = TB_LITERAL(tb_circle2d){center, radius};
    return shape;
}

tb_shape2d tb_shape2d_capsule(tb_vec2 a, tb_vec2 b, float radius)
{
    TB_ASSERT_MSG(tb_collision2d_finite(a) && tb_collision2d_finite(b) && radius >= 0.0f &&
                      isfinite(radius),
                  "a finite capsule of a radius of 0 or more");
    tb_shape2d shape = {.type = TB_SHAPE2D_CAPSULE};

    shape.as.capsule = TB_LITERAL(tb_capsule2d){a, b, radius};
    return shape;
}

tb_shape2d tb_shape2d_polygon(const tb_vec2 *points, size_t count)
{
    TB_ASSERT_MSG(points != NULL && count >= 3, "a polygon of three corners or more");
    tb_shape2d shape = {.type = TB_SHAPE2D_POLYGON};

    shape.as.polygon = TB_LITERAL(tb_polygon2d){points, count};
    return shape;
}

bool tb_polygon2d_is_convex(const tb_vec2 *points, size_t count)
{
    float turn = 0.0f;

    if (points == NULL || count < 3)
    {
        return false;
    }
    /* Every corner lies on one side of every edge, or on it; a star whose
     * edges cross turns one way all around and still fails this. */
    for (size_t edge = 0; edge < count; edge++)
    {
        const tb_vec2 from = points[edge];
        const tb_vec2 along = tb_vec2_sub(points[(edge + 1) % count], from);

        for (size_t corner = 0; corner < count; corner++)
        {
            const float side = tb_collision2d_cross(along, tb_vec2_sub(points[corner], from));

            if (!isfinite(side) || (side > 0.0f && turn < 0.0f) || (side < 0.0f && turn > 0.0f))
            {
                return false;
            }
            if (turn == 0.0f)
            {
                turn = side;
            }
        }
    }
    return turn != 0.0f;
}

/* ---------------------------------------------------------------------------
 * Cores.
 * ------------------------------------------------------------------------- */

static float tb_collision2d_winding_of(const tb_vec2 *points, size_t count)
{
    float area = 0.0f;

    for (size_t index = 0; index < count; index++)
    {
        area += tb_collision2d_cross(points[index], points[(index + 1) % count]);
    }
    return area < 0.0f ? -1.0f : 1.0f;
}

/* The core of a shape, in `core`, whose storage its points may be. */
static void tb_collision2d_core_of(const tb_shape2d *shape, tb_collision2d_core *core)
{
    TB_ASSERT(shape != NULL);
    *core = TB_LITERAL(tb_collision2d_core){.winding = 1.0f};
    core->points = core->storage;
    switch (shape->type)
    {
    case TB_SHAPE2D_BOX:
        TB_ASSERT_MSG(tb_collision2d_box_valid(shape->as.box),
                      "a finite box, its minimum at most its maximum");
        core->storage[0] = shape->as.box.minimum;
        core->storage[1] = TB_LITERAL(tb_vec2){shape->as.box.maximum.x, shape->as.box.minimum.y};
        core->storage[2] = shape->as.box.maximum;
        core->storage[3] = TB_LITERAL(tb_vec2){shape->as.box.minimum.x, shape->as.box.maximum.y};
        core->count = TB_COLLISION2D_BOX_POINTS;
        core->is_box = true;
        return;
    case TB_SHAPE2D_CIRCLE:
        TB_ASSERT_MSG(tb_collision2d_finite(shape->as.circle.center) &&
                          shape->as.circle.radius >= 0.0f,
                      "a finite circle of a radius of 0 or more");
        core->storage[0] = shape->as.circle.center;
        core->count = 1;
        core->radius = shape->as.circle.radius;
        return;
    case TB_SHAPE2D_CAPSULE:
        TB_ASSERT_MSG(tb_collision2d_finite(shape->as.capsule.a) &&
                          tb_collision2d_finite(shape->as.capsule.b) &&
                          shape->as.capsule.radius >= 0.0f,
                      "a finite capsule of a radius of 0 or more");
        core->storage[0] = shape->as.capsule.a;
        core->storage[1] = shape->as.capsule.b;
        core->count = 2;
        core->radius = shape->as.capsule.radius;
        return;
    case TB_SHAPE2D_POLYGON:
        TB_ASSERT_MSG(shape->as.polygon.points != NULL && shape->as.polygon.count >= 3,
                      "a polygon of three corners or more");
        core->points = shape->as.polygon.points;
        core->count = shape->as.polygon.count;
        core->winding = tb_collision2d_winding_of(core->points, core->count);
        return;
    case TB_SHAPE2D_TYPE_COUNT:
        break;
    }
    TB_ASSERT_MSG(false, "a shape of a known type");
}

/* The faces a core has: a point has none, and a segment four, its two
 * sides and its two ends, so that segments in one line are told apart. */
static size_t tb_collision2d_face_count(const tb_collision2d_core *core)
{
    if (core->count == 1)
    {
        return 0;
    }
    if (core->count == 2 || core->is_box)
    {
        return 4;
    }
    return core->count;
}

/* A face of a core: a point on it, and its normal, of length 1, out of the
 * core. False for a face of no length, which separates nothing. */
static bool tb_collision2d_face(const tb_collision2d_core *core, size_t index, tb_vec2 *point,
                                tb_vec2 *normal)
{
    if (core->is_box)
    {
        static const tb_vec2 normals[4] = {
            {-1.0f, 0.0f}, {1.0f, 0.0f}, {0.0f, -1.0f}, {0.0f, 1.0f}};

        /* The first and third faces pass through the minimum corner. */
        *point = (index % 2) == 0 ? core->points[0] : core->points[2];
        *normal = normals[index];
        return true;
    }
    const tb_vec2 from = core->points[index % core->count];
    const tb_vec2 to = core->points[(index + 1) % core->count];
    tb_vec2 along = tb_vec2_sub(to, from);

    if (core->count == 2)
    {
        along = tb_vec2_sub(core->points[1], core->points[0]);
    }
    const float length = tb_vec2_length(along);
    if (!(length > 0.0f))
    {
        return false;
    }
    const tb_vec2 unit = tb_vec2_scale(along, 1.0f / length);
    const tb_vec2 side = {unit.y * core->winding, -unit.x * core->winding};
    if (core->count != 2)
    {
        *point = from;
        *normal = side;
        return true;
    }
    switch (index)
    {
    case 0:
        *point = core->points[0];
        *normal = side;
        return true;
    case 1:
        *point = core->points[0];
        *normal = tb_vec2_negate(side);
        return true;
    case 2:
        *point = core->points[1];
        *normal = unit;
        return true;
    default:
        *point = core->points[0];
        *normal = tb_vec2_negate(unit);
        return true;
    }
}

/* How far the nearest point of a core is in front of a face. */
static float tb_collision2d_separation(const tb_collision2d_core *core, tb_vec2 point,
                                       tb_vec2 normal)
{
    float least = FLT_MAX;

    for (size_t index = 0; index < core->count; index++)
    {
        const float distance = tb_vec2_dot(normal, tb_vec2_sub(core->points[index], point));

        if (distance < least)
        {
            least = distance;
        }
    }
    return least;
}

/* The point of a segment nearest a point. */
static tb_vec2 tb_collision2d_nearest_on_segment(tb_vec2 from, tb_vec2 to, tb_vec2 point)
{
    const tb_vec2 along = tb_vec2_sub(to, from);
    const float length_squared = tb_vec2_length_squared(along);

    if (!(length_squared > 0.0f))
    {
        return from;
    }
    const float share =
        tb_clamp(tb_vec2_dot(tb_vec2_sub(point, from), along) / length_squared, 0.0f, 1.0f);
    return tb_vec2_add(from, tb_vec2_scale(along, share));
}

/* The edges a core has: a point is one of no length, a segment one. */
static size_t tb_collision2d_edge_count(const tb_collision2d_core *core)
{
    return core->count <= 2 ? 1 : core->count;
}

/* The nearest points of the corners of one core and the edges of another,
 * when they are nearer than the nearest found so far. */
static void tb_collision2d_nearest_corners(const tb_collision2d_core *corners,
                                           const tb_collision2d_core *edges, float *least_squared,
                                           tb_vec2 *on_corners, tb_vec2 *on_edges)
{
    const size_t edge_count = tb_collision2d_edge_count(edges);

    for (size_t corner = 0; corner < corners->count; corner++)
    {
        for (size_t edge = 0; edge < edge_count; edge++)
        {
            const tb_vec2 from = edges->points[edge];
            const tb_vec2 to = edges->points[(edge + 1) % edges->count];
            const tb_vec2 nearest =
                tb_collision2d_nearest_on_segment(from, to, corners->points[corner]);
            const float distance_squared =
                tb_vec2_length_squared(tb_vec2_sub(nearest, corners->points[corner]));

            if (distance_squared < *least_squared)
            {
                *least_squared = distance_squared;
                *on_corners = corners->points[corner];
                *on_edges = nearest;
            }
        }
    }
}

/* The point of a core farthest against a direction. */
static tb_vec2 tb_collision2d_deepest(const tb_collision2d_core *core, tb_vec2 normal)
{
    tb_vec2 deepest = core->points[0];
    float least = tb_vec2_dot(normal, deepest);

    for (size_t index = 1; index < core->count; index++)
    {
        const float along = tb_vec2_dot(normal, core->points[index]);

        if (along < least)
        {
            least = along;
            deepest = core->points[index];
        }
    }
    return deepest;
}

static bool tb_collision2d_contact_of(const tb_collision2d_core *a, const tb_collision2d_core *b,
                                      tb_contact2d *contact)
{
    const float radii = a->radius + b->radius;
    float most = 0.0f;
    tb_vec2 axis = {0};
    bool any = false;
    tb_vec2 point = {0};
    tb_vec2 normal = {0};

    /* The cores' separation along each face's normal: the greatest is how
     * far apart they are along the axis that parts them soonest. */
    for (size_t face = 0; face < tb_collision2d_face_count(a); face++)
    {
        if (!tb_collision2d_face(a, face, &point, &normal))
        {
            continue;
        }
        const float separation = tb_collision2d_separation(b, point, normal);
        if (!any || separation > most)
        {
            most = separation;
            axis = normal;
            any = true;
        }
    }
    for (size_t face = 0; face < tb_collision2d_face_count(b); face++)
    {
        if (!tb_collision2d_face(b, face, &point, &normal))
        {
            continue;
        }
        const float separation = tb_collision2d_separation(a, point, normal);
        if (!any || separation > most)
        {
            most = separation;
            axis = tb_vec2_negate(normal);
            any = true;
        }
    }
    if (any && most <= 0.0f)
    {
        /* The cores overlap: the shapes do by that much more than their radii. */
        contact->normal = axis;
        contact->depth = radii - most;
        contact->point =
            tb_vec2_sub(tb_collision2d_deepest(b, axis), tb_vec2_scale(axis, b->radius));
        return true;
    }

    /* The cores are apart: the shapes overlap when their nearest points
     * are within their radii. */
    float least_squared = FLT_MAX;
    tb_vec2 on_a = a->points[0];
    tb_vec2 on_b = b->points[0];
    tb_vec2 on_corners = {0};
    tb_vec2 on_edges = {0};

    tb_collision2d_nearest_corners(a, b, &least_squared, &on_a, &on_b);
    const float before = least_squared;
    tb_collision2d_nearest_corners(b, a, &least_squared, &on_corners, &on_edges);
    if (least_squared < before)
    {
        on_a = on_edges;
        on_b = on_corners;
    }
    const float distance = sqrtf(least_squared);
    if (distance > radii)
    {
        return false;
    }
    if (distance > 0.0f)
    {
        axis = tb_vec2_scale(tb_vec2_sub(on_b, on_a), 1.0f / distance);
    }
    else if (!any)
    {
        /* Two points in one place: no direction parts them sooner. */
        axis = TB_LITERAL(tb_vec2){1.0f, 0.0f};
    }
    contact->normal = axis;
    contact->depth = radii - distance;
    contact->point = tb_vec2_sub(on_b, tb_vec2_scale(axis, b->radius));
    return true;
}

/* ---------------------------------------------------------------------------
 * Queries on shapes.
 * ------------------------------------------------------------------------- */

tb_aabb2d tb_shape2d_bounds(const tb_shape2d *shape)
{
    tb_collision2d_core core = TB_ZERO;

    tb_collision2d_core_of(shape, &core);
    if (core.points == NULL || core.count == 0)
    {
        /* A shape that broke its contract, in a build without assertions. */
        return TB_LITERAL(tb_aabb2d) TB_ZERO;
    }
    tb_aabb2d bounds = {.minimum = core.points[0], .maximum = core.points[0]};
    for (size_t index = 1; index < core.count; index++)
    {
        bounds.minimum = tb_vec2_min(bounds.minimum, core.points[index]);
        bounds.maximum = tb_vec2_max(bounds.maximum, core.points[index]);
    }
    bounds.minimum = tb_vec2_sub(bounds.minimum, TB_LITERAL(tb_vec2){core.radius, core.radius});
    bounds.maximum = tb_vec2_add(bounds.maximum, TB_LITERAL(tb_vec2){core.radius, core.radius});
    return bounds;
}

bool tb_shape2d_contact(const tb_shape2d *a, const tb_shape2d *b, tb_contact2d *contact)
{
    tb_collision2d_core core_a = TB_ZERO;
    tb_collision2d_core core_b = TB_ZERO;
    tb_contact2d found = TB_ZERO;

    TB_ASSERT(contact != NULL);
    tb_collision2d_core_of(a, &core_a);
    tb_collision2d_core_of(b, &core_b);
    if (!tb_collision2d_contact_of(&core_a, &core_b, &found))
    {
        return false;
    }
    *contact = found;
    return true;
}

bool tb_shape2d_overlaps(const tb_shape2d *a, const tb_shape2d *b)
{
    tb_contact2d ignored = TB_ZERO;

    return tb_shape2d_contact(a, b, &ignored);
}

/* ---------------------------------------------------------------------------
 * Rays.
 * ------------------------------------------------------------------------- */

/* A ray's first meeting with something, kept while it is the nearest. */
typedef struct tb_collision2d_meeting
{
    bool met;
    float t;
    tb_vec2 normal;
} tb_collision2d_meeting;

static void tb_collision2d_meet(tb_collision2d_meeting *meeting, float t, tb_vec2 normal)
{
    if (!meeting->met || t < meeting->t)
    {
        meeting->met = true;
        meeting->t = t;
        meeting->normal = normal;
    }
}

static void tb_collision2d_ray_box(tb_aabb2d box, tb_ray2d ray, tb_collision2d_meeting *meeting)
{
    const float origin[2] = {ray.origin.x, ray.origin.y};
    const float direction[2] = {ray.direction.x, ray.direction.y};
    const float low[2] = {box.minimum.x, box.minimum.y};
    const float high[2] = {box.maximum.x, box.maximum.y};
    float enter = -INFINITY;
    float leave = INFINITY;
    tb_vec2 normal = {0};

    for (size_t axis = 0; axis < 2; axis++)
    {
        if (direction[axis] == 0.0f)
        {
            if (origin[axis] < low[axis] || origin[axis] > high[axis])
            {
                return;
            }
            continue;
        }
        const bool forward = direction[axis] > 0.0f;
        const float near_t = ((forward ? low[axis] : high[axis]) - origin[axis]) / direction[axis];
        const float far_t = ((forward ? high[axis] : low[axis]) - origin[axis]) / direction[axis];
        if (near_t > enter)
        {
            enter = near_t;
            normal = TB_LITERAL(tb_vec2){0};
            if (axis == 0)
            {
                normal.x = forward ? -1.0f : 1.0f;
            }
            else
            {
                normal.y = forward ? -1.0f : 1.0f;
            }
        }
        if (far_t < leave)
        {
            leave = far_t;
        }
    }
    if (enter > leave || leave < 0.0f)
    {
        return;
    }
    if (enter < 0.0f)
    {
        tb_collision2d_meet(meeting, 0.0f, TB_LITERAL(tb_vec2){0});
        return;
    }
    tb_collision2d_meet(meeting, enter, normal);
}

static void tb_collision2d_ray_circle(tb_vec2 center, float radius, tb_ray2d ray,
                                      tb_collision2d_meeting *meeting)
{
    const tb_vec2 from_center = tb_vec2_sub(ray.origin, center);
    const float a = tb_vec2_length_squared(ray.direction);
    const float b = tb_vec2_dot(from_center, ray.direction);
    const float c = tb_vec2_length_squared(from_center) - radius * radius;

    if (c <= 0.0f)
    {
        tb_collision2d_meet(meeting, 0.0f, TB_LITERAL(tb_vec2){0});
        return;
    }
    const float discriminant = b * b - a * c;
    if (discriminant < 0.0f || b >= 0.0f)
    {
        /* It passes beside the circle, or goes away from it. */
        return;
    }
    const float t = (-b - sqrtf(discriminant)) / a;
    if (t < 0.0f)
    {
        return;
    }
    const tb_vec2 point = tb_vec2_add(ray.origin, tb_vec2_scale(ray.direction, t));
    tb_vec2 normal = tb_vec2_sub(point, center);
    if (tb_vec2_length_squared(normal) > 0.0f)
    {
        normal = tb_vec2_normalize(normal);
    }
    else
    {
        normal = tb_vec2_negate(tb_vec2_normalize(ray.direction));
    }
    tb_collision2d_meet(meeting, t, normal);
}

/* A ray against one side of something: a segment met from its front. */
static void tb_collision2d_ray_side(tb_vec2 from, tb_vec2 to, tb_vec2 normal, tb_ray2d ray,
                                    tb_collision2d_meeting *meeting)
{
    const tb_vec2 along = tb_vec2_sub(to, from);
    const float turn = tb_collision2d_cross(ray.direction, along);

    if (turn == 0.0f || tb_vec2_dot(normal, ray.direction) >= 0.0f)
    {
        return;
    }
    const tb_vec2 to_side = tb_vec2_sub(from, ray.origin);
    const float t = tb_collision2d_cross(to_side, along) / turn;
    const float share = tb_collision2d_cross(to_side, ray.direction) / turn;
    if (t < 0.0f || share < 0.0f || share > 1.0f)
    {
        return;
    }
    tb_collision2d_meet(meeting, t, normal);
}

static void tb_collision2d_ray_capsule(tb_capsule2d capsule, tb_ray2d ray,
                                       tb_collision2d_meeting *meeting)
{
    const tb_vec2 along = tb_vec2_sub(capsule.b, capsule.a);
    const float length = tb_vec2_length(along);
    const tb_vec2 nearest = tb_collision2d_nearest_on_segment(capsule.a, capsule.b, ray.origin);

    if (tb_vec2_length_squared(tb_vec2_sub(ray.origin, nearest)) <= capsule.radius * capsule.radius)
    {
        tb_collision2d_meet(meeting, 0.0f, TB_LITERAL(tb_vec2){0});
        return;
    }
    tb_collision2d_ray_circle(capsule.a, capsule.radius, ray, meeting);
    if (!(length > 0.0f))
    {
        return;
    }
    tb_collision2d_ray_circle(capsule.b, capsule.radius, ray, meeting);
    const tb_vec2 unit = tb_vec2_scale(along, 1.0f / length);
    const tb_vec2 side = {unit.y, -unit.x};
    const tb_vec2 offset = tb_vec2_scale(side, capsule.radius);
    tb_collision2d_ray_side(tb_vec2_add(capsule.a, offset), tb_vec2_add(capsule.b, offset), side,
                            ray, meeting);
    tb_collision2d_ray_side(tb_vec2_sub(capsule.a, offset), tb_vec2_sub(capsule.b, offset),
                            tb_vec2_negate(side), ray, meeting);
}

static void tb_collision2d_ray_polygon(const tb_collision2d_core *core, tb_ray2d ray,
                                       tb_collision2d_meeting *meeting)
{
    float enter = -INFINITY;
    float leave = INFINITY;
    tb_vec2 entered = {0};
    tb_vec2 point = {0};
    tb_vec2 normal = {0};

    /* The ray is inside the polygon while it is behind every face. */
    for (size_t face = 0; face < core->count; face++)
    {
        if (!tb_collision2d_face(core, face, &point, &normal))
        {
            continue;
        }
        const float toward = tb_vec2_dot(normal, ray.direction);
        const float ahead = tb_vec2_dot(normal, tb_vec2_sub(point, ray.origin));
        if (toward == 0.0f)
        {
            if (ahead < 0.0f)
            {
                return;
            }
            continue;
        }
        const float t = ahead / toward;
        if (toward < 0.0f && t > enter)
        {
            enter = t;
            entered = normal;
        }
        if (toward > 0.0f && t < leave)
        {
            leave = t;
        }
    }
    if (enter > leave || leave < 0.0f)
    {
        return;
    }
    if (enter < 0.0f)
    {
        tb_collision2d_meet(meeting, 0.0f, TB_LITERAL(tb_vec2){0});
        return;
    }
    tb_collision2d_meet(meeting, enter, entered);
}

bool tb_shape2d_raycast(const tb_shape2d *shape, tb_ray2d ray, float max_t, tb_ray2d_hit *hit)
{
    tb_collision2d_meeting meeting = {0};
    tb_collision2d_core core = TB_ZERO;

    TB_ASSERT(shape != NULL && hit != NULL);
    TB_ASSERT_MSG(tb_collision2d_finite(ray.origin) && tb_collision2d_finite(ray.direction) &&
                      tb_vec2_length_squared(ray.direction) > 0.0f,
                  "a finite ray with a direction");
    TB_ASSERT_MSG(max_t >= 0.0f, "a distance of 0 or more");
    switch (shape->type)
    {
    case TB_SHAPE2D_BOX:
        TB_ASSERT_MSG(tb_collision2d_box_valid(shape->as.box),
                      "a finite box, its minimum at most its maximum");
        tb_collision2d_ray_box(shape->as.box, ray, &meeting);
        break;
    case TB_SHAPE2D_CIRCLE:
        tb_collision2d_ray_circle(shape->as.circle.center, shape->as.circle.radius, ray, &meeting);
        break;
    case TB_SHAPE2D_CAPSULE:
        tb_collision2d_ray_capsule(shape->as.capsule, ray, &meeting);
        break;
    case TB_SHAPE2D_POLYGON:
        tb_collision2d_core_of(shape, &core);
        tb_collision2d_ray_polygon(&core, ray, &meeting);
        break;
    case TB_SHAPE2D_TYPE_COUNT:
        TB_ASSERT_MSG(false, "a shape of a known type");
        break;
    }
    if (!meeting.met || meeting.t > max_t)
    {
        return false;
    }
    hit->t = meeting.t;
    hit->point = tb_vec2_add(ray.origin, tb_vec2_scale(ray.direction, meeting.t));
    hit->normal = meeting.normal;
    return true;
}

/* ---------------------------------------------------------------------------
 * A box swept against a box.
 * ------------------------------------------------------------------------- */

/* When a moving span and a still one begin and stop sharing length, as
 * shares of the motion. False when they never do. */
static bool tb_collision2d_span_times(float low, float high, float motion, float target_low,
                                      float target_high, float *enter, float *leave)
{
    if (motion > 0.0f)
    {
        *enter = (target_low - high) / motion;
        *leave = (target_high - low) / motion;
        return true;
    }
    if (motion < 0.0f)
    {
        *enter = (target_high - low) / motion;
        *leave = (target_low - high) / motion;
        return true;
    }
    if (high <= target_low || low >= target_high)
    {
        return false;
    }
    *enter = -INFINITY;
    *leave = INFINITY;
    return true;
}

/* A box that overlaps its target before it moves: met only while it goes
 * farther in, by the face it is nearest to leaving through. */
static bool tb_collision2d_sweep_inside(tb_aabb2d box, tb_vec2 motion, tb_aabb2d target,
                                        tb_sweep2d_hit *hit)
{
    const float left = box.maximum.x - target.minimum.x;
    const float right = target.maximum.x - box.minimum.x;
    const float up = box.maximum.y - target.minimum.y;
    const float down = target.maximum.y - box.minimum.y;
    const float across = left <= right ? left : right;
    const float along = up <= down ? up : down;
    tb_vec2 normal = {0};
    float depth = 0.0f;

    if (across < along)
    {
        normal.x = left <= right ? -1.0f : 1.0f;
        depth = across;
    }
    else
    {
        normal.y = up <= down ? -1.0f : 1.0f;
        depth = along;
    }
    if (tb_vec2_dot(motion, normal) >= 0.0f)
    {
        return false;
    }
    *hit = TB_LITERAL(tb_sweep2d_hit){.t = 0.0f, .normal = normal, .depth = depth};
    return true;
}

bool tb_aabb2d_sweep(tb_aabb2d box, tb_vec2 motion, tb_aabb2d target, tb_sweep2d_hit *hit)
{
    float enter_x = 0.0f;
    float leave_x = 0.0f;
    float enter_y = 0.0f;
    float leave_y = 0.0f;

    TB_ASSERT(hit != NULL);
    TB_ASSERT_MSG(tb_collision2d_box_valid(box) && tb_collision2d_box_valid(target),
                  "finite boxes, each minimum at most its maximum");
    TB_ASSERT_MSG(tb_collision2d_finite(motion), "a finite motion");
    if (!tb_collision2d_span_times(box.minimum.x, box.maximum.x, motion.x, target.minimum.x,
                                   target.maximum.x, &enter_x, &leave_x) ||
        !tb_collision2d_span_times(box.minimum.y, box.maximum.y, motion.y, target.minimum.y,
                                   target.maximum.y, &enter_y, &leave_y))
    {
        return false;
    }
    const float enter = enter_x > enter_y ? enter_x : enter_y;
    const float leave = leave_x < leave_y ? leave_x : leave_y;
    if (enter >= leave || leave <= 0.0f || enter > 1.0f)
    {
        return false;
    }
    if (enter < 0.0f)
    {
        return tb_collision2d_sweep_inside(box, motion, target, hit);
    }
    tb_vec2 normal = {0};
    if (enter_x > enter_y)
    {
        normal.x = motion.x > 0.0f ? -1.0f : 1.0f;
    }
    else
    {
        normal.y = motion.y > 0.0f ? -1.0f : 1.0f;
    }
    *hit = TB_LITERAL(tb_sweep2d_hit){.t = enter, .normal = normal, .depth = 0.0f};
    return true;
}
