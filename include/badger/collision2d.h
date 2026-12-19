/** @file collision2d.h
 * @brief Collision queries in 2D: whether two shapes overlap and by how
 * much, where a ray or a moving box first meets one, a grid of tiles
 * queried the same ways, a broad phase that finds which boxes are near
 * which, and the step that moves a character's box and slides it along
 * what it meets.
 *
 * @code
 * const tb_shape2d ball = tb_shape2d_circle((tb_vec2){4, 4}, 1);
 * const tb_shape2d wall = tb_shape2d_box(tb_aabb2d_from_rect(5, 0, 2, 8));
 * tb_contact2d contact = {0};
 * if (tb_shape2d_contact(&ball, &wall, &contact))
 * {
 *     // move the ball out: contact.normal points from the ball to the wall
 *     center = tb_vec2_sub(center, tb_vec2_scale(contact.normal, contact.depth));
 * }
 * @endcode
 *
 * **Queries only.** Nothing here owns an object, remembers one between
 * calls, or moves one by itself: there are no bodies, no world and no
 * solver. A caller keeps its own objects however it likes, asks a question
 * with plain values, and decides what the answer means.
 *
 * **The two layers.** Everything up to the broad phase is the primitive
 * layer: each function answers one question and decides nothing.
 * tb_move_and_slide2d() is the productivity layer: the kinematic step every
 * platformer and top-down game writes, built only from tb_aabb2d_sweep()
 * and tb_tiles2d_sweep(), which a game with needs of its own calls
 * instead.
 *
 * **Coordinates** are the caller's: any unit, either direction of y. Where
 * a direction matters (which face of a one-way tile is solid, what a floor
 * is), y points down unless a description says otherwise, as the canvas
 * has it (badger/canvas.h).
 *
 * **Shapes.** A box aligned with the axes, a circle, a capsule (a segment
 * with a radius) and a convex polygon. Two shapes that only touch overlap,
 * with a depth of 0, as geometry.h's shapes do. A ray's direction need not
 * have length 1, and a distance along it counts in lengths of its
 * direction, so a segment from `a` to `b` is the ray `{a, b - a}` cast as
 * far as 1.
 *
 * **Determinism.** Every function is a pure function of its arguments,
 * computed in one order: the same inputs give the same floats on one
 * build, which is what a replay needs. Different compilers and platforms
 * may round differently.
 *
 * **Contract violations**, such as a coordinate that is not finite, a
 * polygon of fewer than three points or a negative radius, fail an
 * assertion.
 *
 * @par Threading
 * Thread-safe: every function is pure, and reads only its arguments,
 * except those of a broad phase (#tb_broadphase2d), which is externally
 * synchronized.
 */
#ifndef TB_COLLISION2D_H
#define TB_COLLISION2D_H

#include "badger/allocator.h"
#include "badger/api.h"
#include "badger/math.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ---------------------------------------------------------------------------
 * Shapes.
 * ------------------------------------------------------------------------- */

/** @brief A box aligned with the axes; `minimum` is at most `maximum` on
 * both. The 2D counterpart of #tb_aabb. */
typedef struct tb_aabb2d
{
    tb_vec2 minimum; /**< The corner with the smallest coordinates. */
    tb_vec2 maximum; /**< The corner with the largest coordinates. */
} tb_aabb2d;

/** @brief A circle, or a disc: the points no farther than `radius` from `center`. */
typedef struct tb_circle2d
{
    tb_vec2 center; /**< The center. */
    float radius;   /**< The radius, at least 0. */
} tb_circle2d;

/** @brief A capsule: the points no farther than `radius` from the segment
 * from `a` to `b`. With `a` equal to `b` it is a circle. */
typedef struct tb_capsule2d
{
    tb_vec2 a;    /**< One end of its segment. */
    tb_vec2 b;    /**< The other end. */
    float radius; /**< The radius, at least 0. */
} tb_capsule2d;

/** @brief A convex polygon: its corners in order around it, either way.
 * The corners are borrowed: they outlive every query the polygon is given
 * to. */
typedef struct tb_polygon2d
{
    const tb_vec2 *points; /**< Its corners, in order around it; borrowed. */
    size_t count;          /**< At least 3. */
} tb_polygon2d;

