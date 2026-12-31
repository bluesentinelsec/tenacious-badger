/* The broad phase of badger/collision2d.h: a uniform grid whose cells are
 * hashed into buckets, filled by a counting sort the first time it is asked
 * anything after a box was put in. */
#include "badger/collision2d.h"

#include "badger/assert.h"
#include "badger/fatal.h"
#include "badger/size.h"

#include <math.h>
#include <stdalign.h>

/* Buckets when a description gives none. */
#define TB_BROADPHASE2D_DEFAULT_BUCKETS 1024u

/* The most cells a box lies in and is still sorted into them; a larger one
 * is kept apart and tested against everything, which costs less than
 * writing it into every cell it covers. */
#define TB_BROADPHASE2D_MOST_CELLS 64

/* The farthest cell a coordinate is counted to, either way. */
#define TB_BROADPHASE2D_MOST_CELL 1073741824.0f

typedef struct tb_broadphase2d_item
{
    size_t id;
    tb_aabb2d bounds;
    int32_t left; /* The cells it lies in, from left to right and top to bottom. */
    int32_t top;
    int32_t right;
    int32_t bottom;
    bool is_large;     /* Kept apart, in no cell. */
    uint64_t found_by; /* The last query that found it. */
} tb_broadphase2d_item;

/* An item in a cell. */
typedef struct tb_broadphase2d_entry
{
    size_t item;
    int32_t column;
    int32_t row;
} tb_broadphase2d_entry;

struct tb_broadphase2d
{
    tb_allocator allocator;
    float cell_size;
    size_t bucket_count; /* A power of two. */
    tb_broadphase2d_item *items;
    size_t item_count;
    size_t item_capacity;
    size_t *starts; /* Each bucket's first entry, and one past the last bucket's. */
    size_t *filled; /* Entries written to each bucket while it is filled. */
    tb_broadphase2d_entry *entries;
    size_t entry_count;
    size_t entry_capacity;
    size_t *large; /* The items kept apart, in the order they were put in. */
    size_t large_count;
    size_t large_capacity;
    uint64_t query;
    bool is_built; /* The entries are those of the items. */
};

static bool tb_broadphase2d_box_valid(tb_aabb2d box)
{
    return isfinite(box.minimum.x) && isfinite(box.minimum.y) && isfinite(box.maximum.x) &&
           isfinite(box.maximum.y) && box.minimum.x <= box.maximum.x &&
           box.minimum.y <= box.maximum.y;
}

static int32_t tb_broadphase2d_cell(const tb_broadphase2d *broadphase, float value)
{
    const float cell = floorf(value / broadphase->cell_size);

    return (int32_t)tb_clamp(cell, -TB_BROADPHASE2D_MOST_CELL, TB_BROADPHASE2D_MOST_CELL);
}

static size_t tb_broadphase2d_bucket(const tb_broadphase2d *broadphase, int32_t column, int32_t row)
{
    /* Two large odd numbers spread neighbouring cells over the buckets. */
    const uint64_t across = (uint64_t)(uint32_t)column * 0x9e3779b97f4a7c15u;
    const uint64_t down = (uint64_t)(uint32_t)row * 0xc2b2ae3d27d4eb4fu;
    const uint64_t mixed = across ^ down;

    return (size_t)((mixed ^ (mixed >> 29)) & (uint64_t)(broadphase->bucket_count - 1));
}

/* Room for `required` elements, growing only when there are fewer. */
static void *tb_broadphase2d_reserve(const tb_broadphase2d *broadphase, void *memory,
                                     size_t *capacity, size_t required, size_t element_size,
                                     size_t alignment)
{
    size_t grown = *capacity;

    if (required <= *capacity)
    {
        return memory;
    }
    /* coverage-off: no broad phase holds SIZE_MAX bytes */
    if (!tb_size_grow(*capacity, required, element_size, &grown))
    {
        tb_fatal_message("collision2d: a broad phase too large to grow");
    }
    /* coverage-on */
    void *const moved = tb_allocator_realloc(
        &broadphase->allocator, memory, *capacity * element_size, grown * element_size, alignment);
    *capacity = grown;
    return moved;
}

