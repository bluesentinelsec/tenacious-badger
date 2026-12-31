/* Edge collapse with quadrics, after Garland and Heckbert.
 *
 * Vertices at one position are one place: they are apart only in their normals and texture
 * coordinates, along a seam or a hard edge. A collapse moves a place onto a neighboring one.
 * Each of its vertices must then have one to become, which is the one it shares a triangle
 * with; where a seam runs through the place, only a neighbor along the seam has one for the
 * vertices of both sides. So seams and hard edges need no other rule.
 *
 * The quadrics put the collapses in order. How far the result is from the full mesh is not
 * read from them, as they give a kind of average, but measured (tb_simplifier_error()). */
#include "mesh_simplify.h"

#include "badger/hash.h"
#include "badger/memory.h"

#include <math.h>
#include <string.h>

#define NONE UINT32_MAX
/* A place with more triangles or more vertices than these stays: the pole of a sphere. */
#define MOST_AROUND 48u
#define MOST_WEDGES 8u
/* The cosine of the most that a collapse may turn a triangle by. */
#define LEAST_TURN 0.25f
/* How much an edge that only one triangle has weighs beside the surface, and a seam. */
#define BORDER_WEIGHT 10.0
#define SEAM_WEIGHT 1.0
/* A normal that is off shows as far as the surface it is off on is large: this much of it. */
#define NORMAL_WEIGHT 0.25f
/* How far off a line of a texture, as a share of its length, is still on it. */
#define LINE_WIDTH 0.001f
/* How many triangles further on the nearest is looked for. */
#define MOST_STEPS 32u

/* The sum of the squares of the distances from planes, each by its weight. */
typedef struct tb_quadric
{
    double xx;
    double xy;
    double xz;
    double yy;
    double yz;
    double zz;
    double x;
    double y;
    double z;
    double one;
    double weight;
} tb_quadric;

typedef struct tb_heap_entry
{
    float cost;
    uint32_t place;
} tb_heap_entry;

struct tb_simplifier
{
    const tb_mesh_vertex *vertices;
    size_t vertex_count;
    size_t triangle_count; /* as given */
    size_t left;
    uint32_t *corners; /* three vertices a triangle; NONE for one that is gone */
    /* A place is named by its first vertex. These are by vertex, or by place. */
    uint32_t *place_of;
    uint32_t *next_wedge;  /* round the vertices of a place */
    uint32_t *became;      /* the vertex that took its place, or itself */
    uint32_t *first;       /* a place's first corner, of `corners` */
    uint32_t *next_corner; /* by corner: the place's next */
    uint32_t *seen;        /* by place: when it was last looked at */
    uint32_t clock;
    bool *used; /* by vertex: whether a triangle given has it */
    tb_quadric *quadrics;
    bool *queued;
    tb_heap_entry *heap;
    size_t heap_count;
};

/* What a collapse makes of the vertices of a place. */
typedef struct tb_collapse
{
    uint32_t onto; /* NONE for no collapse */
    float cost;
    uint32_t from[MOST_WEDGES];
    uint32_t to[MOST_WEDGES];
    uint32_t count;
} tb_collapse;

/* The triangles about a place. */
typedef struct tb_around
{
    uint32_t place;
    uint32_t corners[MOST_AROUND]; /* the place's corner of each */
    uint32_t count;
    uint32_t neighbors[MOST_AROUND * 2u];
    uint32_t shared[MOST_AROUND * 2u]; /* how many triangles have the edge to it */
    uint32_t neighbor_count;
    uint32_t borders;
    bool stays;
} tb_around;

/* ---------------------------------------------------------------------------
 * Quadrics.
 * ------------------------------------------------------------------------- */

/* Add the plane through a point with a normal of unit length. */
static void quadric_add_plane(tb_quadric *quadric, tb_vec3 normal, tb_vec3 point, double weight)
{
    const double x = (double)normal.x;
    const double y = (double)normal.y;
    const double z = (double)normal.z;
    const double off = -(x * (double)point.x + y * (double)point.y + z * (double)point.z);

    quadric->xx += weight * x * x;
    quadric->xy += weight * x * y;
    quadric->xz += weight * x * z;
    quadric->yy += weight * y * y;
    quadric->yz += weight * y * z;
    quadric->zz += weight * z * z;
    quadric->x += weight * x * off;
    quadric->y += weight * y * off;
    quadric->z += weight * z * off;
    quadric->one += weight * off * off;
    quadric->weight += weight;
}

static void quadric_add(tb_quadric *quadric, const tb_quadric *other)
{
    quadric->xx += other->xx;
    quadric->xy += other->xy;
    quadric->xz += other->xz;
    quadric->yy += other->yy;
    quadric->yz += other->yz;
    quadric->zz += other->zz;
    quadric->x += other->x;
    quadric->y += other->y;
    quadric->z += other->z;
    quadric->one += other->one;
    quadric->weight += other->weight;
}