/** @brief A ray: the points `origin + t * direction` for every `t >= 0`. */
typedef struct tb_ray2d
{
    tb_vec2 origin;    /**< Where the ray starts. */
    tb_vec2 direction; /**< Where it goes; not 0, and of any length. */
} tb_ray2d;

/** @brief Which shape a #tb_shape2d holds. */
typedef enum tb_shape2d_type
{
    TB_SHAPE2D_BOX,       /**< #tb_aabb2d. */
    TB_SHAPE2D_CIRCLE,    /**< #tb_circle2d. */
    TB_SHAPE2D_CAPSULE,   /**< #tb_capsule2d. */
    TB_SHAPE2D_POLYGON,   /**< #tb_polygon2d. */
    TB_SHAPE2D_TYPE_COUNT /**< The number of types; not a type. */
} tb_shape2d_type;

/** @brief Any one shape, so that one function tests every pair. Make one
 * with tb_shape2d_box() and its kin, or fill `type` and the member of that
 * type. */
typedef struct tb_shape2d
{
    tb_shape2d_type type; /**< Which member of `as` is the shape. */
    /** The shape, as its type. */
    union {
        tb_aabb2d box;        /**< For #TB_SHAPE2D_BOX. */
        tb_circle2d circle;   /**< For #TB_SHAPE2D_CIRCLE. */
        tb_capsule2d capsule; /**< For #TB_SHAPE2D_CAPSULE. */
        tb_polygon2d polygon; /**< For #TB_SHAPE2D_POLYGON. */
    } as;
} tb_shape2d;

/** @brief How two shapes overlap. */
typedef struct tb_contact2d
{
    /** Length 1, from the first shape toward the second: moving the first
     * back along it by `depth`, or the second forward, leaves them
     * touching. */
    tb_vec2 normal;
    float depth;   /**< How far they overlap along `normal`; 0 when they only touch. */
    tb_vec2 point; /**< The point of the second shape deepest in the first. */
} tb_contact2d;

/** @brief Where a ray met something. */
typedef struct tb_ray2d_hit
{
    float t; /**< How far along the ray, in lengths of its direction; 0 when it starts inside. */
    tb_vec2 point; /**< The point met: `origin + t * direction`. */
    /** Length 1, out of what was met, against the ray; zero when the ray
     * starts inside. */
    tb_vec2 normal;
} tb_ray2d_hit;

/** @brief Where a moving box met something. */
typedef struct tb_sweep2d_hit
{
    /** The share of the motion made when they meet, from 0 to 1: the box
     * moves `t * motion` and touches. */
    float t;
    tb_vec2 normal; /**< Length 1, along an axis, out of what was met: the face it met. */
    /** More than 0 when the box overlapped it before it moved, by this much
     * along `normal`; `t` is then 0. */
    float depth;
} tb_sweep2d_hit;

/**
 * @brief The box with its minimum corner at `x`, `y`, of a size: a
 * rectangle as the canvas and image editors give one.
 * @param x Its smallest x. @param y Its smallest y.
 * @param width Across; at least 0. @param height Down; at least 0.
 * @return The box.
 */
TB_API tb_aabb2d tb_aabb2d_from_rect(float x, float y, float width, float height);

/**
 * @brief The box around a point, half a size each way.
 * @param center Its middle. @param half_size Half its size; at least 0 on both axes.
 * @return The box.
 */
TB_API tb_aabb2d tb_aabb2d_from_center(tb_vec2 center, tb_vec2 half_size);

/** @brief A box moved. @param box The box. @param by How far, on each axis.
 * @return The box at its new place. */
TB_API tb_aabb2d tb_aabb2d_translate(tb_aabb2d box, tb_vec2 by);

/** @brief The smallest box that holds both boxes. @param a One. @param b The other.
 * @return The box. */
TB_API tb_aabb2d tb_aabb2d_union(tb_aabb2d a, tb_aabb2d b);

/** @brief Whether `point` is in the box or on its edge.
 * @param box The box. @param point The point. @return Whether it is. */
TB_API bool tb_aabb2d_contains_point(tb_aabb2d box, tb_vec2 point);

/** @brief Whether two boxes share a point, touching included: the fast
 * test a broad phase makes. @param a One. @param b The other.
 * @return Whether they do. */