tb_broadphase2d *tb_broadphase2d_create(const tb_broadphase2d_desc *desc)
{
    TB_ASSERT(desc != NULL);
    TB_ASSERT_MSG(desc->cell_size > 0.0f && isfinite(desc->cell_size), "a cell of some size");
    const tb_allocator allocator = tb_allocator_resolve(desc->allocator);
    tb_broadphase2d *const broadphase = TB_ALLOCATOR_NEW(&allocator, tb_broadphase2d);
    size_t bucket_count = 1;
    const size_t wanted =
        desc->bucket_count != 0 ? desc->bucket_count : (size_t)TB_BROADPHASE2D_DEFAULT_BUCKETS;

    while (bucket_count < wanted && bucket_count <= SIZE_MAX / 4)
    {
        bucket_count *= 2;
    }
    broadphase->allocator = allocator;
    broadphase->cell_size = desc->cell_size;
    broadphase->bucket_count = bucket_count;
    broadphase->starts = (size_t *)tb_allocator_calloc(&allocator, bucket_count + 1, sizeof(size_t),
                                                       alignof(size_t));
    broadphase->filled =
        (size_t *)tb_allocator_calloc(&allocator, bucket_count, sizeof(size_t), alignof(size_t));
    broadphase->is_built = true;
    return broadphase;
}

void tb_broadphase2d_destroy(tb_broadphase2d *broadphase)
{
    if (broadphase == NULL)
    {
        return;
    }
    const tb_allocator allocator = broadphase->allocator;
    tb_allocator_free(&allocator, broadphase->items,
                      broadphase->item_capacity * sizeof(*broadphase->items),
                      alignof(tb_broadphase2d_item));
    tb_allocator_free(&allocator, broadphase->entries,
                      broadphase->entry_capacity * sizeof(*broadphase->entries),
                      alignof(tb_broadphase2d_entry));
    tb_allocator_free(&allocator, broadphase->large,
                      broadphase->large_capacity * sizeof(*broadphase->large), alignof(size_t));
    tb_allocator_free_array(&allocator, broadphase->starts, broadphase->bucket_count + 1,
                            sizeof(size_t), alignof(size_t));
    tb_allocator_free_array(&allocator, broadphase->filled, broadphase->bucket_count,
                            sizeof(size_t), alignof(size_t));
    TB_ALLOCATOR_DELETE(&allocator, tb_broadphase2d, broadphase);
}

void tb_broadphase2d_clear(tb_broadphase2d *broadphase)
{
    TB_ASSERT(broadphase != NULL);
    broadphase->item_count = 0;
    broadphase->large_count = 0;
    broadphase->is_built = false;
}

void tb_broadphase2d_insert(tb_broadphase2d *broadphase, size_t id, tb_aabb2d bounds)
{
    TB_ASSERT(broadphase != NULL);
    TB_ASSERT_MSG(tb_broadphase2d_box_valid(bounds),
                  "a finite box, its minimum at most its maximum");
    broadphase->items = (tb_broadphase2d_item *)tb_broadphase2d_reserve(
        broadphase, broadphase->items, &broadphase->item_capacity, broadphase->item_count + 1,
        sizeof(*broadphase->items), alignof(tb_broadphase2d_item));
    tb_broadphase2d_item *const item = &broadphase->items[broadphase->item_count];

    *item = TB_LITERAL(tb_broadphase2d_item){.id = id, .bounds = bounds};
    item->left = tb_broadphase2d_cell(broadphase, bounds.minimum.x);
    item->top = tb_broadphase2d_cell(broadphase, bounds.minimum.y);
    item->right = tb_broadphase2d_cell(broadphase, bounds.maximum.x);
    item->bottom = tb_broadphase2d_cell(broadphase, bounds.maximum.y);
    const int64_t across = (int64_t)item->right - (int64_t)item->left + 1;
    const int64_t down = (int64_t)item->bottom - (int64_t)item->top + 1;
    item->is_large = across * down > TB_BROADPHASE2D_MOST_CELLS;
    if (item->is_large)
    {
        broadphase->large = (size_t *)tb_broadphase2d_reserve(
            broadphase, broadphase->large, &broadphase->large_capacity, broadphase->large_count + 1,
            sizeof(*broadphase->large), alignof(size_t));
        broadphase->large[broadphase->large_count] = broadphase->item_count;
        broadphase->large_count++;
    }
    broadphase->item_count++;
    broadphase->is_built = false;
}

