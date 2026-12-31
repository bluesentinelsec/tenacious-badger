/* An image from a file, a sprite sheet with its image, and a sheet's frame
 * drawn: what a 2D game does before anything else. The cases load real
 * files, written to a scratch directory, from the file system and through
 * a VFS, on the null backend; check that every failure names its reason
 * and its file and leaves nothing made; and check where a trimmed,
 * mirrored frame is placed, which needs no renderer at all. */
#include "badger/bitmap.h"
#include "badger/canvas.h"
#include "badger/fs.h"
#include "badger/gui.h"
#include "badger/path.h"
#include "badger/sprite.h"
#include "badger/str.h"
#include "badger/stream.h"
#include "badger/vfs.h"
#include "badger/window.h"

#include "badger/test.h"

#define TOLERANCE 1e-5f

/* ---------------------------------------------------------------------------
 * A frame as a sprite: no renderer.
 * ------------------------------------------------------------------------- */

/* A frame 16 by 24, trimmed to the 9 by 18 pixels at (3, 2) of it, kept at
 * (36, 0) of the image, with its pivot at its feet: (8, 24). */
static const tb_sprite_frame jump = {.name = "jump",
                                     .rect = {36, 0, 9, 18},
                                     .offset_x = 3,
                                     .offset_y = 2,
                                     .source_width = 16,
                                     .source_height = 24,
                                     .pivot_x = 8.0f,
                                     .pivot_y = 24.0f};

/* Where a sprite's top left is drawn, before it is turned. */
static tb_vec2 top_left_of(const tb_canvas_sprite *sprite)
{
    const float across = sprite->size.x < 0.0f ? -sprite->size.x : sprite->size.x;
    const float down = sprite->size.y < 0.0f ? -sprite->size.y : sprite->size.y;
    const tb_vec2 corner = {sprite->position.x - sprite->pivot.x * across,
                            sprite->position.y - sprite->pivot.y * down};

    return corner;
}

/* A trimmed frame is drawn where its pixels were in the untrimmed frame:
 * with the pivot at (100, 200), the frame's top left is at (92, 176), and
 * its pixels 3 right and 2 down of that. */
TB_TEST(canvas_frame, a_trimmed_frame_is_placed_by_its_pivot_and_its_trimming)
{
    const tb_canvas_sprite sprite = tb_canvas_sprite_from_frame(
        NULL, &jump, TB_TEMPORARY(tb_canvas_frame_placement, .position = {100.0f, 200.0f}));
    const tb_vec2 corner = top_left_of(&sprite);

    TB_TEST_EXPECT_INT(sprite.source.x, ==, 36);
    TB_TEST_EXPECT_INT(sprite.source.y, ==, 0);
    TB_TEST_EXPECT_UINT(sprite.source.width, ==, 9);
    TB_TEST_EXPECT_UINT(sprite.source.height, ==, 18);
    TB_TEST_EXPECT_FLOAT(sprite.size.x, ==, 9.0f);
    TB_TEST_EXPECT_FLOAT(sprite.size.y, ==, 18.0f);
    TB_TEST_EXPECT_FLOAT_NEAR(corner.x, 95.0f, TOLERANCE);
    TB_TEST_EXPECT_FLOAT_NEAR(corner.y, 178.0f, TOLERANCE);
    /* A zeroed placement tints nothing. */
    TB_TEST_EXPECT_FLOAT(sprite.tint.x, ==, 1.0f);
    TB_TEST_EXPECT_FLOAT(sprite.tint.w, ==, 1.0f);
    TB_TEST_EXPECT_FLOAT(sprite.rotation, ==, 0.0f);

    /* No placement at all is a zeroed one: the pivot at the origin. */
    const tb_canvas_sprite plain = tb_canvas_sprite_from_frame(NULL, &jump, NULL);
    TB_TEST_EXPECT_FLOAT_NEAR(top_left_of(&plain).x, -5.0f, TOLERANCE);
    TB_TEST_EXPECT_FLOAT_NEAR(top_left_of(&plain).y, -22.0f, TOLERANCE);
}