TB_API bool tb_aabb2d_overlaps(tb_aabb2d a, tb_aabb2d b);

/** @brief A box as a shape. @param box The box. @return The shape. */
TB_API tb_shape2d tb_shape2d_box(tb_aabb2d box);

/** @brief A circle as a shape. @param center Its center.
 * @param radius At least 0. @return The shape. */
TB_API tb_shape2d tb_shape2d_circle(tb_vec2 center, float radius);

/** @brief A capsule as a shape. @param a One end of its segment.
 * @param b The other. @param radius At least 0. @return The shape. */
TB_API tb_shape2d tb_shape2d_capsule(tb_vec2 a, tb_vec2 b, float radius);

/**
 * @brief A convex polygon as a shape.
 * @param points Its corners, in order around it, either way; borrowed for
 * as long as the shape is used.
 * @param count At least 3.
 * @return The shape.
 */
TB_API tb_shape2d tb_shape2d_polygon(const tb_vec2 *points, size_t count);

/**
 * @brief Whether points are the corners of a convex polygon, in order
 * around it: what a polygon read from a file is checked with before it is
 * queried, since the queries do not check.
 * @param points The corners; NULL only at count 0. @param count How many.
 * @return true for three or more corners that turn one way all around,
 * with some area; false otherwise.
 */
TB_API bool tb_polygon2d_is_convex(const tb_vec2 *points, size_t count);

/* ---------------------------------------------------------------------------
 * Queries on shapes.
 * ------------------------------------------------------------------------- */

/** @brief The smallest box that holds a shape. @param shape Required.
 * @return The box. */
TB_API tb_aabb2d tb_shape2d_bounds(const tb_shape2d *shape);

/**
 * @brief Whether two shapes share a point, touching included.
 * @param a Required. @param b Required.
 * @return Whether they do: what tb_shape2d_contact() returns, without the
 * contact.
 */
TB_API bool tb_shape2d_overlaps(const tb_shape2d *a, const tb_shape2d *b);

/**
 * @brief How two shapes overlap: the shortest move that parts them.
 * @param a Required. @param b Required.
 * @param[out] contact Required; the contact when they overlap, and left
 * alone when they do not. Shapes whose centers coincide, which no
 * direction parts sooner than another, are parted along x.
 * @return Whether they share a point, touching included.
 */
TB_API bool tb_shape2d_contact(const tb_shape2d *a, const tb_shape2d *b, tb_contact2d *contact);

/**
 * @brief Where a ray first meets a shape, no farther than `max_t` along it:
 * a line of sight, a shot, or, with a direction from one point to another
 * and `max_t` of 1, a segment.
 * @param shape Required.
 * @param ray The ray; its direction not 0.
 * @param max_t How far to look, in lengths of the direction; at least 0,
 * and INFINITY for a ray without end.
 * @param[out] hit Required; where it met, and left alone when it did not.
 * A ray that starts inside meets at 0, with a normal of zero.
 * @return Whether it met the shape.
 */
TB_API bool tb_shape2d_raycast(const tb_shape2d *shape, tb_ray2d ray, float max_t,
                               tb_ray2d_hit *hit);

/**
 * @brief Where a box moving in a straight line first meets another box: the
 * time of impact a platformer's movement needs.
 *
 * Boxes that touch do not meet while the motion goes along the edge they
 * share or away from it, so a box resting on a floor slides along it; they
 * meet at 0 when it goes into the edge. A box that overlaps the target
 * before it moves meets it at 0 only while the motion goes farther in, by
 * the face it is nearest to leaving through: it is never held on its way
 * out.
 * @param box The box that moves.
 * @param motion How far it moves, on each axis.
 * @param target The box it may meet, which stays.
 * @param[out] hit Required; how they met, and left alone when they did not.
 * @return Whether the box meets the target on its way.
 */
TB_API bool tb_aabb2d_sweep(tb_aabb2d box, tb_vec2 motion, tb_aabb2d target, tb_sweep2d_hit *hit);

/* ---------------------------------------------------------------------------
 * A grid of tiles.
 * ------------------------------------------------------------------------- */

/** @brief What a tile is, as bits of its cell's byte. */
typedef enum tb_tile2d_flags
{
    TB_TILE2D_SOLID = 1 << 0, /**< Solid on every side. */
    /** Solid from above only: a box moving down lands on its top, and
     * passes through it any other way. Rays and rectangles do not see it. */
    TB_TILE2D_ONE_WAY = 1 << 1
} tb_tile2d_flags;