/* How far a point is from the planes: the root of the mean of the squares. */
static float quadric_distance(const tb_quadric *quadric, tb_vec3 point)
{
    const double x = (double)point.x;
    const double y = (double)point.y;
    const double z = (double)point.z;
    const double squares = quadric->xx * x * x + quadric->yy * y * y + quadric->zz * z * z +
                           2.0 * (quadric->xy * x * y + quadric->xz * x * z + quadric->yz * y * z) +
                           2.0 * (quadric->x * x + quadric->y * y + quadric->z * z) + quadric->one;

    if (squares <= 0.0 || quadric->weight <= 0.0)
    {
        return 0.0f;
    }
    return (float)sqrt(squares / quadric->weight);
}

/* ---------------------------------------------------------------------------
 * The mesh as places and corners.
 * ------------------------------------------------------------------------- */

static uint32_t corner_after(uint32_t corner)
{
    return corner % 3u == 2u ? corner - 2u : corner + 1u;
}

static uint32_t corner_before(uint32_t corner)
{
    return corner % 3u == 0u ? corner + 2u : corner - 1u;
}

static uint32_t place_at(const tb_simplifier *simplifier, uint32_t corner)
{
    return simplifier->place_of[simplifier->corners[corner]];
}

static tb_vec3 position_at(const tb_simplifier *simplifier, uint32_t corner)
{
    return simplifier->vertices[simplifier->corners[corner]].position;
}

/* Twice a triangle's area, along its normal. */
static tb_vec3 triangle_span(tb_vec3 a, tb_vec3 b, tb_vec3 c)
{
    return tb_vec3_cross(tb_vec3_sub(b, a), tb_vec3_sub(c, a));
}

/* The slot of a position among those seen: that of the vertex that has it, or an empty one. */
static size_t find_slot(const tb_simplifier *simplifier, const uint32_t *slots, size_t slot_count,
                        tb_vec3 given)
{
    /* Adding 0 makes -0 a 0, whose bytes are others. */
    const tb_vec3 position = {given.x + 0.0f, given.y + 0.0f, given.z + 0.0f};
    size_t slot = (size_t)tb_hash_bytes(&position, sizeof(position)) & (slot_count - 1u);

    while (slots[slot] != 0)
    {
        const tb_vec3 other = simplifier->vertices[slots[slot] - 1u].position;
        if (other.x == position.x && other.y == position.y && other.z == position.z)
        {
            break;
        }
        slot = (slot + 1u) & (slot_count - 1u);
    }
    return slot;
}

/* Give each vertex its place: that of the first one with its position. */
static void find_places(tb_simplifier *simplifier)
{
    size_t slot_count = 16;
    uint32_t *slots = NULL; /* one more than a vertex; 0 for none */

    while (slot_count < simplifier->vertex_count * 2u)
    {
        slot_count *= 2u;
    }
    slots = (uint32_t *)tb_calloc(slot_count, sizeof(*slots));
    for (size_t index = 0; index < simplifier->vertex_count; index++)
    {
        const uint32_t vertex = (uint32_t)index;
        const size_t slot =
            find_slot(simplifier, slots, slot_count, simplifier->vertices[index].position);
        simplifier->became[index] = vertex;
        simplifier->next_wedge[index] = vertex;
        simplifier->place_of[index] = vertex;
        if (slots[slot] == 0)
        {
            slots[slot] = vertex + 1u;
            continue;
        }
        const uint32_t place = slots[slot] - 1u;
        simplifier->place_of[index] = place;
        simplifier->next_wedge[index] = simplifier->next_wedge[place];
        simplifier->next_wedge[place] = vertex;
    }
    tb_free(slots);
}

static void link_corner(tb_simplifier *simplifier, uint32_t place, uint32_t corner)
{
    simplifier->next_corner[corner] = simplifier->first[place];
    simplifier->first[place] = corner;
}

/* Take the triangles whose corners are three places. */
static void take_triangles(tb_simplifier *simplifier, const uint32_t *indices)
{
    for (size_t index = 0; index < simplifier->vertex_count; index++)
    {
        simplifier->first[index] = NONE;
    }
    for (size_t triangle = 0; triangle < simplifier->triangle_count; triangle++)
    {
        const uint32_t corner = (uint32_t)(triangle * 3u);
        const uint32_t *const given = &indices[triangle * 3u];
        const uint32_t places[3] = {simplifier->place_of[given[0]], simplifier->place_of[given[1]],
                                    simplifier->place_of[given[2]]};
        const bool whole =
            places[0] != places[1] && places[1] != places[2] && places[2] != places[0];
        for (uint32_t side = 0; side < 3u; side++)
        {
            simplifier->corners[corner + side] = whole ? given[side] : NONE;
            if (whole)
            {
                link_corner(simplifier, places[side], corner + side);
                simplifier->used[given[side]] = true;
            }
        }
        simplifier->left += whole ? 1u : 0u;
    }
}