/* Scaled, the frame grows from its pivot; mirrored, it is mirrored about
 * its pivot, so that a character turned around keeps its feet in place: the
 * 9 pixels that were 5 left to 4 right of the pivot are 4 left to 5 right. */
TB_TEST(canvas_frame, a_frame_is_scaled_and_mirrored_about_its_pivot)
{
    tb_canvas_sprite sprite = tb_canvas_sprite_from_frame(NULL, &jump,
                                                          TB_TEMPORARY(tb_canvas_frame_placement,
                                                                       .position = {100.0f, 200.0f},
                                                                       .scale = {2.0f, 3.0f}));

    TB_TEST_EXPECT_FLOAT(sprite.size.x, ==, 18.0f);
    TB_TEST_EXPECT_FLOAT(sprite.size.y, ==, 54.0f);
    TB_TEST_EXPECT_FLOAT_NEAR(top_left_of(&sprite).x, 90.0f, TOLERANCE);
    TB_TEST_EXPECT_FLOAT_NEAR(top_left_of(&sprite).y, 134.0f, TOLERANCE);

    sprite = tb_canvas_sprite_from_frame(
        NULL, &jump,
        TB_TEMPORARY(tb_canvas_frame_placement, .position = {100.0f, 200.0f}, .rotation = 0.5f,
                     .flip_x = true, .tint = {1.0f, 0.0f, 0.0f, 0.5f}));
    /* A negative size is how the canvas mirrors. */
    TB_TEST_EXPECT_FLOAT(sprite.size.x, ==, -9.0f);
    TB_TEST_EXPECT_FLOAT(sprite.size.y, ==, 18.0f);
    TB_TEST_EXPECT_FLOAT_NEAR(top_left_of(&sprite).x, 96.0f, TOLERANCE);
    TB_TEST_EXPECT_FLOAT_NEAR(top_left_of(&sprite).y, 178.0f, TOLERANCE);
    TB_TEST_EXPECT_FLOAT(sprite.rotation, ==, 0.5f);
    TB_TEST_EXPECT_FLOAT(sprite.tint.y, ==, 0.0f);
    TB_TEST_EXPECT_FLOAT(sprite.tint.w, ==, 0.5f);

    /* A negative scale mirrors as a flip does, and both together do not. */
    sprite = tb_canvas_sprite_from_frame(
        NULL, &jump,
        TB_TEMPORARY(tb_canvas_frame_placement, .scale = {-2.0f, 1.0f}, .flip_y = true));
    TB_TEST_EXPECT_FLOAT(sprite.size.x, ==, -18.0f);
    TB_TEST_EXPECT_FLOAT(sprite.size.y, ==, -18.0f);
    /* Top to bottom, the 18 pixels 22 above to 4 above the pivot are 4 to 22 below. */
    TB_TEST_EXPECT_FLOAT_NEAR(top_left_of(&sprite).y, 4.0f, TOLERANCE);
    sprite = tb_canvas_sprite_from_frame(
        NULL, &jump,
        TB_TEMPORARY(tb_canvas_frame_placement, .scale = {-1.0f, 0.0f}, .flip_x = true));
    TB_TEST_EXPECT_FLOAT(sprite.size.x, ==, 9.0f);
}

TB_TEST(image_load, every_result_has_a_name)
{
    TB_TEST_EXPECT_STRING(tb_image_result_name(TB_IMAGE_OK), ==, "ok");
    TB_TEST_EXPECT_STRING(tb_image_result_name(TB_IMAGE_INVALID), ==, "invalid argument");
    TB_TEST_EXPECT_STRING(tb_image_result_name(TB_IMAGE_NO_MEMORY), ==, "out of memory");
    TB_TEST_EXPECT_STRING(tb_image_result_name(TB_IMAGE_TOO_LARGE), ==, "too large");
    TB_TEST_EXPECT_STRING(tb_image_result_name(TB_IMAGE_NOT_FOUND), ==, "not found");
    TB_TEST_EXPECT_STRING(tb_image_result_name(TB_IMAGE_NO_IMAGE), ==, "no image");
    TB_TEST_EXPECT_STRING(tb_image_result_name((tb_image_result)99), ==, "unknown result");
}