/**
 * @brief What a tile is, for a grid whose tiles the caller holds in a form
 * of its own. @param user As the grid has it. @param column From 0, below
 * the grid's columns. @param row From 0, below its rows.
 * @return The cell's #tb_tile2d_flags; 0 for an empty one.
 */
typedef uint8_t tb_tiles2d_at(void *user, int32_t column, int32_t row);

/**
 * @brief A grid of tiles: where it is, how large a cell is, and what each
 * cell holds. A plain description of tiles the caller owns: the queries
 * read it and keep nothing. Zero-initialize, then set what differs.
 *
 * Cell (0, 0) has its minimum corner at `origin`; columns go along x and
 * rows along y. Everything outside the grid is empty.
 */
typedef struct tb_tiles2d
{
    tb_vec2 origin;  /**< The minimum corner of cell (0, 0). */
    tb_vec2 cell;    /**< A cell's size; more than 0 on both axes. */
    int32_t columns; /**< Cells across; at least 0. */
    int32_t rows;    /**< Cells down; at least 0. */
    /** Each cell's #tb_tile2d_flags, `columns * rows` bytes, row by row;
     * borrowed. NULL to ask `at`. */
    const uint8_t *cells;
    tb_tiles2d_at
        *at;    /**< Asked for each cell when `cells` is NULL; with neither, every cell is empty. */
    void *user; /**< Given to `at`. */
    /** The world's y points up: a one-way tile is landed on from larger y.
     * By default y points down, as on the canvas. */
    bool y_up;
} tb_tiles2d;

/** @brief A cell of a grid. */
typedef struct tb_tile2d_cell
{
    int32_t column; /**< From 0, along x. */
    int32_t row;    /**< From 0, along y. */
} tb_tile2d_cell;

/**
 * @brief What a cell holds.
 * @param tiles Required. @param column Any. @param row Any.
 * @return Its #tb_tile2d_flags; 0 for an empty cell and for one outside the grid.
 */
TB_API uint8_t tb_tiles2d_flags_at(const tb_tiles2d *tiles, int32_t column, int32_t row);

/**
 * @brief The cell a point is in.
 * @param tiles Required. @param point The point.
 * @param[out] cell Required; the cell, also when it is outside the grid: a
 * point left of the grid is in a column below 0.
 * @return Whether the cell is in the grid.
 */
TB_API bool tb_tiles2d_cell_of(const tb_tiles2d *tiles, tb_vec2 point, tb_tile2d_cell *cell);

/** @brief The box of a cell. @param tiles Required. @param column Any.
 * @param row Any. @return Its box, also for a cell outside the grid. */
TB_API tb_aabb2d tb_tiles2d_cell_bounds(const tb_tiles2d *tiles, int32_t column, int32_t row);

/**
 * @brief The solid cells a box shares area with: whether there is room for
 * something, what an explosion reaches. A cell the box only touches is not
 * one of them, so a box that fills one cell finds that cell alone. One-way
 * tiles are not seen.
 * @param tiles Required. @param box The box.
 * @param[out] cells Receives the cells, row by row; NULL only at capacity 0.
 * @param capacity How many `cells` has room for.
 * @return How many there are, which may be more than were written: 0 says
 * the box is clear.
 */
TB_API size_t tb_tiles2d_query(const tb_tiles2d *tiles, tb_aabb2d box, tb_tile2d_cell *cells,
                               size_t capacity);

/**
 * @brief Where a ray first meets a solid cell, as tb_shape2d_raycast()
 * meets a shape. It steps from cell to cell along the ray, so its cost is
 * the cells the ray crosses, not the grid's size. One-way tiles are not
 * seen.
 * @param tiles Required. @param ray The ray; its direction not 0.
 * @param max_t How far to look; at least 0, and INFINITY for no end.
 * @param[out] hit Required; where it met, and left alone when it did not.
 * @param[out] cell The cell met; NULL when nobody asks.
 * @return Whether it met a solid cell.
 */
TB_API bool tb_tiles2d_raycast(const tb_tiles2d *tiles, tb_ray2d ray, float max_t,
                               tb_ray2d_hit *hit, tb_tile2d_cell *cell);

