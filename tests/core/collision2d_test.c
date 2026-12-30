/* badger/collision2d.h decides whether a character stands, falls through a
 * floor or sticks to a wall. Each query is checked on cases whose answer is
 * known, at the edges where it is decided (touching, starting inside, a
 * corner), and then on many inputs against the slow way that cannot be
 * wrong: a formula of its own, a march in small steps, or every cell and
 * every pair. */
#include "badger/collision2d.h"

#include "badger/assert.h"
#include "badger/memory.h"
#include "badger/sort.h"

#include "badger/test.h"

#include <math.h>
#include <string.h>

#define TOLERANCE 1e-4f

/* A number from `low` to `high`; half the time on a quarter, so that shapes
 * touch and line up far more often than chance would have them. */
static float random_between(float low, float high)
{
    const float share = (float)tb_test_random_below(1u << 20) / (float)(1u << 20);
    const float value = low + (high - low) * share;

    if (tb_test_random_below(2) == 0)
    {
        return floorf(value * 4.0f) / 4.0f;
    }
    return value;
}

/* A number that is never on a quarter: for rays, which must not run along
 * an edge where either answer is right. */
static float random_ragged(float low, float high)
{
    const float share = (float)(tb_test_random_below(1u << 20) * 2 + 1) / (float)(1u << 21);

    return low + (high - low) * share * 0.99873f;
}

static tb_vec2 random_point(float low, float high)
{
    const tb_vec2 point = {random_between(low, high), random_between(low, high)};

    return point;
}

static tb_aabb2d random_box(float low, float high, float most_size)
{
    const tb_vec2 corner = random_point(low, high);
    const tb_vec2 size = {random_between(0.25f, most_size), random_between(0.25f, most_size)};

    return tb_aabb2d_from_rect(corner.x, corner.y, size.x, size.y);
}

/* The corners of the polygons the random shapes borrow: a triangle, a
 * square on its corner and a hexagon, around the origin, in both turns. */
static const tb_vec2 triangle[3] = {{0.0f, -1.5f}, {1.5f, 1.0f}, {-1.5f, 1.0f}};
static const tb_vec2 diamond[4] = {{0.0f, 1.0f}, {1.0f, 0.0f}, {0.0f, -1.0f}, {-1.0f, 0.0f}};
static const tb_vec2 hexagon[6] = {{2.0f, 0.0f},  {1.0f, 1.75f},   {-1.0f, 1.75f},
                                   {-2.0f, 0.0f}, {-1.0f, -1.75f}, {1.0f, -1.75f}};

typedef struct shape_storage
{
    tb_vec2 points[6];
} shape_storage;

/* A shape of a random type near the origin; a polygon's corners are kept
 * in `storage`, which outlives the shape. */
static tb_shape2d random_shape(shape_storage *storage)
{
    const tb_vec2 at = random_point(-4.0f, 4.0f);
    const tb_vec2 *corners = triangle;
    size_t count = 3;

    switch (tb_test_random_below(6))
    {
    case 0:
        return tb_shape2d_box(random_box(-4.0f, 4.0f, 3.0f));
    case 1:
        return tb_shape2d_circle(at, random_between(0.0f, 2.0f));
    case 2:
        return tb_shape2d_capsule(at, tb_vec2_add(at, random_point(-2.0f, 2.0f)),
                                  random_between(0.0f, 1.0f));
    case 3:
        corners = diamond;
        count = 4;
        break;
    case 4:
        corners = hexagon;
        count = 6;
        break;
    default:
        break;
    }
    for (size_t index = 0; index < count; index++)
    {
        storage->points[index] = tb_vec2_add(corners[index], at);
    }
    return tb_shape2d_polygon(storage->points, count);
}

/* A shape moved, its corners in `storage`. */
static tb_shape2d moved_shape(const tb_shape2d *shape, tb_vec2 by, shape_storage *storage)
{
    tb_shape2d moved = *shape;

    switch (shape->type)
    {
    case TB_SHAPE2D_BOX:
        moved.as.box = tb_aabb2d_translate(shape->as.box, by);
        break;
    case TB_SHAPE2D_CIRCLE:
        moved.as.circle.center = tb_vec2_add(shape->as.circle.center, by);
        break;
    case TB_SHAPE2D_CAPSULE:
        moved.as.capsule.a = tb_vec2_add(shape->as.capsule.a, by);
        moved.as.capsule.b = tb_vec2_add(shape->as.capsule.b, by);
        break;
    case TB_SHAPE2D_POLYGON:
        for (size_t index = 0; index < shape->as.polygon.count; index++)
        {
            storage->points[index] = tb_vec2_add(shape->as.polygon.points[index], by);
        }
        moved.as.polygon.points = storage->points;
        break;
    case TB_SHAPE2D_TYPE_COUNT:
        break;
    }
    return moved;
}

/* ---------------------------------------------------------------------------
 * Boxes and shapes.
 * ------------------------------------------------------------------------- */

TB_TEST(collision2d, boxes_are_made_moved_and_joined)
{
    const tb_aabb2d box = tb_aabb2d_from_rect(1.0f, 2.0f, 3.0f, 4.0f);
    const tb_aabb2d centered =
        tb_aabb2d_from_center(TB_LITERAL(tb_vec2){0.0f, 0.0f}, TB_LITERAL(tb_vec2){1.0f, 2.0f});
    const tb_aabb2d moved = tb_aabb2d_translate(box, TB_LITERAL(tb_vec2){-1.0f, 1.0f});
    const tb_aabb2d both = tb_aabb2d_union(box, centered);

    TB_TEST_EXPECT_FLOAT(box.maximum.x, ==, 4.0f);
    TB_TEST_EXPECT_FLOAT(box.maximum.y, ==, 6.0f);
    TB_TEST_EXPECT_FLOAT(centered.minimum.y, ==, -2.0f);
    TB_TEST_EXPECT_FLOAT(moved.minimum.x, ==, 0.0f);
    TB_TEST_EXPECT_FLOAT(moved.maximum.y, ==, 7.0f);
    TB_TEST_EXPECT_FLOAT(both.minimum.x, ==, -1.0f);
    TB_TEST_EXPECT_FLOAT(both.maximum.y, ==, 6.0f);
    TB_TEST_EXPECT(tb_aabb2d_contains_point(box, TB_LITERAL(tb_vec2){1.0f, 6.0f}));
    TB_TEST_EXPECT(!tb_aabb2d_contains_point(box, TB_LITERAL(tb_vec2){0.99f, 3.0f}));
}

/* Touching is overlapping, as geometry.h's boxes have it: a broad phase
 * must not drop a pair that a narrow phase would call touching. */
TB_TEST(collision2d, boxes_that_touch_overlap)
{
    const tb_aabb2d box = tb_aabb2d_from_rect(0.0f, 0.0f, 2.0f, 2.0f);

    TB_TEST_EXPECT(tb_aabb2d_overlaps(box, tb_aabb2d_from_rect(1.0f, 1.0f, 2.0f, 2.0f)));
    TB_TEST_EXPECT(tb_aabb2d_overlaps(box, tb_aabb2d_from_rect(2.0f, 0.0f, 1.0f, 1.0f)));
    TB_TEST_EXPECT(tb_aabb2d_overlaps(box, tb_aabb2d_from_rect(2.0f, 2.0f, 1.0f, 1.0f)));
    TB_TEST_EXPECT(!tb_aabb2d_overlaps(box, tb_aabb2d_from_rect(2.01f, 0.0f, 1.0f, 1.0f)));
    TB_TEST_EXPECT(!tb_aabb2d_overlaps(box, tb_aabb2d_from_rect(0.0f, -3.0f, 2.0f, 2.5f)));
}

TB_TEST(collision2d, a_polygon_is_convex_when_every_corner_is_on_one_side_of_every_edge)
{
    const tb_vec2 dart[4] = {{0.0f, 0.0f}, {2.0f, 0.0f}, {0.5f, 0.5f}, {0.0f, 2.0f}};
    const tb_vec2 star[5] = {
        {0.0f, 2.0f}, {1.2f, -1.6f}, {-1.9f, 0.6f}, {1.9f, 0.6f}, {-1.2f, -1.6f}};
    const tb_vec2 line[3] = {{0.0f, 0.0f}, {1.0f, 1.0f}, {2.0f, 2.0f}};
    tb_vec2 reversed[6] = TB_ZERO;

    for (size_t index = 0; index < 6; index++)
    {
        reversed[index] = hexagon[5 - index];
    }
    TB_TEST_EXPECT(tb_polygon2d_is_convex(triangle, 3));
    TB_TEST_EXPECT(tb_polygon2d_is_convex(hexagon, 6));
    TB_TEST_EXPECT(tb_polygon2d_is_convex(reversed, 6));
    TB_TEST_EXPECT(!tb_polygon2d_is_convex(dart, 4));
    TB_TEST_EXPECT(!tb_polygon2d_is_convex(star, 5));
    TB_TEST_EXPECT(!tb_polygon2d_is_convex(line, 3));
    TB_TEST_EXPECT(!tb_polygon2d_is_convex(triangle, 2));
    TB_TEST_EXPECT(!tb_polygon2d_is_convex(NULL, 0));
}

TB_TEST(collision2d, a_shape_has_the_box_that_holds_it)
{
    const tb_shape2d capsule =
        tb_shape2d_capsule(TB_LITERAL(tb_vec2){0.0f, 0.0f}, TB_LITERAL(tb_vec2){4.0f, 2.0f}, 0.5f);
    const tb_shape2d polygon = tb_shape2d_polygon(hexagon, 6);
    const tb_aabb2d around = tb_shape2d_bounds(&capsule);
    const tb_aabb2d sides = tb_shape2d_bounds(&polygon);

    TB_TEST_EXPECT_FLOAT(around.minimum.x, ==, -0.5f);
    TB_TEST_EXPECT_FLOAT(around.minimum.y, ==, -0.5f);
    TB_TEST_EXPECT_FLOAT(around.maximum.x, ==, 4.5f);
    TB_TEST_EXPECT_FLOAT(around.maximum.y, ==, 2.5f);
    TB_TEST_EXPECT_FLOAT(sides.minimum.x, ==, -2.0f);
    TB_TEST_EXPECT_FLOAT(sides.maximum.y, ==, 1.75f);
}