/* ---------------------------------------------------------------------------
 * Files.
 * ------------------------------------------------------------------------- */

#define PATH_CAPACITY 1024

/* A scratch directory of files, a VFS that mounts it at "art", and a
 * renderer on the null backend. */
typedef struct stage
{
    char directory[PATH_CAPACITY];
    char paths[8][PATH_CAPACITY]; /* The files written, to remove. */
    size_t path_count;
    tb_vfs *vfs;
    tb_window_system *system;
    tb_window *window;
    tb_renderer *renderer;
} stage;

/* The path of a file of the scratch directory, in the file system. */
static const char *file_path(stage *set, const char *name)
{
    char *const path = set->paths[set->path_count];
    const tb_path_view root = {set->directory, tb_str_length(set->directory)};
    const tb_path_view leaf = {name, tb_str_length(name)};
    size_t length = 0;

    TB_TEST_REQUIRE_UINT(set->path_count, <, TB_TEST_COUNT_OF(set->paths));
    TB_TEST_REQUIRE_UINT(
        tb_path_rooted_join(tb_fs_native_style(), root, leaf, path, PATH_CAPACITY, &length), ==,
        TB_PATH_OK);
    set->path_count++;
    return path;
}

static const char *write_file(stage *set, const char *name, const void *bytes, size_t length)
{
    const char *const path = file_path(set, name);

    TB_TEST_REQUIRE_UINT(
        tb_fs_write_file(TB_LITERAL(tb_path_view){path, tb_str_length(path)}, bytes, length), ==,
        TB_FS_OK);
    return path;
}

/* A PNG of 8 by 4 pixels: four cells of 2 by 2... of a color each. */
static const char *write_png(stage *set, const char *name)
{
    tb_bitmap *const bitmap = tb_bitmap_create(8, 4, TB_BITMAP_RGBA8, NULL);
    tb_stream stream = {0};
    size_t length = 0;

    for (uint32_t y = 0; y < 4; y++)
    {
        for (uint32_t x = 0; x < 8; x++)
        {
            tb_bitmap_set_pixel(
                bitmap, x, y,
                TB_LITERAL(tb_bitmap_color){(uint8_t)(x * 30), (uint8_t)(y * 60), 128, 255});
        }
    }
    tb_stream_open_buffer(NULL, &stream);
    TB_TEST_REQUIRE_UINT(tb_bitmap_write_png(bitmap, NULL, &stream, NULL), ==, TB_BITMAP_OK);
    const unsigned char *const bytes = tb_stream_buffer_bytes(&stream, &length);
    const char *const path = write_file(set, name, bytes, length);
    (void)tb_stream_close(&stream);
    tb_bitmap_destroy(bitmap);
    return path;
}

static void open_stage(stage *set)
{
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    tb_renderer_options options = {0};

    *set = TB_LITERAL(stage) TB_ZERO;
    if (tb_window_system_open(NULL, &set->system, NULL) != TB_WINDOW_OK)
    {
        TB_TEST_SKIP("no windowing here");
    }
    TB_TEST_REQUIRE_UINT(
        tb_window_create(set->system,
                         TB_TEMPORARY(tb_window_options, .title = "images", .width = 160,
                                      .height = 120, .fixed_size = true),
                         &set->window, NULL),
        ==, TB_WINDOW_OK);
    options.window = set->window;
    options.device = TB_LITERAL(tb_rhi_device_options){.backend = TB_RHI_BACKEND_NULL};
    if (tb_renderer_create(&options, &set->renderer, &error) != TB_RHI_OK)
    {
        tb_window_destroy(set->window);
        tb_window_system_close(set->system);
        TB_TEST_SKIP("no renderer: %s", error.message);
    }
    TB_TEST_REQUIRE_UINT(
        tb_fs_temp_directory(TB_LITERAL(tb_path_view){0}, set->directory, sizeof(set->directory)),
        ==, TB_FS_OK);
    set->vfs = tb_vfs_create(NULL);
    TB_TEST_REQUIRE_UINT(tb_vfs_mount_directory(set->vfs, "art", 3, set->directory, 0), ==,
                         TB_VFS_OK);
}

