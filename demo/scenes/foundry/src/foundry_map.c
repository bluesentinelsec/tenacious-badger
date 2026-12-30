#include "foundry_map.h"

#include "badger/collision2d.h"

#include <math.h>

/* Half as wide as someone who walks. */
#define WALKER_HALF 0.35f
#define WALKER_HEIGHT 1.8f
#define GRAVITY 18.0f
/* Cells each way that a tick's motion can reach. */
#define REACH 1
#define MOST_WALLS 9
/* Cells along its way that the camera looks ahead. */
#define LOOK_AHEAD 2.2

/* One letter a cell; # is solid. South, where one begins, is the last row. */
static const char *const plan[FOUNDRY_ROWS] = {
    "################################", /* */
    "##########RRRRRRRRRRRR##########", /* the shaft */
    "##########RRRRRRRRRRRR##########", /* */
    "#DDDDDDD##RRRRwwwwRRRR##WWWWWWW#", /* the dark store, and the cistern */
    "#DDDDDDD##RRRRwwwwRRRR##WqqqqqW#", /* */
    "#DD#D#DD321wwwwwwwwwwwccWqqqqqW#", /* */
    "#DDDDDDD321wwwwwwwwwwwccWqqqqqW#", /* */
    "#DD#D#DD##RRRRwwwwRRRR##WqqqqqW#", /* */
    "#DDDDDDD##RRRRwwwwRRRR##WWWWWWW#", /* */
    "###33#####RRRRwwwwRRRR#####cc###", /* */
    "###22##########cc##########cc###", /* */
    "###11####AAAAAAAAAAAAAA####cc###", /* the casting hall */
    "###cc####A#AAAAAAAAAA#A####cc###", /* */
    "###cc####AALLLLAALLLLAA####cc###", /* */
    "###cc####AALAAAAAAAALAA####cc###", /* */
    "###ccccccAAAAAA##AAAAAAcccccc###", /* */
    "###ccccccAAAAAA##AAAAAAcccccc###", /* */
    "#########AALAAAAAAAALAA#########", /* */
    "#########AALLLLAALLLLAA#########", /* */
    "#########A#AAAAAAAAAA#A#########", /* */
    "#########AAAAAAAAAAAAAA#########", /* */
    "###############cc###############", /* */
    "###############cc###############", /* */
    "############SSSSSSSS############", /* the entrance */
    "############SSSSSSSS############", /* */
    "############S#SSSS#S############", /* */
    "############SSSSSSSS############", /* */
    "############SSSSSSSS############", /* */
    "################################", /* */
};

static const foundry_sector sectors[] = {
    {'S', 0.0f, 4.0f, FOUNDRY_TILES, FOUNDRY_SLABS, FOUNDRY_IRON},
    {'c', 0.0f, 3.0f, FOUNDRY_TREAD, FOUNDRY_SLABS, FOUNDRY_IRON},
    {'A', 0.0f, 9.0f, FOUNDRY_TILES, FOUNDRY_PLATES, FOUNDRY_IRON},
    {'L', -1.2f, 9.0f, FOUNDRY_LAVA, FOUNDRY_ROCK, FOUNDRY_IRON},
    {'R', -6.0f, 12.0f, FOUNDRY_LAVA, FOUNDRY_ROCK, FOUNDRY_ROCK},
    {'w', 0.0f, 12.0f, FOUNDRY_TREAD, FOUNDRY_ROCK, FOUNDRY_ROCK},
    {'1', 0.4f, 3.4f, FOUNDRY_TREAD, FOUNDRY_SLABS, FOUNDRY_IRON},
    {'2', 0.8f, 3.8f, FOUNDRY_TREAD, FOUNDRY_SLABS, FOUNDRY_IRON},
    {'3', 1.2f, 4.2f, FOUNDRY_TREAD, FOUNDRY_SLABS, FOUNDRY_IRON},
    {'D', 1.6f, 5.6f, FOUNDRY_TREAD, FOUNDRY_GRID, FOUNDRY_IRON},
    {'W', 0.0f, 5.0f, FOUNDRY_TILES, FOUNDRY_PAINT, FOUNDRY_IRON},
    {'q', -0.4f, 5.0f, FOUNDRY_TILES, FOUNDRY_PAINT, FOUNDRY_IRON},
};