/* ---------------------------------------------------------------------------
 * Contacts.
 * ------------------------------------------------------------------------- */

/* The cases a game meets every tick, each with the answer worked by hand. */
TB_TEST(collision2d, a_contact_says_how_far_and_which_way_shapes_overlap)
{
    const tb_shape2d box = tb_shape2d_box(tb_aabb2d_from_rect(0.0f, 0.0f, 4.0f, 2.0f));
    tb_contact2d contact = TB_ZERO;

    /* A circle on a box's side: out through that side. */
    tb_shape2d other = tb_shape2d_circle(TB_LITERAL(tb_vec2){2.0f, -0.5f}, 1.0f);
    TB_TEST_REQUIRE(tb_shape2d_contact(&other, &box, &contact));
    TB_TEST_EXPECT_FLOAT_NEAR(contact.normal.x, 0.0f, TOLERANCE);
    TB_TEST_EXPECT_FLOAT_NEAR(contact.normal.y, 1.0f, TOLERANCE);
    TB_TEST_EXPECT_FLOAT_NEAR(contact.depth, 0.5f, TOLERANCE);
    TB_TEST_EXPECT_FLOAT_NEAR(contact.point.x, 2.0f, TOLERANCE);
    TB_TEST_EXPECT_FLOAT_NEAR(contact.point.y, 0.0f, TOLERANCE);

    /* A circle at a box's corner: along the line from its center to the
     * corner, which no face's normal is. */
    other = tb_shape2d_circle(TB_LITERAL(tb_vec2){-0.6f, -0.8f}, 1.5f);
    TB_TEST_REQUIRE(tb_shape2d_contact(&other, &box, &contact));
    TB_TEST_EXPECT_FLOAT_NEAR(contact.normal.x, 0.6f, TOLERANCE);
    TB_TEST_EXPECT_FLOAT_NEAR(contact.normal.y, 0.8f, TOLERANCE);
    TB_TEST_EXPECT_FLOAT_NEAR(contact.depth, 0.5f, TOLERANCE);

    /* Near the corner and outside the circle's reach: apart, and the
     * contact is left alone. */
    other = tb_shape2d_circle(TB_LITERAL(tb_vec2){-0.8f, -0.8f}, 1.0f);
    contact.depth = 77.0f;
    TB_TEST_EXPECT(!tb_shape2d_contact(&other, &box, &contact));
    TB_TEST_EXPECT(!tb_shape2d_overlaps(&other, &box));
    TB_TEST_EXPECT_FLOAT(contact.depth, ==, 77.0f);

    /* Two boxes: out by the shallower axis. */
    other = tb_shape2d_box(tb_aabb2d_from_rect(3.5f, -1.0f, 2.0f, 4.0f));
    TB_TEST_REQUIRE(tb_shape2d_contact(&box, &other, &contact));
    TB_TEST_EXPECT_FLOAT(contact.normal.x, ==, 1.0f);
    TB_TEST_EXPECT_FLOAT(contact.normal.y, ==, 0.0f);
    TB_TEST_EXPECT_FLOAT_NEAR(contact.depth, 0.5f, TOLERANCE);

    /* Touching overlaps, by nothing. */
    other = tb_shape2d_box(tb_aabb2d_from_rect(4.0f, 0.0f, 1.0f, 1.0f));
    TB_TEST_REQUIRE(tb_shape2d_contact(&box, &other, &contact));
    TB_TEST_EXPECT_FLOAT(contact.depth, ==, 0.0f);

    /* A circle whose center is inside: out through the nearest side, by
     * its radius more. */
    other = tb_shape2d_circle(TB_LITERAL(tb_vec2){1.0f, 0.25f}, 0.5f);
    TB_TEST_REQUIRE(tb_shape2d_contact(&box, &other, &contact));
    TB_TEST_EXPECT_FLOAT_NEAR(contact.normal.y, -1.0f, TOLERANCE);
    TB_TEST_EXPECT_FLOAT_NEAR(contact.depth, 0.75f, TOLERANCE);

    /* Circles in one place part along x. */
    const tb_shape2d same = tb_shape2d_circle(TB_LITERAL(tb_vec2){3.0f, 3.0f}, 1.0f);
    TB_TEST_REQUIRE(tb_shape2d_contact(&same, &same, &contact));
    TB_TEST_EXPECT_FLOAT(contact.normal.x, ==, 1.0f);
    TB_TEST_EXPECT_FLOAT_NEAR(contact.depth, 2.0f, TOLERANCE);
}

/* Capsules are segments with a radius: crossing, side by side, end to end
 * in one line, and one that is a point. */
TB_TEST(collision2d, capsules_overlap_by_their_segments_and_radii)
{
    const tb_shape2d lying =
        tb_shape2d_capsule(TB_LITERAL(tb_vec2){0.0f, 0.0f}, TB_LITERAL(tb_vec2){4.0f, 0.0f}, 0.5f);
    tb_contact2d contact = TB_ZERO;

    tb_shape2d other = tb_shape2d_capsule(TB_LITERAL(tb_vec2){2.0f, -3.0f},
                                          TB_LITERAL(tb_vec2){2.0f, 0.25f}, 0.25f);
    TB_TEST_REQUIRE(tb_shape2d_contact(&lying, &other, &contact));
    TB_TEST_EXPECT_FLOAT_NEAR(contact.normal.y, -1.0f, TOLERANCE);
    TB_TEST_EXPECT_FLOAT_NEAR(contact.depth, 1.0f, TOLERANCE);

    other = tb_shape2d_capsule(TB_LITERAL(tb_vec2){1.0f, 1.25f}, TB_LITERAL(tb_vec2){3.0f, 1.25f},
                               0.5f);
    TB_TEST_EXPECT(!tb_shape2d_overlaps(&lying, &other));
    other = tb_shape2d_capsule(TB_LITERAL(tb_vec2){1.0f, 0.75f}, TB_LITERAL(tb_vec2){3.0f, 0.75f},
                               0.5f);
    TB_TEST_REQUIRE(tb_shape2d_contact(&lying, &other, &contact));
    TB_TEST_EXPECT_FLOAT_NEAR(contact.normal.y, 1.0f, TOLERANCE);
    TB_TEST_EXPECT_FLOAT_NEAR(contact.depth, 0.25f, TOLERANCE);

    /* In one line, apart: no side's normal parts them, only an end's. */
    other =
        tb_shape2d_capsule(TB_LITERAL(tb_vec2){5.5f, 0.0f}, TB_LITERAL(tb_vec2){8.0f, 0.0f}, 0.25f);
    TB_TEST_EXPECT(!tb_shape2d_overlaps(&lying, &other));
    other =
        tb_shape2d_capsule(TB_LITERAL(tb_vec2){4.5f, 0.0f}, TB_LITERAL(tb_vec2){8.0f, 0.0f}, 0.25f);
    TB_TEST_REQUIRE(tb_shape2d_contact(&lying, &other, &contact));
    TB_TEST_EXPECT_FLOAT_NEAR(contact.normal.x, 1.0f, TOLERANCE);
    TB_TEST_EXPECT_FLOAT_NEAR(contact.depth, 0.25f, TOLERANCE);

    /* A capsule of no length is a circle. */
    other =
        tb_shape2d_capsule(TB_LITERAL(tb_vec2){2.0f, 1.0f}, TB_LITERAL(tb_vec2){2.0f, 1.0f}, 0.75f);
    TB_TEST_REQUIRE(tb_shape2d_contact(&lying, &other, &contact));
    TB_TEST_EXPECT_FLOAT_NEAR(contact.depth, 0.25f, TOLERANCE);
}

/* A polygon's corners may turn either way, and give the same answers. */
TB_TEST(collision2d, a_polygon_turned_either_way_overlaps_alike)
{
    tb_vec2 reversed[6] = TB_ZERO;
    const tb_shape2d circle = tb_shape2d_circle(TB_LITERAL(tb_vec2){2.5f, 0.0f}, 1.0f);
    tb_contact2d forward = TB_ZERO;
    tb_contact2d backward = TB_ZERO;

    for (size_t index = 0; index < 6; index++)
    {
        reversed[index] = hexagon[5 - index];
    }
    const tb_shape2d one = tb_shape2d_polygon(hexagon, 6);
    const tb_shape2d other = tb_shape2d_polygon(reversed, 6);
    TB_TEST_REQUIRE(tb_shape2d_contact(&one, &circle, &forward));
    TB_TEST_REQUIRE(tb_shape2d_contact(&other, &circle, &backward));
    TB_TEST_EXPECT_FLOAT_NEAR(forward.depth, 0.5f, TOLERANCE);
    TB_TEST_EXPECT_FLOAT_NEAR(forward.normal.x, 1.0f, TOLERANCE);
    TB_TEST_EXPECT_FLOAT_NEAR(backward.depth, forward.depth, TOLERANCE);
    TB_TEST_EXPECT_FLOAT_NEAR(backward.normal.x, forward.normal.x, TOLERANCE);
}

/* How far apart two simple shapes are, by the formula of each pair. */
static float gap_between_circles(tb_circle2d a, tb_circle2d b)
{
    return tb_vec2_distance(a.center, b.center) - a.radius - b.radius;
}

static float gap_between_circle_and_box(tb_circle2d circle, tb_aabb2d box)
{
    const tb_vec2 nearest = {tb_clamp(circle.center.x, box.minimum.x, box.maximum.x),
                             tb_clamp(circle.center.y, box.minimum.y, box.maximum.y)};

    return tb_vec2_distance(circle.center, nearest) - circle.radius;
}

/* Circles, and circles against boxes, have formulas of their own that share
 * nothing with the routine every pair goes through. */