/* The triangle on the other side of the edge from a corner to the next: its corner at the
 * edge's start. NONE at a border. */
static uint32_t across_edge(const tb_simplifier *simplifier, uint32_t corner)
{
    const uint32_t from = place_at(simplifier, corner);
    const uint32_t to = place_at(simplifier, corner_after(corner));

    for (uint32_t at = simplifier->first[from]; at != NONE; at = simplifier->next_corner[at])
    {
        if (place_at(simplifier, corner_before(at)) == to)
        {
            return at;
        }
    }
    return NONE;
}

/* What the line of the edge from a corner to the next weighs: nothing within a surface. */
static double edge_weight(const tb_simplifier *simplifier, uint32_t corner)
{
    const uint32_t across = across_edge(simplifier, corner);

    if (across == NONE)
    {
        return BORDER_WEIGHT;
    }
    if (simplifier->corners[across] != simplifier->corners[corner] ||
        simplifier->corners[corner_before(across)] != simplifier->corners[corner_after(corner)])
    {
        return SEAM_WEIGHT;
    }
    return 0.0;
}

/* The planes of each triangle about its places; and through the edges that must keep their
 * line, planes that stand on the triangle. */
static void make_quadrics(tb_simplifier *simplifier)
{
    for (size_t index = 0; index < simplifier->triangle_count * 3u; index++)
    {
        const uint32_t corner = (uint32_t)index;
        if (simplifier->corners[corner] == NONE)
        {
            continue;
        }
        const uint32_t next = corner_after(corner);
        const tb_vec3 from = position_at(simplifier, corner);
        const tb_vec3 along = tb_vec3_sub(position_at(simplifier, next), from);
        const tb_vec3 span = triangle_span(from, position_at(simplifier, next),
                                           position_at(simplifier, corner_before(corner)));
        const float area = tb_vec3_length(span);
        if (area <= 0.0f)
        {
            continue;
        }
        const tb_vec3 normal = tb_vec3_scale(span, 1.0f / area);
        const double weight = edge_weight(simplifier, corner);
        tb_quadric *const quadric = &simplifier->quadrics[place_at(simplifier, corner)];
        quadric_add_plane(quadric, normal, from, (double)area);
        if (weight > 0.0)
        {
            const tb_vec3 standing = tb_vec3_normalize(tb_vec3_cross(along, normal));
            const double heavy = weight * (double)tb_vec3_length_squared(along);
            quadric_add_plane(quadric, standing, from, heavy);
            quadric_add_plane(&simplifier->quadrics[place_at(simplifier, next)], standing, from,
                              heavy);
        }
    }
}

/* ---------------------------------------------------------------------------
 * What a place may become.
 * ------------------------------------------------------------------------- */

static void around_add_neighbor(tb_around *around, uint32_t place)
{
    uint32_t at = 0;

    while (at < around->neighbor_count && around->neighbors[at] != place)
    {
        at++;
    }
    if (at == around->neighbor_count)
    {
        around->neighbors[at] = place;
        around->shared[at] = 0;
        around->neighbor_count++;
    }
    around->shared[at]++;
}

/* Look at the triangles about a place, and forget those that are gone. */
static void look_around(tb_simplifier *simplifier, uint32_t place, tb_around *around)
{
    uint32_t *link = &simplifier->first[place];

    around->place = place;
    around->count = 0;
    around->neighbor_count = 0;
    around->borders = 0;
    around->stays = false;
    while (*link != NONE)
    {
        const uint32_t corner = *link;
        if (simplifier->corners[corner] == NONE)
        {
            *link = simplifier->next_corner[corner];
            continue;
        }
        link = &simplifier->next_corner[corner];
        if (around->count == MOST_AROUND)
        {
            around->stays = true;
            return;
        }
        around->corners[around->count] = corner;
        around->count++;
        around_add_neighbor(around, place_at(simplifier, corner_after(corner)));
        around_add_neighbor(around, place_at(simplifier, corner_before(corner)));
    }
    for (uint32_t index = 0; index < around->neighbor_count; index++)
    {
        around->borders += around->shared[index] == 1u ? 1u : 0u;
        around->stays = around->stays || around->shared[index] > 2u;
    }
    /* Where a border meets itself, or another, the surface would be pinched. */
    around->stays = around->stays || around->count == 0 || around->borders > 2u;
}

/* How many of the neighbors of a place, marked seen at `clock`, another is a neighbor of. */
static uint32_t common_neighbors(tb_simplifier *simplifier, uint32_t onto, uint32_t clock)
{
    uint32_t common = 0;

    for (uint32_t at = simplifier->first[onto]; at != NONE; at = simplifier->next_corner[at])
    {
        if (simplifier->corners[at] == NONE)
        {
            continue;
        }
        const uint32_t sides[2] = {place_at(simplifier, corner_after(at)),
                                   place_at(simplifier, corner_before(at))};
        for (uint32_t side = 0; side < 2u; side++)
        {
            if (simplifier->seen[sides[side]] == clock)
            {
                simplifier->seen[sides[side]] = clock + 1u;
                common++;
            }
        }
    }
    return common;
}

