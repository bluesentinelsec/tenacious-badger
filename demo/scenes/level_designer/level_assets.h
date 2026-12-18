/* The editor's assets: what is dragged into a level. The demo makes them
 * itself: an actor of each kind, and materials, which are colors. They are
 * in folders, shown through a filter, and each has a thumbnail that is
 * drawn into pixels when it is first wanted, a few a frame. It knows
 * nothing of the GUI or the renderer. */
#ifndef LEVEL_ASSETS_H
#define LEVEL_ASSETS_H

#include "level_world.h"

#include "badger/str.h"
#include "badger/text.h"

/* Pixels a side of a thumbnail, four bytes each: red, green, blue, alpha. */
#define LEVEL_THUMBNAIL_SIDE 64u
#define LEVEL_THUMBNAIL_BYTES ((size_t)LEVEL_THUMBNAIL_SIDE * LEVEL_THUMBNAIL_SIDE * 4u)
/* Every folder, to level_assets_filter(). */
#define LEVEL_FOLDER_ANY SIZE_MAX

typedef enum level_asset_type
{
    LEVEL_ASSET_ACTOR,    /* dropped on the ground, it is an actor of its kind */
    LEVEL_ASSET_MATERIAL, /* dropped on an actor, it is the actor's color */
    LEVEL_ASSET_TYPE_COUNT
} level_asset_type;

/* The folders, in the order a tree shows them. */
typedef enum level_folder_id
{
    LEVEL_FOLDER_ACTORS,
    LEVEL_FOLDER_MATERIALS,
    LEVEL_FOLDER_BASIC,     /* in Materials */
    LEVEL_FOLDER_GENERATED, /* in Materials */
    LEVEL_FOLDER_COUNT
} level_folder_id;

typedef enum level_thumbnail
{
    LEVEL_THUMBNAIL_NONE,   /* never asked for */
    LEVEL_THUMBNAIL_WANTED, /* waiting its turn to be drawn */
    LEVEL_THUMBNAIL_READY   /* drawn */
} level_thumbnail;

typedef struct level_asset
{
    char name[LEVEL_NAME_CAPACITY];
    level_asset_type type;
    size_t folder;     /* a level_folder_id */
    level_kind kind;   /* an actor's */
    tb_vec4 color;     /* a material's, and what an actor's thumbnail is drawn in */
    uint8_t thumbnail; /* a level_thumbnail */
} level_asset;

typedef struct level_assets
{
    level_asset *assets;
    size_t count;
    /* Those the filter shows, as indices of `assets`, in their order. */
    size_t *shown;
    size_t shown_count;
    /* Thumbnails waiting to be drawn, the first wanted first. */
    size_t *wanted;
    size_t wanted_count;
    size_t ready;      /* thumbnails drawn */
    uint64_t revision; /* grows when what is shown changes */
} level_assets;

/* The catalog: an actor of each kind, sixteen named materials, and
 * `generated` materials more, each of a color of its own. All are shown. */
void level_assets_init(level_assets *assets, size_t generated);
void level_assets_free(level_assets *assets);

/* A folder's name, and the folder it is in: LEVEL_FOLDER_ANY at the top. */
const char *level_folder_name(size_t folder);
size_t level_folder_parent(size_t folder);
/* A type's name: "Material". */
const char *level_asset_type_name(level_asset_type type);

/* Show the assets in a folder or in a folder in it (LEVEL_FOLDER_ANY for
 * every folder), of a type (LEVEL_ASSET_TYPE_COUNT for every type), whose
 * names hold the text searched for, whatever the case of its letters. */
void level_assets_filter(level_assets *assets, size_t folder, level_asset_type type,
                         tb_text search);

/* Ask for an asset's thumbnail: it waits its turn. Asking again does
 * nothing. */
void level_assets_want(level_assets *assets, size_t index);
/* Draw the thumbnail that has waited longest into LEVEL_THUMBNAIL_BYTES of
 * pixels. Returns its asset's index; SIZE_MAX when none waits. */
size_t level_assets_load_next(level_assets *assets, uint8_t *pixels);
/* Draw an asset's thumbnail: a lit ball for a material, a shape for an
 * actor's kind, over nothing. */
void level_asset_draw(const level_asset *asset, uint8_t *pixels);

#endif