TB_TEST(collision2d, simple_pairs_overlap_as_their_formulas_say)
{
    for (size_t round = 0; round < 4000; round++)
    {
        const tb_circle2d first = {random_point(-5.0f, 5.0f), random_between(0.0f, 2.0f)};
        const tb_circle2d second = {random_point(-5.0f, 5.0f), random_between(0.0f, 2.0f)};
        const tb_aabb2d box = random_box(-5.0f, 5.0f, 4.0f);
        const tb_shape2d a = tb_shape2d_circle(first.center, first.radius);
        const tb_shape2d b = tb_shape2d_circle(second.center, second.radius);
        const tb_shape2d c = tb_shape2d_box(box);
        tb_contact2d contact = TB_ZERO;

        TB_TEST_CONTEXT("round %zu", round);
        float gap = gap_between_circles(first, second);
        if (fabsf(gap) > TOLERANCE)
        {
            TB_TEST_EXPECT(tb_shape2d_overlaps(&a, &b) == (gap < 0.0f));
        }
        if (gap < -TOLERANCE && tb_shape2d_contact(&a, &b, &contact))
        {
            TB_TEST_EXPECT_FLOAT_NEAR(contact.depth, -gap, TOLERANCE);
        }
        gap = gap_between_circle_and_box(first, box);
        if (fabsf(gap) > TOLERANCE)
        {
            TB_TEST_EXPECT(tb_shape2d_overlaps(&a, &c) == (gap < 0.0f));
            TB_TEST_EXPECT(tb_shape2d_overlaps(&c, &a) == (gap < 0.0f));
        }
        /* With the center outside the box, the depth is what the gap lacks. */
        if (gap < -TOLERANCE && gap > -first.radius + TOLERANCE &&
            tb_shape2d_contact(&a, &c, &contact))
        {
            TB_TEST_EXPECT_FLOAT_NEAR(contact.depth, -gap, TOLERANCE);
        }
        const tb_aabb2d other = random_box(-5.0f, 5.0f, 4.0f);
        const tb_shape2d d = tb_shape2d_box(other);
        TB_TEST_EXPECT(tb_shape2d_overlaps(&c, &d) == tb_aabb2d_overlaps(box, other));
    }
}

/* Whatever two shapes are, a contact is the shortest way apart: moved by a
 * little more they no longer overlap, and by a little less they still do;
 * and it is the same contact from the other side. */
TB_TEST(collision2d, parting_any_two_shapes_by_their_contact_leaves_them_touching)
{
    size_t contacts = 0;

    for (size_t round = 0; round < 6000; round++)
    {
        shape_storage storage_a = TB_ZERO;
        shape_storage storage_b = TB_ZERO;
        shape_storage storage_moved = TB_ZERO;
        const tb_shape2d a = random_shape(&storage_a);
        const tb_shape2d b = random_shape(&storage_b);
        tb_contact2d contact = TB_ZERO;
        tb_contact2d reverse = TB_ZERO;

        TB_TEST_CONTEXT("round %zu: types %d and %d", round, (int)a.type, (int)b.type);
        const bool overlapping = tb_shape2d_contact(&a, &b, &contact);
        TB_TEST_EXPECT(tb_shape2d_overlaps(&a, &b) == overlapping);
        TB_TEST_EXPECT(tb_shape2d_contact(&b, &a, &reverse) == overlapping);
        if (!overlapping)
        {
            continue;
        }
        contacts++;
        TB_TEST_EXPECT_FLOAT_NEAR(tb_vec2_length(contact.normal), 1.0f, TOLERANCE);
        TB_TEST_EXPECT_FLOAT(contact.depth, >=, 0.0f);
        TB_TEST_EXPECT_FLOAT_NEAR(reverse.depth, contact.depth, 4.0f * TOLERANCE);
        const tb_shape2d apart = moved_shape(
            &b, tb_vec2_scale(contact.normal, contact.depth + 8.0f * TOLERANCE), &storage_moved);
        TB_TEST_EXPECT(!tb_shape2d_overlaps(&a, &apart));
        if (contact.depth > 16.0f * TOLERANCE)
        {
            const tb_shape2d nearer =
                moved_shape(&b, tb_vec2_scale(contact.normal, contact.depth - 8.0f * TOLERANCE),
                            &storage_moved);
            TB_TEST_EXPECT(tb_shape2d_overlaps(&a, &nearer));
        }
    }
    /* The rounds did test something. */
    TB_TEST_EXPECT_UINT(contacts, >, 1000);
}

static void contact_with_a_polygon_of_two_corners(void *context)
{
    tb_contact2d contact = TB_ZERO;
    tb_shape2d broken = {.type = TB_SHAPE2D_POLYGON};
    const tb_shape2d circle = tb_shape2d_circle(TB_LITERAL(tb_vec2){0.0f, 0.0f}, 1.0f);

    (void)context;
    broken.as.polygon = TB_LITERAL(tb_polygon2d){triangle, 2};
    (void)tb_shape2d_contact(&broken, &circle, &contact);
}

TB_TEST(collision2d, a_polygon_of_two_corners_is_a_contract_violation)
{
    if (!tb_assert_library_enabled())
    {
        TB_TEST_SKIP("assertions disabled");
    }
    TB_TEST_EXPECT_TRAP(contact_with_a_polygon_of_two_corners, NULL, "three corners");
}

/* ---------------------------------------------------------------------------
 * Rays.
 * ------------------------------------------------------------------------- */

TB_TEST(collision2d, a_ray_meets_each_shape_where_it_enters)
{
    const tb_ray2d ray = {.origin = {-5.0f, 0.5f}, .direction = {2.0f, 0.0f}};
    tb_ray2d_hit hit = {0};

    /* A distance counts in lengths of the direction. */
    tb_shape2d shape = tb_shape2d_box(tb_aabb2d_from_rect(1.0f, 0.0f, 2.0f, 2.0f));
    TB_TEST_REQUIRE(tb_shape2d_raycast(&shape, ray, INFINITY, &hit));
    TB_TEST_EXPECT_FLOAT_NEAR(hit.t, 3.0f, TOLERANCE);
    TB_TEST_EXPECT_FLOAT_NEAR(hit.point.x, 1.0f, TOLERANCE);
    TB_TEST_EXPECT_FLOAT(hit.normal.x, ==, -1.0f);
    TB_TEST_EXPECT_FLOAT(hit.normal.y, ==, 0.0f);

    shape = tb_shape2d_circle(TB_LITERAL(tb_vec2){3.0f, 0.5f}, 2.0f);
    TB_TEST_REQUIRE(tb_shape2d_raycast(&shape, ray, INFINITY, &hit));
    TB_TEST_EXPECT_FLOAT_NEAR(hit.t, 3.0f, TOLERANCE);
    TB_TEST_EXPECT_FLOAT_NEAR(hit.normal.x, -1.0f, TOLERANCE);

    /* A capsule standing in the way is met on its side; one lying along
     * the ray, on the round of its end. */
    shape =
        tb_shape2d_capsule(TB_LITERAL(tb_vec2){2.0f, -3.0f}, TB_LITERAL(tb_vec2){2.0f, 3.0f}, 1.0f);
    TB_TEST_REQUIRE(tb_shape2d_raycast(&shape, ray, INFINITY, &hit));
    TB_TEST_EXPECT_FLOAT_NEAR(hit.t, 3.0f, TOLERANCE);
    TB_TEST_EXPECT_FLOAT_NEAR(hit.normal.x, -1.0f, TOLERANCE);
    shape =
        tb_shape2d_capsule(TB_LITERAL(tb_vec2){2.0f, 0.5f}, TB_LITERAL(tb_vec2){6.0f, 0.5f}, 1.0f);
    TB_TEST_REQUIRE(tb_shape2d_raycast(&shape, ray, INFINITY, &hit));
    TB_TEST_EXPECT_FLOAT_NEAR(hit.t, 3.0f, TOLERANCE);

    shape = tb_shape2d_polygon(diamond, 4);
    TB_TEST_REQUIRE(tb_shape2d_raycast(&shape, ray, INFINITY, &hit));
    TB_TEST_EXPECT_FLOAT_NEAR(hit.point.x, -0.5f, TOLERANCE);
    TB_TEST_EXPECT_FLOAT_NEAR(hit.normal.x, -0.70710678f, TOLERANCE);
    TB_TEST_EXPECT_FLOAT_NEAR(hit.normal.y, 0.70710678f, TOLERANCE);
}

/* A segment is a ray cast as far as 1; a ray that starts inside meets at
 * once, with no normal; one that goes away, or passes beside, meets nothing
 * and leaves the hit alone. */
TB_TEST(collision2d, a_ray_stops_short_starts_inside_and_misses)
{
    const tb_shape2d box = tb_shape2d_box(tb_aabb2d_from_rect(1.0f, 0.0f, 2.0f, 2.0f));
    const tb_shape2d circle = tb_shape2d_circle(TB_LITERAL(tb_vec2){2.0f, 1.0f}, 1.0f);
    const tb_shape2d capsule =
        tb_shape2d_capsule(TB_LITERAL(tb_vec2){1.0f, 1.0f}, TB_LITERAL(tb_vec2){3.0f, 1.0f}, 0.5f);
    const tb_shape2d polygon = tb_shape2d_polygon(diamond, 4);
    const tb_shape2d *const shapes[] = {&box, &circle, &capsule, &polygon};
    tb_ray2d_hit hit = {.t = 55.0f};

    const tb_ray2d segment = {.origin = {-2.0f, 1.0f}, .direction = {2.5f, 0.0f}};
    TB_TEST_EXPECT(!tb_shape2d_raycast(&box, segment, 1.0f, &hit));
    TB_TEST_EXPECT_FLOAT(hit.t, ==, 55.0f);
    TB_TEST_EXPECT(tb_shape2d_raycast(&box, segment, 1.2f, &hit));
    TB_TEST_EXPECT_FLOAT_NEAR(hit.t, 1.2f, TOLERANCE);

    for (size_t index = 0; index < TB_TEST_COUNT_OF(shapes); index++)
    {
        const tb_vec2 inside =
            index == 3 ? TB_LITERAL(tb_vec2){0.25f, 0.0f} : TB_LITERAL(tb_vec2){2.0f, 1.0f};
        const tb_ray2d from_inside = {.origin = inside, .direction = {0.3f, 1.0f}};
        const tb_ray2d away = {.origin = {-8.0f, 0.5f}, .direction = {-1.0f, 0.1f}};
        const tb_ray2d beside = {.origin = {-8.0f, 9.0f}, .direction = {1.0f, 0.0f}};

        TB_TEST_CONTEXT("shape %zu", index);
        TB_TEST_REQUIRE(tb_shape2d_raycast(shapes[index], from_inside, INFINITY, &hit));
        TB_TEST_EXPECT_FLOAT(hit.t, ==, 0.0f);
        TB_TEST_EXPECT_FLOAT(tb_vec2_length(hit.normal), ==, 0.0f);
        TB_TEST_EXPECT(!tb_shape2d_raycast(shapes[index], away, INFINITY, &hit));
        TB_TEST_EXPECT(!tb_shape2d_raycast(shapes[index], beside, INFINITY, &hit));
    }
}