size_t tb_broadphase2d_count(const tb_broadphase2d *broadphase)
{
    TB_ASSERT(broadphase != NULL);
    return broadphase->item_count;
}

/* Call a step for every cell of every item that is sorted into cells. */
typedef void tb_broadphase2d_step(tb_broadphase2d *broadphase, size_t item, int32_t column,
                                  int32_t row);

static void tb_broadphase2d_each_cell(tb_broadphase2d *broadphase, tb_broadphase2d_step *step)
{
    for (size_t index = 0; index < broadphase->item_count; index++)
    {
        const tb_broadphase2d_item *const item = &broadphase->items[index];

        if (item->is_large)
        {
            continue;
        }
        for (int32_t row = item->top; row <= item->bottom; row++)
        {
            for (int32_t column = item->left; column <= item->right; column++)
            {
                step(broadphase, index, column, row);
            }
        }
    }
}

static void tb_broadphase2d_count_cell(tb_broadphase2d *broadphase, size_t item, int32_t column,
                                       int32_t row)
{
    (void)item;
    broadphase->starts[tb_broadphase2d_bucket(broadphase, column, row) + 1]++;
    broadphase->entry_count++;
}

static void tb_broadphase2d_fill_cell(tb_broadphase2d *broadphase, size_t item, int32_t column,
                                      int32_t row)
{
    const size_t bucket = tb_broadphase2d_bucket(broadphase, column, row);
    const size_t place = broadphase->starts[bucket] + broadphase->filled[bucket];

    broadphase->entries[place] = TB_LITERAL(tb_broadphase2d_entry){item, column, row};
    broadphase->filled[bucket]++;
}

/* Sort the items into their cells' buckets, in the order they were put in. */
static void tb_broadphase2d_build(tb_broadphase2d *broadphase)
{
    if (broadphase->is_built)
    {
        return;
    }
    for (size_t bucket = 0; bucket <= broadphase->bucket_count; bucket++)
    {
        broadphase->starts[bucket] = 0;
    }
    for (size_t bucket = 0; bucket < broadphase->bucket_count; bucket++)
    {
        broadphase->filled[bucket] = 0;
    }
    broadphase->entry_count = 0;
    tb_broadphase2d_each_cell(broadphase, tb_broadphase2d_count_cell);
    for (size_t bucket = 0; bucket < broadphase->bucket_count; bucket++)
    {
        broadphase->starts[bucket + 1] += broadphase->starts[bucket];
    }
    broadphase->entries = (tb_broadphase2d_entry *)tb_broadphase2d_reserve(
        broadphase, broadphase->entries, &broadphase->entry_capacity, broadphase->entry_count,
        sizeof(*broadphase->entries), alignof(tb_broadphase2d_entry));
    tb_broadphase2d_each_cell(broadphase, tb_broadphase2d_fill_cell);
    broadphase->is_built = true;
}

/* Whether a query that looks through a region's cells costs more than one
 * that looks at every item. */
static bool tb_broadphase2d_region_is_large(const tb_broadphase2d *broadphase, int32_t left,
                                            int32_t top, int32_t right, int32_t bottom)
{
    const int64_t across = (int64_t)right - (int64_t)left + 1;
    const int64_t down = (int64_t)bottom - (int64_t)top + 1;

    return across * down > TB_BROADPHASE2D_MOST_CELLS ||
           (uint64_t)(across * down) > (uint64_t)broadphase->item_count;
}

/* Count an item a query found, once, and write its number while there is room. */
static void tb_broadphase2d_find(tb_broadphase2d *broadphase, size_t index, tb_aabb2d region,
                                 size_t *ids, size_t capacity, size_t *count)
{
    tb_broadphase2d_item *const item = &broadphase->items[index];

    if (item->found_by == broadphase->query || !tb_aabb2d_overlaps(item->bounds, region))
    {
        return;
    }
    item->found_by = broadphase->query;
    if (*count < capacity)
    {
        ids[*count] = item->id;
    }
    (*count)++;
}

