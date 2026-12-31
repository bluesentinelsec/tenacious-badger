/* The grid of tiles of badger/collision2d.h, and the move that slides a box
 * along what it meets, built on the queries alone. */
#include "badger/collision2d.h"

#include "badger/assert.h"

#include <math.h>

/* The farthest cell a coordinate is counted to, either way: far beyond any
 * grid, and far inside what an int32_t holds once a neighbour is added. */
#define TB_TILES2D_MOST_CELL 1073741824.0f

static bool tb_tiles2d_valid(const tb_tiles2d *tiles)
{
    return tiles != NULL && isfinite(tiles->origin.x) && isfinite(tiles->origin.y) &&
           tiles->cell.x > 0.0f && tiles->cell.y > 0.0f && isfinite(tiles->cell.x) &&
           isfinite(tiles->cell.y) && tiles->columns >= 0 && tiles->rows >= 0;
}

/* The cell a coordinate is in, along one axis. */
static int32_t tb_tiles2d_index(float value, float origin, float size)
{
    const float cell = floorf((value - origin) / size);

    return (int32_t)tb_clamp(cell, -TB_TILES2D_MOST_CELL, TB_TILES2D_MOST_CELL);
}

static int32_t tb_tiles2d_clamp_index(int32_t index, int32_t count)
{
    if (index < 0)
    {
        return 0;
    }
    return index >= count ? count - 1 : index;
}

uint8_t tb_tiles2d_flags_at(const tb_tiles2d *tiles, int32_t column, int32_t row)
{
    TB_ASSERT_MSG(tb_tiles2d_valid(tiles), "a grid with cells of some size");
    if (column < 0 || row < 0 || column >= tiles->columns || row >= tiles->rows)
    {
        return 0;
    }
    if (tiles->cells != NULL)
    {
        return tiles->cells[(size_t)row * (size_t)tiles->columns + (size_t)column];
    }
    return tiles->at != NULL ? tiles->at(tiles->user, column, row) : 0;
}

bool tb_tiles2d_cell_of(const tb_tiles2d *tiles, tb_vec2 point, tb_tile2d_cell *cell)
{
    TB_ASSERT_MSG(tb_tiles2d_valid(tiles), "a grid with cells of some size");
    TB_ASSERT(cell != NULL);
    cell->column = tb_tiles2d_index(point.x, tiles->origin.x, tiles->cell.x);
    cell->row = tb_tiles2d_index(point.y, tiles->origin.y, tiles->cell.y);
    return cell->column >= 0 && cell->row >= 0 && cell->column < tiles->columns &&
           cell->row < tiles->rows;
}

tb_aabb2d tb_tiles2d_cell_bounds(const tb_tiles2d *tiles, int32_t column, int32_t row)
{
    TB_ASSERT_MSG(tb_tiles2d_valid(tiles), "a grid with cells of some size");
    /* Both corners from the cell's number, never one from the other, so
     * that neighbours share an edge to the last bit. */
    const tb_aabb2d bounds = {.minimum = {tiles->origin.x + (float)column * tiles->cell.x,
                                          tiles->origin.y + (float)row * tiles->cell.y},
                              .maximum = {tiles->origin.x + ((float)column + 1.0f) * tiles->cell.x,
                                          tiles->origin.y + ((float)row + 1.0f) * tiles->cell.y}};

    return bounds;
}

/* The cells a box may reach, a cell more each way than its corners are in,
 * since a corner on an edge rounds to either side; clamped to the grid.
 * False when the grid has none of them. */
static bool tb_tiles2d_range(const tb_tiles2d *tiles, tb_aabb2d box, tb_tile2d_cell *first,
                             tb_tile2d_cell *last)
{
    if (tiles->columns == 0 || tiles->rows == 0)
    {
        return false;
    }
    const int32_t left = tb_tiles2d_index(box.minimum.x, tiles->origin.x, tiles->cell.x) - 1;
    const int32_t right = tb_tiles2d_index(box.maximum.x, tiles->origin.x, tiles->cell.x) + 1;
    const int32_t top = tb_tiles2d_index(box.minimum.y, tiles->origin.y, tiles->cell.y) - 1;
    const int32_t bottom = tb_tiles2d_index(box.maximum.y, tiles->origin.y, tiles->cell.y) + 1;

    if (right < 0 || bottom < 0 || left >= tiles->columns || top >= tiles->rows)
    {
        return false;
    }
    first->column = tb_tiles2d_clamp_index(left, tiles->columns);
    first->row = tb_tiles2d_clamp_index(top, tiles->rows);
    last->column = tb_tiles2d_clamp_index(right, tiles->columns);
    last->row = tb_tiles2d_clamp_index(bottom, tiles->rows);
    return true;
}