/* Whether a place has a triangle with two others. */
static bool has_triangle(const tb_simplifier *simplifier, uint32_t place, uint32_t b, uint32_t c)
{
    for (uint32_t at = simplifier->first[place]; at != NONE; at = simplifier->next_corner[at])
    {
        if (simplifier->corners[at] == NONE)
        {
            continue;
        }
        const uint32_t after = place_at(simplifier, corner_after(at));
        const uint32_t before = place_at(simplifier, corner_before(at));
        if ((after == b && before == c) || (after == c && before == b))
        {
            return true;
        }
    }
    return false;
}

/* Whether the surface stays a surface when an edge becomes a point: some of it is left, only the
 * triangles of the edge join its ends, and no triangle falls on another. */
static bool keeps_shape(tb_simplifier *simplifier, const tb_around *around, uint32_t neighbor)
{
    const uint32_t onto = around->neighbors[neighbor];

    if (around->borders > 0 && around->shared[neighbor] != 1u)
    {
        return false;
    }
    if (around->count == around->shared[neighbor])
    {
        return false; /* nothing would be left there */
    }
    if (simplifier->clock > UINT32_MAX - 4u)
    {
        memset(simplifier->seen, 0, simplifier->vertex_count * sizeof(*simplifier->seen));
        simplifier->clock = 0;
    }
    simplifier->clock += 2u; /* one for seen, one for counted */
    for (uint32_t index = 0; index < around->neighbor_count; index++)
    {
        simplifier->seen[around->neighbors[index]] = simplifier->clock;
    }
    if (common_neighbors(simplifier, onto, simplifier->clock) != around->shared[neighbor])
    {
        return false;
    }
    for (uint32_t index = 0; index < around->count; index++)
    {
        const uint32_t after = place_at(simplifier, corner_after(around->corners[index]));
        const uint32_t before = place_at(simplifier, corner_before(around->corners[index]));
        if (after != onto && before != onto && has_triangle(simplifier, onto, after, before))
        {
            return false;
        }
    }
    return true;
}

static uint32_t wedge_to(const tb_collapse *collapse, uint32_t vertex)
{
    for (uint32_t index = 0; index < collapse->count; index++)
    {
        if (collapse->from[index] == vertex)
        {
            return collapse->to[index];
        }
    }
    return NONE;
}

/* The vertex of the place collapsed onto that a triangle has, or NONE. */
static uint32_t onto_vertex(const tb_simplifier *simplifier, uint32_t corner, uint32_t onto)
{
    const uint32_t after = corner_after(corner);
    const uint32_t before = corner_before(corner);

    if (place_at(simplifier, after) == onto)
    {
        return simplifier->corners[after];
    }
    return place_at(simplifier, before) == onto ? simplifier->corners[before] : NONE;
}

/* What each vertex of a place becomes: that of the other place it has a triangle with. False
 * where it has two, or there are too many. */
static bool map_wedges(const tb_simplifier *simplifier, const tb_around *around,
                       tb_collapse *collapse)
{
    collapse->count = 0;
    for (uint32_t index = 0; index < around->count; index++)
    {
        const uint32_t vertex = simplifier->corners[around->corners[index]];
        const uint32_t onto = onto_vertex(simplifier, around->corners[index], collapse->onto);
        const uint32_t known = wedge_to(collapse, vertex);
        if (onto == NONE || onto == known)
        {
            continue;
        }
        if (known != NONE || collapse->count == MOST_WEDGES)
        {
            return false;
        }
        collapse->from[collapse->count] = vertex;
        collapse->to[collapse->count] = onto;
        collapse->count++;
    }
    return true;
}

/* A point's shares of the corners of a triangle, as it is seen along the triangle's normal. */
static tb_vec3 shares_of(tb_vec3 a, tb_vec3 b, tb_vec3 c, tb_vec3 point)
{
    const tb_vec3 span = triangle_span(a, b, c);
    const float square = tb_vec3_length_squared(span);
    const float of_a = tb_vec3_dot(triangle_span(point, b, c), span) / square;
    const float of_b = tb_vec3_dot(triangle_span(point, c, a), span) / square;

    return TB_LITERAL(tb_vec3){of_a, of_b, 1.0f - of_a - of_b};
}

static float least_share(tb_vec3 shares)
{
    return fminf(shares.x, fminf(shares.y, shares.z));
}

/* The same where a triangle shows only a line of its texture: how far along it the coordinates
 * change so much, or INFINITY for a change that leaves the line. */