static const foundry_lamp lamps[] = {
    /* The entrance: one white lamp over the way in, one that is failing. */
    {{32.0f, 3.7f, 49.0f}, {1.0f, 0.93f, 0.8f}, 11.0f, 15.0f, 1.1f, FOUNDRY_STEADY, true, true},
    {{26.0f, 3.7f, 53.0f}, {0.75f, 0.9f, 1.0f}, 6.6f, 10.0f, 0.0f, FOUNDRY_FAILING, true, true},
    {{32.0f, 2.7f, 44.0f}, {1.0f, 0.25f, 0.12f}, 5.5f, 10.0f, 0.0f, FOUNDRY_PULSING, true, true},
    /* The casting hall: four lamps high up, and what the channels give. */
    {{24.0f, 8.4f, 27.0f}, {1.0f, 0.78f, 0.5f}, 74.8f, 21.2f, 0.9f, FOUNDRY_STEADY, true, true},
    {{40.0f, 8.4f, 27.0f}, {0.45f, 0.65f, 1.0f}, 74.8f, 21.2f, 0.9f, FOUNDRY_STEADY, true, true},
    {{24.0f, 8.4f, 37.0f}, {0.45f, 0.65f, 1.0f}, 74.8f, 21.2f, 0.9f, FOUNDRY_STEADY, true, true},
    {{40.0f, 8.4f, 37.0f}, {1.0f, 0.78f, 0.5f}, 74.8f, 21.2f, 0.9f, FOUNDRY_STEADY, true, true},
    {{26.0f, -0.3f, 27.0f}, {1.0f, 0.3f, 0.06f}, 9.9f, 11.2f, 0.0f, FOUNDRY_BURNING, false, false},
    {{38.0f, -0.3f, 27.0f}, {1.0f, 0.3f, 0.06f}, 9.9f, 11.2f, 0.0f, FOUNDRY_BURNING, false, false},
    {{26.0f, -0.3f, 37.0f}, {1.0f, 0.3f, 0.06f}, 9.9f, 11.2f, 0.0f, FOUNDRY_BURNING, false, false},
    {{38.0f, -0.3f, 37.0f}, {1.0f, 0.3f, 0.06f}, 9.9f, 11.2f, 0.0f, FOUNDRY_BURNING, false, false},
    /* The corridors. */
    {{12.0f, 2.7f, 32.0f}, {0.35f, 1.0f, 0.5f}, 4.8f, 10.0f, 0.0f, FOUNDRY_STEADY, true, true},
    {{8.0f, 2.7f, 26.0f}, {0.35f, 1.0f, 0.5f}, 4.8f, 10.0f, 0.0f, FOUNDRY_FAILING, true, true},
    {{52.0f, 2.7f, 32.0f}, {0.3f, 0.7f, 1.0f}, 4.8f, 10.0f, 0.0f, FOUNDRY_STEADY, true, true},
    {{56.0f, 2.7f, 24.0f}, {0.3f, 0.7f, 1.0f}, 4.8f, 10.0f, 0.0f, FOUNDRY_STEADY, true, true},
    {{32.0f, 2.7f, 21.0f}, {1.0f, 0.25f, 0.12f}, 4.4f, 8.8f, 0.0f, FOUNDRY_PULSING, true, true},
    /* The dark store: one lamp among its pillars, and an alarm. */
    {{9.0f, 5.2f, 12.0f}, {1.0f, 0.9f, 0.7f}, 30.8f, 11.2f, 0.75f, FOUNDRY_FAILING, true, true},
    {{3.0f, 4.6f, 7.0f}, {1.0f, 0.08f, 0.05f}, 6.6f, 11.2f, 0.0f, FOUNDRY_PULSING, true, true},
    /* The shaft: the lava far below, and two lamps over the walk. */
    {{24.0f, -4.4f, 5.0f}, {1.0f, 0.28f, 0.05f}, 24.0f, 22.5f, 0.0f, FOUNDRY_BURNING, false, false},
    {{40.0f, -4.4f, 5.0f}, {1.0f, 0.28f, 0.05f}, 24.0f, 22.5f, 0.0f, FOUNDRY_BURNING, false, false},
    {{24.0f, -4.4f, 17.0f}, {1.0f, 0.28f, 0.05f}, 24.0f, 22.5f, 0.0f, FOUNDRY_BURNING, true, false},
    {{40.0f, -4.4f, 17.0f}, {1.0f, 0.28f, 0.05f}, 24.0f, 22.5f, 0.0f, FOUNDRY_BURNING, true, false},
    {{32.0f, 9.0f, 12.0f}, {0.6f, 0.75f, 1.0f}, 88.0f, 22.5f, 0.6f, FOUNDRY_STEADY, true, true},
    /* The cistern. */
    {{55.0f, 4.6f, 9.0f}, {0.25f, 0.8f, 1.0f}, 19.8f, 13.8f, 0.0f, FOUNDRY_STEADY, true, true},
    {{55.0f, 4.6f, 15.0f}, {0.3f, 1.0f, 0.75f}, 15.4f, 12.5f, 0.0f, FOUNDRY_STEADY, true, true},
};