size_t tb_tiles2d_query(const tb_tiles2d *tiles, tb_aabb2d box, tb_tile2d_cell *cells,
                        size_t capacity)
{
    tb_tile2d_cell first = {0};
    tb_tile2d_cell last = {0};
    size_t count = 0;

    TB_ASSERT_MSG(tb_tiles2d_valid(tiles), "a grid with cells of some size");
    TB_ASSERT(cells != NULL || capacity == 0);
    if (!tb_tiles2d_range(tiles, box, &first, &last))
    {
        return 0;
    }
    for (int32_t row = first.row; row <= last.row; row++)
    {
        for (int32_t column = first.column; column <= last.column; column++)
        {
            if ((tb_tiles2d_flags_at(tiles, column, row) & TB_TILE2D_SOLID) == 0)
            {
                continue;
            }
            const tb_aabb2d bounds = tb_tiles2d_cell_bounds(tiles, column, row);
            const bool shares_area =
                box.minimum.x < bounds.maximum.x && box.maximum.x > bounds.minimum.x &&
                box.minimum.y < bounds.maximum.y && box.maximum.y > bounds.minimum.y;
            if (!shares_area)
            {
                continue;
            }
            if (count < capacity)
            {
                cells[count] = TB_LITERAL(tb_tile2d_cell){column, row};
            }
            count++;
        }
    }
    return count;
}

bool tb_tiles2d_raycast(const tb_tiles2d *tiles, tb_ray2d ray, float max_t, tb_ray2d_hit *hit,
                        tb_tile2d_cell *cell)
{
    tb_ray2d_hit entered = {0};

    TB_ASSERT_MSG(tb_tiles2d_valid(tiles), "a grid with cells of some size");
    TB_ASSERT(hit != NULL);
    if (tiles->columns == 0 || tiles->rows == 0)
    {
        return false;
    }
    /* Where the ray comes into the grid; outside it there is nothing. */
    const tb_aabb2d grid = {.minimum = tiles->origin,
                            .maximum = {tiles->origin.x + (float)tiles->columns * tiles->cell.x,
                                        tiles->origin.y + (float)tiles->rows * tiles->cell.y}};
    const tb_shape2d grid_shape = tb_shape2d_box(grid);
    if (!tb_shape2d_raycast(&grid_shape, ray, max_t, &entered))
    {
        return false;
    }
    int32_t column = tb_tiles2d_clamp_index(
        tb_tiles2d_index(entered.point.x, tiles->origin.x, tiles->cell.x), tiles->columns);
    int32_t row = tb_tiles2d_clamp_index(
        tb_tiles2d_index(entered.point.y, tiles->origin.y, tiles->cell.y), tiles->rows);
    const int32_t step_x = ray.direction.x > 0.0f ? 1 : -1;
    const int32_t step_y = ray.direction.y > 0.0f ? 1 : -1;
    float t = entered.t;
    tb_vec2 normal = entered.normal;

    /* From cell to cell along the ray: each step crosses one edge, so the
     * ray leaves the grid within its columns and rows. */
    const int64_t most_steps = (int64_t)tiles->columns + (int64_t)tiles->rows + 2;
    for (int64_t step = 0; step < most_steps; step++)
    {
        if ((tb_tiles2d_flags_at(tiles, column, row) & TB_TILE2D_SOLID) != 0)
        {
            hit->t = t;
            hit->point = tb_vec2_add(ray.origin, tb_vec2_scale(ray.direction, t));
            hit->normal = normal;
            if (cell != NULL)
            {
                *cell = TB_LITERAL(tb_tile2d_cell){column, row};
            }
            return true;
        }
        const tb_aabb2d bounds = tb_tiles2d_cell_bounds(tiles, column, row);
        float leave_x = INFINITY;
        float leave_y = INFINITY;
        if (ray.direction.x != 0.0f)
        {
            const float edge = step_x > 0 ? bounds.maximum.x : bounds.minimum.x;
            leave_x = (edge - ray.origin.x) / ray.direction.x;
        }
        if (ray.direction.y != 0.0f)
        {
            const float edge = step_y > 0 ? bounds.maximum.y : bounds.minimum.y;
            leave_y = (edge - ray.origin.y) / ray.direction.y;
        }
        if (leave_x < leave_y)
        {
            t = leave_x;
            column += step_x;
            normal = TB_LITERAL(tb_vec2){(float)-step_x, 0.0f};
        }
        else
        {
            t = leave_y;
            row += step_y;
            normal = TB_LITERAL(tb_vec2){0.0f, (float)-step_y};
        }
        if (t > max_t || column < 0 || row < 0 || column >= tiles->columns || row >= tiles->rows)
        {
            return false;
        }
    }
    return false;
}