static void close_stage(stage *set)
{
    tb_vfs_destroy(set->vfs);
    for (size_t index = 0; index < set->path_count; index++)
    {
        const tb_path_view path = {set->paths[index], tb_str_length(set->paths[index])};

        /* A path asked for and never written is not there to remove. */
        (void)tb_fs_remove(path);
    }
    TB_TEST_EXPECT_UINT(
        tb_fs_remove(TB_LITERAL(tb_path_view){set->directory, tb_str_length(set->directory)}), ==,
        TB_FS_OK);
    tb_renderer_destroy(set->renderer);
    tb_window_destroy(set->window);
    tb_window_system_close(set->system);
}

/* The productivity target: an image from a file in three calls, load, draw
 * and destroy, from the file system and from a VFS alike. */
TB_TEST(image_load, an_image_from_a_file_is_load_draw_destroy)
{
    stage set = TB_ZERO;
    tb_image *image = NULL;
    tb_image_error error = {.result = TB_IMAGE_INVALID};
    tb_canvas_stats stats = {0};
    uint32_t width = 0;
    uint32_t height = 0;

    open_stage(&set);
    const char *const path = write_png(&set, "hero.png");

    TB_TEST_REQUIRE_UINT(tb_image_load(set.renderer, NULL, path, NULL, &image, &error), ==,
                         TB_IMAGE_OK);
    const tb_camera camera = tb_camera_orthographic(10.0f);
    TB_TEST_REQUIRE(
        tb_renderer_begin_frame(set.renderer, &camera, TB_LITERAL(tb_vec4){0, 0, 0, 1}));
    tb_canvas_draw_image(set.renderer, image, TB_LITERAL(tb_vec2){8, 8},
                         TB_LITERAL(tb_vec4){1, 1, 1, 1});
    tb_renderer_end_frame(set.renderer);
    tb_image_destroy(set.renderer, image);

    tb_canvas_stats_of(set.renderer, &stats);
    TB_TEST_EXPECT_UINT(stats.quads + stats.dropped, ==, 1);
    /* The error is left alone by a load that worked. */
    TB_TEST_EXPECT_UINT(error.result, ==, TB_IMAGE_INVALID);

    /* Through a VFS, with pixel art's filter. */
    TB_TEST_REQUIRE_UINT(
        tb_image_load(set.renderer, set.vfs, "art/hero.png",
                      TB_TEMPORARY(tb_image_load_options, .filter = TB_IMAGE_NEAREST), &image,
                      NULL),
        ==, TB_IMAGE_OK);
    tb_image_size(image, &width, &height);
    TB_TEST_EXPECT_UINT(width, ==, 8);
    TB_TEST_EXPECT_UINT(height, ==, 4);
    tb_image_destroy(set.renderer, image);
    close_stage(&set);
}

/* A load that fails says what failed and for which file, never only
 * "false", and leaves no image. */