/* A march along the ray in small steps finds the same first point, for
 * every type of shape. */
TB_TEST(collision2d, a_ray_meets_what_a_march_along_it_finds)
{
    enum
    {
        STEPS = 400
    };
    size_t hits = 0;

    for (size_t round = 0; round < 1500; round++)
    {
        shape_storage storage = TB_ZERO;
        const tb_shape2d shape = random_shape(&storage);
        const tb_ray2d ray = {.origin = {random_ragged(-8.0f, 8.0f), random_ragged(-8.0f, 8.0f)},
                              .direction = {random_ragged(-6.0f, 6.0f) - 0.013f,
                                            random_ragged(-6.0f, 6.0f) + 0.017f}};
        const float max_t = 2.0f;
        const float length = tb_vec2_length(ray.direction);
        tb_ray2d_hit hit = {0};
        float first_inside = -1.0f;

        TB_TEST_CONTEXT("round %zu: type %d", round, (int)shape.type);
        const bool met = tb_shape2d_raycast(&shape, ray, max_t, &hit);
        /* A point is well inside when a small circle around it overlaps by
         * more than its radius: rounding at the edge is not a failure. */
        for (int step = 0; step <= STEPS && first_inside < 0.0f; step++)
        {
            const float t = max_t * (float)step / (float)STEPS;
            const tb_shape2d probe =
                tb_shape2d_circle(tb_vec2_add(ray.origin, tb_vec2_scale(ray.direction, t)), 0.01f);
            tb_contact2d contact = TB_ZERO;

            if (tb_shape2d_contact(&probe, &shape, &contact) && contact.depth > 0.03f)
            {
                first_inside = t;
            }
        }
        if (!met)
        {
            TB_TEST_EXPECT_FLOAT(first_inside, <, 0.0f);
            continue;
        }
        hits++;
        TB_TEST_EXPECT_FLOAT(hit.t, >=, 0.0f);
        TB_TEST_EXPECT_FLOAT(hit.t, <=, max_t);
        /* Nothing is well inside before the hit, and the hit is on the shape. */
        if (first_inside >= 0.0f)
        {
            TB_TEST_EXPECT_FLOAT(first_inside, >=, hit.t - 0.001f);
            TB_TEST_EXPECT_FLOAT(first_inside, <=,
                                 hit.t + max_t / (float)STEPS + 0.05f / length + 0.4f);
        }
        const tb_shape2d at_hit = tb_shape2d_circle(hit.point, 0.002f);
        TB_TEST_EXPECT(tb_shape2d_overlaps(&at_hit, &shape));
        if (hit.t > 0.0f)
        {
            TB_TEST_EXPECT_FLOAT_NEAR(tb_vec2_length(hit.normal), 1.0f, TOLERANCE);
            TB_TEST_EXPECT_FLOAT(tb_vec2_dot(hit.normal, ray.direction), <=, 0.0f);
            /* Just before it, the ray is still outside. */
            const tb_shape2d before = tb_shape2d_circle(
                tb_vec2_add(ray.origin, tb_vec2_scale(ray.direction, hit.t - 0.01f / length)),
                0.0f);
            TB_TEST_EXPECT(!tb_shape2d_overlaps(&before, &shape) || hit.t < 0.01f / length);
        }
    }
    TB_TEST_EXPECT_UINT(hits, >, 100);
}

/* ---------------------------------------------------------------------------
 * Sweeps.
 * ------------------------------------------------------------------------- */

TB_TEST(collision2d, a_swept_box_meets_at_its_time_of_impact)
{
    const tb_aabb2d box = tb_aabb2d_from_rect(0.0f, 0.0f, 1.0f, 1.0f);
    const tb_aabb2d wall = tb_aabb2d_from_rect(3.0f, -1.0f, 1.0f, 4.0f);
    tb_sweep2d_hit hit = {.t = 9.0f};

    /* Two units to the wall, of a motion of four. */
    TB_TEST_REQUIRE(tb_aabb2d_sweep(box, TB_LITERAL(tb_vec2){4.0f, 0.5f}, wall, &hit));
    TB_TEST_EXPECT_FLOAT(hit.t, ==, 0.5f);
    TB_TEST_EXPECT_FLOAT(hit.normal.x, ==, -1.0f);
    TB_TEST_EXPECT_FLOAT(hit.normal.y, ==, 0.0f);
    TB_TEST_EXPECT_FLOAT(hit.depth, ==, 0.0f);

    /* Short of it, away from it and past its end: nothing, and the hit is
     * left alone. */
    hit.t = 9.0f;
    TB_TEST_EXPECT(!tb_aabb2d_sweep(box, TB_LITERAL(tb_vec2){1.5f, 0.0f}, wall, &hit));
    TB_TEST_EXPECT(!tb_aabb2d_sweep(box, TB_LITERAL(tb_vec2){-4.0f, 0.0f}, wall, &hit));
    TB_TEST_EXPECT(!tb_aabb2d_sweep(box, TB_LITERAL(tb_vec2){4.0f, 12.0f}, wall, &hit));
    TB_TEST_EXPECT(!tb_aabb2d_sweep(box, TB_LITERAL(tb_vec2){0.0f, 0.0f}, wall, &hit));
    TB_TEST_EXPECT_FLOAT(hit.t, ==, 9.0f);

    /* From above, onto its top. */
    const tb_aabb2d floor = tb_aabb2d_from_rect(-4.0f, 3.0f, 8.0f, 1.0f);
    TB_TEST_REQUIRE(tb_aabb2d_sweep(box, TB_LITERAL(tb_vec2){1.0f, 8.0f}, floor, &hit));
    TB_TEST_EXPECT_FLOAT(hit.t, ==, 0.25f);
    TB_TEST_EXPECT_FLOAT(hit.normal.y, ==, -1.0f);

    /* Past a corner by a hair's breadth: the boxes never share area. */
    const tb_aabb2d corner = tb_aabb2d_from_rect(1.0f, 1.0f, 1.0f, 1.0f);
    TB_TEST_EXPECT(!tb_aabb2d_sweep(box, TB_LITERAL(tb_vec2){2.0f, -2.0f}, corner, &hit));
    TB_TEST_EXPECT(!tb_aabb2d_sweep(box, TB_LITERAL(tb_vec2){1.0f, 1.0f}, corner, &hit) ||
                   hit.t == 0.0f);
}

/* What lets a character stand and walk: a box that rests on a floor slides
 * along it, is stopped going into it, and is free to leave. */
TB_TEST(collision2d, a_box_that_touches_slides_along_and_is_held_only_going_in)
{
    const tb_aabb2d floor = tb_aabb2d_from_rect(-4.0f, 1.0f, 8.0f, 1.0f);
    const tb_aabb2d resting = tb_aabb2d_from_rect(0.0f, 0.0f, 1.0f, 1.0f);
    tb_sweep2d_hit hit = {0};

    TB_TEST_EXPECT(!tb_aabb2d_sweep(resting, TB_LITERAL(tb_vec2){3.0f, 0.0f}, floor, &hit));
    TB_TEST_EXPECT(!tb_aabb2d_sweep(resting, TB_LITERAL(tb_vec2){3.0f, -2.0f}, floor, &hit));
    TB_TEST_REQUIRE(tb_aabb2d_sweep(resting, TB_LITERAL(tb_vec2){3.0f, 0.5f}, floor, &hit));
    TB_TEST_EXPECT_FLOAT(hit.t, ==, 0.0f);
    TB_TEST_EXPECT_FLOAT(hit.normal.y, ==, -1.0f);
    TB_TEST_EXPECT_FLOAT(hit.depth, ==, 0.0f);

    /* A box that begins inside is held only from going farther in, by the
     * face it is nearest to leaving through, and says how deep it is. */
    const tb_aabb2d sunk = tb_aabb2d_from_rect(0.0f, 0.25f, 1.0f, 1.0f);
    TB_TEST_REQUIRE(tb_aabb2d_sweep(sunk, TB_LITERAL(tb_vec2){0.0f, 1.0f}, floor, &hit));
    TB_TEST_EXPECT_FLOAT(hit.t, ==, 0.0f);
    TB_TEST_EXPECT_FLOAT(hit.normal.y, ==, -1.0f);
    TB_TEST_EXPECT_FLOAT(hit.depth, ==, 0.25f);
    TB_TEST_EXPECT(!tb_aabb2d_sweep(sunk, TB_LITERAL(tb_vec2){0.0f, -1.0f}, floor, &hit));
    TB_TEST_EXPECT(!tb_aabb2d_sweep(sunk, TB_LITERAL(tb_vec2){2.0f, 0.0f}, floor, &hit));
}

static bool shares_area(tb_aabb2d a, tb_aabb2d b)
{
    return a.minimum.x < b.maximum.x && a.maximum.x > b.minimum.x && a.minimum.y < b.maximum.y &&
           a.maximum.y > b.minimum.y;
}

/* A box moved in small steps first shares area with its target just after
 * the time the sweep gives, and never does when the sweep meets nothing. */