bool tb_tiles2d_sweep(const tb_tiles2d *tiles, tb_aabb2d box, tb_vec2 motion, tb_sweep2d_hit *hit,
                      tb_tile2d_cell *cell)
{
    tb_tile2d_cell first = {0};
    tb_tile2d_cell last = {0};
    tb_sweep2d_hit nearest = {0};
    tb_tile2d_cell nearest_cell = {0};
    bool met = false;

    TB_ASSERT_MSG(tb_tiles2d_valid(tiles), "a grid with cells of some size");
    TB_ASSERT(hit != NULL);
    const tb_aabb2d swept = tb_aabb2d_union(box, tb_aabb2d_translate(box, motion));
    if (!tb_tiles2d_range(tiles, swept, &first, &last))
    {
        return false;
    }
    const float landing = tiles->y_up ? 1.0f : -1.0f;
    for (int32_t row = first.row; row <= last.row; row++)
    {
        for (int32_t column = first.column; column <= last.column; column++)
        {
            const uint8_t flags = tb_tiles2d_flags_at(tiles, column, row);
            tb_sweep2d_hit found = {0};

            if ((flags & (TB_TILE2D_SOLID | TB_TILE2D_ONE_WAY)) == 0 ||
                !tb_aabb2d_sweep(box, motion, tb_tiles2d_cell_bounds(tiles, column, row), &found))
            {
                continue;
            }
            if ((flags & TB_TILE2D_SOLID) != 0)
            {
                /* A face against another solid cell is inside the wall:
                 * nothing reaches it without passing the neighbour first. */
                const uint8_t neighbour = tb_tiles2d_flags_at(
                    tiles, column + (int32_t)found.normal.x, row + (int32_t)found.normal.y);
                if (found.depth == 0.0f && (neighbour & TB_TILE2D_SOLID) != 0)
                {
                    continue;
                }
            }
            else if (found.depth > 0.0f || found.normal.y != landing)
            {
                /* A one-way tile holds only what lands on it from above. */
                continue;
            }
            if (!met || found.t < nearest.t)
            {
                met = true;
                nearest = found;
                nearest_cell = TB_LITERAL(tb_tile2d_cell){column, row};
            }
        }
    }
    if (!met)
    {
        return false;
    }
    *hit = nearest;
    if (cell != NULL)
    {
        *cell = nearest_cell;
    }
    return true;
}

/* ---------------------------------------------------------------------------
 * Move and slide.
 * ------------------------------------------------------------------------- */

/* What a move met first, and the box of it. */
typedef struct tb_move_and_slide2d_meeting
{
    tb_sweep2d_hit hit;
    tb_aabb2d target;
    tb_move_and_slide2d_hit what;
} tb_move_and_slide2d_meeting;