TB_TEST(image_load, a_failed_load_names_its_reason_and_its_file)
{
    stage set = TB_ZERO;
    tb_image *image = (tb_image *)&set;
    tb_image_error error = TB_ZERO;

    open_stage(&set);
    const char *const png = write_png(&set, "hero.png");
    const char *const junk = write_file(&set, "junk.png", "not an image at all", 19);
    const char *const missing = file_path(&set, "missing.png");

    TB_TEST_EXPECT_UINT(tb_image_load(set.renderer, NULL, missing, NULL, &image, &error), ==,
                        TB_IMAGE_NOT_FOUND);
    TB_TEST_EXPECT_POINTER(image, ==, NULL);
    TB_TEST_EXPECT_UINT(error.result, ==, TB_IMAGE_NOT_FOUND);
    TB_TEST_EXPECT_STRING(error.path, ==, missing);
    TB_TEST_EXPECT(tb_str_starts_with(error.message, missing));
    TB_TEST_EXPECT(tb_str_ends_with(error.message, ": no such file"));

    image = (tb_image *)&set;
    TB_TEST_EXPECT_UINT(
        tb_image_load(set.renderer, set.vfs, "art/missing.png", NULL, &image, &error), ==,
        TB_IMAGE_NOT_FOUND);
    TB_TEST_EXPECT_POINTER(image, ==, NULL);
    TB_TEST_EXPECT_STRING(error.message, ==, "art/missing.png: no such file");

    TB_TEST_EXPECT_UINT(tb_image_load(set.renderer, NULL, junk, NULL, &image, &error), ==,
                        TB_IMAGE_UNKNOWN_FORMAT);
    TB_TEST_EXPECT_POINTER(image, ==, NULL);
    TB_TEST_EXPECT_STRING(error.path, ==, junk);
    TB_TEST_EXPECT(tb_str_starts_with(error.message, junk));

    /* An image wider than the caller allows. */
    TB_TEST_EXPECT_UINT(tb_image_load(set.renderer, NULL, png,
                                      TB_TEMPORARY(tb_image_load_options, .max_side = 4), &image,
                                      &error),
                        ==, TB_IMAGE_TOO_LARGE);
    TB_TEST_EXPECT_POINTER(image, ==, NULL);
    TB_TEST_EXPECT_UINT(error.result, ==, TB_IMAGE_TOO_LARGE);

    /* Nobody need ask why. */
    TB_TEST_EXPECT_UINT(tb_image_load(set.renderer, NULL, missing, NULL, &image, NULL), ==,
                        TB_IMAGE_NOT_FOUND);
    close_stage(&set);
}

/* The primitive under the load takes a bitmap of any format and layout,
 * and leaves it its caller's. */
TB_TEST(image_load, an_image_is_made_from_a_bitmap_of_any_format)
{
    stage set = TB_ZERO;
    uint32_t width = 0;
    uint32_t height = 0;

    open_stage(&set);
    tb_bitmap *const bgra = tb_bitmap_create(6, 5, TB_BITMAP_BGRA8, NULL);
    tb_bitmap_fill(bgra, TB_LITERAL(tb_bitmap_color){10, 20, 30, 255});
    tb_image *image = tb_image_create_from_bitmap(set.renderer, bgra, TB_IMAGE_NEAREST, "bgra");
    TB_TEST_REQUIRE_POINTER(image, !=, NULL);
    tb_image_size(image, &width, &height);
    TB_TEST_EXPECT_UINT(width, ==, 6);
    TB_TEST_EXPECT_UINT(height, ==, 5);
    tb_image_destroy(set.renderer, image);

    /* A region of a wider bitmap: its rows are its parent's stride apart. */
    tb_bitmap *const region =
        tb_bitmap_wrap_region(bgra, TB_LITERAL(tb_bitmap_rect){1, 1, 3, 2}, NULL);
    image = tb_image_create_from_bitmap(set.renderer, region, TB_IMAGE_LINEAR, NULL);
    TB_TEST_REQUIRE_POINTER(image, !=, NULL);
    tb_image_size(image, &width, &height);
    TB_TEST_EXPECT_UINT(width, ==, 3);
    TB_TEST_EXPECT_UINT(height, ==, 2);
    tb_image_destroy(set.renderer, image);
    tb_bitmap_destroy(region);
    tb_bitmap_destroy(bgra);
    close_stage(&set);
}

static const char hero_sheet[] =
    "{\"format\":\"badger-sprites\",\"version\":1,\"image\":\"hero.png\","
    "\"grid\":{\"name\":\"walk\",\"imageWidth\":8,\"imageHeight\":4,"
    "\"cellWidth\":2,\"cellHeight\":2},"
    "\"animations\":[{\"name\":\"walk\",\"loop\":\"loop\",\"steps\":["
    "{\"frame\":\"walk_0\",\"duration\":100},{\"frame\":\"walk_1\",\"duration\":100}]}]}";