TB_TEST(collision2d, a_swept_box_meets_what_small_steps_find)
{
    enum
    {
        STEPS = 2000
    };
    size_t hits = 0;

    for (size_t round = 0; round < 3000; round++)
    {
        const tb_aabb2d box = random_box(-6.0f, 6.0f, 2.0f);
        const tb_aabb2d target = random_box(-6.0f, 6.0f, 4.0f);
        const tb_vec2 motion = random_point(-10.0f, 10.0f);
        tb_sweep2d_hit hit = {0};
        float first_step = -1.0f;

        if (shares_area(box, target))
        {
            continue;
        }
        TB_TEST_CONTEXT("round %zu", round);
        const bool met = tb_aabb2d_sweep(box, motion, target, &hit);
        for (int step = 1; step <= STEPS && first_step < 0.0f; step++)
        {
            const float t = (float)step / (float)STEPS;
            const tb_aabb2d moved = tb_aabb2d_translate(box, tb_vec2_scale(motion, t));
            /* A shared sliver thinner than rounding is not area. */
            const tb_aabb2d inner = {
                .minimum = tb_vec2_add(moved.minimum, TB_LITERAL(tb_vec2){TOLERANCE, TOLERANCE}),
                .maximum = tb_vec2_sub(moved.maximum, TB_LITERAL(tb_vec2){TOLERANCE, TOLERANCE})};

            if (shares_area(inner, target))
            {
                first_step = t;
            }
        }
        if (!met)
        {
            TB_TEST_EXPECT_FLOAT(first_step, <, 0.0f);
            continue;
        }
        hits++;
        TB_TEST_EXPECT_FLOAT(hit.depth, ==, 0.0f);
        TB_TEST_EXPECT_FLOAT(hit.t, >=, 0.0f);
        TB_TEST_EXPECT_FLOAT(hit.t, <=, 1.0f);
        TB_TEST_EXPECT_FLOAT(tb_vec2_dot(hit.normal, motion), <, 0.0f);
        /* At the time of impact the boxes touch and share no area. */
        const tb_aabb2d at_impact = tb_aabb2d_translate(box, tb_vec2_scale(motion, hit.t));
        const tb_aabb2d inner = {
            .minimum = tb_vec2_add(at_impact.minimum, TB_LITERAL(tb_vec2){TOLERANCE, TOLERANCE}),
            .maximum = tb_vec2_sub(at_impact.maximum, TB_LITERAL(tb_vec2){TOLERANCE, TOLERANCE})};
        TB_TEST_EXPECT(!shares_area(inner, target));
        if (first_step >= 0.0f)
        {
            TB_TEST_EXPECT_FLOAT(first_step, >=, hit.t - 1.0f / (float)STEPS);
        }
    }
    TB_TEST_EXPECT_UINT(hits, >, 200);
}

/* ---------------------------------------------------------------------------
 * Tiles.
 * ------------------------------------------------------------------------- */

enum
{
    MAP_COLUMNS = 12,
    MAP_ROWS = 8
};

/* A room: `#` is solid, `=` is one-way, anything else is empty. */
static const char *const room[MAP_ROWS] = {
    "############", "#..........#", "#..........#", "#...==.....#",
    "#.......##.#", "#..#.......#", "#..#.......#", "############",
};

typedef struct map
{
    uint8_t cells[MAP_COLUMNS * MAP_ROWS];
    tb_tiles2d tiles;
} map;

/* The room as a grid of cells 16 units a side, its corner at (32, 16). */
static void make_room(map *made)
{
    for (int32_t row = 0; row < MAP_ROWS; row++)
    {
        for (int32_t column = 0; column < MAP_COLUMNS; column++)
        {
            const char tile = room[row][column];
            uint8_t flags = 0;

            if (tile == '#')
            {
                flags = TB_TILE2D_SOLID;
            }
            else if (tile == '=')
            {
                flags = TB_TILE2D_ONE_WAY;
            }
            made->cells[row * MAP_COLUMNS + column] = flags;
        }
    }
    made->tiles = TB_LITERAL(tb_tiles2d){.origin = {32.0f, 16.0f},
                                         .cell = {16.0f, 16.0f},
                                         .columns = MAP_COLUMNS,
                                         .rows = MAP_ROWS,
                                         .cells = made->cells};
}

/* A grid of random walls, a third of it solid, at a ragged origin. */
static void make_random_map(map *made)
{
    for (size_t index = 0; index < TB_TEST_COUNT_OF(made->cells); index++)
    {
        made->cells[index] = tb_test_random_below(3) == 0 ? (uint8_t)TB_TILE2D_SOLID : (uint8_t)0;
    }
    made->tiles = TB_LITERAL(tb_tiles2d){.origin = {-3.5f, 2.25f},
                                         .cell = {1.5f, 1.25f},
                                         .columns = MAP_COLUMNS,
                                         .rows = MAP_ROWS,
                                         .cells = made->cells};
}

static uint8_t checkerboard_at(void *user, int32_t column, int32_t row)
{
    size_t *const asked = (size_t *)user;

    (*asked)++;
    return (column + row) % 2 == 0 ? (uint8_t)TB_TILE2D_SOLID : (uint8_t)0;
}

TB_TEST(collision2d_tiles, a_grid_knows_its_cells_and_nothing_outside)
{
    map made = TB_ZERO;
    tb_tile2d_cell cell = {0};

    make_room(&made);
    TB_TEST_EXPECT_UINT(tb_tiles2d_flags_at(&made.tiles, 0, 0), ==, TB_TILE2D_SOLID);
    TB_TEST_EXPECT_UINT(tb_tiles2d_flags_at(&made.tiles, 1, 1), ==, 0);
    TB_TEST_EXPECT_UINT(tb_tiles2d_flags_at(&made.tiles, 4, 3), ==, TB_TILE2D_ONE_WAY);
    TB_TEST_EXPECT_UINT(tb_tiles2d_flags_at(&made.tiles, -1, 0), ==, 0);
    TB_TEST_EXPECT_UINT(tb_tiles2d_flags_at(&made.tiles, 0, MAP_ROWS), ==, 0);

    TB_TEST_EXPECT(
        tb_tiles2d_cell_of(&made.tiles, TB_LITERAL(tb_vec2){32.0f + 40.0f, 16.0f + 20.0f}, &cell));
    TB_TEST_EXPECT_INT(cell.column, ==, 2);
    TB_TEST_EXPECT_INT(cell.row, ==, 1);
    TB_TEST_EXPECT(!tb_tiles2d_cell_of(&made.tiles, TB_LITERAL(tb_vec2){31.0f, 16.0f}, &cell));
    TB_TEST_EXPECT_INT(cell.column, ==, -1);
    const tb_aabb2d bounds = tb_tiles2d_cell_bounds(&made.tiles, 2, 1);
    TB_TEST_EXPECT_FLOAT(bounds.minimum.x, ==, 64.0f);
    TB_TEST_EXPECT_FLOAT(bounds.maximum.y, ==, 48.0f);

    /* Tiles the caller keeps in a form of its own are asked for; a grid
     * with neither is empty. */
    size_t asked = 0;
    tb_tiles2d asking = {
        .cell = {1.0f, 1.0f}, .columns = 4, .rows = 4, .at = checkerboard_at, .user = &asked};
    TB_TEST_EXPECT_UINT(tb_tiles2d_flags_at(&asking, 2, 2), ==, TB_TILE2D_SOLID);
    TB_TEST_EXPECT_UINT(tb_tiles2d_flags_at(&asking, 2, 1), ==, 0);
    TB_TEST_EXPECT_UINT(tb_tiles2d_flags_at(&asking, 9, 9), ==, 0);
    TB_TEST_EXPECT_UINT(asked, ==, 2);
    asking.at = NULL;
    TB_TEST_EXPECT_UINT(tb_tiles2d_flags_at(&asking, 2, 2), ==, 0);
}

/* A box finds the solid cells it shares area with, not those it touches,
 * and counts more than it has room to write. */
TB_TEST(collision2d_tiles, a_query_finds_the_solid_cells_a_box_shares_area_with)
{
    map made = TB_ZERO;
    tb_tile2d_cell cells[8] = TB_ZERO;

    make_room(&made);
    /* Exactly the cell (1, 1), which is empty: its walls are only touched. */
    TB_TEST_EXPECT_UINT(
        tb_tiles2d_query(&made.tiles, tb_aabb2d_from_rect(48.0f, 32.0f, 16.0f, 16.0f), cells, 8),
        ==, 0);
    /* A unit into the corner: the three cells of it. */
    TB_TEST_EXPECT_UINT(
        tb_tiles2d_query(&made.tiles, tb_aabb2d_from_rect(47.0f, 31.0f, 16.0f, 16.0f), cells, 8),
        ==, 3);
    TB_TEST_EXPECT_INT(cells[0].column, ==, 0);
    TB_TEST_EXPECT_INT(cells[0].row, ==, 0);
    TB_TEST_EXPECT_INT(cells[1].column, ==, 1);
    TB_TEST_EXPECT_INT(cells[2].row, ==, 1);
    TB_TEST_EXPECT_UINT(
        tb_tiles2d_query(&made.tiles, tb_aabb2d_from_rect(47.0f, 31.0f, 16.0f, 16.0f), cells, 1),
        ==, 3);
    TB_TEST_EXPECT_UINT(
        tb_tiles2d_query(&made.tiles, tb_aabb2d_from_rect(47.0f, 31.0f, 16.0f, 16.0f), NULL, 0), ==,
        3);
    /* One-way tiles are not seen, and outside the grid there is nothing. */
    TB_TEST_EXPECT_UINT(tb_tiles2d_query(&made.tiles,
                                         tb_aabb2d_from_rect(32.0f + 4.5f * 16.0f,
                                                             16.0f + 3.2f * 16.0f, 8.0f, 8.0f),
                                         cells, 8),
                        ==, 0);
    TB_TEST_EXPECT_UINT(
        tb_tiles2d_query(&made.tiles, tb_aabb2d_from_rect(-900.0f, 0.0f, 50.0f, 50.0f), cells, 8),
        ==, 0);

    for (size_t round = 0; round < 400; round++)
    {
        map random = TB_ZERO;
        size_t expected = 0;

        make_random_map(&random);
        const tb_aabb2d box = random_box(-6.0f, 16.0f, 6.0f);
        TB_TEST_CONTEXT("round %zu", round);
        for (int32_t row = 0; row < MAP_ROWS; row++)
        {
            for (int32_t column = 0; column < MAP_COLUMNS; column++)
            {
                if (tb_tiles2d_flags_at(&random.tiles, column, row) != 0 &&
                    shares_area(box, tb_tiles2d_cell_bounds(&random.tiles, column, row)))
                {
                    expected++;
                }
            }
        }
        TB_TEST_EXPECT_UINT(tb_tiles2d_query(&random.tiles, box, NULL, 0), ==, expected);
    }
}