static float line_slide(const tb_mesh_vertex *a, const tb_mesh_vertex *b, const tb_mesh_vertex *c,
                        float u, float v)
{
    const tb_vec2 to_b = {b->uv.x - a->uv.x, b->uv.y - a->uv.y};
    const tb_vec2 to_c = {c->uv.x - a->uv.x, c->uv.y - a->uv.y};
    const float square_b = to_b.x * to_b.x + to_b.y * to_b.y;
    const float square_c = to_c.x * to_c.x + to_c.y * to_c.y;
    const tb_vec2 line = square_b > square_c ? to_b : to_c;
    const float square = fmaxf(square_b, square_c);
    const float change = u * line.x + v * line.y;

    if (fabsf(u * line.y - v * line.x) > LINE_WIDTH * square || square <= 0.0f)
    {
        return INFINITY;
    }
    const tb_vec3 side_b = tb_vec3_sub(b->position, a->position);
    const tb_vec3 side_c = tb_vec3_sub(c->position, a->position);
    const float at_b = to_b.x * line.x + to_b.y * line.y;
    const float at_c = to_c.x * line.x + to_c.y * line.y;
    /* How fast the coordinate changes, as twice the area times its gradient's length. */
    const float speed =
        tb_vec3_length(tb_vec3_sub(tb_vec3_scale(side_c, at_b), tb_vec3_scale(side_b, at_c)));
    return fabsf(change) * tb_vec3_length(tb_vec3_cross(side_b, side_c)) / speed;
}

/* How far along a triangle its texture coordinates change by `u` and `v`. */
static float texture_slide(const tb_mesh_vertex *a, const tb_mesh_vertex *b,
                           const tb_mesh_vertex *c, float u, float v)
{
    const tb_vec2 to_b = {b->uv.x - a->uv.x, b->uv.y - a->uv.y};
    const tb_vec2 to_c = {c->uv.x - a->uv.x, c->uv.y - a->uv.y};
    const float area = to_b.x * to_c.y - to_b.y * to_c.x;

    if (u == 0.0f && v == 0.0f)
    {
        return 0.0f;
    }
    if (area == 0.0f)
    {
        return line_slide(a, b, c, u, v);
    }
    const float of_b = (u * to_c.y - v * to_c.x) / area;
    const float of_c = (v * to_b.x - u * to_b.y) / area;
    return tb_vec3_length(tb_vec3_add(tb_vec3_scale(tb_vec3_sub(b->position, a->position), of_b),
                                      tb_vec3_scale(tb_vec3_sub(c->position, a->position), of_c)));
}

/* How far off a vertex's texture and normal are at a point of a triangle, as a length:
 * how far the texture slid, or a part of how large the surface with the wrong normal is.
 * `across` is how large that surface is, past which neither is seen. */
static float looks_off(const tb_simplifier *simplifier, uint32_t vertex, const uint32_t triangle[3],
                       tb_vec3 shares, float across)
{
    const tb_mesh_vertex *const wanted = &simplifier->vertices[vertex];
    const tb_mesh_vertex *const a = &simplifier->vertices[triangle[0]];
    const tb_mesh_vertex *const b = &simplifier->vertices[triangle[1]];
    const tb_mesh_vertex *const c = &simplifier->vertices[triangle[2]];
    const float u = a->uv.x * shares.x + b->uv.x * shares.y + c->uv.x * shares.z - wanted->uv.x;
    const float v = a->uv.y * shares.x + b->uv.y * shares.y + c->uv.y * shares.z - wanted->uv.y;
    const float slid = fminf(texture_slide(a, b, c, u, v), across);
    const tb_vec3 normal = tb_vec3_add(
        tb_vec3_scale(a->normal, shares.x),
        tb_vec3_add(tb_vec3_scale(b->normal, shares.y), tb_vec3_scale(c->normal, shares.z)));
    const float length = tb_vec3_length(normal);
    float turned = 1.0f;

    if (length > 0.0f)
    {
        turned = tb_vec3_length(tb_vec3_sub(tb_vec3_scale(normal, 1.0f / length), wanted->normal));
    }
    return fmaxf(slid, turned * across * NORMAL_WEIGHT);
}

/* What a collapse costs, or infinity where it may not be: what stays of the triangles about
 * the place must not turn over, and every vertex needs one to become. */