size_t tb_broadphase2d_query(tb_broadphase2d *broadphase, tb_aabb2d region, size_t *ids,
                             size_t capacity)
{
    size_t count = 0;

    TB_ASSERT(broadphase != NULL);
    TB_ASSERT(ids != NULL || capacity == 0);
    TB_ASSERT_MSG(tb_broadphase2d_box_valid(region),
                  "a finite box, its minimum at most its maximum");
    tb_broadphase2d_build(broadphase);
    broadphase->query++;
    const int32_t left = tb_broadphase2d_cell(broadphase, region.minimum.x);
    const int32_t top = tb_broadphase2d_cell(broadphase, region.minimum.y);
    const int32_t right = tb_broadphase2d_cell(broadphase, region.maximum.x);
    const int32_t bottom = tb_broadphase2d_cell(broadphase, region.maximum.y);

    if (tb_broadphase2d_region_is_large(broadphase, left, top, right, bottom))
    {
        for (size_t index = 0; index < broadphase->item_count; index++)
        {
            tb_broadphase2d_find(broadphase, index, region, ids, capacity, &count);
        }
        return count;
    }
    for (size_t index = 0; index < broadphase->large_count; index++)
    {
        tb_broadphase2d_find(broadphase, broadphase->large[index], region, ids, capacity, &count);
    }
    for (int32_t row = top; row <= bottom; row++)
    {
        for (int32_t column = left; column <= right; column++)
        {
            const size_t bucket = tb_broadphase2d_bucket(broadphase, column, row);

            for (size_t place = broadphase->starts[bucket]; place < broadphase->starts[bucket + 1];
                 place++)
            {
                const tb_broadphase2d_entry *const entry = &broadphase->entries[place];

                if (entry->column == column && entry->row == row)
                {
                    tb_broadphase2d_find(broadphase, entry->item, region, ids, capacity, &count);
                }
            }
        }
    }
    return count;
}

static void tb_broadphase2d_add_pair(const tb_broadphase2d *broadphase, size_t first, size_t second,
                                     tb_broadphase2d_pair *pairs, size_t capacity, size_t *count)
{
    if (*count < capacity)
    {
        pairs[*count] = TB_LITERAL(tb_broadphase2d_pair){broadphase->items[first].id,
                                                         broadphase->items[second].id};
    }
    (*count)++;
}

size_t tb_broadphase2d_pairs(tb_broadphase2d *broadphase, tb_broadphase2d_pair *pairs,
                             size_t capacity)
{
    size_t count = 0;

    TB_ASSERT(broadphase != NULL);
    TB_ASSERT(pairs != NULL || capacity == 0);
    tb_broadphase2d_build(broadphase);
    for (size_t bucket = 0; bucket < broadphase->bucket_count; bucket++)
    {
        const size_t end = broadphase->starts[bucket + 1];

        for (size_t place = broadphase->starts[bucket]; place < end; place++)
        {
            const tb_broadphase2d_entry *const entry = &broadphase->entries[place];
            const tb_broadphase2d_item *const item = &broadphase->items[entry->item];

            for (size_t other_place = place + 1; other_place < end; other_place++)
            {
                const tb_broadphase2d_entry *const other = &broadphase->entries[other_place];
                const tb_broadphase2d_item *const other_item = &broadphase->items[other->item];

                if (other->column != entry->column || other->row != entry->row ||
                    !tb_aabb2d_overlaps(item->bounds, other_item->bounds))
                {
                    continue;
                }
                /* Two boxes share every cell their overlap lies in: the pair
                 * is counted in the first of them alone. */
                const int32_t column =
                    item->left > other_item->left ? item->left : other_item->left;
                const int32_t row = item->top > other_item->top ? item->top : other_item->top;
                if (column == entry->column && row == entry->row)
                {
                    tb_broadphase2d_add_pair(broadphase, entry->item, other->item, pairs, capacity,
                                             &count);
                }
            }
        }
    }
    /* What is kept apart is tested against everything else: against the
     * others kept apart once, by the one put in later. */
    for (size_t place = 0; place < broadphase->large_count; place++)
    {
        const size_t index = broadphase->large[place];
        const tb_broadphase2d_item *const item = &broadphase->items[index];

        for (size_t other = 0; other < broadphase->item_count; other++)
        {
            const tb_broadphase2d_item *const other_item = &broadphase->items[other];

            if (other == index || (other_item->is_large && other > index) ||
                !tb_aabb2d_overlaps(item->bounds, other_item->bounds))
            {
                continue;
            }
            tb_broadphase2d_add_pair(broadphase, other < index ? other : index,
                                     other < index ? index : other, pairs, capacity, &count);
        }
    }
    return count;
}