/* A sheet and its image in one call, the image found beside the sheet's
 * file; then a frame of it drawn. */
TB_TEST(image_load, a_sheet_loads_with_the_image_it_names)
{
    stage set = TB_ZERO;
    tb_sprite_sheet *sheet = NULL;
    tb_image *image = NULL;
    tb_image_error error = TB_ZERO;
    tb_canvas_stats stats = {0};
    uint32_t width = 0;
    uint32_t height = 0;

    open_stage(&set);
    (void)write_png(&set, "hero.png");
    const char *const path =
        write_file(&set, "hero.sprites.json", hero_sheet, sizeof(hero_sheet) - 1u);

    TB_TEST_REQUIRE_UINT(
        tb_image_load_sheet(set.renderer, NULL, path, NULL, &sheet, &image, &error), ==,
        TB_IMAGE_OK);
    TB_TEST_EXPECT_UINT(tb_sprite_sheet_frame_count(sheet), ==, 8);
    TB_TEST_EXPECT_UINT(tb_sprite_sheet_animation_count(sheet), ==, 1);
    tb_image_size(image, &width, &height);
    TB_TEST_EXPECT_UINT(width, ==, 8);

    /* A player's frame, drawn: the whole of playing a sprite. */
    tb_sprite_player player = TB_SPRITE_PLAYER_INIT;
    TB_TEST_REQUIRE(tb_sprite_player_play(&player, sheet, "walk"));
    (void)tb_sprite_player_advance(&player, 0.15, NULL);
    TB_TEST_EXPECT_STRING(tb_sprite_player_frame(&player)->name, ==, "walk_1");
    const tb_camera camera = tb_camera_orthographic(10.0f);
    TB_TEST_REQUIRE(
        tb_renderer_begin_frame(set.renderer, &camera, TB_LITERAL(tb_vec4){0, 0, 0, 1}));
    tb_canvas_draw_sprite_frame(
        set.renderer, image, tb_sprite_player_frame(&player),
        TB_TEMPORARY(tb_canvas_frame_placement, .position = {40, 40}, .flip_x = true));
    tb_canvas_draw_sprite_frame(set.renderer, image, tb_sprite_sheet_frame(sheet, 0), NULL);
    tb_renderer_end_frame(set.renderer);
    tb_canvas_stats_of(set.renderer, &stats);
    TB_TEST_EXPECT_UINT(stats.quads + stats.dropped, ==, 2);
    tb_image_destroy(set.renderer, image);
    tb_sprite_sheet_destroy(sheet);

    /* Through a VFS, the image is beside the sheet in the VFS. */
    TB_TEST_REQUIRE_UINT(tb_image_load_sheet(set.renderer, set.vfs, "art/hero.sprites.json", NULL,
                                             &sheet, &image, &error),
                         ==, TB_IMAGE_OK);
    TB_TEST_EXPECT_UINT(tb_sprite_sheet_frame_count(sheet), ==, 8);
    tb_image_destroy(set.renderer, image);
    tb_sprite_sheet_destroy(sheet);
    close_stage(&set);
}

/* A sheet whose file is broken, names no image, or names one that is not
 * there fails with the file at fault, and leaves neither a sheet nor an
 * image. */