/* The camera's way, in cells: through the entrance, round the hall, up to the dark store,
 * over the shaft, round the cistern and back. */
static const tb_vec2 way[] = {
    {16.0f, 26.6f}, {16.0f, 22.0f}, {16.0f, 20.0f}, {14.0f, 18.4f}, {12.6f, 16.2f}, {8.5f, 16.0f},
    {4.0f, 15.4f},  {4.0f, 11.0f},  {4.3f, 9.3f},   {4.5f, 7.7f},   {4.62f, 6.75f}, {5.5f, 6.45f},
    {7.0f, 6.2f},   {10.0f, 6.0f},  {16.0f, 6.0f},  {21.0f, 6.0f},  {24.5f, 6.0f},  {25.0f, 8.4f},
    {28.0f, 8.6f},  {28.0f, 12.0f}, {28.0f, 15.4f}, {23.0f, 16.0f}, {19.4f, 16.2f}, {18.0f, 18.4f},
    {16.0f, 20.0f}, {16.0f, 23.0f}, {17.4f, 26.6f},
};

#define WAY_COUNT (sizeof(way) / sizeof(way[0]))

const foundry_sector *foundry_sector_at(int column, int row)
{
    if (column < 0 || column >= FOUNDRY_COLUMNS || row < 0 || row >= FOUNDRY_ROWS)
    {
        return NULL;
    }
    for (size_t index = 0; index < sizeof(sectors) / sizeof(sectors[0]); index++)
    {
        if (sectors[index].letter == plan[row][column])
        {
            return &sectors[index];
        }
    }
    return NULL;
}

/* ---------------------------------------------------------------------------
 * What closes it.
 * ------------------------------------------------------------------------- */

/* A floor or a ceiling. */
static foundry_face level_face(int column, int row, float height, bool faces_up,
                               foundry_surface surface)
{
    const float west = (float)column * FOUNDRY_CELL;
    const float north = (float)row * FOUNDRY_CELL;
    const float east = west + FOUNDRY_CELL;
    const float south = north + FOUNDRY_CELL;
    foundry_face face = {.normal = {0.0f, faces_up ? 1.0f : -1.0f, 0.0f}, .surface = surface};

    face.corners[0] = TB_LITERAL(tb_vec3){west, height, faces_up ? south : north};
    face.corners[1] = TB_LITERAL(tb_vec3){east, height, faces_up ? south : north};
    face.corners[2] = TB_LITERAL(tb_vec3){east, height, faces_up ? north : south};
    face.corners[3] = TB_LITERAL(tb_vec3){west, height, faces_up ? north : south};
    for (int corner = 0; corner < 4; corner++)
    {
        const tb_vec3 at = face.corners[corner];
        face.across[corner] = TB_LITERAL(tb_vec2){at.x, faces_up ? at.z : -at.z};
    }
    return face;
}

/* A part of a cell's side, seen from within the cell, which is `toward` its neighbor. */
static foundry_face side_face(int column, int row, tb_vec2 toward, float low, float high,
                              foundry_surface surface)
{
    const float half = FOUNDRY_CELL * 0.5f;
    const tb_vec3 middle = {((float)column + 0.5f) * FOUNDRY_CELL + toward.x * half, 0.0f,
                            ((float)row + 0.5f) * FOUNDRY_CELL + toward.y * half};
    const tb_vec3 normal = {-toward.x, 0.0f, -toward.y};
    /* To the right of one who faces it. */
    const tb_vec3 right = {normal.z, 0.0f, -normal.x};
    foundry_face face = {.normal = normal, .surface = surface};

    for (int corner = 0; corner < 4; corner++)
    {
        const float side = corner == 1 || corner == 2 ? half : -half;
        const float height = corner >= 2 ? high : low;
        const tb_vec3 at = tb_vec3_add(middle, tb_vec3_scale(right, side));
        face.corners[corner] = TB_LITERAL(tb_vec3){at.x, height, at.z};
        face.across[corner] = TB_LITERAL(tb_vec2){at.x * right.x + at.z * right.z, -height};
    }
    return face;
}