TB_TEST(collision2d_tiles, a_ray_steps_to_the_first_solid_cell)
{
    map made = TB_ZERO;
    tb_ray2d_hit hit = {0};
    tb_tile2d_cell cell = {0};

    make_room(&made);
    /* From the room's middle to the right: its far wall, past the one-way
     * tiles' row. */
    const tb_ray2d right = {.origin = {32.0f + 24.0f, 16.0f + 56.0f}, .direction = {1.0f, 0.0f}};
    TB_TEST_REQUIRE(tb_tiles2d_raycast(&made.tiles, right, INFINITY, &hit, &cell));
    TB_TEST_EXPECT_FLOAT_NEAR(hit.point.x, 32.0f + 11.0f * 16.0f, TOLERANCE);
    TB_TEST_EXPECT_FLOAT(hit.normal.x, ==, -1.0f);
    TB_TEST_EXPECT_INT(cell.column, ==, 11);
    TB_TEST_EXPECT_INT(cell.row, ==, 3);
    TB_TEST_EXPECT(!tb_tiles2d_raycast(&made.tiles, right, 100.0f, &hit, NULL));

    /* Down onto the block in the floor. */
    const tb_ray2d down = {.origin = {32.0f + 3.5f * 16.0f, 16.0f + 24.0f},
                           .direction = {0.0f, 2.0f}};
    TB_TEST_REQUIRE(tb_tiles2d_raycast(&made.tiles, down, INFINITY, &hit, &cell));
    TB_TEST_EXPECT_FLOAT_NEAR(hit.point.y, 16.0f + 5.0f * 16.0f, TOLERANCE);
    TB_TEST_EXPECT_FLOAT(hit.normal.y, ==, -1.0f);
    TB_TEST_EXPECT_INT(cell.row, ==, 5);

    /* From outside: the wall's outer face. From inside a wall: at once. */
    const tb_ray2d from_outside = {.origin = {0.0f, 16.0f + 40.0f}, .direction = {4.0f, 0.0f}};
    TB_TEST_REQUIRE(tb_tiles2d_raycast(&made.tiles, from_outside, INFINITY, &hit, &cell));
    TB_TEST_EXPECT_FLOAT_NEAR(hit.t, 8.0f, TOLERANCE);
    TB_TEST_EXPECT_INT(cell.column, ==, 0);
    const tb_ray2d from_wall = {.origin = {40.0f, 24.0f}, .direction = {1.0f, 1.0f}};
    TB_TEST_REQUIRE(tb_tiles2d_raycast(&made.tiles, from_wall, INFINITY, &hit, &cell));
    TB_TEST_EXPECT_FLOAT(hit.t, ==, 0.0f);
    TB_TEST_EXPECT_FLOAT(tb_vec2_length(hit.normal), ==, 0.0f);

    /* A ray that never reaches the grid, and a grid with no cells. */
    const tb_ray2d away = {.origin = {0.0f, 0.0f}, .direction = {-1.0f, -1.0f}};
    TB_TEST_EXPECT(!tb_tiles2d_raycast(&made.tiles, away, INFINITY, &hit, &cell));
    made.tiles.columns = 0;
    TB_TEST_EXPECT(!tb_tiles2d_raycast(&made.tiles, right, INFINITY, &hit, &cell));
}

/* A ray against every solid cell's box finds the same first one. */
TB_TEST(collision2d_tiles, a_ray_meets_what_every_cell_tested_finds)
{
    size_t hits = 0;

    for (size_t round = 0; round < 2000; round++)
    {
        map random = TB_ZERO;
        const tb_ray2d ray = {.origin = {random_ragged(-8.0f, 18.0f), random_ragged(-2.0f, 16.0f)},
                              .direction = {random_ragged(-9.0f, 9.0f) - 0.011f,
                                            random_ragged(-9.0f, 9.0f) + 0.019f}};
        const float max_t = 3.0f;
        tb_ray2d_hit hit = {0};
        float nearest = INFINITY;

        make_random_map(&random);
        TB_TEST_CONTEXT("round %zu", round);
        for (int32_t row = 0; row < MAP_ROWS; row++)
        {
            for (int32_t column = 0; column < MAP_COLUMNS; column++)
            {
                const tb_shape2d box =
                    tb_shape2d_box(tb_tiles2d_cell_bounds(&random.tiles, column, row));
                tb_ray2d_hit found = {0};

                if (tb_tiles2d_flags_at(&random.tiles, column, row) != 0 &&
                    tb_shape2d_raycast(&box, ray, max_t, &found) && found.t < nearest)
                {
                    nearest = found.t;
                }
            }
        }
        const bool met = tb_tiles2d_raycast(&random.tiles, ray, max_t, &hit, NULL);
        TB_TEST_EXPECT(met == (nearest <= max_t));
        if (met && nearest <= max_t)
        {
            hits++;
            TB_TEST_EXPECT_FLOAT_NEAR(hit.t, nearest, TOLERANCE);
        }
    }
    TB_TEST_EXPECT_UINT(hits, >, 500);
}

/* The sweep over every cell, by the same rules: what the sweep of the cells
 * the motion passes must equal. */
static bool sweep_every_cell(const tb_tiles2d *tiles, tb_aabb2d box, tb_vec2 motion,
                             tb_sweep2d_hit *nearest)
{
    bool met = false;

    for (int32_t row = 0; row < tiles->rows; row++)
    {
        for (int32_t column = 0; column < tiles->columns; column++)
        {
            tb_sweep2d_hit found = {0};

            if ((tb_tiles2d_flags_at(tiles, column, row) & TB_TILE2D_SOLID) == 0 ||
                !tb_aabb2d_sweep(box, motion, tb_tiles2d_cell_bounds(tiles, column, row), &found))
            {
                continue;
            }
            const uint8_t neighbour = tb_tiles2d_flags_at(tiles, column + (int32_t)found.normal.x,
                                                          row + (int32_t)found.normal.y);
            if (found.depth == 0.0f && (neighbour & TB_TILE2D_SOLID) != 0)
            {
                continue;
            }
            if (!met || found.t < nearest->t)
            {
                met = true;
                *nearest = found;
            }
        }
    }
    return met;
}

TB_TEST(collision2d_tiles, a_sweep_meets_what_every_cell_swept_finds)
{
    size_t hits = 0;

    for (size_t round = 0; round < 3000; round++)
    {
        map random = TB_ZERO;
        const tb_aabb2d box = random_box(-6.0f, 16.0f, 2.0f);
        const tb_vec2 motion = random_point(-8.0f, 8.0f);
        tb_sweep2d_hit hit = {0};
        tb_sweep2d_hit expected = {0};
        tb_tile2d_cell cell = {0};

        make_random_map(&random);
        TB_TEST_CONTEXT("round %zu", round);
        const bool met = tb_tiles2d_sweep(&random.tiles, box, motion, &hit, &cell);
        TB_TEST_EXPECT(met == sweep_every_cell(&random.tiles, box, motion, &expected));
        if (met)
        {
            hits++;
            TB_TEST_EXPECT_FLOAT(hit.t, ==, expected.t);
            TB_TEST_EXPECT_FLOAT(hit.normal.x, ==, expected.normal.x);
            TB_TEST_EXPECT_FLOAT(hit.normal.y, ==, expected.normal.y);
            TB_TEST_EXPECT_UINT(tb_tiles2d_flags_at(&random.tiles, cell.column, cell.row), ==,
                                TB_TILE2D_SOLID);
        }
    }
    TB_TEST_EXPECT_UINT(hits, >, 800);
}

/* A one-way tile is landed on from above and passed every other way; with
 * y up, above is the other side. */
TB_TEST(collision2d_tiles, a_one_way_tile_holds_only_what_lands_on_it)
{
    map made = TB_ZERO;
    tb_sweep2d_hit hit = {0};
    tb_tile2d_cell cell = {0};

    make_room(&made);
    /* The one-way tiles are cells (4, 3) and (5, 3): their top is y 64. */
    const tb_aabb2d above = tb_aabb2d_from_rect(32.0f + 4.25f * 16.0f, 40.0f, 8.0f, 8.0f);
    TB_TEST_REQUIRE(
        tb_tiles2d_sweep(&made.tiles, above, TB_LITERAL(tb_vec2){0.0f, 32.0f}, &hit, &cell));
    TB_TEST_EXPECT_FLOAT(hit.t, ==, 0.5f);
    TB_TEST_EXPECT_FLOAT(hit.normal.y, ==, -1.0f);
    TB_TEST_EXPECT_INT(cell.column, ==, 4);
    TB_TEST_EXPECT_INT(cell.row, ==, 3);

    /* Up through it from below, across it from the side, and falling
     * while already in it. */
    const tb_aabb2d below = tb_aabb2d_from_rect(32.0f + 4.25f * 16.0f, 84.0f, 8.0f, 8.0f);
    TB_TEST_EXPECT(
        !tb_tiles2d_sweep(&made.tiles, below, TB_LITERAL(tb_vec2){0.0f, -24.0f}, &hit, &cell));
    const tb_aabb2d beside = tb_aabb2d_from_rect(32.0f + 3.0f * 16.0f, 68.0f, 8.0f, 8.0f);
    TB_TEST_EXPECT(
        !tb_tiles2d_sweep(&made.tiles, beside, TB_LITERAL(tb_vec2){20.0f, 0.0f}, &hit, &cell));
    const tb_aabb2d inside = tb_aabb2d_from_rect(32.0f + 4.25f * 16.0f, 60.0f, 8.0f, 8.0f);
    TB_TEST_EXPECT(
        !tb_tiles2d_sweep(&made.tiles, inside, TB_LITERAL(tb_vec2){0.0f, 4.0f}, &hit, &cell));

    made.tiles.y_up = true;
    TB_TEST_EXPECT(
        !tb_tiles2d_sweep(&made.tiles, above, TB_LITERAL(tb_vec2){0.0f, 32.0f}, &hit, &cell));
    TB_TEST_REQUIRE(
        tb_tiles2d_sweep(&made.tiles, below, TB_LITERAL(tb_vec2){0.0f, -24.0f}, &hit, &cell));
    TB_TEST_EXPECT_FLOAT(hit.normal.y, ==, 1.0f);
}