static float collapse_cost(const tb_simplifier *simplifier, const tb_around *around,
                           const tb_collapse *collapse)
{
    const tb_vec3 from = simplifier->vertices[around->place].position;
    const tb_vec3 to = simplifier->vertices[collapse->onto].position;
    const float moved = tb_vec3_length(tb_vec3_sub(to, from));
    float inside[MOST_WEDGES] = {0}; /* how well the triangle found covers where it was */
    float off[MOST_WEDGES] = {0};
    float cost = quadric_distance(&simplifier->quadrics[around->place], to);

    for (uint32_t index = 0; index < collapse->count; index++)
    {
        inside[index] = -INFINITY;
    }
    for (uint32_t index = 0; index < around->count; index++)
    {
        const uint32_t corner = around->corners[index];
        const uint32_t after = corner_after(corner);
        const uint32_t before = corner_before(corner);
        const tb_vec3 b = position_at(simplifier, after);
        const tb_vec3 c = position_at(simplifier, before);
        const tb_vec3 was = triangle_span(from, b, c);
        const tb_vec3 is = triangle_span(to, b, c);
        const float whole = tb_vec3_length(was) * tb_vec3_length(is);
        uint32_t wedge = 0;
        if (onto_vertex(simplifier, corner, collapse->onto) != NONE)
        {
            continue; /* it goes */
        }
        while (wedge < collapse->count && collapse->from[wedge] != simplifier->corners[corner])
        {
            wedge++;
        }
        if (wedge == collapse->count || whole <= 0.0f || tb_vec3_dot(was, is) < whole * LEAST_TURN)
        {
            return INFINITY;
        }
        const tb_vec3 shares = shares_of(to, b, c, from);
        if (least_share(shares) > inside[wedge])
        {
            const uint32_t triangle[3] = {collapse->to[wedge], simplifier->corners[after],
                                          simplifier->corners[before]};
            inside[wedge] = least_share(shares);
            off[wedge] = looks_off(simplifier, collapse->from[wedge], triangle, shares, moved);
        }
    }
    for (uint32_t index = 0; index < collapse->count; index++)
    {
        cost = fmaxf(cost, off[index]);
    }
    return cost;
}

/* The best a place may do. */
static tb_collapse best_collapse(tb_simplifier *simplifier, const tb_around *around)
{
    tb_collapse best = {.onto = NONE, .cost = INFINITY};

    if (around->stays)
    {
        return best;
    }
    for (uint32_t index = 0; index < around->neighbor_count; index++)
    {
        tb_collapse tried = {.onto = around->neighbors[index]};
        const tb_vec3 to = simplifier->vertices[tried.onto].position;
        if (quadric_distance(&simplifier->quadrics[around->place], to) >= best.cost ||
            !map_wedges(simplifier, around, &tried))
        {
            continue;
        }
        tried.cost = collapse_cost(simplifier, around, &tried);
        if (tried.cost < best.cost && keeps_shape(simplifier, around, index))
        {
            best = tried;
        }
    }
    return best;
}

/* ---------------------------------------------------------------------------
 * The order of the collapses: a heap, each place in it at most once.
 * ------------------------------------------------------------------------- */

static bool goes_before(tb_heap_entry left, tb_heap_entry right)
{
    return left.cost < right.cost || (left.cost == right.cost && left.place < right.place);
}

static void heap_put(tb_simplifier *simplifier, tb_heap_entry entry)
{
    tb_heap_entry *const heap = simplifier->heap;
    size_t at = simplifier->heap_count;

    if (simplifier->queued[entry.place])
    {
        return;
    }
    simplifier->queued[entry.place] = true;
    simplifier->heap_count++;
    while (at > 0 && goes_before(entry, heap[(at - 1u) / 2u]))
    {
        heap[at] = heap[(at - 1u) / 2u];
        at = (at - 1u) / 2u;
    }
    heap[at] = entry;
}

static tb_heap_entry heap_take(tb_simplifier *simplifier)
{
    tb_heap_entry *const heap = simplifier->heap;
    const tb_heap_entry taken = heap[0];
    const tb_heap_entry last = heap[simplifier->heap_count - 1u];
    size_t at = 0;
    size_t child = 1;

    simplifier->heap_count--;
    simplifier->queued[taken.place] = false;
    while (child < simplifier->heap_count)
    {
        if (child + 1u < simplifier->heap_count && goes_before(heap[child + 1u], heap[child]))
        {
            child++;
        }
        if (!goes_before(heap[child], last))
        {
            break;
        }
        heap[at] = heap[child];
        at = child;
        child = at * 2u + 1u;
    }
    heap[at] = last;
    return taken;
}

static void remove_triangle(tb_simplifier *simplifier, uint32_t corner)
{
    const uint32_t triangle = corner - corner % 3u;

    for (uint32_t side = 0; side < 3u; side++)
    {
        simplifier->corners[triangle + side] = NONE;
    }
    simplifier->left--;
}

static void collapse_place(tb_simplifier *simplifier, const tb_around *around,
                           const tb_collapse *collapse)
{
    for (uint32_t index = 0; index < around->count; index++)
    {
        const uint32_t corner = around->corners[index];
        if (onto_vertex(simplifier, corner, collapse->onto) != NONE)
        {
            remove_triangle(simplifier, corner);
            continue;
        }
        simplifier->corners[corner] = wedge_to(collapse, simplifier->corners[corner]);
        link_corner(simplifier, collapse->onto, corner);
    }
    simplifier->first[around->place] = NONE;
    uint32_t wedge = around->place;
    do
    {
        /* One whose triangles are gone already goes where any of the others does. */
        const uint32_t to = wedge_to(collapse, wedge);
        simplifier->became[wedge] = to == NONE ? collapse->to[0] : to;
        wedge = simplifier->next_wedge[wedge];
    } while (wedge != around->place);
    quadric_add(&simplifier->quadrics[collapse->onto], &simplifier->quadrics[around->place]);
    /* One that could not go may be able to now. */
    for (uint32_t index = 0; index < around->neighbor_count; index++)
    {
        heap_put(simplifier, TB_LITERAL(tb_heap_entry){.cost = collapse->cost,
                                                       .place = around->neighbors[index]});
    }
}