size_t foundry_cell_faces(int column, int row, foundry_face faces[FOUNDRY_CELL_FACES])
{
    static const tb_vec2 sides[4] = {{1.0f, 0.0f}, {-1.0f, 0.0f}, {0.0f, 1.0f}, {0.0f, -1.0f}};
    const foundry_sector *const here = foundry_sector_at(column, row);
    size_t count = 0;

    if (here == NULL)
    {
        return 0;
    }
    faces[count++] = level_face(column, row, here->floor, true, here->ground);
    faces[count++] = level_face(column, row, here->ceiling, false, here->roof);
    for (size_t side = 0; side < 4; side++)
    {
        const foundry_sector *const next =
            foundry_sector_at(column + (int)sides[side].x, row + (int)sides[side].y);
        if (next == NULL)
        {
            faces[count++] =
                side_face(column, row, sides[side], here->floor, here->ceiling, here->walls);
            continue;
        }
        if (next->floor > here->floor)
        {
            faces[count++] =
                side_face(column, row, sides[side], here->floor, next->floor, here->walls);
        }
        if (next->ceiling < here->ceiling)
        {
            faces[count++] =
                side_face(column, row, sides[side], next->ceiling, here->ceiling, here->walls);
        }
    }
    return count;
}

/* ---------------------------------------------------------------------------
 * Its lamps.
 * ------------------------------------------------------------------------- */

const foundry_lamp *foundry_lamps(size_t *count)
{
    *count = sizeof(lamps) / sizeof(lamps[0]);
    return lamps;
}

float foundry_lamp_level(size_t lamp, double seconds)
{
    /* Each at a time of its own, so that no two go together. */
    const float t = (float)fmod(seconds + (double)lamp * 7.31, 600.0);

    if (lamps[lamp].flicker == FOUNDRY_FAILING)
    {
        const float buzz = sinf(t * 31.0f) * sinf(t * 17.3f);
        const bool out = sinf(t * 1.7f) + sinf(t * 2.9f) > 1.1f;
        return out ? 0.12f + (buzz > 0.35f ? 0.7f : 0.0f) : 1.0f;
    }
    if (lamps[lamp].flicker == FOUNDRY_PULSING)
    {
        return 0.55f + 0.45f * sinf(t * 3.0f);
    }
    if (lamps[lamp].flicker == FOUNDRY_BURNING)
    {
        return 1.0f + 0.08f * sinf(t * 2.3f) + 0.06f * sinf(t * 5.1f);
    }
    return 1.0f;
}

/* ---------------------------------------------------------------------------
 * Walking.
 * ------------------------------------------------------------------------- */

foundry_walker foundry_start(float *yaw)
{
    const tb_vec3 feet = {32.0f, 0.0f, 53.0f};

    *yaw = 0.0f;
    return TB_LITERAL(foundry_walker){.feet = feet, .safe = feet};
}

static int cell_of(float place)
{
    return (int)floorf(place / FOUNDRY_CELL);
}

/* Whether someone whose feet are at a height can walk into a cell. */
static bool lets_in(int column, int row, float feet)
{
    const foundry_sector *const sector = foundry_sector_at(column, row);

    return sector != NULL && sector->floor <= feet + FOUNDRY_STEP &&
           sector->ceiling >= fmaxf(feet, sector->floor) + WALKER_HEIGHT;
}

/* The highest floor under someone. */
static float ground_under(tb_vec3 feet, foundry_surface *surface)
{
    float highest = -INFINITY;

    for (int corner = 0; corner < 4; corner++)
    {
        const float x = feet.x + (corner % 2 == 0 ? -WALKER_HALF : WALKER_HALF);
        const float z = feet.z + (corner / 2 == 0 ? -WALKER_HALF : WALKER_HALF);
        const foundry_sector *const sector = foundry_sector_at(cell_of(x), cell_of(z));
        if (sector != NULL && sector->floor > highest && sector->floor <= feet.y + FOUNDRY_STEP)
        {
            highest = sector->floor;
            *surface = sector->ground;
        }
    }
    return highest;
}