/* ---------------------------------------------------------------------------
 * The broad phase.
 * ------------------------------------------------------------------------- */

static int compare_pairs(const void *left, const void *right, void *context)
{
    const tb_broadphase2d_pair *const a = (const tb_broadphase2d_pair *)left;
    const tb_broadphase2d_pair *const b = (const tb_broadphase2d_pair *)right;

    (void)context;
    if (a->first != b->first)
    {
        return a->first < b->first ? -1 : 1;
    }
    if (a->second != b->second)
    {
        return a->second < b->second ? -1 : 1;
    }
    return 0;
}

static int compare_ids(const void *left, const void *right, void *context)
{
    const size_t a = *(const size_t *)left;
    const size_t b = *(const size_t *)right;

    (void)context;
    if (a == b)
    {
        return 0;
    }
    return a < b ? -1 : 1;
}

enum
{
    BOXES = 160,
    MOST_PAIRS = BOXES * BOXES / 2
};

/* Boxes of every size, some far larger than a cell, many on quarters. */
static void fill_boxes(tb_aabb2d *boxes, size_t count)
{
    for (size_t index = 0; index < count; index++)
    {
        const float most_size = tb_test_random_below(12) == 0 ? 60.0f : 6.0f;

        boxes[index] = random_box(-40.0f, 40.0f, most_size);
    }
}

/* The pairs and the regions of a broad phase are those of testing every
 * box against every other, whatever its cells and buckets. */
TB_TEST(collision2d_broadphase, it_finds_the_pairs_and_regions_that_testing_every_box_finds)
{
    static tb_aabb2d boxes[BOXES];
    static tb_broadphase2d_pair pairs[MOST_PAIRS];
    static tb_broadphase2d_pair expected[MOST_PAIRS];
    static size_t ids[BOXES];
    static size_t expected_ids[BOXES];
    static const float cell_sizes[] = {1.0f, 4.0f, 9.5f, 100.0f};
    static const size_t bucket_counts[] = {1, 16, 0};

    for (size_t round = 0; round < 24; round++)
    {
        tb_broadphase2d *const broadphase = tb_broadphase2d_create(
            TB_TEMPORARY(tb_broadphase2d_desc, .cell_size = cell_sizes[round % 4],
                         .bucket_count = bucket_counts[round % 3]));
        size_t expected_count = 0;

        TB_TEST_CONTEXT("round %zu", round);
        fill_boxes(boxes, BOXES);
        for (size_t index = 0; index < BOXES; index++)
        {
            tb_broadphase2d_insert(broadphase, index, boxes[index]);
            for (size_t other = 0; other < index; other++)
            {
                if (tb_aabb2d_overlaps(boxes[index], boxes[other]))
                {
                    expected[expected_count] = TB_LITERAL(tb_broadphase2d_pair){other, index};
                    expected_count++;
                }
            }
        }
        TB_TEST_EXPECT_UINT(tb_broadphase2d_count(broadphase), ==, BOXES);
        const size_t count = tb_broadphase2d_pairs(broadphase, pairs, MOST_PAIRS);
        TB_TEST_REQUIRE_UINT(count, ==, expected_count);
        tb_sort(pairs, count, sizeof(pairs[0]), compare_pairs, NULL);
        tb_sort(expected, expected_count, sizeof(expected[0]), compare_pairs, NULL);
        TB_TEST_EXPECT_BYTES(pairs, expected, count * sizeof(pairs[0]));
        /* Counted in full with room for none, or for a few. */
        TB_TEST_EXPECT_UINT(tb_broadphase2d_pairs(broadphase, NULL, 0), ==, expected_count);
        TB_TEST_EXPECT_UINT(tb_broadphase2d_pairs(broadphase, pairs, 3), ==, expected_count);

        for (size_t query = 0; query < 40; query++)
        {
            const tb_aabb2d region =
                random_box(-45.0f, 45.0f, tb_test_random_below(5) == 0 ? 90.0f : 12.0f);
            size_t expected_found = 0;

            for (size_t index = 0; index < BOXES; index++)
            {
                if (tb_aabb2d_overlaps(boxes[index], region))
                {
                    expected_ids[expected_found] = index;
                    expected_found++;
                }
            }
            const size_t found = tb_broadphase2d_query(broadphase, region, ids, BOXES);
            TB_TEST_REQUIRE_UINT(found, ==, expected_found);
            tb_sort(ids, found, sizeof(ids[0]), compare_ids, NULL);
            TB_TEST_EXPECT_BYTES(ids, expected_ids, found * sizeof(ids[0]));
            TB_TEST_EXPECT_UINT(tb_broadphase2d_query(broadphase, region, NULL, 0), ==,
                                expected_found);
        }
        tb_broadphase2d_destroy(broadphase);
    }
    tb_broadphase2d_destroy(NULL);
}

/* The same boxes put in the same order give the same pairs in the same
 * order, which a replay needs; and once it has held as many, clearing and
 * filling it allocates nothing. */
TB_TEST(collision2d_broadphase, it_is_repeatable_and_allocates_only_when_it_grows)
{
    static tb_aabb2d boxes[BOXES];
    static tb_broadphase2d_pair first[MOST_PAIRS];
    static tb_broadphase2d_pair second[MOST_PAIRS];
    tb_broadphase2d *const broadphase = tb_broadphase2d_create(
        TB_TEMPORARY(tb_broadphase2d_desc, .cell_size = 5.0f, .bucket_count = 64));

    fill_boxes(boxes, BOXES);
    for (size_t index = 0; index < BOXES; index++)
    {
        tb_broadphase2d_insert(broadphase, index, boxes[index]);
    }
    const size_t count = tb_broadphase2d_pairs(broadphase, first, MOST_PAIRS);
    const size_t allocations = tb_memory_allocations_made();
    for (size_t tick = 0; tick < 5; tick++)
    {
        tb_broadphase2d_clear(broadphase);
        TB_TEST_EXPECT_UINT(tb_broadphase2d_count(broadphase), ==, 0);
        TB_TEST_EXPECT_UINT(tb_broadphase2d_pairs(broadphase, second, MOST_PAIRS), ==, 0);
        for (size_t index = 0; index < BOXES; index++)
        {
            tb_broadphase2d_insert(broadphase, index, boxes[index]);
        }
        TB_TEST_REQUIRE_UINT(tb_broadphase2d_pairs(broadphase, second, MOST_PAIRS), ==, count);
        TB_TEST_EXPECT_BYTES(second, first, count * sizeof(first[0]));
    }
    TB_TEST_EXPECT_UINT(tb_memory_allocations_made(), ==, allocations);
    tb_broadphase2d_destroy(broadphase);
}

/* ---------------------------------------------------------------------------
 * Move and slide.
 * ------------------------------------------------------------------------- */

TB_TEST(collision2d_move, a_box_with_nothing_in_its_way_moves_all_the_way)
{
    tb_move_and_slide2d_result result = TB_ZERO;

    tb_move_and_slide2d(TB_TEMPORARY(tb_move_and_slide2d_desc, .position = {1.0f, 2.0f},
                                     .size = {1.0f, 1.0f}, .motion = {3.0f, -4.0f}),
                        &result);
    TB_TEST_EXPECT_FLOAT(result.position.x, ==, 4.0f);
    TB_TEST_EXPECT_FLOAT(result.position.y, ==, -2.0f);
    TB_TEST_EXPECT_UINT(result.hit_count, ==, 0);
    TB_TEST_EXPECT(!result.on_floor && !result.on_wall && !result.on_ceiling);
    TB_TEST_EXPECT_FLOAT(tb_vec2_length(result.remaining), ==, 0.0f);
}

/* Falling into the room's corner: it lands, then slides along the floor to
 * the wall, and says what it met. */
TB_TEST(collision2d_move, a_box_lands_slides_and_stops_in_a_corner)
{
    map made = TB_ZERO;
    tb_move_and_slide2d_result result = TB_ZERO;

    make_room(&made);
    /* The floor's top is y 16 + 7 * 16 = 128; the right wall's face x 208. */
    tb_move_and_slide2d(TB_TEMPORARY(tb_move_and_slide2d_desc, .position = {180.0f, 110.0f},
                                     .size = {10.0f, 12.0f}, .motion = {40.0f, 20.0f},
                                     .tiles = &made.tiles),
                        &result);
    TB_TEST_EXPECT_FLOAT(result.position.x, ==, 198.0f);
    TB_TEST_EXPECT_FLOAT(result.position.y, ==, 116.0f);
    TB_TEST_EXPECT(result.on_floor);
    TB_TEST_EXPECT(result.on_wall);
    TB_TEST_EXPECT(!result.on_ceiling);
    TB_TEST_REQUIRE_UINT(result.hit_count, ==, 2);
    TB_TEST_EXPECT(result.hits[0].is_tile);
    TB_TEST_EXPECT_FLOAT(result.hits[0].normal.y, ==, -1.0f);
    TB_TEST_EXPECT_INT(result.hits[0].cell.row, ==, 7);
    TB_TEST_EXPECT_FLOAT(result.hits[1].normal.x, ==, -1.0f);
    TB_TEST_EXPECT_INT(result.hits[1].cell.column, ==, 11);

    /* Jumping into the ceiling. */
    tb_move_and_slide2d(TB_TEMPORARY(tb_move_and_slide2d_desc, .position = {100.0f, 40.0f},
                                     .size = {10.0f, 12.0f}, .motion = {0.0f, -30.0f},
                                     .tiles = &made.tiles),
                        &result);
    TB_TEST_EXPECT_FLOAT(result.position.y, ==, 32.0f);
    TB_TEST_EXPECT(result.on_ceiling);
    TB_TEST_EXPECT(!result.on_floor);
}