static bool tb_move_and_slide2d_nearest(const tb_move_and_slide2d_desc *desc, tb_aabb2d box,
                                        tb_vec2 motion, tb_move_and_slide2d_meeting *meeting)
{
    tb_sweep2d_hit found = {0};
    tb_tile2d_cell cell = {0};
    bool met = false;

    if (desc->tiles != NULL && tb_tiles2d_sweep(desc->tiles, box, motion, &found, &cell))
    {
        met = true;
        meeting->hit = found;
        meeting->target = tb_tiles2d_cell_bounds(desc->tiles, cell.column, cell.row);
        meeting->what = TB_LITERAL(tb_move_and_slide2d_hit){
            .normal = found.normal, .is_tile = true, .cell = cell};
    }
    for (size_t index = 0; index < desc->box_count; index++)
    {
        if (!tb_aabb2d_sweep(box, motion, desc->boxes[index], &found))
        {
            continue;
        }
        if (!met || found.t < meeting->hit.t)
        {
            met = true;
            meeting->hit = found;
            meeting->target = desc->boxes[index];
            meeting->what =
                TB_LITERAL(tb_move_and_slide2d_hit){.normal = found.normal, .box = index};
        }
    }
    return met;
}

/* The greatest minimum of a span of a size that ends at or before an edge,
 * as floats add: where a box stops against a face, never inside it. */
static float tb_move_and_slide2d_before(float edge, float size)
{
    float minimum = edge - size;

    while (minimum + size > edge)
    {
        minimum = nextafterf(minimum, -INFINITY);
    }
    return minimum;
}

void tb_move_and_slide2d(const tb_move_and_slide2d_desc *desc, tb_move_and_slide2d_result *result)
{
    TB_ASSERT(desc != NULL && result != NULL);
    TB_ASSERT_MSG(isfinite(desc->position.x) && isfinite(desc->position.y) &&
                      isfinite(desc->motion.x) && isfinite(desc->motion.y),
                  "a finite position and motion");
    TB_ASSERT_MSG(desc->size.x > 0.0f && desc->size.y > 0.0f && isfinite(desc->size.x) &&
                      isfinite(desc->size.y),
                  "a box of some size");
    TB_ASSERT(desc->boxes != NULL || desc->box_count == 0);
    const uint32_t most_slides =
        desc->max_slides == 0 || desc->max_slides > TB_MOVE_AND_SLIDE2D_MOST_HITS
            ? TB_MOVE_AND_SLIDE2D_MOST_HITS
            : desc->max_slides;
    const float floor_normal = desc->y_up ? 1.0f : -1.0f;
    tb_vec2 position = desc->position;
    tb_vec2 remaining = desc->motion;

    *result = TB_LITERAL(tb_move_and_slide2d_result) TB_ZERO;
    while ((remaining.x != 0.0f || remaining.y != 0.0f) && result->hit_count < most_slides)
    {
        const tb_aabb2d box = {.minimum = position, .maximum = tb_vec2_add(position, desc->size)};
        tb_move_and_slide2d_meeting meeting = TB_ZERO;

        if (!tb_move_and_slide2d_nearest(desc, box, remaining, &meeting))
        {
            position = tb_vec2_add(position, remaining);
            remaining = TB_LITERAL(tb_vec2){0};
            break;
        }
        const tb_vec2 normal = meeting.hit.normal;
        position = tb_vec2_add(position, tb_vec2_scale(remaining, meeting.hit.t));
        remaining = tb_vec2_scale(remaining, 1.0f - meeting.hit.t);
        if (normal.x != 0.0f)
        {
            remaining.x = 0.0f;
        }
        else
        {
            remaining.y = 0.0f;
        }
        /* Against the face it met, to the last bit: a box a rounding inside
         * a floor would catch on the next thing beside it. One that began
         * inside is left where it is. */
        if (meeting.hit.depth == 0.0f && normal.x < 0.0f)
        {
            position.x = tb_move_and_slide2d_before(meeting.target.minimum.x, desc->size.x);
        }
        else if (meeting.hit.depth == 0.0f && normal.x > 0.0f)
        {
            position.x = meeting.target.maximum.x;
        }
        else if (meeting.hit.depth == 0.0f && normal.y < 0.0f)
        {
            position.y = tb_move_and_slide2d_before(meeting.target.minimum.y, desc->size.y);
        }
        else if (meeting.hit.depth == 0.0f && normal.y > 0.0f)
        {
            position.y = meeting.target.maximum.y;
        }
        result->on_wall = result->on_wall || normal.x != 0.0f;
        result->on_floor = result->on_floor || normal.y == floor_normal;
        result->on_ceiling = result->on_ceiling || normal.y == -floor_normal;
        result->hits[result->hit_count] = meeting.what;
        result->hit_count++;
    }
    result->position = position;
    result->remaining = remaining;
}