/**
 * @brief Where a moving box first meets a solid cell, as tb_aabb2d_sweep()
 * meets a box. Only the cells the motion passes are looked at.
 *
 * A face between two solid cells is never met: a box sliding along a floor
 * made of tiles does not catch on the seams between them. A one-way tile is
 * met only by a box that moves down onto its top from above it.
 * @param tiles Required. @param box The box that moves.
 * @param motion How far it moves, on each axis.
 * @param[out] hit Required; how they met, and left alone when they did not.
 * @param[out] cell The cell met; NULL when nobody asks. Of several met at
 * the same time, the first by row, then by column.
 * @return Whether the box meets a cell on its way.
 */
TB_API bool tb_tiles2d_sweep(const tb_tiles2d *tiles, tb_aabb2d box, tb_vec2 motion,
                             tb_sweep2d_hit *hit, tb_tile2d_cell *cell);

/* ---------------------------------------------------------------------------
 * A broad phase.
 * ------------------------------------------------------------------------- */

/**
 * @brief A broad phase: boxes a caller puts in, by a number of its own,
 * found again by region and by pairs that overlap, without testing every
 * box against every other. A uniform grid, hashed: the boxes may be
 * anywhere.
 *
 * It holds numbers and boxes, never objects: a caller clears it and puts
 * its boxes in again each tick, or whenever they move. It allocates when
 * it is made and when it holds more than it ever has; clearing keeps its
 * memory.
 *
 * Made by tb_broadphase2d_create(); owned by the caller; destroyed by
 * tb_broadphase2d_destroy().
 * @par Threading
 * Externally synchronized: the queries arrange what was put in the first
 * time they are asked, so they change it too.
 */
typedef struct tb_broadphase2d tb_broadphase2d;

/** @brief A broad phase to make. Zero-initialize, then set what differs. */
typedef struct tb_broadphase2d_desc
{
    /** The size of a cell of its grid: about the size of the boxes put in,
     * so that each lies in a few cells. More than 0; required. */
    float cell_size;
    /** Buckets its cells are hashed into: about the number of boxes. 0 for
     * 1024; rounded up to a power of two. */
    size_t bucket_count;
    const tb_allocator *allocator; /**< Where it lives; NULL for the heap. Copied. */
} tb_broadphase2d_desc;

/** @brief Two boxes of a broad phase that overlap, by their numbers. */
typedef struct tb_broadphase2d_pair
{
    size_t first;  /**< The one put in earlier. */
    size_t second; /**< The one put in later. */
} tb_broadphase2d_pair;

/**
 * @brief Make an empty broad phase.
 * @param desc Required, with a cell size.
 * @return The broad phase; never NULL. Running out of memory ends the
 * process, as allocation does. Destroy it with tb_broadphase2d_destroy().
 */
TB_API tb_broadphase2d *tb_broadphase2d_create(const tb_broadphase2d_desc *desc);

/** @brief Destroy a broad phase and release its memory.
 * @param broadphase The broad phase; NULL is ignored. */
TB_API void tb_broadphase2d_destroy(tb_broadphase2d *broadphase);

/** @brief Take every box out, keeping the memory for the next ones.
 * @param broadphase Required. */
TB_API void tb_broadphase2d_clear(tb_broadphase2d *broadphase);

/**
 * @brief Put a box in.
 * @param broadphase Required.
 * @param id The caller's number for it, given back by the queries: an
 * index, usually. The same number may be put in more than once, as an
 * object of several boxes; each is then found by itself.
 * @param bounds Its box; finite.
 */
TB_API void tb_broadphase2d_insert(tb_broadphase2d *broadphase, size_t id, tb_aabb2d bounds);

/** @brief The boxes put in since it was cleared. @param broadphase Required.
 * @return How many. */
TB_API size_t tb_broadphase2d_count(const tb_broadphase2d *broadphase);

/**
 * @brief The boxes that share a point with a region, touching included.
 * @param broadphase Required. @param region The region; finite.
 * @param[out] ids Receives their numbers, each box once; NULL only at capacity 0.
 * @param capacity How many `ids` has room for.
 * @return How many there are, which may be more than were written.
 */