/* The bug every tile game has once: a box pressed onto a floor of tiles, or
 * of boxes side by side, catches on the seam between two of them. It must
 * cross every seam at its full speed. */
TB_TEST(collision2d_move, a_box_walks_along_a_floor_without_catching_on_its_seams)
{
    map made = TB_ZERO;
    tb_aabb2d slabs[16] = TB_ZERO;
    /* Past the block that stands on the room's floor. */
    tb_vec2 on_tiles = {100.3f, 114.9f};
    tb_vec2 on_boxes = {3.1f, -7.77f};

    make_room(&made);
    for (size_t index = 0; index < 16; index++)
    {
        /* Slabs 7.3 wide: their edges are no round numbers. */
        slabs[index] = tb_aabb2d_from_rect(7.3f * (float)index, 0.0f, 7.3f, 5.0f);
    }
    for (size_t tick = 0; tick < 40; tick++)
    {
        tb_move_and_slide2d_result result = TB_ZERO;
        const float before = on_tiles.x;

        TB_TEST_CONTEXT("tick %zu", tick);
        tb_move_and_slide2d(TB_TEMPORARY(tb_move_and_slide2d_desc, .position = on_tiles,
                                         .size = {9.7f, 11.3f}, .motion = {2.37f, 3.1f},
                                         .tiles = &made.tiles),
                            &result);
        TB_TEST_EXPECT(result.on_floor);
        TB_TEST_EXPECT(!result.on_wall);
        /* The whole step, less only the rounding of making it in two parts. */
        TB_TEST_EXPECT_FLOAT_NEAR(result.position.x, before + 2.37f, TOLERANCE);
        TB_TEST_EXPECT_FLOAT(result.position.y + 11.3f, <=, 128.0f);
        on_tiles = result.position;

        const float before_boxes = on_boxes.x;
        tb_move_and_slide2d(TB_TEMPORARY(tb_move_and_slide2d_desc, .position = on_boxes,
                                         .size = {4.9f, 6.1f}, .motion = {1.63f, 2.9f},
                                         .boxes = slabs, .box_count = 16),
                            &result);
        TB_TEST_EXPECT(result.on_floor);
        TB_TEST_EXPECT(!result.on_wall);
        TB_TEST_EXPECT(!result.hits[0].is_tile);
        TB_TEST_EXPECT_FLOAT_NEAR(result.position.x, before_boxes + 1.63f, TOLERANCE);
        TB_TEST_EXPECT_FLOAT(result.position.y + 6.1f, <=, 0.0f);
        on_boxes = result.position;
    }
}

/* A character on a one-way platform stands on it, and one below jumps up
 * through it. */
TB_TEST(collision2d_move, a_box_stands_on_a_one_way_tile_and_jumps_up_through_it)
{
    map made = TB_ZERO;
    tb_move_and_slide2d_result result = TB_ZERO;

    make_room(&made);
    tb_move_and_slide2d(TB_TEMPORARY(tb_move_and_slide2d_desc, .position = {100.0f, 44.0f},
                                     .size = {8.0f, 8.0f}, .motion = {0.0f, 30.0f},
                                     .tiles = &made.tiles),
                        &result);
    TB_TEST_EXPECT_FLOAT(result.position.y, ==, 56.0f);
    TB_TEST_EXPECT(result.on_floor);
    tb_move_and_slide2d(TB_TEMPORARY(tb_move_and_slide2d_desc, .position = {100.0f, 84.0f},
                                     .size = {8.0f, 8.0f}, .motion = {0.0f, -40.0f},
                                     .tiles = &made.tiles),
                        &result);
    TB_TEST_EXPECT_FLOAT(result.position.y, ==, 44.0f);
    TB_TEST_EXPECT_UINT(result.hit_count, ==, 0);
}

/* A box that begins inside something is held from going farther in and is
 * let out; and with y up, a floor is met from above it, at larger y. */
TB_TEST(collision2d_move, a_box_inside_something_is_let_out_and_up_is_the_callers)
{
    const tb_aabb2d block = tb_aabb2d_from_rect(0.0f, 0.0f, 10.0f, 10.0f);
    tb_move_and_slide2d_result result = TB_ZERO;
    tb_move_and_slide2d_desc desc = {.position = {8.0f, 2.0f},
                                     .size = {4.0f, 4.0f},
                                     .motion = {-3.0f, 0.0f},
                                     .boxes = &block,
                                     .box_count = 1};

    tb_move_and_slide2d(&desc, &result);
    TB_TEST_EXPECT_FLOAT(result.position.x, ==, 8.0f);
    TB_TEST_EXPECT(result.on_wall);
    desc.motion = TB_LITERAL(tb_vec2){5.0f, 1.0f};
    tb_move_and_slide2d(&desc, &result);
    TB_TEST_EXPECT_FLOAT(result.position.x, ==, 13.0f);
    TB_TEST_EXPECT_FLOAT(result.position.y, ==, 3.0f);
    TB_TEST_EXPECT_UINT(result.hit_count, ==, 0);

    desc = TB_LITERAL(tb_move_and_slide2d_desc){.position = {2.0f, 14.0f},
                                                .size = {4.0f, 4.0f},
                                                .motion = {0.0f, -9.0f},
                                                .boxes = &block,
                                                .box_count = 1,
                                                .y_up = true};
    tb_move_and_slide2d(&desc, &result);
    TB_TEST_EXPECT_FLOAT(result.position.y, ==, 10.0f);
    TB_TEST_EXPECT(result.on_floor);
    TB_TEST_EXPECT(!result.on_ceiling);

    /* With one slide allowed, it stops where it met the block's side, half
     * way, and gives back the half of its fall it did not make. */
    desc = TB_LITERAL(tb_move_and_slide2d_desc){.position = {-6.0f, -6.0f},
                                                .size = {4.0f, 4.0f},
                                                .motion = {4.0f, 8.0f},
                                                .boxes = &block,
                                                .box_count = 1,
                                                .max_slides = 1};
    tb_move_and_slide2d(&desc, &result);
    TB_TEST_EXPECT_UINT(result.hit_count, ==, 1);
    TB_TEST_EXPECT(result.on_wall);
    TB_TEST_EXPECT_FLOAT(result.position.x, ==, -4.0f);
    TB_TEST_EXPECT_FLOAT(result.position.y, ==, -2.0f);
    TB_TEST_EXPECT_FLOAT(result.remaining.x, ==, 0.0f);
    TB_TEST_EXPECT_FLOAT(result.remaining.y, ==, 4.0f);
    desc.max_slides = 0;
    tb_move_and_slide2d(&desc, &result);
    TB_TEST_EXPECT_FLOAT(result.position.y, ==, 2.0f);
    TB_TEST_EXPECT_FLOAT(tb_vec2_length(result.remaining), ==, 0.0f);
}

/* A box thrown about a random level for thousands of moves never ends a
 * move sharing area with anything solid, and the same moves from the same
 * start end in the same place to the last bit. */
TB_TEST(collision2d_move, a_box_thrown_about_a_level_never_ends_inside_it)
{
    enum
    {
        MOVES = 4000,
        SLABS = 6
    };
    tb_vec2 ends[2] = TB_ZERO;

    for (size_t run = 0; run < 2; run++)
    {
        map made = TB_ZERO;
        tb_aabb2d slabs[SLABS] = TB_ZERO;
        const tb_vec2 size = {0.83f, 1.07f};
        tb_vec2 position = {0};
        uint64_t state = 0x9e3779b97f4a7c15u;

        /* Its own generator, so that both runs see the same level and moves. */
        for (size_t index = 0; index < TB_TEST_COUNT_OF(made.cells); index++)
        {
            state = state * 6364136223846793005u + 1442695040888963407u;
            made.cells[index] = (state >> 60) < 4 ? (uint8_t)TB_TILE2D_SOLID : (uint8_t)0;
        }
        made.cells[0] = 0;
        made.tiles = TB_LITERAL(tb_tiles2d){.origin = {-3.5f, 2.25f},
                                            .cell = {1.5f, 1.25f},
                                            .columns = MAP_COLUMNS,
                                            .rows = MAP_ROWS,
                                            .cells = made.cells};
        for (size_t index = 0; index < SLABS; index++)
        {
            slabs[index] = tb_aabb2d_from_rect(-9.0f + 5.1f * (float)index,
                                               13.0f + 0.4f * (float)index, 5.1f, 0.9f);
        }
        /* It starts in the first cell, which is empty. */
        position = TB_LITERAL(tb_vec2){-3.4f, 2.3f};
        for (size_t move = 0; move < MOVES; move++)
        {
            tb_move_and_slide2d_result result = TB_ZERO;
            tb_vec2 motion = {0};

            state = state * 6364136223846793005u + 1442695040888963407u;
            motion.x = (float)((state >> 40) & 0xffffu) / 65535.0f * 4.0f - 2.0f;
            state = state * 6364136223846793005u + 1442695040888963407u;
            motion.y = (float)((state >> 40) & 0xffffu) / 65535.0f * 4.0f - 2.0f;
            tb_move_and_slide2d(TB_TEMPORARY(tb_move_and_slide2d_desc, .position = position,
                                             .size = size, .motion = motion, .tiles = &made.tiles,
                                             .boxes = slabs, .box_count = SLABS),
                                &result);
            position = result.position;
            if (run == 0)
            {
                const tb_aabb2d box = {.minimum = position, .maximum = tb_vec2_add(position, size)};

                TB_TEST_CONTEXT("move %zu", move);
                TB_TEST_REQUIRE_UINT(tb_tiles2d_query(&made.tiles, box, NULL, 0), ==, 0);
                for (size_t index = 0; index < SLABS; index++)
                {
                    TB_TEST_REQUIRE(!shares_area(box, slabs[index]));
                }
            }
        }
        ends[run] = position;
    }
    TB_TEST_EXPECT(memcmp(&ends[0], &ends[1], sizeof(ends[0])) == 0);
}