void foundry_walk(foundry_walker *walker, tb_vec2 motion, float seconds)
{
    const int column = cell_of(walker->feet.x);
    const int row = cell_of(walker->feet.z);
    tb_aabb2d walls[MOST_WALLS] = TB_ZERO;
    size_t wall_count = 0;
    tb_move_and_slide2d_result moved = TB_ZERO;
    foundry_surface surface = FOUNDRY_TREAD;

    for (int down = -REACH; down <= REACH; down++)
    {
        for (int across = -REACH; across <= REACH; across++)
        {
            if (!lets_in(column + across, row + down, walker->feet.y))
            {
                walls[wall_count] = tb_aabb2d_from_rect((float)(column + across) * FOUNDRY_CELL,
                                                        (float)(row + down) * FOUNDRY_CELL,
                                                        FOUNDRY_CELL, FOUNDRY_CELL);
                wall_count++;
            }
        }
    }
    tb_move_and_slide2d(
        TB_TEMPORARY(tb_move_and_slide2d_desc,
                     .position = {walker->feet.x - WALKER_HALF, walker->feet.z - WALKER_HALF},
                     .size = {WALKER_HALF * 2.0f, WALKER_HALF * 2.0f}, .motion = motion,
                     .boxes = walls, .box_count = wall_count),
        &moved);
    walker->feet.x = moved.position.x + WALKER_HALF;
    walker->feet.z = moved.position.y + WALKER_HALF;
    walker->falling += GRAVITY * seconds;
    walker->feet.y -= walker->falling * seconds;
    walker->burned = false;

    /* From where the feet were, so that a fast fall does not go through a floor. */
    const tb_vec3 from = {walker->feet.x, walker->feet.y + walker->falling * seconds,
                          walker->feet.z};
    const float ground = ground_under(from, &surface);
    if (walker->feet.y > ground)
    {
        return;
    }
    walker->feet.y = ground;
    walker->falling = 0.0f;
    if (surface == FOUNDRY_LAVA)
    {
        walker->feet = walker->safe;
        walker->burned = true;
        return;
    }
    walker->safe = walker->feet;
}

/* ---------------------------------------------------------------------------
 * The camera's own way.
 * ------------------------------------------------------------------------- */

/* Between the middle two of four, on a curve through them all. */
static float curve(float a, float b, float c, float d, float t)
{
    return b +
           0.5f * t *
               (c - a + t * (2.0f * a - 5.0f * b + 4.0f * c - d + t * (3.0f * (b - c) + d - a)));
}

/* The floor's height at a place, between the middles of the four cells about it, so that
 * steps are a slope; what burns is not a floor. */
static float slope_at(float x, float z)
{
    const float across = x / FOUNDRY_CELL - 0.5f;
    const float down = z / FOUNDRY_CELL - 0.5f;
    const float right = across - floorf(across);
    const float below = down - floorf(down);
    float height = 0.0f;
    float whole = 0.0f;

    for (int corner = 0; corner < 4; corner++)
    {
        const int step_right = corner % 2;
        const int step_down = corner / 2;
        const foundry_sector *const sector =
            foundry_sector_at((int)floorf(across) + step_right, (int)floorf(down) + step_down);
        const float share =
            (step_right == 1 ? right : 1.0f - right) * (step_down == 1 ? below : 1.0f - below);
        if (sector != NULL && sector->ground != FOUNDRY_LAVA)
        {
            height += share * sector->floor;
            whole += share;
        }
    }
    return whole > 0.0f ? height / whole : 0.0f;
}

/* A point of the way, by how many of its points have been passed. */
static tb_vec3 way_at(double passed)
{
    const double along = fmod(passed, (double)WAY_COUNT);
    const size_t index = (size_t)along % WAY_COUNT;
    const float t = (float)(along - floor(along));
    const tb_vec2 a = way[(index + WAY_COUNT - 1) % WAY_COUNT];
    const tb_vec2 b = way[index];
    const tb_vec2 c = way[(index + 1) % WAY_COUNT];
    const tb_vec2 d = way[(index + 2) % WAY_COUNT];
    const float x = curve(a.x, b.x, c.x, d.x, t) * FOUNDRY_CELL;
    const float z = curve(a.y, b.y, c.y, d.y, t) * FOUNDRY_CELL;

    return TB_LITERAL(tb_vec3){x, FOUNDRY_EYES + slope_at(x, z), z};
}

/* From one of the way's points to the next, in cells. */
static double way_length(size_t from)
{
    const tb_vec2 a = way[from % WAY_COUNT];
    const tb_vec2 b = way[(from + 1u) % WAY_COUNT];

    return (double)hypotf(b.x - a.x, b.y - a.y);
}

/* The way's points passed after so many cells, so that it is gone along evenly. */
static double way_passed(double cells)
{
    size_t index = 0;
    double left = cells;

    while (left >= way_length(index))
    {
        left -= way_length(index);
        index++;
    }
    return (double)index + left / way_length(index);
}

void foundry_tour(double seconds, tb_vec3 *eye, tb_vec3 *target)
{
    double whole = 0.0;

    for (size_t index = 0; index < WAY_COUNT; index++)
    {
        whole += way_length(index);
    }
    const double gone = fmod(seconds, FOUNDRY_TOUR_SECONDS) / FOUNDRY_TOUR_SECONDS * whole;
    *eye = way_at(way_passed(gone));
    *target = way_at(way_passed(gone + LOOK_AHEAD));
}