tb_simplifier *tb_simplifier_create(const tb_mesh_vertex *vertices, size_t vertex_count,
                                    const uint32_t *indices, size_t index_count)
{
    tb_simplifier *const made = (tb_simplifier *)tb_calloc(1, sizeof(*made));

    made->vertices = vertices;
    made->vertex_count = vertex_count;
    made->triangle_count = index_count / 3u;
    made->corners = (uint32_t *)tb_calloc(index_count, sizeof(*made->corners));
    made->next_corner = (uint32_t *)tb_calloc(index_count, sizeof(*made->next_corner));
    made->place_of = (uint32_t *)tb_calloc(vertex_count, sizeof(*made->place_of));
    made->next_wedge = (uint32_t *)tb_calloc(vertex_count, sizeof(*made->next_wedge));
    made->became = (uint32_t *)tb_calloc(vertex_count, sizeof(*made->became));
    made->first = (uint32_t *)tb_calloc(vertex_count, sizeof(*made->first));
    made->seen = (uint32_t *)tb_calloc(vertex_count, sizeof(*made->seen));
    made->used = (bool *)tb_calloc(vertex_count, sizeof(*made->used));
    made->quadrics = (tb_quadric *)tb_calloc(vertex_count, sizeof(*made->quadrics));
    made->queued = (bool *)tb_calloc(vertex_count, sizeof(*made->queued));
    made->heap = (tb_heap_entry *)tb_calloc(vertex_count, sizeof(*made->heap));
    find_places(made);
    take_triangles(made, indices);
    make_quadrics(made);
    for (size_t index = 0; index < vertex_count; index++)
    {
        tb_around around = {0};
        look_around(made, (uint32_t)index, &around);
        const tb_collapse best = best_collapse(made, &around);
        if (best.onto != NONE)
        {
            heap_put(made, TB_LITERAL(tb_heap_entry){.cost = best.cost, .place = (uint32_t)index});
        }
    }
    return made;
}

void tb_simplifier_run(tb_simplifier *simplifier, size_t wanted)
{
    while (simplifier->left > wanted && simplifier->heap_count > 0)
    {
        const tb_heap_entry next = heap_take(simplifier);
        tb_around around = {0};
        look_around(simplifier, next.place, &around);
        /* What is around it may have changed since it was put there. */
        const tb_collapse best = best_collapse(simplifier, &around);
        if (best.onto == NONE)
        {
            continue;
        }
        if (best.cost > next.cost)
        {
            heap_put(simplifier, TB_LITERAL(tb_heap_entry){.cost = best.cost, .place = next.place});
            continue;
        }
        collapse_place(simplifier, &around, &best);
    }
}

size_t tb_simplifier_triangles(const tb_simplifier *simplifier)
{
    return simplifier->left;
}

size_t tb_simplifier_write(const tb_simplifier *simplifier, uint32_t *indices)
{
    size_t written = 0;

    for (size_t corner = 0; corner < simplifier->triangle_count * 3u; corner++)
    {
        if (simplifier->corners[corner] != NONE)
        {
            indices[written] = simplifier->corners[corner];
            written++;
        }
    }
    return written;
}

/* ---------------------------------------------------------------------------
 * How far the result is from the full mesh.
 * ------------------------------------------------------------------------- */

/* The shares of a triangle's corners in its point nearest to another: inside it, or on the
 * nearest of its sides. */
static tb_vec3 nearest_shares(tb_vec3 a, tb_vec3 b, tb_vec3 c, tb_vec3 point)
{
    const tb_vec3 corners[3] = {a, b, c};
    const tb_vec3 inside = shares_of(a, b, c, point);
    float best[3] = {1.0f, 0.0f, 0.0f};
    float nearest = INFINITY;

    if (least_share(inside) >= 0.0f)
    {
        return inside;
    }
    for (int side = 0; side < 3; side++)
    {
        const int next = (side + 1) % 3;
        const tb_vec3 along = tb_vec3_sub(corners[next], corners[side]);
        const float ahead =
            tb_vec3_dot(tb_vec3_sub(point, corners[side]), along) / tb_vec3_length_squared(along);
        const float at = fminf(fmaxf(ahead, 0.0f), 1.0f);
        const tb_vec3 found = tb_vec3_add(corners[side], tb_vec3_scale(along, at));
        const float away = tb_vec3_length_squared(tb_vec3_sub(point, found));
        if (away < nearest)
        {
            nearest = away;
            best[side] = 1.0f - at;
            best[next] = at;
            best[(side + 2) % 3] = 0.0f;
        }
    }
    return TB_LITERAL(tb_vec3){best[0], best[1], best[2]};
}