TB_API size_t tb_broadphase2d_query(tb_broadphase2d *broadphase, tb_aabb2d region, size_t *ids,
                                    size_t capacity);

/**
 * @brief Every two boxes that share a point, touching included: the pairs
 * a narrow phase then tests exactly (tb_shape2d_contact()).
 * @param broadphase Required.
 * @param[out] pairs Receives the pairs, each once; NULL only at capacity 0.
 * The same boxes put in the same order give the same pairs in the same
 * order.
 * @param capacity How many `pairs` has room for.
 * @return How many there are, which may be more than were written.
 */
TB_API size_t tb_broadphase2d_pairs(tb_broadphase2d *broadphase, tb_broadphase2d_pair *pairs,
                                    size_t capacity);

/* ---------------------------------------------------------------------------
 * Move and slide: the productivity layer.
 * ------------------------------------------------------------------------- */

/** @brief The most things one move reports that it met. */
#define TB_MOVE_AND_SLIDE2D_MOST_HITS 4u

/**
 * @brief A box to move through tiles and boxes, sliding along what it
 * meets. Zero-initialize, then set what differs.
 */
typedef struct tb_move_and_slide2d_desc
{
    tb_vec2 position;        /**< The box's minimum corner before it moves. */
    tb_vec2 size;            /**< The box's size; more than 0 on both axes. */
    tb_vec2 motion;          /**< How far it would move: its velocity times the tick's seconds. */
    const tb_tiles2d *tiles; /**< A grid of tiles it meets; NULL for none. */
    const tb_aabb2d
        *boxes;       /**< Boxes it meets, as doors and platforms are; NULL only at count 0. */
    size_t box_count; /**< Of `boxes`. */
    /** The most times it turns to slide along something in one move; 0 for
     * #TB_MOVE_AND_SLIDE2D_MOST_HITS, which is also the most. */
    uint32_t max_slides;
    /** The world's y points up: a floor is what is met from above it, at
     * larger y. By default y points down, as on the canvas. */
    bool y_up;
} tb_move_and_slide2d_desc;

/** @brief One thing a move met. */
typedef struct tb_move_and_slide2d_hit
{
    tb_vec2 normal;      /**< Out of what was met, along an axis. */
    bool is_tile;        /**< It was a cell of the tiles; otherwise one of the boxes. */
    tb_tile2d_cell cell; /**< The cell, for a tile. */
    size_t box;          /**< The box's index in `boxes`, for a box. */
} tb_move_and_slide2d_hit;

/** @brief Where a move ended, and what it met. */
typedef struct tb_move_and_slide2d_result
{
    tb_vec2 position;   /**< The box's minimum corner after the move. */
    tb_vec2 remaining;  /**< Motion it did not make: zero unless it ran out of slides. */
    bool on_floor;      /**< It met something below it: it stands, and may jump. */
    bool on_ceiling;    /**< It met something above it. */
    bool on_wall;       /**< It met something beside it. */
    uint32_t hit_count; /**< Of `hits`. */
    tb_move_and_slide2d_hit hits[TB_MOVE_AND_SLIDE2D_MOST_HITS]; /**< What it met, in order. */
} tb_move_and_slide2d_result;

/**
 * @brief Move a box as far as it goes, and slide what is left of its motion
 * along what it met: the step of a kinematic character, as Godot's
 * `move_and_slide` makes it. The productivity layer over tb_aabb2d_sweep()
 * and tb_tiles2d_sweep(), which it is built from and nothing else.
 *
 * It meets the nearest thing on its way, stops against it exactly, never
 * inside it by a rounding, takes from its motion the part that goes into
 * it, and goes on with the rest. What it leaves to its caller, as every
 * opinion it does not hold: gravity, jumping, and what a velocity becomes
 * after a hit; a caller usually zeroes the vertical part on a floor or a
 * ceiling, and the horizontal part on a wall. A box that begins inside
 * something is held from going farther in and let out, never moved out by
 * itself (tb_shape2d_contact() says how far to move it).
 *
 * It keeps nothing between calls and allocates nothing: the same
 * description gives the same result.
 * @param desc Required.
 * @param[out] result Required; filled.
 */
TB_API void tb_move_and_slide2d(const tb_move_and_slide2d_desc *desc,
                                tb_move_and_slide2d_result *result);

#endif