TB_TEST(image_load, a_sheet_that_fails_says_which_file_and_leaves_nothing)
{
    static const char no_image[] = "{\"format\":\"badger-sprites\",\"version\":1,"
                                   "\"grid\":{\"name\":\"a\",\"imageWidth\":8,\"imageHeight\":4,"
                                   "\"cellWidth\":2,\"cellHeight\":2}}";
    stage set = TB_ZERO;
    tb_sprite_sheet *sheet = (tb_sprite_sheet *)&set;
    tb_image *image = (tb_image *)&set;
    tb_image_error error = TB_ZERO;

    open_stage(&set);
    const char *const lonely =
        write_file(&set, "lonely.sprites.json", hero_sheet, sizeof(hero_sheet) - 1u);
    const char *const broken = write_file(&set, "broken.sprites.json", "{\"format\":", 10);
    const char *const bare = write_file(&set, "bare.sprites.json", no_image, sizeof(no_image) - 1u);
    const char *const missing = file_path(&set, "missing.sprites.json");

    /* The sheet is read, and its image, hero.png, is not there. */
    TB_TEST_EXPECT_UINT(
        tb_image_load_sheet(set.renderer, NULL, lonely, NULL, &sheet, &image, &error), ==,
        TB_IMAGE_NOT_FOUND);
    TB_TEST_EXPECT_POINTER(sheet, ==, NULL);
    TB_TEST_EXPECT_POINTER(image, ==, NULL);
    TB_TEST_EXPECT(tb_str_ends_with(error.path, "hero.png"));
    TB_TEST_EXPECT(tb_str_ends_with(error.message, "hero.png: no such file"));

    TB_TEST_EXPECT_UINT(tb_image_load_sheet(set.renderer, set.vfs, "art/lonely.sprites.json", NULL,
                                            &sheet, &image, &error),
                        ==, TB_IMAGE_NOT_FOUND);
    TB_TEST_EXPECT_STRING(error.path, ==, "art/hero.png");

    TB_TEST_EXPECT_UINT(
        tb_image_load_sheet(set.renderer, NULL, broken, NULL, &sheet, &image, &error), ==,
        TB_IMAGE_SHEET_INVALID);
    TB_TEST_EXPECT_STRING(error.path, ==, broken);
    TB_TEST_EXPECT(tb_str_starts_with(error.message, broken));
    TB_TEST_EXPECT_UINT(tb_image_load_sheet(set.renderer, set.vfs, "art/broken.sprites.json", NULL,
                                            &sheet, &image, &error),
                        ==, TB_IMAGE_SHEET_INVALID);
    TB_TEST_EXPECT_STRING(error.path, ==, "art/broken.sprites.json");

    TB_TEST_EXPECT_UINT(tb_image_load_sheet(set.renderer, NULL, bare, NULL, &sheet, &image, &error),
                        ==, TB_IMAGE_NO_IMAGE);
    TB_TEST_EXPECT_STRING(error.path, ==, bare);
    TB_TEST_EXPECT(tb_str_ends_with(error.message, ": no image"));

    TB_TEST_EXPECT_UINT(
        tb_image_load_sheet(set.renderer, NULL, missing, NULL, &sheet, &image, &error), ==,
        TB_IMAGE_NOT_FOUND);
    TB_TEST_EXPECT_STRING(error.path, ==, missing);
    TB_TEST_EXPECT_UINT(tb_image_load_sheet(set.renderer, set.vfs, "art/missing.sprites.json", NULL,
                                            &sheet, &image, &error),
                        ==, TB_IMAGE_NOT_FOUND);
    TB_TEST_EXPECT_POINTER(sheet, ==, NULL);
    TB_TEST_EXPECT_POINTER(image, ==, NULL);
    close_stage(&set);
}

/* An image cut by a grid, with no file for the sheet: the cells are counted
 * from the image's own size. */