typedef struct tb_nearest
{
    float away; /* squared */
    uint32_t corner;
    tb_vec3 shares;
} tb_nearest;

/* Whether a place has a triangle nearer to a point than the nearest so far. */
static bool look_nearer(const tb_simplifier *simplifier, uint32_t place, tb_vec3 point,
                        tb_nearest *nearest)
{
    bool nearer = false;

    for (uint32_t at = simplifier->first[place]; at != NONE; at = simplifier->next_corner[at])
    {
        if (simplifier->corners[at] == NONE)
        {
            continue;
        }
        const tb_vec3 a = position_at(simplifier, at);
        const tb_vec3 b = position_at(simplifier, corner_after(at));
        const tb_vec3 c = position_at(simplifier, corner_before(at));
        const tb_vec3 span = triangle_span(a, b, c);
        const float square = tb_vec3_length_squared(span);
        const float over = tb_vec3_dot(tb_vec3_sub(point, a), span);
        if (square <= 0.0f || over * over >= nearest->away * square)
        {
            continue; /* without an area, or in a plane that is farther away */
        }
        const tb_vec3 shares = nearest_shares(a, b, c, point);
        const tb_vec3 found =
            tb_vec3_add(tb_vec3_scale(a, shares.x),
                        tb_vec3_add(tb_vec3_scale(b, shares.y), tb_vec3_scale(c, shares.z)));
        const float away = tb_vec3_length_squared(tb_vec3_sub(point, found));
        if (away < nearest->away)
        {
            *nearest = TB_LITERAL(tb_nearest){.away = away, .corner = at, .shares = shares};
            nearer = true;
        }
    }
    return nearer;
}

/* The nearest triangle left to a place that went: looked for from the place it became, and on
 * to the neighbors of the nearest for as long as one is nearer. */
static tb_nearest find_nearest(tb_simplifier *simplifier, uint32_t place)
{
    const tb_vec3 point = simplifier->vertices[place].position;
    uint32_t vertex = place;
    tb_nearest nearest = {.away = INFINITY, .corner = NONE};
    bool nearer = false;

    while (simplifier->became[vertex] != vertex)
    {
        vertex = simplifier->became[vertex];
    }
    simplifier->became[place] = vertex; /* the next search begins there */
    nearer = look_nearer(simplifier, simplifier->place_of[vertex], point, &nearest);
    for (uint32_t step = 0; nearer && step < MOST_STEPS; step++)
    {
        const uint32_t triangle = nearest.corner - nearest.corner % 3u;
        nearer = false;
        for (uint32_t side = 0; side < 3u; side++)
        {
            if (look_nearer(simplifier, place_at(simplifier, triangle + side), point, &nearest))
            {
                nearer = true;
            }
        }
    }
    return nearest;
}

static float place_error(tb_simplifier *simplifier, uint32_t place)
{
    const tb_nearest nearest = find_nearest(simplifier, place);
    float off = INFINITY;
    uint32_t vertex = place;

    if (nearest.corner == NONE)
    {
        return 0.0f; /* what is left there has no area */
    }
    const uint32_t found[3] = {simplifier->corners[nearest.corner],
                               simplifier->corners[corner_after(nearest.corner)],
                               simplifier->corners[corner_before(nearest.corner)]};
    const float across = sqrtf(tb_vec3_length(triangle_span(
        simplifier->vertices[found[0]].position, simplifier->vertices[found[1]].position,
        simplifier->vertices[found[2]].position)));
    /* On a seam, the vertex of the side that the triangle is of. */
    do
    {
        if (simplifier->used[vertex])
        {
            off = fminf(off, looks_off(simplifier, vertex, found, nearest.shares, across));
        }
        vertex = simplifier->next_wedge[vertex];
    } while (vertex != place);
    return fmaxf(sqrtf(nearest.away), off < INFINITY ? off : 0.0f);
}

float tb_simplifier_error(tb_simplifier *simplifier)
{
    float error = 0.0f;

    for (size_t index = 0; index < simplifier->vertex_count; index++)
    {
        if (simplifier->became[index] != index && simplifier->place_of[index] == index)
        {
            error = fmaxf(error, place_error(simplifier, (uint32_t)index));
        }
    }
    return error;
}

void tb_simplifier_destroy(tb_simplifier *simplifier)
{
    tb_free(simplifier->corners);
    tb_free(simplifier->next_corner);
    tb_free(simplifier->place_of);
    tb_free(simplifier->next_wedge);
    tb_free(simplifier->became);
    tb_free(simplifier->first);
    tb_free(simplifier->seen);
    tb_free(simplifier->used);
    tb_free(simplifier->quadrics);
    tb_free(simplifier->queued);
    tb_free(simplifier->heap);
    tb_free(simplifier);
}