TB_TEST(image_load, an_image_is_cut_into_a_sheet_by_a_grid)
{
    stage set = TB_ZERO;
    tb_sprite_sheet *sheet = NULL;
    tb_image *image = NULL;
    tb_image_error error = TB_ZERO;

    open_stage(&set);
    const char *const path = write_png(&set, "tiles.png");
    const tb_sprite_grid grid = {.name = "tile", .cell_width = 4, .cell_height = 2};

    TB_TEST_REQUIRE_UINT(
        tb_image_load_grid(set.renderer, NULL, path, &grid, NULL, &sheet, &image, &error), ==,
        TB_IMAGE_OK);
    TB_TEST_EXPECT_UINT(tb_sprite_sheet_frame_count(sheet), ==, 4);
    TB_TEST_EXPECT_UINT(tb_sprite_sheet_find_frame(sheet, "tile_3"), ==, 3);
    TB_TEST_EXPECT_INT(tb_sprite_sheet_frame(sheet, 3)->rect.x, ==, 4);
    TB_TEST_EXPECT_INT(tb_sprite_sheet_frame(sheet, 3)->rect.y, ==, 2);
    TB_TEST_EXPECT_STRING(tb_sprite_sheet_image(sheet), ==, path);
    tb_image_destroy(set.renderer, image);
    tb_sprite_sheet_destroy(sheet);

    /* A grid with no name cuts nothing, and the image loaded for it is
     * destroyed again. */
    const tb_sprite_grid nameless = {.cell_width = 4, .cell_height = 2};
    TB_TEST_EXPECT_UINT(tb_image_load_grid(set.renderer, set.vfs, "art/tiles.png", &nameless, NULL,
                                           &sheet, &image, &error),
                        ==, TB_IMAGE_SHEET_INVALID);
    TB_TEST_EXPECT_POINTER(sheet, ==, NULL);
    TB_TEST_EXPECT_POINTER(image, ==, NULL);
    TB_TEST_EXPECT_STRING(error.path, ==, "art/tiles.png");
    TB_TEST_EXPECT_UINT(tb_image_load_grid(set.renderer, set.vfs, "art/none.png", &grid, NULL,
                                           &sheet, &image, &error),
                        ==, TB_IMAGE_NOT_FOUND);
    TB_TEST_EXPECT_POINTER(sheet, ==, NULL);
    close_stage(&set);
}

/* An image widget is given a path: it loads the image, owns it, and
 * destroys it with itself or when it is given another; a file that is not
 * there still gives a widget, and says why it shows nothing. */
TB_TEST(image_load, an_image_widget_takes_a_path)
{
    stage set = TB_ZERO;
    tb_image_error error = TB_ZERO;
    uint32_t width = 0;
    uint32_t height = 0;

    open_stage(&set);
    const char *const path = write_png(&set, "hero.png");
    tb_gui *const gui = tb_gui_create(NULL);

    const tb_widget picture = tb_image_widget(
        tb_gui_root(gui), TB_TEMPORARY(tb_image_widget_desc, .path = path, .renderer = set.renderer,
                                       .filter = TB_IMAGE_NEAREST, .error = &error));
    TB_TEST_REQUIRE_POINTER(tb_image_widget_image(picture), !=, NULL);
    TB_TEST_EXPECT_UINT(error.result, ==, TB_IMAGE_OK);
    tb_image_size(tb_image_widget_image(picture), &width, &height);
    TB_TEST_EXPECT_UINT(width, ==, 8);
    TB_TEST_EXPECT_UINT(height, ==, 4);

    /* Through a VFS; then given none, which destroys the one it loaded. */
    const tb_widget other =
        tb_image_widget(tb_gui_root(gui), TB_TEMPORARY(tb_image_widget_desc, .path = "art/hero.png",
                                                       .renderer = set.renderer, .vfs = set.vfs));
    TB_TEST_EXPECT_POINTER(tb_image_widget_image(other), !=, NULL);
    TB_TEST_EXPECT(tb_image_widget_set_image(other, NULL));
    TB_TEST_EXPECT_POINTER(tb_image_widget_image(other), ==, NULL);

    const tb_widget empty = tb_image_widget(
        tb_gui_root(gui), TB_TEMPORARY(tb_image_widget_desc, .path = "art/none.png",
                                       .renderer = set.renderer, .vfs = set.vfs, .error = &error));
    TB_TEST_EXPECT(tb_widget_alive(empty));
    TB_TEST_EXPECT_POINTER(tb_image_widget_image(empty), ==, NULL);
    TB_TEST_EXPECT_UINT(error.result, ==, TB_IMAGE_NOT_FOUND);
    TB_TEST_EXPECT_STRING(error.message, ==, "art/none.png: no such file");

    /* One destroyed by itself, and the rest with the GUI: the leak check
     * of the suite sees an image left behind. */
    tb_widget_destroy(picture);
    tb_gui_destroy(gui);
    close_stage(&set);
}
